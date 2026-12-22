#include "Slic3r/Biz/Preset/PresetInteractor.hpp"

#include "Slic3r/Domain/ConfigDefsFDM.hpp"
#include "Slic3r/Domain/ConfigContainer.hpp"
#include "Slic3r/Domain/Types.hpp"
#include "Slic3r/Assert.hpp"
#include "Slic3r/Uuid.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Biz/Preset/HwConfigEvaluator.hpp"
#include "Slic3r/Biz/Preset/HwBundleEvaluator.hpp"
#include "Slic3r/Biz/Preset/PresetEvaluator.hpp"
#include "Slic3r/Biz/Preset/IO/BundleLoader.hpp"
#include "Slic3r/Biz/Preset/IO/PresetSaver.hpp"
#include "Slic3r/Biz/Preset/IPresetChangedListener.hpp"
#include "Slic3r/Biz/Preset/IMatDbLinkChecker.hpp"
#include "Slic3r/Biz/Preset/IPrinterChangeAdapter.hpp"
#include "Slic3r/Biz/Preset/ProjectPresetView.hpp"
#include "Slic3r/Biz/Preset/PresetCollectionEvaluator.hpp"

#include "Slic3r/Biz/PrintToolConfigObservableList.hpp"
#include "Slic3r/Biz/OverridableConfigBoxObservableList.hpp"
#include "Slic3r/Biz/BackupStore.hpp"

#include "tbb/parallel_for.h"
#include "tbb/blocked_range.h"

#include "Slic3r/Version.hpp"
#include "Slic3r/Biz/Preset/IO/PresetLoader.hpp"

#include <vector>
#include <string>
#include <boost/algorithm/string.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/filesystem/operations.hpp>
#include <Slic3r/Log.hpp>
#include <magic_enum/magic_enum.hpp>

using Slic3r::Domain::Vec2d;
using Slic3r::Domain::Vec2ds;

namespace Slic3r::Biz::Preset {
namespace {

void dump_ep_info(const Domain::Preset::EvaluatedPrinterPreset& preset)
{
    SPDLOG_INFO("HwConfig: {} ({})", preset.hw_config.name, preset.hw_config.id);
    SPDLOG_INFO("Printer: {} ({})", preset.preset.name, preset.preset.id);
    for (const auto& p : preset.prints) {
        SPDLOG_INFO("-------------------------------------------------");
        SPDLOG_INFO("Print: {} ({})", p.preset.name, p.preset.id);
        size_t idx = 0;
        for (const auto& tvs : p.tools) {
            if (idx > 0)
                SPDLOG_INFO("................................................");
            idx++;
            SPDLOG_INFO("Tool {}", idx);
            for (const auto& t : tvs) {
                SPDLOG_INFO("- {} ({})", t.preset.name, t.preset.id);
            }

            size_t tool_idx = 0;
            SPDLOG_INFO("-------------------------------------------------");
            SPDLOG_INFO("Materials:");
            SPDLOG_INFO("-------------------------------------------------");
            for (const auto& tool_mats : p.materials) {
                if (tool_idx > 0)
                    SPDLOG_INFO("................................................");
                tool_idx++;
                SPDLOG_INFO("Tool {}", tool_idx);
                for (const auto& mat : tool_mats) {
                    SPDLOG_INFO("- {} ({})", mat.preset.name, mat.preset.id);
                }
            }
            SPDLOG_INFO("-------------------------------------------------");
        }
    }
}


void append_evaluated_presets_to_runtime(
    RuntimePresets& runtime_presets,
    const Domain::Preset::HwPrinterConfig& hw_config,
    const PresetEvaluator::EvaluatedPrinterPresets& epps
)
{
    auto& dest_printers = runtime_presets.printer[hw_config.id];
    for (const auto& epp : epps) {
        if (runtime_presets.find_printer_preset_by_id(hw_config.id, epp.preset.id) == nullptr) {
            dest_printers.push_back(epp.preset);
        }

        const RuntimePresets::HwConfigPrinterKey printer_key{hw_config.id, epp.preset.id};

        for (const auto& p : epp.prints) {
            if (runtime_presets.find_print_preset_by_id(printer_key, p.preset.id) == nullptr) {
                runtime_presets.print[printer_key].push_back(p.preset);
            }

            const RuntimePresets::HwConfingPrinterPrintKey print_key{
                hw_config.id,
                epp.preset.id,
                p.preset.id
            };

            size_t tool_idx = 0;
            for (const auto& tools : p.tools) {
                for (const auto& tool : tools) {
                    if (runtime_presets.find_tool_print_preset_by_id(print_key, tool_idx, tool.preset.id) != nullptr) {
                        continue;
                    }
                    runtime_presets.add_tool_print(print_key, hw_config, tool_idx, tool.preset);
                }
                tool_idx++;
            }

            size_t material_idx = 0;
            for (const auto& materials : p.materials) {
                for (const auto& material : materials) {
                    if (runtime_presets.find_material_preset_by_id(print_key, material_idx, material.preset.id) != nullptr) {
                        continue;
                    }
                    runtime_presets
                        .add_material(print_key, hw_config, material_idx, material.preset);
                }
                material_idx++;
            }
        }
    }
}


} // namespace

bool PresetItem::preset_runtime_only() const
{
    return origin == Domain::Preset::PresetOrigin::Runtime;
}

std::string PresetItem::ui_preset_name() const
{
    switch (origin) {
    case Domain::Preset::PresetOrigin::System:
        return name;

    case Domain::Preset::PresetOrigin::Runtime:
        //TRN {} is preset name
        return fmt::format(fmt::runtime(_u8L("(From 3mf) {}")), name);

    case Domain::Preset::PresetOrigin::User:
        //TRN {} is preset name
        return fmt::format(fmt::runtime(_u8L("(User) {}")), name);
    }

    UNREACHABLE();
    return "";
}

std::string PresetItem::ui_hw_config_name() const
{
    if (hw_printer_config_runtime_only) {
        //TRN {} is preset name
        return fmt::format(fmt::runtime(_u8L("(From 3mf) {}")), hw_printer_config_name);
    }
    return hw_printer_config_name;
}

PresetInteractor::PresetInteractor(
    Domain::Workbench& workbench,
    Scene::SceneInteractor& scene_interactor,
    BackupStore& backup_store,
    Slicing::SlicingInteractor& slicing_interactor
) :
    m_workbench(workbench),
    m_scene_interactor(scene_interactor),
    m_slicing_interactor(slicing_interactor),
    m_backup_store(backup_store),
    m_object_settings_interactor(
        m_object_settings_interactor_accessor,
        m_workbench,
        scene_interactor,
        *this
    ),
    m_printer_cbi(&scene_interactor, &slicing_interactor, m_printer_cbi_accessor),
    m_print_tool_cbi(m_workbench, scene_interactor, slicing_interactor, m_print_tool_cbi_accessor)
{

    add_listener<IPresetChangedListener>(&m_object_settings_interactor);
}

void PresetInteractor::set_material_selection_persistence(
    MaterialSelectionLoadCallback load_callback,
    MaterialSelectionSaveCallback save_callback
)
{
    m_material_selection_load_callback = std::move(load_callback);
    m_material_selection_save_callback = std::move(save_callback);
}

bool PresetInteractor::has_persisted_material_selection(const std::string& printer_preset_id) const
{
    if (!m_material_selection_load_callback)
        return false;
    const auto selection = m_material_selection_load_callback(printer_preset_id);
    return selection && std::any_of(selection->begin(), selection->end(),
                                    [](const std::string& id) { return !id.empty(); });
}

void PresetInteractor::restore_persisted_materials_for_loaded_project(Domain::SelectionId project_id)
{
    auto& pending = get_or_create_project_context(project_id).pending_material_restores;
    for (const auto& container : m_workbench.project(project_id).config_containers()) {
        if (container->print_technology() == Domain::PrinterTechnology::FFF)
            pending.insert(container->id().id);
    }
}

void PresetInteractor::update_vendor_presets(std::mutex& mut, Domain::Preset::Bundle& preset_bundle, const std::string& vendor_id)
{
    spdlog::stopwatch sw;
    auto& mut_vendor_bundle = preset_bundle.vendor_bundles.at(vendor_id);

    auto upgrade_hw_config_features =
        [&preset_bundle, &vendor_id, this](Domain::Preset::HwPrinterConfig& hw_config)
    {
        if (hw_config.vendor_id == vendor_id) {
            auto result = migrate_hw_config(preset_bundle, hw_config);
            if (!result.has_value()) {
                SPDLOG_WARN(
                    "Error updating hw_config (name: {}, id: {}) features upgrade failed with error: {}",
                    hw_config.name,
                    hw_config.id,
                    result.error()
                );
            }
        }
    };

    for (auto& hw_config : preset_bundle.printer_configs | std::views::values) {
        upgrade_hw_config_features(hw_config);
    }

    for (auto& hw_config : mut_vendor_bundle.printer_configs) {
        upgrade_hw_config_features(hw_config);
    }

    for (auto& p : m_project_contexts | std::views::values) {
        for (auto& hw_config : p.runtime_presets.printer_configs | std::views::values) {
            upgrade_hw_config_features(hw_config);
        }

        if (p.invalid_hw_config.has_value() && p.invalid_hw_config->vendor_id == vendor_id) {
            p.invalid_hw_config = std::nullopt;
            // change_hw_config_and_validate() works on the selected project only
            if (p.project_id == m_selected_project_id) {
                change_hw_config_and_validate(p.project_id, [](auto&){});
            }
        }
    }

    for (auto& p : m_workbench.projects() | std::views::values) {
        for (auto& cc : p.config_containers()) {
            upgrade_hw_config_features(cc->mutable_selected_preset().hw_config);
        }
    }


    const auto& vendor_bundle = mut_vendor_bundle;

    // Update presets for global hw configs
    PresetEvaluator preset_evaluator{vendor_bundle.presets, vendor_bundle.vendor_data.info};
    tbb::parallel_for(
        tbb::blocked_range<size_t>(0, vendor_bundle.printer_configs.size()),
        [&](const tbb::blocked_range<size_t>& r) {
            for (size_t i = r.begin(); i != r.end(); ++i) {
                try {
                    const auto& hw_config = vendor_bundle.printer_configs[i];
                    auto epps = preset_evaluator.evaluate(hw_config, true);
                    {
                        std::lock_guard<std::mutex> guard(mut);
                        preset_bundle.evaluated_presets[hw_config.id] = std::move(epps);
                    }
                } catch (const std::exception& e) {
                    SPDLOG_ERROR("{}", e.what());
                }
            }
        }
    );

    // Update presets for runtime per-project hw configs
    std::vector<std::pair<size_t, std::string_view>> project_id_and_hw_config_id_pairs;
    for (auto& [p_id, ctx] : m_project_contexts) {
        for (const auto& hw_id: ctx.runtime_presets.printer_configs | std::views::keys) {
            project_id_and_hw_config_id_pairs.emplace_back(p_id, hw_id);
        }

        auto& rtp = ctx.runtime_presets;
        const auto pred = [](const auto& p){ return p.origin != Domain::Preset::PresetOrigin::Runtime; };
        const auto erase_non_runtime = [&pred]<typename RangeT>(RangeT&& range) {
            for (auto& ps : range) {
                std::erase_if(ps, pred);
            }
        };

        erase_non_runtime(rtp.printer | std::views::values);
        erase_non_runtime(rtp.print | std::views::values);
        erase_non_runtime(rtp.tool_print | std::views::values | std::views::join);
        erase_non_runtime(rtp.material | std::views::values | std::views::join);
    }

    tbb::parallel_for(tbb::blocked_range<size_t>(0, project_id_and_hw_config_id_pairs.size()), [&](const tbb::blocked_range<size_t>& range)
    {
        for (size_t i = range.begin(); i != range.end(); ++i) {
            size_t project_id;
            std::string_view hw_id;
            std::tie(project_id, hw_id) = project_id_and_hw_config_id_pairs.at(i);
            auto& ctx = m_project_contexts.at(project_id);
            const auto& hw_config = ctx.runtime_presets.printer_configs.at(std::string(hw_id));

            try {
                auto epps = preset_evaluator.evaluate(hw_config, true);
                {
                    std::lock_guard<std::mutex> guard(mut);
                    append_evaluated_presets_to_runtime(ctx.runtime_presets, hw_config, epps);
                }
            } catch (const std::exception& e) {
                SPDLOG_ERROR("{}", e.what());
            }
        }
    });

    SPDLOG_TRACE("Update vendor {} presets took {} secs", vendor_id, sw);

}

void PresetInteractor::load_preset_bundle(const IO::BundlePaths& bundle_paths)
{
    m_material_selection_cache.clear();
    const bool first_load = !m_workbench.has_preset_bundle();
    std::optional<Domain::Preset::Bundle> preset_bundle_opt;
#if !defined(NDEBUG) && !DEBUG_CONDITION_EVAL && SLIC3R_DEBUG_PRESET_CACHE
    namespace fs = boost::filesystem;
    const std::string bundle_cache_filename = fs::path(fs::path(Slic3r::data_dir()) / "cache" / "bundle_cache").string();
    preset_bundle_opt = IO::deserialize_bundle(bundle_cache_filename, bundle_paths, Slic3r::VERSION);
#endif
    if (! preset_bundle_opt) {
        if (bundle_paths.populate_local_bundle) {
            IO::populate_local_bundle(bundle_paths);
        }
        preset_bundle_opt = std::make_optional(IO::load_bundle(bundle_paths));
        Domain::Preset::Bundle& preset_bundle = *preset_bundle_opt;
        // copy over printer configs from original bundle, so these are not lost on reload
        if (m_workbench.has_preset_bundle()) {
            // Copy over original hw_configs (to preserve them between loads
            std::ranges::copy(
                m_workbench.preset_bundle().printer_configs
                    | std::views::filter(
                        [&preset_bundle](const auto& hw_config)
                        {
                            // filter out removed vendors
                            return preset_bundle.vendor_bundles.contains(
                                hw_config.second.vendor_id
                            );
                        }
                    ),
                std::inserter(preset_bundle.printer_configs, preset_bundle.printer_configs.end())
            );

            for (const auto& hw_config : preset_bundle.printer_configs | std::views::values) {
                auto& vendor_bundle = preset_bundle.vendor_bundles.at(hw_config.vendor_id);
                vendor_bundle.printer_configs.push_back(hw_config);
            }
        }

        // TODO: remove this when config wizard is ready
        {
            HwConfigEvaluator config_eval;
            for (auto& [vendor, vendor_bundle] : preset_bundle.vendor_bundles) {
                if (std::ranges::any_of(
                        preset_bundle.printer_configs | std::views::values,
                        [&](const auto& hw_config) { return hw_config.vendor_id == vendor; }
                    ))
                {
                    continue;
                }
                for (const auto& hw_printer_template : vendor_bundle.vendor_data.printer_configs) {
                    auto printer_config = config_eval.create_printer_config(
                        hw_printer_template,
                        vendor_bundle.vendor_data
                    );
                    preset_bundle.printer_configs.emplace(printer_config.id, printer_config);
                    vendor_bundle.printer_configs.emplace_back(std::move(printer_config));
                }
            }
        }

        preset_bundle.evaluated_presets.clear();
        std::mutex mut;

        for (const auto& vendor_id : preset_bundle.vendor_bundles | std::views::keys) {
            update_vendor_presets(mut, preset_bundle, vendor_id);
        }
#if !defined(NDEBUG) && !DEBUG_CONDITION_EVAL && SLIC3R_DEBUG_PRESET_CACHE
        IO::serialize_bundle(bundle_cache_filename, *preset_bundle_opt, bundle_paths, Slic3r::VERSION);
#endif
    }

    m_bundle_paths = bundle_paths;

    // do not save it now, as we create it anyway again
    // IO::save_bundle_configs(preset_bundle, config_path);

    m_workbench.set_preset_bundle(std::move(*preset_bundle_opt));
    if (first_load) {
        if (m_bundle_paths.persist_last_selection) {
            if (auto res = IO::load_last_selection_state(m_bundle_paths); res.has_value()) {
                m_last_selection = std::move(res.value());
            } else {
                SPDLOG_ERROR("Loading last selection state failed: {}", res.error());
            }
        }
        // A reloaded bundle takes the printer configurations over from the previous one.
        restore_last_selection_hw_config();
    }
    if (m_selected_project_id != Domain::INVALID_ID) {
        ListenerInvokeLaterBag bag;
        if (!fill_printer_configs(false, bag)) {
            select_printer_config_internal(mutable_selected_printer_preset().hw_config.id, false, bag);
        }
        fill_selected_material_cbis(mutable_selected_printer_preset(), true);
        bag.add([this]
        {
            invoke_listeners<IPresetChangedListener>(
                [](IPresetChangedListener* listener)
                {
                    listener->on_preset_bundles_reloaded();
                }
            );
        });
    } else {
        invoke_listeners<IPresetChangedListener>(
            [](IPresetChangedListener* listener)
            {
                listener->on_preset_bundles_initialized();
            }
        );
    }
}

void PresetInteractor::restore_last_selection_hw_config()
{
    if (!m_last_selection.has_value()) {
        return;
    }

    Domain::Preset::HwPrinterConfig hw_config = m_last_selection->hw_config;
    if (const auto migrated = migrate_hw_config(hw_config); !migrated.has_value()) {
        SPDLOG_WARN(
            "Last selected printer configuration '{}' is not used: {}",
            hw_config.name,
            migrated.error()
        );
        m_last_selection.reset();
        return;
    }

    auto& preset_bundle = m_workbench.preset_bundle();

    // The names are not taken over: they follow the printer, tools and feeders as the vendor
    // names them now. The migration has checked that the vendor knows all of them.
    const auto& vendor_data = preset_bundle.vendor_bundles.at(hw_config.vendor_id).vendor_data;
    hw_config.name       = Domain::Preset::suggest_name(hw_config, vendor_data, false);
    hw_config.short_name = Domain::Preset::suggest_name(hw_config, vendor_data, true);

    // The repository version changes with every update of the presets, so it does not make the
    // last selected configuration a different one.
    Domain::Preset::HwPrinterConfig probe = hw_config;
    for (const auto& bundle_config : preset_bundle.printer_configs | std::views::values) {
        probe.repo_version = bundle_config.repo_version;
        if (bundle_config.has_same_values(probe)) {
            m_last_selection->hw_config = bundle_config;
            return;
        }
    }

    if (preset_bundle.printer_configs.contains(hw_config.id)) {
        hw_config.id = generate_uuid();
    }

    auto new_presets = evaluate_new_hw_config(hw_config);
    if (!new_presets.has_value()) {
        SPDLOG_WARN(
            "Last selected printer configuration '{}' is not used: "
            "no system printer preset is available for it",
            hw_config.name
        );
        m_last_selection.reset();
        return;
    }

    preset_bundle.evaluated_presets[hw_config.id] =
        std::move(new_presets->evaluated_presets.at(hw_config.id));
    preset_bundle.printer_configs[hw_config.id] = hw_config;
    preset_bundle.vendor_bundles.at(hw_config.vendor_id).printer_configs.push_back(hw_config);
    m_last_selection->hw_config = std::move(hw_config);
}

namespace {
template <typename Fdm, typename Sla>
std::string get_string(const Domain::Preset::EvaluatedPreset<Fdm, Sla>& p, const std::string& item_name)
{
    const auto* item = p.config_box().items.find(item_name);
    if (item == nullptr)
        return "";
    return item->value().template get<std::string>();
}

template <typename FdmConfigT, typename SlaConfigT>
const std::string* get_system_counterpart_id(
    const Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT>& preset
)
{
    auto it = preset.features.find(IO::FEATURE_BASED_ID);
    if (it != preset.features.end()) {
        return &std::get<std::string>(it->second);
    }
    if (preset.origin == Domain::Preset::PresetOrigin::System) {
        return &preset.id;
    }

    return nullptr;
}

template <typename FdmConfigT, typename SlaConfigT>
const Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT>& get_system_counterpart(
    const Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT>& preset,
    std::function<const Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT>(const std::string& id)>& preset_getter
)
{
    return preset_getter(get_system_counterpart_id(preset));
}

template <typename FdmConfigT, typename SlaConfigT>
std::vector<std::string> save_preset(
    const IO::BundlePaths& paths,
    const std::string& vendor_id,
    const std::string& repo_id,
    Domain::Preset::Bundle& bundle,
    Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT>& t,
    const Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT>* system,
    const KeySet& item_names_to_omit,
    const Domain::Preset::PresetNames& names,
    std::string&& new_name
)
{

    const bool needs_copy = t.origin != Domain::Preset::PresetOrigin::User;
    const bool is_new =
        std::ranges::none_of(names, [&](const auto& name) { return name.name == new_name; });
    std::vector<std::string> ids_to_detach;
    std::set<std::string> root_ids_to_detach;
    if (!new_name.empty()) {
        auto it = std::ranges::find_if(
            names,
            [&](const auto& name) { return name.name == new_name && (!name.id.contains(t.id)); }
        );
        if (it != names.end()) {
            ids_to_detach = std::vector<std::string>(it->id.begin(), it->id.end());
            root_ids_to_detach = it->root_id;
        }
        t.name = std::move(new_name);
    } else {
        ASSERT(!needs_copy);
    }

    const auto original_id = t.id;
    if (needs_copy) {
        if (t.origin == Domain::Preset::PresetOrigin::System) {
            t.features[IO::FEATURE_BASED_ID] = t.id;
            t.features[IO::FEATURE_BASED_ROOT_ID] = t.root_id;
        }
        t.id = generate_uuid();
        t.root_id = generate_uuid();
        t.origin = Domain::Preset::PresetOrigin::User;
    } else if (is_new) {
        t.root_id = generate_uuid();
        t.id = generate_uuid();
    }

    auto path = IO::preset_path(paths, t.kind, t.name, vendor_id, repo_id);
    // The preset gets its own file, whichever file the preset it was saved from is stored in.
    t.user_file = path.string();
    auto node = IO::transform_for_saving(t, system, item_names_to_omit);
    IO::save_transformed_preset_as_user(node, path.string());

    // TODO: this will fail for legacy loaded hw config/preset
    auto& vendor_bundle = bundle.vendor_bundles.at(vendor_id);
    auto& nodes = vendor_bundle.presets.at(t.kind);

    auto it = std::ranges::find_if(
        nodes,
        [&](auto& n) { return n.id == node.id || root_ids_to_detach.contains(n.id); }
    );
    if(it != nodes.end()) {
        *it = node;
    } else {
        nodes.push_back(node);
    }
    return ids_to_detach;
}

SelectedPresetIds from_selected_preset(const Domain::Preset::SelectedPreset& sp)
{
    SelectedPresetIds ret = {
        .hw_config_id = sp.hw_config.id,
        .repo_id = sp.hw_config.repo_id,
        .vendor_id = sp.hw_config.vendor_id,
        .printer_id =  sp.printer.id,
        .print_id = sp.print.id
    };

    ret.tool_ids.reserve(sp.tools.size());
    std::ranges::copy(
        sp.tools | std::ranges::views::transform([](const auto& ep) { return ep.id; }),
        std::back_inserter(ret.tool_ids)
    );

    ret.material_ids.reserve(sp.materials.size());
    std::ranges::copy(
        sp.materials | std::ranges::views::transform([](const auto& ep) { return ep.id; }),
        std::back_inserter(ret.material_ids)
    );

    return ret;
}

// Kind independent identification of a selected preset.
struct SelectedPresetIdentity
{
    Domain::Preset::PresetKind kind;
    Domain::Preset::PresetOrigin origin;
    std::string root_id;
    std::string id;
    std::string name;
    // Id of the system preset which the preset was saved from (empty if there is none).
    std::string based_id;
};

template <typename FdmConfigT, typename SlaConfigT>
SelectedPresetIdentity make_selected_preset_identity(
    const Domain::Preset::EvaluatedPreset<FdmConfigT, SlaConfigT>& preset
)
{
    const std::string* based_id = get_system_counterpart_id(preset);
    return {
        preset.kind,
        preset.origin,
        preset.root_id,
        preset.id,
        preset.name,
        based_id != nullptr ? *based_id : std::string{}
    };
}

// Returns fn() called with the selected printer, print or material (in slot_index) preset
// of selected_preset, std::nullopt for tool print presets or an invalid slot.
template <typename Fn>
auto visit_selected_preset(
    const Domain::Preset::SelectedPreset& selected_preset,
    Domain::Preset::PresetKind kind,
    size_t slot_index,
    Fn&& fn
) -> std::optional<decltype(fn(selected_preset.printer))>
{
    switch (kind) {
    case Domain::Preset::PresetKind::FdmPrinter:
    case Domain::Preset::PresetKind::SlaPrinter:
        return fn(selected_preset.printer);
    case Domain::Preset::PresetKind::FdmPrint:
    case Domain::Preset::PresetKind::SlaPrint:
        return fn(selected_preset.print);
    case Domain::Preset::PresetKind::FdmMaterial:
    case Domain::Preset::PresetKind::SlaMaterial:
        if (slot_index >= selected_preset.materials.size()) {
            return std::nullopt;
        }
        return fn(selected_preset.materials[slot_index]);
    case Domain::Preset::PresetKind::FdmToolPrint:
    case Domain::Preset::PresetKind::SlaToolPrint:
        break;
    }
    return std::nullopt;
}

std::optional<SelectedPresetIdentity> selected_preset_identity(
    const Domain::Preset::SelectedPreset& selected_preset,
    Domain::Preset::PresetKind kind,
    size_t slot_index
)
{
    return visit_selected_preset(
        selected_preset,
        kind,
        slot_index,
        [](const auto& preset) { return make_selected_preset_identity(preset); }
    );
}

// Collects the names of the presets defined by the node and its variants.
void collect_public_preset_names(
    const Domain::Preset::PresetNode& node,
    std::set<std::string_view>& names
)
{
    if (node.name.has_value() && Domain::Preset::is_public_name(*node.name)) {
        names.insert(*node.short_name());
    }
    for (const auto& variant : node.variants) {
        collect_public_preset_names(variant, names);
    }
}

// Returns the root node of the preset in the bundle of the vendor, nullptr if there is none.
const Domain::Preset::RootPresetNode* find_root_preset_node(
    const Domain::Preset::VendorBundles& vendor_bundles,
    const std::string& vendor_id,
    Domain::Preset::PresetKind kind,
    const std::string& root_id
)
{
    const auto vendor_it = vendor_bundles.find(vendor_id);
    if (vendor_it == vendor_bundles.end()) {
        return nullptr;
    }
    const auto& presets = vendor_it->second.presets;
    const auto nodes_it = presets.find(kind);
    if (nodes_it == presets.end()) {
        return nullptr;
    }
    const auto root_it = std::ranges::find_if(
        nodes_it->second,
        [&](const auto& node) { return node.id == root_id; }
    );
    return root_it != nodes_it->second.end() ? &*root_it : nullptr;
}

// Returns true if the file of the user preset contains other presets too.
bool is_user_preset_file_shared(
    const Domain::Preset::VendorBundles& vendor_bundles,
    const std::string& vendor_id,
    const SelectedPresetIdentity& preset
)
{
    const Domain::Preset::RootPresetNode* root =
        find_root_preset_node(vendor_bundles, vendor_id, preset.kind, preset.root_id);
    if (root == nullptr || !root->user_file.has_value()) {
        return false;
    }

    // A file may contain root nodes of any kind, and the variants of a root node may define
    // more presets. Variants of the same name are one preset (for different conditions).
    size_t presets_in_file = 0;
    for (const auto& nodes : vendor_bundles.at(vendor_id).presets | std::views::values) {
        for (const auto& node : nodes) {
            if (node.user_file != root->user_file) {
                continue;
            }
            std::set<std::string_view> names;
            collect_public_preset_names(node, names);
            presets_in_file += std::max<size_t>(names.size(), 1);
        }
    }
    return presets_in_file > 1;
}

// Returns id of the preset of the list to select instead of the removed one: the system preset
// it was saved from if it is in the list, otherwise the first system preset, otherwise the first
// other preset. An empty string if there is no other preset.
std::string replacement_preset_id(
    const PresetItemObservableList& presets,
    const SelectedPresetIdentity& removed
)
{
    const auto& items = presets.items();
    const auto find_item_id = [&items](const auto& predicate)
    {
        for (size_t index = 0, n = items.size(); index < n; ++index) {
            if (predicate(items.at(index))) {
                return items.at(index).id;
            }
        }
        return std::string{};
    };

    // The system preset which the removed one was saved from.
    std::string id = removed.based_id.empty() ?
        std::string{} :
        find_item_id([&](const PresetItem& item) { return item.id == removed.based_id; });
    if (id.empty()) {
        id = find_item_id(
            [](const PresetItem& item)
            { return item.origin == Domain::Preset::PresetOrigin::System; }
        );
    }
    if (id.empty()) {
        id = find_item_id([&](const PresetItem& item) { return item.id != removed.id; });
    }
    return id;
}

std::tuple<const std::string&, const std::string&> sort_key(const PresetItem& item)
{
    return std::tie(item.name, item.hw_printer_config_name);
}

void emplace_item(
    std::vector<PresetItem>& items,
    const std::string& id,
    std::string name,
    Domain::Preset::PresetOrigin origin,
    const std::string& hw_config_id,
    const std::string& hw_config_name,
    bool hw_config_runtime
)
{
    items.emplace_back(
        id,
        std::move(name),
        hw_config_id,
        hw_config_name,
        origin,
        hw_config_runtime
    );
}

/**
 * @brief The rule which selects a printer preset from presets evaluated for a changed hw config:
 * the one with @p printer_root_id, otherwise the first one.
 */
std::string get_selected_printer_id(
    const std::vector<Domain::Preset::EvaluatedPrinterPreset>& epps,
    const std::string& printer_root_id
)
{
    ASSERT(!epps.empty());
    std::string printer_id;
    for (const auto& epp : epps) {
        if (epp.preset.root_id == printer_root_id)
            printer_id = epp.preset.id;
    }
    // we didn't find printer with same root_id, let's just select first one
    return printer_id.empty() ? epps.front().preset.id : printer_id;
}

} // namespace

bool PresetInteractor::can_save_user_preset() const
{
    const auto& vendor_id = selected_printer_preset().hw_config.vendor_id;
    return m_workbench.preset_bundle().vendor_bundles.contains(vendor_id);
}

void PresetInteractor::save_user_preset(
    Domain::Preset::PresetKind kind,
    size_t slot_index
)
{
    InvokeLaterBag bag;
    ASSERT(m_dialog_manager != nullptr);
    const auto& sel_pres = selected_printer_preset();
    std::optional<std::string> preset_name;
    switch (kind) {
    case Domain::Preset::PresetKind::FdmPrinter:
    case Domain::Preset::PresetKind::SlaPrinter:
        kind = Domain::Preset::printer_kind(sel_pres.hw_config.technology);
        preset_name = sel_pres.printer.short_name();
        break;
    case Domain::Preset::PresetKind::FdmPrint:
    case Domain::Preset::PresetKind::SlaPrint:
        kind = Domain::Preset::print_kind(sel_pres.hw_config.technology);
        preset_name = sel_pres.print.short_name();
        break;
    case Domain::Preset::PresetKind::FdmToolPrint:
    case Domain::Preset::PresetKind::SlaToolPrint:
        kind = Domain::Preset::tool_print_kind(sel_pres.hw_config.technology);
        preset_name = sel_pres.tools.at(slot_index).short_name();
        break;
    case Domain::Preset::PresetKind::FdmMaterial:
    case Domain::Preset::PresetKind::SlaMaterial:
        kind = Domain::Preset::material_kind(sel_pres.hw_config.technology);
        preset_name = sel_pres.materials.at(slot_index).short_name();
        break;
    }
    m_unsaved_changes_selected_ids = from_selected_preset(selected_printer_preset());
    ASSERT(m_dialog_manager != nullptr);
    auto new_name = m_dialog_manager->show_save_dialog(kind, preset_name.value(), *this);

    if (new_name.empty()) {
        // cancel was pressed
        return;
    }

    std::set<size_t> saved_slots;
    if (kind != Domain::Preset::PresetKind::FdmPrinter
        && kind != Domain::Preset::PresetKind::SlaPrinter
        && kind != Domain::Preset::PresetKind::FdmPrint
        && kind != Domain::Preset::PresetKind::SlaPrint)
    {
        saved_slots.insert(slot_index);
    }
    save_user_preset_internal(
        kind,
        slot_index,
        {},
        std::move(new_name),
        bag,
        unsaved_changes_reverted_by_save(kind, saved_slots)
    );
    // The saved preset is a new one, selected instead of the one it was saved from.
    bag.add([this] { set_last_selection(selected_printer_preset()); });
}

void PresetInteractor::save_user_tool_print_presets()
{
    InvokeLaterBag bag;
    const auto& selected_preset = selected_printer_preset();

    using namespace Domain::Preset;
    if (selected_preset.technology() == Domain::PrinterTechnology::SLA) {
        save_user_preset(PresetKind::SlaPrint, 0);
        return;
    }

    const size_t tools_cnt = selected_preset.tools.size();
    if (tools_cnt == 1) {
        save_user_preset(PresetKind::FdmPrint, 0);
        return;
    }

    IPresetDialogManager::NamesPerKindMap original_names_per_kind = {
        {PresetKind::FdmPrint, {std::string{selected_preset.print.short_name()}}},
        {PresetKind::FdmToolPrint, {}}
    };
    for (size_t tool_index{}; tool_index < tools_cnt; tool_index++) {
        original_names_per_kind.at(PresetKind::FdmToolPrint)
            .emplace_back(
                selected_preset.is_tool_enabled(tool_index) ?
                    selected_preset.tools.at(tool_index).short_name() :
                    std::string_view{}
            );
    };

    m_unsaved_changes_selected_ids = from_selected_preset(selected_printer_preset());
    ASSERT(m_dialog_manager != nullptr);
    IPresetDialogManager::NamesPerKindMap new_names =
        m_dialog_manager->show_save_print_tool_dialog(original_names_per_kind, *this);

    if (new_names.empty()) {
        // cancel was pressed
        return;
    }

    std::set<size_t> saved_tool_slots;
    for (size_t slot_index{}; slot_index < tools_cnt; slot_index++) {
        if (!new_names.at(PresetKind::FdmToolPrint).at(slot_index).empty())
            saved_tool_slots.insert(slot_index);
    }
    const bool save_print = !new_names.at(PresetKind::FdmPrint).front().empty();
    std::optional<UnsavedChangesBeforeRefill> unsaved_changes = unsaved_changes_reverted_by_save(
        save_print ? PresetKind::FdmPrint : PresetKind::FdmToolPrint,
        saved_tool_slots
    );

    // Only the last refill added to the bag is performed (they share the dedup tag),
    // so the print preset is saved last: its refill covers the tool print presets too.
    // The unsaved changes are resolved by that last refill only.
    for (const size_t slot_index : saved_tool_slots) {
        const bool is_last = !save_print && slot_index == *saved_tool_slots.rbegin();
        save_user_preset_internal(
            PresetKind::FdmToolPrint,
            slot_index,
            {},
            new_names.at(PresetKind::FdmToolPrint).at(slot_index),
            bag,
            is_last ? std::move(unsaved_changes) : std::nullopt
        );
    };

    if (save_print) {
        save_user_preset_internal(
            PresetKind::FdmPrint,
            0,
            {},
            std::move(new_names.at(PresetKind::FdmPrint).front()),
            bag,
            std::move(unsaved_changes)
        );
    }

    if (save_print || !saved_tool_slots.empty()) {
        // The saved presets are new ones, selected instead of the ones they were saved from.
        bag.add([this] { set_last_selection(selected_printer_preset()); });
    }
}

void PresetInteractor::save_user_preset_internal(
    Domain::Preset::PresetKind kind,
    size_t slot_index,
    const KeySet& item_names_to_omit,
    std::string new_name,
    InvokeLaterBag& bag,
    std::optional<UnsavedChangesBeforeRefill> unsaved_changes
)
{
    auto& selected_preset = mutable_selected_printer_preset();
    const auto& ids = m_unsaved_changes_selected_ids;
    auto& preset_bundle   = m_workbench.preset_bundle();
    auto names = get_all_vendor_preset_names(kind, ids.vendor_id);
    std::vector<std::string> ids_to_delete;
    Domain::Preset::PresetOrigin source_origin;

    switch (kind) {
    case Domain::Preset::PresetKind::FdmPrinter:
    case Domain::Preset::PresetKind::SlaPrinter:
        source_origin = selected_preset.printer.origin;
        ids_to_delete = save_preset(
            m_bundle_paths,
            ids.vendor_id,
            ids.repo_id,
            preset_bundle,
            selected_preset.printer,
            get_printer_system_preset(
                m_selected_project_id,
                ids.hw_config_id,
                ids.printer_id
            ),
            item_names_to_omit,
            names,
            std::move(new_name)
        );
        break;

    case Domain::Preset::PresetKind::FdmPrint:
    case Domain::Preset::PresetKind::SlaPrint:
        source_origin = selected_preset.print.origin;
        ids_to_delete = save_preset(
            m_bundle_paths,
            ids.vendor_id,
            ids.repo_id,
            preset_bundle,
            selected_preset.print,
            get_print_system_preset(
                m_selected_project_id,
                ids.hw_config_id,
                ids.printer_id,
                ids.print_id
            ),
            item_names_to_omit,
            names,
            std::move(new_name)
        );
        break;

    case Domain::Preset::PresetKind::FdmToolPrint:
    case Domain::Preset::PresetKind::SlaToolPrint:
        source_origin = selected_preset.tools.at(slot_index).origin;
        ids_to_delete = save_preset(
            m_bundle_paths,
            ids.vendor_id,
            ids.repo_id,
            preset_bundle,
            selected_preset.tools[slot_index],
            get_tool_print_system_preset(
                m_selected_project_id,
                ids.hw_config_id,
                ids.printer_id,
                ids.print_id,
                slot_index,
                ids.tool_ids[slot_index]
            ),
            item_names_to_omit,
            names,
            std::move(new_name)
        );
        break;

    case Domain::Preset::PresetKind::FdmMaterial:
    case Domain::Preset::PresetKind::SlaMaterial:
        source_origin = selected_preset.materials.at(slot_index).origin;
        ids_to_delete = save_preset(
            m_bundle_paths,
            ids.vendor_id,
            ids.repo_id,
            preset_bundle,
            selected_preset.materials[slot_index],
            get_material_system_preset(
                m_selected_project_id,
                ids.hw_config_id,
                ids.printer_id,
                ids.print_id,
                slot_index,
                ids.material_ids[slot_index]
            ),
            item_names_to_omit,
            names,
            std::move(new_name)
        );
        break;
    }

    for (const auto& id_to_delete : ids_to_delete) {
        delete_preset(kind, id_to_delete);
    }


    bag.add(
        [=,
         this,
         &selected_preset,
         vendor_id       = ids.vendor_id,
         unsaved_changes = std::move(unsaved_changes)]
        {
            reload_vendor_presets(vendor_id);

            const bool is_runtime = source_origin == Domain::Preset::PresetOrigin::Runtime;

            InvokeLaterBag inner_bag;
            switch (kind) {
            case Domain::Preset::PresetKind::FdmPrinter:
            case Domain::Preset::PresetKind::SlaPrinter:
                fill_printer_presets(false, inner_bag);
                if (is_runtime) {
                    // For runtime preset being saved we need to reselect the saved user printer
                    // preset to update it donwstream presets (print, tool and material) as these
                    // are distnict to runtime ones
                    select_printer_preset(selected_preset.hw_config.id, selected_preset.printer.id);
                }
                break;

            case Domain::Preset::PresetKind::FdmPrint:
            case Domain::Preset::PresetKind::SlaPrint:
                fill_print_presets(selected_preset, false, inner_bag);
                if (is_runtime) {
                    // For runtime preset being saved we need to reselect the saved user print
                    // preset to update it donwstream presets (tool and material) as these
                    // are distnict to runtime ones
                    select_print_preset(selected_preset.print.id);
                }
                break;

            case Domain::Preset::PresetKind::FdmToolPrint:
            case Domain::Preset::PresetKind::SlaToolPrint:
                fill_tools_presets(selected_preset, false, inner_bag);
                break;

            case Domain::Preset::PresetKind::FdmMaterial:
            case Domain::Preset::PresetKind::SlaMaterial:
                fill_materials_presets(selected_preset, false, inner_bag);
                break;
            }

            // reload_vendor_presets() re-created all the evaluated presets, so the original
            // config boxes cached by all the interactors are dangling now, not only the ones of
            // the saved preset kind.
            refresh_original_config_boxes(selected_preset);

            // The refill above reverted modifications of the refilled presets. Let the user
            // decide which to keep. The dialog runs an event loop, so it is shown only when
            // nothing is dangling.
            if (unsaved_changes) {
                resolve_unsaved_changes_after_refill(
                    *unsaved_changes,
                    _u8L("Saving preset: unsaved changes"),
                    inner_bag
                );
            }
        }, "save_user_preset_internal"
    );
}

namespace {
void update_hw_config_tools_and_materials_features_from_preset(
    Domain::Preset::SelectedPreset& preset
);
} // namespace

std::optional<PresetInteractor::UnsavedChangesBeforeRefill>
PresetInteractor::unsaved_changes_reverted_by_save(
    Domain::Preset::PresetKind kind,
    const std::set<size_t>& saved_slots
) const
{
    using Domain::Preset::PresetKind;
    const bool is_printer = kind == PresetKind::FdmPrinter || kind == PresetKind::SlaPrinter;
    const bool is_print   = kind == PresetKind::FdmPrint || kind == PresetKind::SlaPrint;
    const bool is_tool    = kind == PresetKind::FdmToolPrint || kind == PresetKind::SlaToolPrint;
    const bool is_material = kind == PresetKind::FdmMaterial || kind == PresetKind::SlaMaterial;

    const auto& selected_preset = selected_printer_preset();
    // Only a saved runtime printer preset gets reselected (with its dependent presets),
    // otherwise saving the printer preset refills nothing.
    if (is_printer && selected_preset.printer.origin != Domain::Preset::PresetOrigin::Runtime)
        return std::nullopt;

    const bool refills_print     = is_printer;
    const bool refills_tools     = is_printer || is_print || is_tool;
    const bool refills_materials = is_printer || is_print || is_material;

    // The saved presets and presets which aren't refilled keep their modifications,
    // so their selected configuration is taken as the original one.
    SelectedPresetPtrs presets =
        get_presets_by_ids(evaluated_presets(), selected_runtime_presets(), selected_preset_ids());
    presets.printer = &selected_preset.printer;
    if (!refills_print)
        presets.print = &selected_preset.print;
    for (size_t i = 0, n = presets.tools.size(); i < n; ++i) {
        if (!refills_tools || (!is_material && saved_slots.contains(i)))
            presets.tools[i] = &selected_preset.tools[i];
    }
    for (size_t i = 0, n = presets.materials.size(); i < n; ++i) {
        if (!refills_materials || (is_material && saved_slots.contains(i)))
            presets.materials[i] = &selected_preset.materials[i];
    }

    return unsaved_changes_ignoring_disabled_tools(presets);
}

std::optional<PresetInteractor::UnsavedChangesBeforeRefill>
PresetInteractor::unsaved_changes_reverted_by_print_switch() const
{
    SelectedPresetPtrs presets =
        get_presets_by_ids(evaluated_presets(), selected_runtime_presets(), selected_preset_ids());
    presets.printer = &selected_printer_preset().printer;
    return unsaved_changes_ignoring_disabled_tools(presets);
}

std::optional<PresetInteractor::UnsavedChangesBeforeRefill>
PresetInteractor::unsaved_changes_ignoring_disabled_tools(const SelectedPresetPtrs& refilled) const
{
    const Domain::Preset::SelectedPreset& selected = selected_printer_preset();
    SelectedPresetPtrs presets                     = refilled;
    for (size_t i = 0, n = presets.tools.size(); i < n; ++i) {
        if (!selected.is_tool_enabled(i)) {
            presets.tools[i] = &selected.tools[i];
        }
    }
    Domain::ConfigPack config_original = presets.config();
    Domain::ConfigPack config_selected = selected.config();
    if (dirty_options(config_original, config_selected).empty()) {
        return std::nullopt;
    }
    return UnsavedChangesBeforeRefill{
        .config_original = std::move(config_original),
        .config_selected = std::move(config_selected),
        .preset_names    = presets.names()
    };
}

void PresetInteractor::resolve_unsaved_changes_after_refill(
    const UnsavedChangesBeforeRefill& unsaved_changes,
    const std::string& dialog_title,
    ListenerInvokeLaterBag& bag
)
{
    ASSERT(m_dialog_manager != nullptr);
    auto& selected_preset = mutable_selected_printer_preset();
    // the refilled presets are not modified yet
    const SelectedPresetPtrs presets_new =
        get_presets_by_ids(evaluated_presets(), selected_runtime_presets(), selected_preset_ids());
    Domain::ConfigPack config_new = presets_new.config();

    // The preset is already saved, so the dialog can't be canceled.
    PresetsSwitchStates exit_states = m_dialog_manager->show_unsaved_changes_dialog(
        dialog_title,
        unsaved_changes.config_original,
        unsaved_changes.config_selected,
        &config_new,
        unsaved_changes.preset_names,
        presets_new.names(),
        *this,
        Domain::Preset::get_feature<bool>(selected_preset.hw_config.features, "multi_extruder")
            .value_or(false),
        UnsavedChangesDialogMode::DecisionRequired
    );

    // A non-cancelable dialog decides about each preset. An empty result (e.g. from a dialog
    // manager without UI) transfers nothing, i.e. the unsaved changes are discarded.

    // The refill changed the configuration, whatever the user decides: discarded modifications
    // are reverted, the transferred ones may land in a different preset.
    bag.add([this] { invoke_slicing_input_changed(); });

    // The refilled presets already hold the original values, so only Transfer has an effect.
    // Other decisions are dropped, so that they aren't processed by a later preset selection.
    // (The non-cancelable dialog doesn't offer Save, see UnsavedChangesDialogMode.)
    std::erase_if(
        exit_states,
        [](const auto& item) { return item.second.operation != PresetDiffOperation::Transfer; }
    );
    if (exit_states.empty()) {
        set_unsaved_changes({});
        return;
    }

    std::vector<PresetSwitchKindId> transferred;
    bool material_transferred = false;
    for (const auto& kind_id : exit_states | std::views::keys) {
        transferred.emplace_back(kind_id);
        material_transferred |= kind_id.kind == Domain::Preset::PresetKind::FdmMaterial
            || kind_id.kind == Domain::Preset::PresetKind::SlaMaterial;
    }
    set_unsaved_changes(std::move(exit_states));
    for (const PresetSwitchKindId& kind_id : transferred) {
        process_operation_from_unsaved_changes(
            selected_preset,
            PresetDiffOperation::Transfer,
            bag,
            kind_id.kind,
            kind_id.id
        );
    }
    if (material_transferred) {
        update_hw_config_tools_and_materials_features_from_preset(selected_preset);
    }

    // The config boxes were bound before the transfer, so rebind them to reflect
    // the transferred values and overrides.
    refresh_original_config_boxes(selected_preset);
}

bool PresetInteractor::is_user_preset_selected(
    Domain::Preset::PresetKind kind,
    size_t slot_index
) const
{
    return visit_selected_preset(
               selected_printer_preset(),
               kind,
               slot_index,
               [](const auto& preset) { return preset.origin; }
           )
        == Domain::Preset::PresetOrigin::User;
}

UserPresetRemovalPlan PresetInteractor::user_preset_removal_plan(
    Domain::Preset::PresetKind kind,
    size_t slot_index
) const
{
    using Status = UserPresetRemovalPlan::Status;

    const auto& selected_preset = selected_printer_preset();
    const std::optional<SelectedPresetIdentity> removed =
        selected_preset_identity(selected_preset, kind, slot_index);
    if (!removed.has_value() || removed->origin != Domain::Preset::PresetOrigin::User) {
        return {};
    }

    UserPresetRemovalPlan plan{
        .status  = Status::Removable,
        .kind    = removed->kind,
        .id      = removed->id,
        .root_id = removed->root_id,
        .name    = removed->name
    };
    if (is_user_preset_file_shared(
            m_workbench.preset_bundle().vendor_bundles,
            selected_preset.hw_config.vendor_id,
            *removed
        ))
    {
        plan.status = Status::FileShared;
        return plan;
    }

    if (Domain::Preset::is_material(removed->kind)) {
        // The removed material is replaced in all the slots it is selected in.
        for (size_t index = 0, n = selected_preset.materials.size(); index < n; ++index) {
            if (selected_preset.materials[index].id == removed->id) {
                plan.ids_to_select.emplace(
                    index,
                    replacement_preset_id(m_material_presets.at(index), *removed)
                );
            }
        }
    } else {
        const PresetItemObservableList& presets =
            Domain::Preset::is_printer(removed->kind) ? m_printer_presets : m_print_presets;
        plan.ids_to_select.emplace(0, replacement_preset_id(presets, *removed));
    }
    if (std::ranges::any_of(
            plan.ids_to_select | std::views::values,
            [](const std::string& id) { return id.empty(); }
        ))
    {
        plan.status = Status::NoReplacement;
        return plan;
    }
    plan.used_in_other_config_containers = is_preset_used(plan.kind, plan.id, &selected_preset);
    return plan;
}

bool PresetInteractor::is_user_preset_removal_plan_valid(const UserPresetRemovalPlan& plan) const
{
    if (!plan.is_removable()) {
        return false;
    }

    const auto& selected_preset = selected_printer_preset();
    const auto is_selected_in_slot = [&](size_t slot_index)
    {
        return visit_selected_preset(
                   selected_preset,
                   plan.kind,
                   slot_index,
                   [](const auto& preset) { return preset.id; }
               )
            == plan.id;
    };
    if (!std::ranges::all_of(plan.ids_to_select | std::views::keys, is_selected_in_slot)) {
        return false;
    }
    return find_root_preset_node(
               m_workbench.preset_bundle().vendor_bundles,
               selected_preset.hw_config.vendor_id,
               plan.kind,
               plan.root_id
           )
        != nullptr;
}

bool PresetInteractor::remove_user_preset(const UserPresetRemovalPlan& plan)
{
    if (!is_user_preset_removal_plan_valid(plan)) {
        SPDLOG_WARN("Preset \"{}\" is not removed, its removal plan isn't valid", plan.name);
        // Unsaved changes resolved for the removal would be applied by another preset switch.
        set_unsaved_changes({});
        return false;
    }

    auto& selected_preset = mutable_selected_printer_preset();

    const std::string hw_config_id = selected_preset.hw_config.id;
    const std::string vendor_id    = selected_preset.hw_config.vendor_id;
    const std::string repo_id      = selected_preset.hw_config.repo_id;

    // A valid plan has its root node in the bundle.
    auto& nodes = m_workbench.preset_bundle().vendor_bundles.at(vendor_id).presets.at(plan.kind);
    const auto root_it = std::ranges::find_if(
        nodes,
        [&](const auto& node) { return node.id == plan.root_id; }
    );
    ASSERT(root_it != nodes.end(), plan.root_id);

    // The file is removed first: if it fails, nothing is changed and the preset stays selected.
    // Otherwise the preset would be loaded from the file again at the next start.
    const boost::filesystem::path path = root_it->user_file.has_value() ?
        boost::filesystem::path(*root_it->user_file) :
        IO::preset_path(m_bundle_paths, plan.kind, plan.name, vendor_id, repo_id);
    boost::system::error_code ec;
    // A missing file is not an error, there is just nothing to remove.
    boost::filesystem::remove(path, ec);
    if (ec) {
        SPDLOG_ERROR(
            "Preset \"{}\" is not removed, removing of its file {} failed: {}",
            plan.name,
            path.string(),
            ec.message()
        );
        // The unsaved changes were resolved for a switch which doesn't happen.
        set_unsaved_changes({});
        return false;
    }
    // The evaluated presets aren't changed here, reload_vendor_presets() below re-creates them.
    nodes.erase(root_it);

    const bool is_printer = Domain::Preset::is_printer(plan.kind);
    const bool is_print   = Domain::Preset::is_print(plan.kind);

    // The other config containers (of all the projects) which still use the removed preset keep
    // it as a project preset. It is done before the selection below, so the selection caches
    // the original config boxes after all the runtime presets are added.
    if (detach_preset_usages(plan.kind, plan.id, &selected_preset)) {
        // Adding the runtime presets may have moved the ones the selected preset uses.
        refresh_original_config_boxes(selected_preset);
    }

    ListenerInvokeLaterBag bag;

    // Select another preset first, so the unsaved changes are processed as for any other switch.
    if (is_printer) {
        select_printer_preset_internal(
            hw_config_id,
            plan.ids_to_select.begin()->second,
            false,
            bag
        );
    } else if (is_print) {
        select_print_preset_internal(plan.ids_to_select.begin()->second, false, bag);
    } else {
        for (const auto& [slot_index, id_to_select] : plan.ids_to_select) {
            select_material_preset_internal(slot_index, id_to_select, false, std::nullopt, bag);
        }
    }

    // The original config boxes cached by the selection above point into the evaluated presets
    // till they are re-created.
    bag.add(
        [this, is_printer, is_print, vendor_id]
        {
            reload_vendor_presets(vendor_id);

            auto& selected_preset = mutable_selected_printer_preset();
            // The other preset is already selected (with the unsaved changes processed),
            // so only the list of presets is refilled.
            InvokeLaterBag inner_bag;
            if (is_printer) {
                fill_printer_presets(true, inner_bag);
            } else if (is_print) {
                fill_print_presets(selected_preset, true, inner_bag);
            } else {
                fill_materials_presets(selected_preset, true, inner_bag);
            }

            // reload_vendor_presets() re-created all the evaluated presets, so the original
            // config boxes cached by all the interactors are dangling now.
            refresh_original_config_boxes(selected_preset);
        },
        "remove_user_preset"
    );
    // Another preset is selected instead of the removed one.
    bag.add([this] { set_last_selection(selected_printer_preset()); });
    bag.add([this] { invoke_slicing_input_changed(); });

    m_backup_store.invalidate_backup(m_selected_project_id);
    return true;
}

void PresetInteractor::reload_vendor_presets(const std::string& vendor_id)
{
    std::mutex mut;
    auto& preset_bundle = m_workbench.preset_bundle();
    update_vendor_presets(mut, preset_bundle, vendor_id);
    Domain::Preset::VendorBundle& vendor_bundle = preset_bundle.vendor_bundles.at(vendor_id);
    vendor_bundle.preset_names = IO::collect_names(vendor_bundle.presets);
}

void PresetInteractor::refresh_original_config_boxes(
    Domain::Preset::SelectedPreset& selected_preset
)
{
    const auto& [original_printer_preset_ref, printer_is_runtime] =
        get_printer_preset(selected_preset.hw_config.id, selected_preset.printer.id);
    m_printer_cbi_accessor.set_original_config_box(
        &original_printer_preset_ref.get().config_box()
    );
    update_print_tool_cbi(selected_preset, selected_config_container_context().config_container_id);
    fill_selected_material_cbis(selected_preset, true);
}

const PresetInteractorConfigContainerContext& PresetInteractor::config_container_context(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id
) const
{
    auto it = get_project_context(project_id);
    ASSERT(it != m_project_contexts.end());
    const auto& project_ctx = it->second;
    const auto& cccs        = project_ctx.config_containers;
    return cccs.find(config_container_id)->second;
}

const PresetInteractorConfigContainerContext&
PresetInteractor::selected_config_container_context() const
{
    auto it = get_project_context(m_selected_project_id);
    ASSERT(it != m_project_contexts.end());
    const auto& project_ctx = it->second;
    const auto& cccs        = project_ctx.config_containers;
    ASSERT(project_ctx.selected_config_container_id != Domain::INVALID_ID);
    auto cc_it = cccs.find(project_ctx.selected_config_container_id);
    ASSERT(cc_it != cccs.end());
    return cc_it->second;
}

PresetInteractorConfigContainerContext& PresetInteractor::initialize_config_container_context(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id
)
{
    auto& project_context{get_or_create_project_context(project_id)};
    PresetInteractorConfigContainerContext ccc{config_container_id};
    const auto [it, inserted]{
        project_context.config_containers.insert({config_container_id, std::move(ccc)})
    };
    ASSERT(inserted);
    return it->second;
}

void PresetInteractor::initialize_config_container_with_default(Domain::ConfigContainer& cc)
{
    const static std::string selected_printer_name =
        "Prusa CORE One"; //"SL1S SPEED";//"Prusa MK4S";
    const auto& preset_bundle     = m_workbench.preset_bundle();

    std::vector<PresetItem> items;
    for (const auto& p : preset_bundle.evaluated_presets | std::views::values | std::views::join) {

        emplace_item(
            items,
            p.preset.id,
            p.preset.name,
            p.preset.origin,
            p.hw_config.id,
            m_use_hw_config_short_name ? p.hw_config.short_name : p.hw_config.name,
            false
        );
    }

    ASSERT(items.size() > 0);

    auto filter_pred = [](const PresetItem& p)
    {
        return p.hw_printer_config_name.starts_with(selected_printer_name)
            && p.origin == Domain::Preset::PresetOrigin::System;
    };
    auto filtered_range = items | std::views::filter(filter_pred);
    auto it = std::ranges::min_element(filtered_range, {}, sort_key);

    // The last selected printer configuration takes precedence, when it is known to the bundle.
    // Its last selected printer preset is used when the bundle has it, otherwise a system one.
    std::optional<PresetItem> last_item;
    if (m_last_selection.has_value()) {
        const auto& last = *m_last_selection;
        auto of_last_config = [&hw_config_id = last.hw_config.id](const PresetItem& p)
        {
            return p.hw_printer_config_id == hw_config_id;
        };
        auto last_range = items | std::views::filter(of_last_config);
        const auto last_printer_it =
            std::ranges::find(last_range, last.printer_id, &PresetItem::id);
        if (last_printer_it != std::ranges::end(last_range)) {
            last_item = *last_printer_it;
        } else {
            auto system_range = last_range
                | std::views::filter(
                    [](const PresetItem& p)
                    {
                        return p.origin == Domain::Preset::PresetOrigin::System;
                    }
                );
            auto system_it = std::ranges::min_element(system_range, {}, sort_key);
            if (system_it != std::ranges::end(system_range)) {
                last_item = *system_it;
            }
        }
    }

    const PresetItem p = last_item.has_value() ? *last_item
        : it == std::ranges::end(filtered_range) ? items.front()
        : *it;

    InvokeLaterBag bag;
    fill_config_container_with_selected_preset(
        cc,
        p.hw_printer_config_id,
        p.id,
        false,
        bag,
        last_item.has_value() ? &*m_last_selection : nullptr
    );
}

void PresetInteractor::initialize_config_container_with_selected(Domain::ConfigContainer& cc)
{
    auto& selected_preset = cc.mutable_selected_preset();
    selected_preset = this->selected_printer_preset();
}

void PresetInteractor::on_selected_project_changed(size_t index)
{
    m_selected_project_id = index;
    // ensure the project context is created
    get_or_create_project_context(m_selected_project_id);
}


void PresetInteractor::on_selected_config_container_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId container_id
)
{
    m_selected_project_id                                                  = project_id;
    get_or_create_project_context(project_id).selected_config_container_id = container_id;

    // update selected config
    get_or_create_config_container_context(m_selected_project_id, container_id);
    auto& p = get_or_create_project_context(m_selected_project_id);
    p.invalid_hw_config = std::nullopt;

    ListenerInvokeLaterBag bag;

    Domain::Preset::SelectedPreset& selected_preset = mutable_selected_printer_preset();
    fill_printer_configs(true, bag);
    fill_printer_presets(true, bag);

    fill_tool_items(selected_preset.hw_config);
    fill_sheet_items(selected_preset.hw_config);

    fill_print_presets(selected_preset, true, bag);
    fill_tools_presets(selected_preset, true, bag);
    fill_materials_presets(selected_preset, true, bag);
    if (p.pending_material_restores.erase(container_id) != 0) {
        restore_cached_materials(selected_preset, bag);
        drop_unmatched_matdb_links(selected_preset);
    }

    update_print_tool_cbi(selected_preset, container_id);

    bag.add([this, project_id, container_id]{
        // notify listeners on changes
        invoke_listeners<IPresetChangedListener>(
            [&](auto* l) { l->on_config_container_selection_changed(project_id, container_id); }
            );
    });
    bag.add([this] { invoke_slicing_input_changed(); });
}

namespace {

bool has_print_for_all_tools(const Domain::Preset::EvaluatedPrinterPreset& epp)
{
    const auto has_all_tools = [](const Domain::Preset::EvaluatedPrintPreset& print)
    { return std::ranges::none_of(print.tools, [](const auto& tool) { return tool.empty(); }); };
    return PresetEvaluator::needs_tool_print(epp.hw_config) ?
        std::ranges::any_of(epp.prints, has_all_tools) :
        !epp.prints.empty();
}

bool has_system_printer_preset(const PrinterPresetProjectView& view)
{
    return std::ranges::any_of(
        view.items(),
        [](const auto& preset)
        { return preset.first.get().origin == Domain::Preset::PresetOrigin::System; }
    );
}

} // namespace

HwConfigValidity PresetInteractor::validate_external_hw_config(
    const Domain::Preset::HwPrinterConfig& hw_config
) const
{
    const auto logic_hw_config = evaluate_external_printer_config(hw_config);
    if (!logic_hw_config.has_value()) {
        return HwConfigValidity::NoPresets;
    }
    const auto epps = evaluate_presets_for_hw_config(logic_hw_config.value());
    if (epps.empty()) {
        return HwConfigValidity::NoPresets;
    }
    return std::ranges::any_of(epps, has_print_for_all_tools) ?
        HwConfigValidity::Valid :
        HwConfigValidity::NoCommonPrint;
}

std::optional<std::string> PresetInteractor::find_external_printer_config(
    const Domain::Preset::HwPrinterConfig& printer
) const
{
    auto pred = [this, &printer](
                    const PresetViewElement<Domain::Preset::HwPrinterConfig>& hw_config_pair
                )
    {
        const auto& hw_config = hw_config_pair.first.get();
        if (!(printer.model == hw_config.model && printer.tool_count == hw_config.tool_count))
            return false;
        if (!printer.sheet.id.empty() && printer.sheet.id != hw_config.sheet.id) {
            return false;
        }
        for (size_t i = 0; i < hw_config.tool_count; i++) {
            if (printer.tools.at(i).id != hw_config.tools.at(i).id) {
                return false;
            }
        }
        const bool same_feeders = std::ranges::equal(
            printer.feeders,
            hw_config.feeders,
            [](const auto& lhs, const auto& rhs)
            { return lhs.first == rhs.first && lhs.second.model == rhs.second.model; }
        );
        return same_feeders
            && has_system_printer_preset(
                   get_printer_presets_view(m_selected_project_id, hw_config.id)
            );
    };
    auto items = get_printer_configs_view(m_selected_project_id).items();
    auto it = std::ranges::find_if(items, pred);
    if (it == std::ranges::end(items))
        return std::nullopt;
    return (*it).first.get().id;
}

tl::expected<void, std::string> PresetInteractor::select_external_printer_config(
    const Domain::Preset::HwPrinterConfig& printer,
    const PreferredMaterialTypes& material_types,
    bool user
)
{
    InvokeLaterBag bag;
    if (const std::optional<std::string> hw_config_id = find_external_printer_config(printer)) {
        auto hw_config = get_printer_config(*hw_config_id).first.get();
        if (duplicate_hw_config_if_needed_and_update(hw_config, bag)) {
            update_changed_printer_configs_internal({hw_config}, false, bag);
        }
        select_printer_config_internal(hw_config.id, false, bag, material_types);
    } else {
        // create new config
        auto hw_config_result = evaluate_external_printer_config(printer);
        if (!hw_config_result.has_value()) {
            // we didn't match the config
            return tl::unexpected{hw_config_result.error()};
        }
        auto hw_config = hw_config_result.value();
        update_changed_printer_configs_internal({hw_config}, false, bag);
        if (!m_workbench.preset_bundle().printer_configs.contains(hw_config.id)
            || !has_system_printer_preset(
                get_printer_presets_view(m_selected_project_id, hw_config.id)
            ))
        {
            return tl::unexpected{
                fmt::format("No printer presets available for printer config '{}'", hw_config.name)
            };
        }
        select_printer_config_internal(hw_config.id, false, bag, material_types);
    }
    if (user) {
        set_last_selection(selected_printer_preset());
    }

    bag.add([this] { invoke_slicing_input_changed(); });
    return {};
}

tl::expected<Domain::Preset::HwPrinterConfig, std::string>
PresetInteractor::evaluate_external_printer_config(const Domain::Preset::HwPrinterConfig& printer) const
{
    if (!m_workbench.has_preset_bundle()) {
        return tl::unexpected{std::string{"Preset bundle is not loaded"}};
    }
    return HwBundleEvaluator{m_workbench.preset_bundle()}.evaluate_config(printer);
}

std::optional<NewHwConfigPresets> PresetInteractor::evaluate_new_hw_config(
    const Domain::Preset::HwPrinterConfig& hw_config
) const
{
    std::vector<Domain::Preset::EvaluatedPrinterPreset> epps =
        evaluate_presets_for_hw_config(hw_config);
    if (epps.empty())
        return std::nullopt;

    NewHwConfigPresets new_presets{.hw_config = hw_config};
    new_presets.evaluated_presets.emplace(hw_config.id, std::move(epps));

    const PrinterPresetProjectView printer_presets{
        new_presets.evaluated_presets,
        no_runtime_presets(),
        hw_config.id
    };
    if (!has_system_printer_preset(printer_presets))
        return std::nullopt;

    return new_presets;
}

std::string
PresetInteractor::ui_hw_config_summary(const Domain::Preset::HwPrinterConfig& hw_config) const
{
    const Domain::Preset::VendorData* vendor_data = nullptr;
    if (m_workbench.has_preset_bundle()) {
        const auto& vendor_bundles = m_workbench.preset_bundle().vendor_bundles;
        if (auto it = vendor_bundles.find(hw_config.vendor_id); it != vendor_bundles.end()) {
            vendor_data = &it->second.vendor_data;
        }
    }

    const Domain::Preset::HwPrinterConfigDef* printer_def =
        vendor_data ? vendor_data->find_printer_config_def_by_id(hw_config.printer_id) : nullptr;

    std::vector<std::string> tools;
    for (const Domain::Preset::HwToolConfig& tool : hw_config.tools) {
        if (!tool.name.empty()) {
            tools.push_back(tool.name);
        }
    }

    std::vector<std::string> feeders;
    for (const Domain::Preset::HwFeederConfig& feeder : hw_config.feeders | std::views::values) {
        const Domain::Preset::HwFeederConfigDef* feeder_def =
            vendor_data ? vendor_data->find_feeder_config_def_by_id(feeder.id) : nullptr;
        feeders.push_back(feeder_def ? feeder_def->name : feeder.model.model);
    }

    std::vector<std::string> parts{
        printer_def ? printer_def->name : hw_config.model.model,
        boost::algorithm::join(tools, ", "),
        hw_config.sheet.name,
        boost::algorithm::join(feeders, ", ")
    };
    std::erase_if(parts, [](const std::string& part) { return part.empty(); });
    return boost::algorithm::join(parts, " / ");
}

bool PresetInteractor::update_changed_printer_configs(
    const std::vector<Domain::Preset::HwPrinterConfig>& hw_configs,
    bool select_same_root_printer_preset
)
{
    ListenerInvokeLaterBag bag;
    return update_changed_printer_configs_internal(hw_configs, select_same_root_printer_preset, bag);
}

bool PresetInteractor::update_changed_printer_configs_internal(
    const std::vector<Domain::Preset::HwPrinterConfig>& hw_configs,
    bool select_same_root_printer_preset,
    ListenerInvokeLaterBag& bag
)
{
    auto& preset_bundle{m_workbench.preset_bundle()};

    const std::string& selected_printer_root_id{selected_printer_preset().printer.root_id};

    std::vector<PresetEvaluator::EvaluatedPrinterPresets> evaluated_presets;
    evaluated_presets.resize(hw_configs.size());

    tbb::parallel_for( //
        tbb::blocked_range<size_t>(0, hw_configs.size()),
        [&preset_bundle, &evaluated_presets, &hw_configs](const tbb::blocked_range<size_t>& range)
        {
            for (std::size_t index{range.begin()}; index < range.end(); ++index) {
                const Domain::Preset::HwPrinterConfig& hw_config{hw_configs[index]};
                const auto& vendor_bundle{preset_bundle.vendor_bundles.at(hw_config.vendor_id)};
                PresetEvaluator
                    preset_evaluator{vendor_bundle.presets, vendor_bundle.vendor_data.info};
                PresetEvaluator::EvaluatedPrinterPresets& evaluated_printer_presets{
                    evaluated_presets.at(index)};
                try {
                    evaluated_printer_presets = preset_evaluator.evaluate(hw_config);
                } catch (const std::exception& e) {
                    SPDLOG_ERROR("{}", e.what());
                }

                std::erase_if(evaluated_printer_presets,
                              [](const Domain::Preset::EvaluatedPrinterPreset& epp)
                              { return epp.prints.empty(); });
            }
        });

    std::set<std::string> vendor_ids;
    for (const Domain::Preset::HwPrinterConfig& config : hw_configs) {
        vendor_ids.insert(config.vendor_id);
    }
    for (const std::string& vendor_id : vendor_ids) {
        auto& vendor_bundle{preset_bundle.vendor_bundles.at(vendor_id)};

        for (std::size_t index{}; index < hw_configs.size(); ++index) {
            const Domain::Preset::HwPrinterConfig& hw_config{hw_configs[index]};
            if (hw_config.vendor_id != vendor_id) {
                continue;
            }
            auto& evaluated_printer_presets{evaluated_presets.at(index)};
            if (evaluated_printer_presets.empty()) {
                continue;
            }
            preset_bundle.evaluated_presets[hw_config.id] = std::move(evaluated_printer_presets);
            preset_bundle.printer_configs[hw_config.id] = hw_config;

            auto* vb_config{vendor_bundle.find_printer_config(hw_config.id)};
            if (vb_config == nullptr) {
                vendor_bundle.printer_configs.push_back(hw_config);
            } else {
                *vb_config = hw_config;
            }
        }
    }

    std::string selected_hw_config_id{};
    std::string selected_printer_preset_id{};

    for (const Domain::Preset::HwPrinterConfig& hw_config : hw_configs) {
        auto& evaluated_printer_presets{preset_bundle.evaluated_presets[hw_config.id]};
        for (const auto& evaluated_printer_preset : evaluated_printer_presets) {
            if (evaluated_printer_preset.preset.root_id == selected_printer_root_id) {
                selected_hw_config_id = hw_config.id;
                selected_printer_preset_id = evaluated_printer_preset.preset.id;
            }
        }
    }

    fill_printer_configs(false, bag);
    fill_printer_presets(false, bag);

    if (select_same_root_printer_preset && !selected_hw_config_id.empty()) {
        ASSERT(!selected_printer_preset_id.empty());
        select_printer_preset_internal(selected_hw_config_id,
                                       selected_printer_preset_id,
                                       false,
                                       bag);
    }

    return true;
}

tl::expected<bool, std::string>
PresetInteractor::migrate_hw_config(Domain::Preset::HwPrinterConfig& hw_config)
{
    return migrate_hw_config(m_workbench.preset_bundle(), hw_config);
}

std::vector<Domain::Preset::EvaluatedPrinterPreset>
PresetInteractor::evaluate_presets_for_hw_config(
    const Domain::Preset::HwPrinterConfig& hw_config
) const
{
    const auto& vendor_bundle = m_workbench.preset_bundle().vendor_bundles.at(hw_config.vendor_id);
    PresetEvaluator preset_evaluator{vendor_bundle.presets, vendor_bundle.vendor_data.info};
    PresetEvaluator::EvaluatedPrinterPresets epps;
    try {
        epps = preset_evaluator.evaluate(hw_config);
        std::erase_if(
            epps,
            [](const Domain::Preset::EvaluatedPrinterPreset& epp) { return epp.prints.empty(); }
        );
    } catch (const std::exception& e) {
        SPDLOG_ERROR("{}", e.what());
    }

    return epps;
}

bool PresetInteractor::update_changed_selected_preset_hw_config(Domain::Preset::HwPrinterConfig& hw_config)
{
    auto& p = get_or_fail_project_context(m_selected_project_id);
    auto& preset_bundle = m_workbench.preset_bundle();
    auto& vendor_bundle = preset_bundle.vendor_bundles.at(hw_config.vendor_id);
    PresetEvaluator::EvaluatedPrinterPresets epps = evaluate_presets_for_hw_config(hw_config);

    if (epps.empty()) {
        p.invalid_hw_config = hw_config;
        return false;
    }
    const std::string selected_printer_preset_id =
        get_selected_printer_id(epps, selected_printer_preset().printer.root_id);

    ListenerInvokeLaterBag bag;

    auto& project = m_workbench.project(m_selected_project_id);
    const auto& ccc     = selected_config_container_context();
    auto* cc            = project.find_config_container(ccc.config_container_id);
    ASSERT(cc != nullptr);
    duplicate_hw_config_if_needed_and_update(hw_config, bag);
    // the id of hw_config may have been changed by duplication
    for (auto& epp : epps)
        epp.hw_config = hw_config;

    auto* vb_config     = vendor_bundle.find_printer_config(hw_config.id);
    if (vb_config == nullptr)
        vendor_bundle.printer_configs.push_back(hw_config);
    else
        *vb_config = hw_config;

    auto& evaluated_printer_presets = preset_bundle.evaluated_presets[hw_config.id];
    ASSERT(epps.size() > 0);
    evaluated_printer_presets = epps;

    fill_printer_configs(false, bag);
    fill_printer_presets(false, bag);
    select_printer_preset_internal(hw_config.id, selected_printer_preset_id, false, bag);

    return true;
}

Domain::Preset::HwPrinterConfig PresetInteractor::hw_config_to_change(
    Domain::SelectionId project_id
) const
{
    const auto& p = get_or_fail_project_context(project_id);
    const auto* cc =
        m_workbench.project(project_id).find_config_container(p.selected_config_container_id);
    ASSERT(cc != nullptr);
    const auto& selected_preset = cc->selected_preset();

    // we continue with p.invalid_hw_config if it is set (e.g. from previous call)
    // and it matches the id of selected config container (i.e. no printer was changed)
    const bool use_invalid_hw_config =
        p.invalid_hw_config.has_value() && selected_preset.hw_config.id == p.invalid_hw_config->id;
    return use_invalid_hw_config ? p.invalid_hw_config.value() : selected_preset.hw_config;
}

const std::string& PresetInteractor::selected_hw_config_id() const
{
    const auto& project = m_workbench.project(m_selected_project_id);
    const auto& ccc     = selected_config_container_context();
    const auto* cc      = project.find_config_container(ccc.config_container_id);
    ASSERT(cc != nullptr);
    return cc->selected_preset().hw_config.id;
}

const Domain::Preset::HwPrinterConfig& PresetInteractor::current_printer_config() const
{
    return get_printer_config((selected_hw_config_id())).first.get();
}

const Domain::Preset::EvaluatedPrinterPreset::Preset&
PresetInteractor::current_printer_preset() const
{
    const auto& project = m_workbench.project(m_selected_project_id);
    const auto& ccc     = selected_config_container_context();
    const auto* cc      = project.find_config_container(ccc.config_container_id);
    ASSERT(cc != nullptr);

    const auto& selected_preset = cc->selected_preset();
    const auto& hw_config_id    = selected_preset.hw_config.id;
    const auto& printer_id      = selected_preset.printer.id;
    return get_printer_preset(hw_config_id, printer_id).first.get();
}

const Domain::Preset::SelectedPreset& PresetInteractor::selected_printer_preset() const
{
    const auto& project = m_workbench.project(m_selected_project_id);
    const auto& ccc     = selected_config_container_context();
    const auto* cc      = project.find_config_container(ccc.config_container_id);
    return cc->selected_preset();
}

bool PresetInteractor::is_tool_material_preset_selected_and_dirty(
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    const std::string& tool_material_preset_id,
    size_t slot_index
) const
{
    const auto& selected_preset = selected_printer_preset();
    if (selected_preset.hw_config.id != hw_config_id
        || selected_preset.printer.id != printer_preset_id
        || selected_preset.print.id != print_preset_id
        || selected_preset.materials[slot_index].id != tool_material_preset_id)
    {
        return false;
    }
    if (slot_index >= m_material_cbi_list.size())
        return false;
    return m_material_cbi_list.at(slot_index).config_box_overridable_list().lock()->is_dirty();
}

void PresetInteractor::discard_selected_printer_preset_changes()
{
    auto& selected_preset = mutable_selected_printer_preset();
    std::vector<Domain::ConfigItem>& all_items =
        selected_preset.printer.config_box().items.all_items();

    for (Domain::ConfigItem& item : all_items) {
        if (m_printer_cbi.config_box_list().lock()->is_dirty(item.name()))
            set_from_original_value(item);
    }

    invoke_listeners<IPresetChangedListener>(
        [&](auto* l)
        {
            l->on_preset_discarded_changes(
                m_selected_project_id,
                selected_config_container_context().config_container_id,
                PresetItemType::PrinterPreset
            );
        }
    );
}

void PresetInteractor::discard_selected_print_preset_changes()
{
    auto& selected_preset = mutable_selected_printer_preset();
    std::vector<Domain::ConfigItem>& all_items =
        selected_preset.print.config_box().items.all_items();

    for (Domain::ConfigItem& item : all_items) {
        if (m_print_tool_cbi.observable_list().lock()->is_dirty_print(item.name()))
            set_from_original_value(item);
    }

    invoke_listeners<IPresetChangedListener>(
        [&](auto* l)
        {
            l->on_preset_discarded_changes(
                m_selected_project_id,
                selected_config_container_context().config_container_id,
                PresetItemType::PrintPreset
            );
        }
    );
}

void PresetInteractor::discard_selected_tool_print_preset_changes(size_t tool_index)
{
    auto& selected_preset = mutable_selected_printer_preset();
    std::vector<Domain::ConfigItem>& all_items =
        selected_preset.tools.at(tool_index).config_box().overrides.all_items();

    for (Domain::ConfigItem& item : all_items) {
        if (m_print_tool_cbi.observable_list().lock()->is_dirty_tool(item.name(), tool_index))
            set_from_original_value(item, tool_index);
    }

    invoke_listeners<IPresetChangedListener>(
        [&](auto* l)
        {
            l->on_preset_discarded_changes(
                m_selected_project_id,
                selected_config_container_context().config_container_id,
                PresetItemType::ToolPrintPreset
            );
        }
    );
}

void PresetInteractor::discard_selected_tool_material_preset_changes(size_t slot_index)
{
    auto& selected_preset         = mutable_selected_printer_preset();
    Domain::ConfigBox& config_box = selected_preset.materials[slot_index].config_box();

    for (Domain::ConfigItem& item : config_box.items.all_items()) {
        if (m_material_cbi_list.at(slot_index)
                .config_box_overridable_list()
                .lock()
                ->is_dirty(item.name()))
            set_from_original_value(item, slot_index);
    }
    for (Domain::ConfigItem& item : config_box.overrides.all_items()) {
        if (m_material_cbi_list.at(slot_index)
                .config_box_overridable_list()
                .lock()
                ->is_dirty(item.name()))
            set_from_original_value(item, slot_index);
    }
}

void PresetInteractor::set_unsaved_changes(
    PresetsSwitchStates&& unsaved_changes
)
{
    m_unsaved_changes = unsaved_changes;
    m_unsaved_changes_selected_ids = from_selected_preset(selected_printer_preset());
}

Vec2ds PresetInteractor::system_preset_bed_shape(Domain::SelectionId project_id, Domain::SelectionId config_container_id) const
{
    const auto& project = m_workbench.project(project_id);
    const auto cc = project.find_config_container(config_container_id);
    const auto& selected_preset = cc->selected_preset();

    return system_preset_bed_shape(project_id, selected_preset);
}

Vec2ds PresetInteractor::system_preset_bed_shape(
    Domain::SelectionId project_id,
    const Domain::Preset::SelectedPreset& selected_preset
) const
{
    PrinterPresetProjectView view =
        get_printer_presets_view(project_id, selected_preset.hw_config.id);
    for (const auto [printer_preset_ref, is_runtime] : view.items()) {
        if (!is_runtime) {
            auto shape_item = printer_preset_ref.get().config_box().find("bed_shape");
            return (shape_item.item != nullptr) ? shape_item.item->value().get<Vec2ds>() : Vec2ds();
        }
    }

    const auto& hw_printer_preset =
        get_printer_preset(selected_preset.hw_config.id, selected_preset.printer.id).first.get();
    auto shape_item = hw_printer_preset.config_box().find("bed_shape");
    return (shape_item.item != nullptr) ? shape_item.item->value().get<Vec2ds>() : Vec2ds();
}

PresetInteractorConfigContainerContext&
PresetInteractor::mutable_selected_config_container_context()
{
    auto& project_ctx = get_project_context(m_selected_project_id)->second;
    auto& cccs        = project_ctx.config_containers;
    return cccs.find(project_ctx.selected_config_container_id)->second;
}

Domain::Preset::SelectedPreset& PresetInteractor::mutable_selected_printer_preset()
{
    auto& project   = m_workbench.project(m_selected_project_id);
    const auto& ccc = selected_config_container_context();
    auto* cc        = project.find_config_container(ccc.config_container_id);
    return cc->mutable_selected_preset();
}

namespace {

/// An empty macro overrides map holding the alternative of the given technology.
Domain::MacroOverridesMap empty_macro_overrides(const Domain::PrinterTechnology technology)
{
    if (technology == Domain::PrinterTechnology::SLA) {
        return Domain::MacroOverridesMapSLA{};
    }
    return Domain::MacroOverridesMapFDM{};
}

void update_hw_config_tools_and_materials_features_from_preset(
    Domain::Preset::SelectedPreset& preset
)
{
    using Domain::overloaded;
    using Domain::Preset::override_features;

    for (size_t i = 0, n = preset.materials.size(); i < n; i++) {
        const auto& src_mat = preset.materials[i];
        const auto address =
            Domain::Preset::MaterialIterator::from_slot_index(preset.hw_config, i).address();
        auto& dest_mat =
            preset.hw_config.materials[address];
        override_features(dest_mat.features, src_mat.features);
        // TODO: maybe we should use '$.type.abbre'
        std::visit(
            overloaded{
                [&dest_mat](const Domain::FilamentSettings& v)
                {
                    auto it = v.find("filament_type");
                    if (it.item)
                        dest_mat.type = it.item->get<std::string>();
                },
                [](const auto& v) {}
            },
            src_mat.values
        );
        dest_mat.id = src_mat.id;
    }
}

template <typename R>
auto get_first_from_range(R&& range)
{
    for (auto it : range)
        return it;
    PANIC("Empty range");
}

template <typename R>
auto get_named_or_first_from_range(R&& range, const std::string& name)
{
    if (!name.empty()) {
        for (auto it : range) {
            if (it.first.get().short_name() == name) {
                return it;
            }
        }
    }
    return get_first_from_range(range);
}

/**
 * @brief Returns the preset with @p id; without it the one get_named_or_first_from_range() does.
 */
template <typename R>
auto
get_by_id_or_named_or_first_from_range(R&& range, const std::string* id, const std::string& name)
{
    if (id != nullptr && !id->empty()) {
        for (auto it : range) {
            if (it.first.get().id == *id) {
                return it;
            }
        }
    }
    return get_named_or_first_from_range(range, name);
}

/** @brief Returns the item of @p ids at @p index, nullptr when there is none. */
const std::string* id_at(const std::vector<std::string>* ids, size_t index)
{
    return ids != nullptr && index < ids->size() ? &(*ids)[index] : nullptr;
}

template <typename T>
void resize_tool_dependant_presets(
    const Domain::Preset::HwPrinterConfig& hw_config,
    std::vector<T>& presets
)
{
    constexpr bool is_tool = std::is_same_v<T, Domain::Preset::EvaluatedToolPrintPreset::Preset>;

    const bool is_sla = hw_config.technology == Domain::PrinterTechnology::SLA;
    // tool print presets for SLA are always empty
    const size_t slot_count =
        is_tool ? (is_sla ? 0 : hw_config.tool_count) : hw_config.material_slot_count();

    if (presets.size() > slot_count)
        presets.resize(slot_count);
    while (presets.size() < slot_count)
        presets.push_back(presets.empty() ? T{} : presets.back());
}

} // namespace

void PresetInteractor::fill_config_container_with_selected_preset(
    Domain::ConfigContainer& cc,
    const std::string& printer_hw_config_id,
    const std::string& printer_preset_id,
    bool printer_only,
    ListenerInvokeLaterBag& bag,
    const IO::PresetSelectionState* preferred
)
{
    const auto& hw_config      = get_printer_config(printer_hw_config_id).first.get();

    if (printer_only) {
        auto& selected_preset     = cc.mutable_selected_preset();

        const Domain::Preset::PresetKind kind = Domain::Preset::printer_kind(selected_preset.technology());
        // process unsaved changes, if any exist before update selected preset
        process_all_save_changes(selected_preset, bag);

        const auto& printer_preset =
            get_printer_preset(printer_hw_config_id, printer_preset_id).first.get();
        selected_preset.hw_config = hw_config;
        selected_preset.printer   = printer_preset;
        if (selected_preset.macro_overrides.index()
            != empty_macro_overrides(hw_config.technology).index()) {
            selected_preset.macro_overrides = empty_macro_overrides(hw_config.technology);
        }

        resize_tool_dependant_presets(hw_config, selected_preset.tools);
        resize_tool_dependant_presets(hw_config, selected_preset.materials);
        resize_tool_dependant_presets(hw_config, selected_preset.material_matdb_uuids);
        selected_preset.resize_enabled_extruders(hw_config.material_slot_count());

        // Set transferred values after switch to new selected preset
        process_operation_from_unsaved_changes(selected_preset, PresetDiffOperation::Transfer, bag, kind);

        return;
    }

    const auto& p = get_or_create_project_context(m_selected_project_id);
    const auto& preset_bundle = m_workbench.preset_bundle();
    const auto& printer = get_printer_preset(printer_hw_config_id, printer_preset_id).first.get();

    const PrintCoverageProjectView
        coverage{preset_bundle.evaluated_presets, p.runtime_presets, hw_config, printer_preset_id};
    const std::vector<bool> only_first_extruder;
    auto covered_prints = coverage.items(only_first_extruder);
    auto print = get_by_id_or_named_or_first_from_range(
        covered_prints,
        preferred != nullptr ? &preferred->print_id : nullptr,
        get_string(printer, "default_print")
    ).first;
    const auto* preferred_tool_ids     = preferred != nullptr ? &preferred->tool_ids : nullptr;
    const auto* preferred_material_ids = preferred != nullptr ? &preferred->material_ids : nullptr;

    std::vector<Domain::Preset::EvaluatedToolPrintPreset::Preset> tools;

    if (hw_config.technology == Domain::PrinterTechnology::FFF) {
        for (size_t n = hw_config.tool_count, tool_idx = 0; tool_idx < n; ++tool_idx) {
            // TODO: better choose tool-print preset + ask for config values transfer
            ToolPrintPresetProjectView tool_view(
                preset_bundle,
                p.runtime_presets,
                printer_hw_config_id,
                printer_preset_id,
                print.get().id,
                tool_idx
            );
            if (std::ranges::empty(tool_view.items())) {
                tools.emplace_back(PresetEvaluator::tool_print_placeholder(print.get(), hw_config));
                continue;
            }
            tools.emplace_back(
                get_by_id_or_named_or_first_from_range(
                    tool_view.items(),
                    id_at(preferred_tool_ids, tool_idx),
                    get_string(print.get(), "default_tool_print")
                ).first.get()
            );
        }
    }

    std::vector<Domain::Preset::EvaluatedMaterialPreset::Preset> materials;
    for (size_t n = hw_config.material_slot_count(), slot_idx = 0; slot_idx < n; ++slot_idx) {
        // TODO: better choose tool-print preset + ask for config values transfer
        MaterialPresetProjectView material_view(
            preset_bundle,
            p.runtime_presets,
            printer_hw_config_id,
            printer_preset_id,
            print.get().id,
            slot_idx
        );
        materials.emplace_back(
            get_by_id_or_named_or_first_from_range(
               material_view.items(),
               id_at(preferred_material_ids, slot_idx),
               get_string(print.get(), "default_material")
            ).first.get()
        );
    }

    auto& selected_preset = cc.mutable_selected_preset();

    // save print_id as the `print` may get invalid after save
    std::string print_id = print.get().id;

    // process unsaved changes, if any exist before update selected preset
    process_all_save_changes(selected_preset, bag);
    const auto& reloaded_printer_preset =
        get_printer_preset(printer_hw_config_id, printer_preset_id).first.get();
    // we need to get fresh print preset reference, as the eventual save may invalidate `print`
    const auto& reloaded_print =
        get_print_preset(printer_hw_config_id, printer_preset_id, print_id).first.get();
    const auto mat_size = materials.size();
    selected_preset = Domain::Preset::SelectedPreset{
        .hw_config = hw_config,
        .printer   = reloaded_printer_preset,
        .print     = reloaded_print,
        .tools     = std::move(tools),
        .materials = std::move(materials),
        .material_matdb_uuids = Domain::Preset::MatDbUuids{mat_size},
        .macro_overrides = empty_macro_overrides(hw_config.technology),
    };

    // Set transfered values after switch to new selected preset
    process_operation_from_unsaved_changes(selected_preset, PresetDiffOperation::Transfer, bag);

    update_hw_config_tools_and_materials_features_from_preset(selected_preset);
}

namespace {

struct PresetMatchKey
{
    std::string_view id;
    std::string_view short_name;
    Domain::Preset::PresetOrigin origin;
};

template <typename Fdm, typename Sla>
PresetMatchKey match_key(const Domain::Preset::EvaluatedPreset<Fdm, Sla>& preset)
{
    return {preset.id, preset.short_name(), preset.origin};
}

struct SelectionInfo
{
    // Domain::INVALID_ID for an empty range
    size_t index;
    // the previously selected preset was found by its id
    bool kept_by_id;
};

/**
 * @brief The rule which selects a preset in a refilled preset list (e.g. after a parent preset change).
 *
 * Previously selected preset is kept if found by id, or by short name and origin. Otherwise
 * (or when there was no previous selection) @p preferred is looked up by id, then by short name.
 * Falls back to the first preset.
 * @param key_of    Returns PresetMatchKey for an element of @p range.
 * @param selected  Key of the previously selected preset; empty id means no previous selection.
 */
template <typename Range, typename KeyFn>
SelectionInfo get_preset_selection(
    Range&& range,
    KeyFn&& key_of,
    const PresetMatchKey& selected,
    const std::string& preferred
)
{
    std::optional<size_t> by_id;
    std::optional<size_t> by_name;
    std::optional<size_t> preferred_by_id;
    std::optional<size_t> preferred_by_name;
    size_t count = 0;

    for (auto&& element : range) {
        const PresetMatchKey key = key_of(element);
        if (key.id == selected.id)
            by_id = count;
        if (key.short_name == selected.short_name && key.origin == selected.origin)
            by_name = count;
        if (!preferred.empty()) {
            if (!preferred_by_id && key.id == preferred)
                preferred_by_id = count;
            if (!preferred_by_name && key.short_name == preferred)
                preferred_by_name = count;
        }
        ++count;
    }

    const size_t first = count == 0 ? Domain::INVALID_ID : 0;
    const bool use_preferred =
        // is a new project,
        selected.id.empty()
        // or we don't find preset with same name as the old one
        || (!by_id.has_value() && !by_name.has_value());

    const size_t index = use_preferred ?
        preferred_by_id.value_or(preferred_by_name.value_or(first)) :
        by_id.value_or(by_name.value_or(first));

    return {index, by_id.has_value()};
}

/** @brief Returns id of the preset which get_preset_selection() selects from preset view items. */
template <typename Range, typename Fdm, typename Sla>
std::string get_selected_preset_id(
    Range&& range,
    const Domain::Preset::EvaluatedPreset<Fdm, Sla>& selected,
    const std::string& preferred
)
{
    const SelectionInfo selection = get_preset_selection(
        range,
        [](const auto& element) { return match_key(element.first.get()); },
        match_key(selected),
        preferred
    );

    size_t index = 0;
    for (const auto& [preset_ref, is_runtime] : range) {
        if (index++ == selection.index)
            return preset_ref.get().id;
    }
    return {};
}

void
set_items(PresetItemObservableList& dest, std::vector<PresetItem>&& items, size_t selected_index)
{
    ASSERT(selected_index == Domain::INVALID_ID || !items.empty());
    dest.set_items(std::move(items), selected_index);
    dest.set_selected_index(selected_index);
}

template <typename R, typename TF, typename TS>
std::optional<size_t> set_items(
    PresetItemObservableList& dest,
    R&& source_items,
    const std::string& hw_config_id,
    const std::string& hw_config_name,
    bool hw_config_runtime,
    const Domain::Preset::EvaluatedPreset<TF, TS>& selected,
    const std::string& preferred
)
{
    std::vector<PresetItem> items;

    for (const auto& [item_rw, is_runtime] : source_items) {
        const auto& item = item_rw.get();
        emplace_item(
            items,
            item.id,
            std::string{item.short_name()},
            item.origin,
            hw_config_id,
            hw_config_name,
            hw_config_runtime
        );
    }

    const SelectionInfo selection = get_preset_selection(
        items,
        [](const PresetItem& item) { return PresetMatchKey{item.id, item.name, item.origin}; },
        match_key(selected),
        preferred
    );
    set_items(dest, std::move(items), selection.index);
    return selection.kept_by_id ? std::nullopt : std::optional{selection.index};
}

/**
 * @brief Returns id of the material preset of @p type from @p view: the Prusament one with
 * the shortest name, otherwise the Generic one with the shortest name, otherwise the first one.
 * Runtime presets are skipped. Empty if there is no preset of @p type.
 */
std::string find_material_id_by_type(const MaterialPresetProjectView& view, const std::string& type)
{
    using Preset = Domain::Preset::EvaluatedMaterialPreset::Preset;
    const Preset* prusament = nullptr;
    const Preset* generic   = nullptr;
    const Preset* first     = nullptr;

    for (const auto& [preset_ref, is_runtime] : view.items()) {
        if (is_runtime)
            continue;
        const Preset& preset = preset_ref.get();
        const auto it        = preset.config_box().find("filament_type");
        if (!it.item || it.item->template get<std::string>() != type)
            continue;

        if (first == nullptr)
            first = &preset;
        const std::string name{preset.short_name()};
        const auto is_shorter = [&name](const Preset* best)
        { return best == nullptr || name.size() < best->short_name().size(); };
        if (name.starts_with("Prusament")) {
            if (is_shorter(prusament))
                prusament = &preset;
        } else if (name.starts_with("Generic")) {
            if (is_shorter(generic))
                generic = &preset;
        }
    }

    const Preset* best = prusament ? prusament : generic ? generic : first;
    return best ? best->id : std::string{};
}

/**
 * @brief Returns id of the material preset from @p view preferred by @p material_types
 * for @p slot_index. Empty if there is no preference or no matching preset.
 */
std::string preferred_material_id(
    const MaterialPresetProjectView& view,
    const PreferredMaterialTypes& material_types,
    size_t slot_index
)
{
    if (slot_index >= material_types.size() || material_types[slot_index].empty())
        return {};
    return find_material_id_by_type(view, material_types[slot_index]);
}

} // namespace

SelectedPresetIds PresetInteractor::selected_preset_ids() const
{
    return from_selected_preset(selected_printer_preset());
}

SelectedPresetIds PresetInteractor::get_preset_ids_after_selection(
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_id,
    const PreferredMaterialTypes& material_types
) const
{
    return get_preset_ids_after_selection(
        evaluated_presets(),
        selected_runtime_presets(),
        get_printer_config(hw_config_id).first.get(),
        printer_preset_id,
        print_id,
        material_types
    );
}

SelectedPresetIds PresetInteractor::get_preset_ids_after_selection(
    const NewHwConfigPresets& new_presets,
    const std::string& printer_preset_id,
    const std::string& print_id,
    const PreferredMaterialTypes& material_types
) const
{
    // a new hw config has no runtime presets
    return get_preset_ids_after_selection(
        new_presets.evaluated_presets,
        no_runtime_presets(),
        new_presets.hw_config,
        printer_preset_id,
        print_id,
        material_types
    );
}

SelectedPresetIds PresetInteractor::get_preset_ids_after_selection(
    const Domain::Preset::EvaluatedPrinterPresets& evaluated_presets,
    const RuntimePresets& runtime,
    const Domain::Preset::HwPrinterConfig& hw_config,
    const std::string& printer_preset_id,
    const std::string& print_id,
    const PreferredMaterialTypes& material_types
) const
{
    const Domain::Preset::SelectedPreset& current = selected_printer_preset();
    const std::string& hw_config_id               = hw_config.id;

    const auto* printer = find_in_view(
        PrinterPresetProjectView{evaluated_presets, runtime, hw_config_id},
        printer_preset_id
    );
    ASSERT(printer != nullptr, std::tuple{hw_config_id, printer_preset_id});

    const PrintPresetProjectView print_presets{
        evaluated_presets, runtime, hw_config_id, printer_preset_id
    };
    const PrintCoverageProjectView
        coverage{evaluated_presets, runtime, hw_config, printer_preset_id};
    SelectedPresetIds ids = {
        .hw_config_id = hw_config_id,
        .repo_id      = hw_config.repo_id,
        .vendor_id    = hw_config.vendor_id,
        .printer_id   = printer_preset_id,
        .print_id     = print_id.empty() ?
            get_selected_preset_id(
                coverage.items(coverage.combinable(current.enabled_extruders, {})),
                current.print,
                get_string(*printer, "default_print")
            ) :
            print_id
    };
    const auto* print = find_in_view(print_presets, ids.print_id);
    ASSERT(print != nullptr, std::tuple{hw_config_id, printer_preset_id, ids.print_id});

    // Previously selected presets per slot, resized the same way select_printer_preset() does.
    std::vector<Domain::Preset::EvaluatedToolPrintPreset::Preset> previous_tools = current.tools;
    resize_tool_dependant_presets(hw_config, previous_tools);
    std::vector<Domain::Preset::EvaluatedMaterialPreset::Preset> previous_materials =
        current.materials;
    resize_tool_dependant_presets(hw_config, previous_materials);

    const size_t tool_count =
        hw_config.technology == Domain::PrinterTechnology::SLA ? 0 : hw_config.tool_count;
    const std::string default_tool_print = get_string(*print, "default_tool_print");
    for (size_t tool_index = 0; tool_index < tool_count; ++tool_index) {
        const ToolPrintPresetProjectView view{
            evaluated_presets, runtime, hw_config_id, printer_preset_id, ids.print_id, tool_index
        };
        ASSERT(tool_index < previous_tools.size(), std::tuple{tool_index, previous_tools.size()});
        ids.tool_ids.emplace_back(get_selected_preset_id(
            view.items(),
            previous_tools[tool_index],
            default_tool_print
        ));
    }

    const std::string default_material = get_string(*print, "default_material");
    for (size_t n = hw_config.material_slot_count(), slot_index = 0; slot_index < n; ++slot_index) {
        const MaterialPresetProjectView view{
            evaluated_presets, runtime, hw_config_id, printer_preset_id, ids.print_id, slot_index
        };
        ASSERT(
            slot_index < previous_materials.size(),
            std::tuple{slot_index, previous_materials.size()}
        );
        std::string material_id = preferred_material_id(view, material_types, slot_index);
        if (material_id.empty()) {
            material_id = get_selected_preset_id(
                view.items(),
                previous_materials[slot_index],
                default_material
            );
        }
        ids.material_ids.emplace_back(std::move(material_id));
    }

    return ids;
}

const Domain::Preset::EvaluatedPrinterPresets& PresetInteractor::evaluated_presets() const
{
    return m_workbench.preset_bundle().evaluated_presets;
}

const RuntimePresets& PresetInteractor::selected_runtime_presets() const
{
    return get_or_fail_project_context(m_selected_project_id).runtime_presets;
}

bool PresetInteractor::fill_printer_configs(bool no_data_update, ListenerInvokeLaterBag& bag)
{
    using Domain::Preset::PresetOrigin;
    const auto& preset_bundle = m_workbench.preset_bundle();
    const auto& p             = get_or_create_project_context(m_selected_project_id);

    std::vector<PresetItem> items;
    const HwPrinterConfigProjectView config_view(preset_bundle, p.runtime_presets);
    for (const auto& [hw_config_rw, hw_config_runtime] : config_view.items()) {
        const auto& hw_config = hw_config_rw.get();
        const auto& name = m_use_hw_config_short_name ? hw_config.short_name : hw_config.name;
        emplace_item(
            items,
            hw_config.id,
            name,
            hw_config_runtime ? PresetOrigin::Runtime : PresetOrigin::System,
            hw_config.id,
            name,
            hw_config_runtime
        );
    }
    std::ranges::sort(
        items,
        {},
        sort_key
    );

    std::optional<size_t> selected_index;
    auto& selected_preset = mutable_selected_printer_preset();
    for (size_t idx = 0; idx < items.size(); ++idx) {
        if (items[idx].hw_printer_config_id == selected_preset.hw_config.id) {
            selected_index = idx;
            break;
        }
    }
    const size_t selected_index_val = selected_index.value_or(0);
    m_printer_configs.set_items(std::move(items), selected_index_val);

    const auto [original_printer_preset, printer_is_runtime] = get_printer_preset_unsafe(
        m_selected_project_id,
        selected_preset.hw_config.id,
        selected_preset.printer.id
    );
    const bool selection_changed = !selected_index.has_value() || original_printer_preset == nullptr;

    // make sure the new selection is propagated
    if (selection_changed) {
        const auto& selected_item = m_printer_configs.items().at(selected_index_val);
        select_printer_config_internal(
            selected_item.hw_printer_config_id,
            no_data_update,
            bag
        );
    } else {
        m_printer_cbi_accessor.set_config_box(
            &selected_preset.printer.config_box(),
            &original_printer_preset->config_box()
        );
    }

    // call set_selected_index after set all configs for m_printer_cbi_accessor
    m_printer_configs.set_selected_index(selected_index_val);

    return selection_changed;
}

void PresetInteractor::fill_printer_presets(
    bool no_data_update,
    ListenerInvokeLaterBag& bag,
    bool cache_outgoing_selection
)
{
    const auto& preset_bundle = m_workbench.preset_bundle();
    const auto& p             = get_or_create_project_context(m_selected_project_id);
    auto& selected_preset     = mutable_selected_printer_preset();
    auto& hw_config           = selected_preset.hw_config;

    std::vector<PresetItem> items;
    const PrinterPresetProjectView printer_view(preset_bundle, p.runtime_presets, hw_config.id);
    for (const auto& [printer_rw, is_runtime] : printer_view.items()) {
        const auto& printer = printer_rw.get();
        emplace_item(
            items,
            printer.id,
            printer.name,
            printer.origin,
            hw_config.id,
            m_use_hw_config_short_name ? hw_config.short_name : hw_config.name,
            is_runtime
        );
    }

    std::ranges::sort(
        items,
        {},
        sort_key
    );

    std::optional<size_t> selected_index;
    std::optional<size_t> selected_index_by_hw;
    size_t idx = 0;
    for (const auto& item : items) {
        if (item.hw_printer_config_id == selected_preset.hw_config.id)
        {
            if (item.id == selected_preset.printer.id)
                selected_index = idx;
            else
                selected_index_by_hw = idx;
        }

        idx++;
    }
    const size_t selected_index_val = selected_index.value_or(selected_index_by_hw.value_or(0));
    m_printer_presets.set_items(std::move(items), selected_index_val);

    // make sure the new selection is propagated
    if (!selected_index.has_value()) {
        const auto& selected_item = m_printer_presets.items().at(selected_index_val);
        select_printer_preset_internal(
            selected_item.hw_printer_config_id,
            selected_item.id,
            no_data_update,
            bag,
            {},
            cache_outgoing_selection
        );
    } else {
        const auto& [original_printer_preset_ref, printer_is_runtime] =
            get_printer_preset(selected_preset.hw_config.id, selected_preset.printer.id);
        m_printer_cbi_accessor.set_config_box(
            &selected_preset.printer.config_box(),
            &original_printer_preset_ref.get().config_box()
        );
    }

    // call set_selected_index after set all configs for m_printer_cbi_accessor
    m_printer_presets.set_selected_index(selected_index_val);
}

bool PresetInteractor::print_has_unsaved_changes() const
{
    return m_unsaved_changes.contains(PresetSwitchKindId{Domain::Preset::PresetKind::FdmPrint})
        || m_unsaved_changes.contains(PresetSwitchKindId{Domain::Preset::PresetKind::SlaPrint});
}

bool PresetInteractor::tool_print_has_unsaved_changes(size_t tool_index) const
{
    return m_unsaved_changes.contains(
        PresetSwitchKindId{Domain::Preset::PresetKind::FdmToolPrint, tool_index}
    );
}

bool PresetInteractor::material_has_unsaved_changes(size_t slot_index) const
{
    return m_unsaved_changes.contains(
               PresetSwitchKindId{Domain::Preset::PresetKind::FdmMaterial, slot_index}
           )
        || m_unsaved_changes.contains(
            PresetSwitchKindId{Domain::Preset::PresetKind::SlaMaterial, slot_index}
        );
}

void PresetInteractor::fill_print_presets(
    const Domain::Preset::SelectedPreset& selected_preset,
    bool no_data_update,
    ListenerInvokeLaterBag& bag
)
{
    const auto& hw_config    = selected_preset.hw_config;
    const auto& hw_config_id = hw_config.id;
    bool hw_config_runtime   = !m_workbench.preset_bundle().printer_configs.contains(hw_config_id);
    const PrintCoverageProjectView coverage =
        get_print_coverage_view(m_selected_project_id, selected_preset);
    const auto changed_selection_index = set_items(
        m_print_presets,
        coverage.items(selected_preset.enabled_extruders),
        hw_config_id,
        m_use_hw_config_short_name ? hw_config.short_name : hw_config.name,
        hw_config_runtime,
        selected_preset.print,
        get_string(selected_preset.printer, "default_print")
    );
    const auto& item = m_print_presets.items().at(
        changed_selection_index.value_or(m_print_presets.selected_index())
    );
    const bool selection_lost = changed_selection_index.has_value();
    select_print_preset_internal(item.id, no_data_update && !selection_lost, bag);
}

void PresetInteractor::fill_tools_presets(
    const Domain::Preset::SelectedPreset& selected_preset,
    bool no_data_update,
    ListenerInvokeLaterBag& bag
)
{
    const Domain::Preset::HwPrinterConfig& hw_config = selected_preset.hw_config;
    bool hw_config_runtime = !m_workbench.preset_bundle().printer_configs.contains(hw_config.id);
    std::vector<PresetItemObservableList> tools;

    const size_t tool_count =
        hw_config.technology == Domain::PrinterTechnology::SLA ? 0 : hw_config.tool_count;
    ASSERT(
        hw_config.technology != Domain::PrinterTechnology::FFF || tool_count > 0,
        selected_preset.print.id
    );
    const bool has_tool_prints = hw_config.technology == Domain::PrinterTechnology::FFF;
    std::vector<std::optional<size_t>> changed_selected_indices;

    if (has_tool_prints) {
        ASSERT(tool_count == selected_preset.tools.size());

        const auto& p = get_or_fail_project_context(m_selected_project_id);
        for (size_t n = selected_preset.hw_config.tool_count, tool_index = 0; tool_index < n;
             ++tool_index)
        {
            PresetItemObservableList items;
            ToolPrintPresetProjectView view(
                m_workbench.preset_bundle(),
                p.runtime_presets,
                hw_config.id,
                selected_preset.printer.id,
                selected_preset.print.id,
                tool_index
            );

            auto changes_selected_index = set_items(
                items,
                view.items(),
                hw_config.id,
                m_use_hw_config_short_name ? hw_config.short_name : hw_config.name,
                hw_config_runtime,
                selected_preset.tools[tool_index],
                get_string(selected_preset.print, "default_tool_print")
            );

            tools.emplace_back(std::move(items));
            changed_selected_indices.emplace_back(changes_selected_index);
        }
    }

    m_tool_print_presets.set_items(std::move(tools));
    if (has_tool_prints) {
        for (size_t n = selected_preset.hw_config.tool_count, tool_index = 0; tool_index < n;
             ++tool_index)
        {
            const auto changed_selected_index = changed_selected_indices.at(tool_index);
            const auto& tool_print_presets = m_tool_print_presets.at(tool_index);
            if (tool_print_presets.items().size() == 0) {
                mutable_selected_printer_preset().tools[tool_index] =
                    PresetEvaluator::tool_print_placeholder(selected_preset.print, hw_config);
                continue;
            }
            const auto& item = tool_print_presets.items().at(
                changed_selected_index.value_or(tool_print_presets.selected_index())
            );
            const bool holds_placeholder = !selected_preset.has_tool_print_preset(tool_index);
            select_tool_print_preset_internal(
                tool_index,
                item.id,
                no_data_update && !holds_placeholder,
                bag
            );
        }
    }

}

void PresetInteractor::fill_materials_presets(
    Domain::Preset::SelectedPreset& selected_preset,
    bool no_data_update,
    ListenerInvokeLaterBag& bag,
    const PreferredMaterialTypes& material_types
)
{
    fill_selected_material_cbis(selected_preset);

    std::vector<PresetItemObservableList> materials;
    std::vector<std::optional<size_t>> changed_selected_indices;
    const auto& p          = get_or_fail_project_context(m_selected_project_id);
    const auto& hw_config  = selected_preset.hw_config;
    bool hw_config_runtime = !m_workbench.preset_bundle().printer_configs.contains(hw_config.id);
    for (size_t n = hw_config.material_slot_count(), slot_index = 0; slot_index < n; ++slot_index) {
        PresetItemObservableList items;
        MaterialPresetProjectView view(
            m_workbench.preset_bundle(),
            p.runtime_presets,
            hw_config.id,
            selected_preset.printer.id,
            selected_preset.print.id,
            slot_index
        );
        auto changed_selected_index = set_items(
            items,
            view.items(),
            hw_config.id,
            m_use_hw_config_short_name ? hw_config.short_name : hw_config.name,
            hw_config_runtime,
            selected_preset.materials[slot_index],
            get_string(selected_preset.print, "default_material")
        );
        if (const std::string preferred_id =
                preferred_material_id(view, material_types, slot_index);
            !preferred_id.empty())
        {
            const auto& list_items = items.items();
            for (size_t index = 0; index < list_items.size(); ++index) {
                if (list_items.at(index).id == preferred_id) {
                    changed_selected_index = index;
                    items.set_selected_index(index);
                    break;
                }
            }
        }
        changed_selected_indices.emplace_back(changed_selected_index);
        materials.emplace_back(std::move(items));
    }
    m_material_presets.set_items(std::move(materials));

    for (size_t n = hw_config.material_slot_count(), slot_index = 0; slot_index < n; ++slot_index) {
        const auto changed_selected_index = changed_selected_indices.at(slot_index);
        const auto& material_presets = m_material_presets.at(slot_index);
        const auto& item             = material_presets.items().at(
            changed_selected_index.value_or(material_presets.selected_index())
        );
        select_material_preset_internal(slot_index, item.id, no_data_update, std::nullopt, bag);
    }
}

PresetInteractor::ToolItems PresetInteractor::get_tool_items(
    const Domain::Preset::HwPrinterConfig& hw_config)
{
    ToolItems result;

    HwConfigEvaluator config_eval;
#if DEBUG_CONDITION_EVAL
    config_eval.set_debug_output([](std::string_view message)
    {
        SPDLOG_INFO(message);
    });
#endif // DEBUG_CONDITION_EVAL
    const auto& tools             = hw_config.vendor_id.empty() ?
                    std::map<std::string, Domain::Preset::HwToolConfigDef>{} :
                    (get_vendor_bundle(m_selected_project_id, hw_config.vendor_id)
             .first.get()
             .vendor_data.defs.at(hw_config.technology)
             .tools);
    HwToolConfigIterator iterator = config_eval.iterate_tools(
        hw_config,
        tools

    );

    for (; iterator != std::end(iterator); ++iterator) {
        result.tool_defs.push_back(*iterator);
    }

    for (size_t tool_index = 0; tool_index < hw_config.tool_count; ++tool_index) {
        // Find selected Tool
        const std::string selected_id = hw_config.tools.at(tool_index).id;
        size_t selected_index         = 0;
        for (HwToolConfigIterator selected_tool_iterator = iterator.begin();
             selected_tool_iterator != iterator.end();
             ++selected_tool_iterator)
        {
            if (selected_id == selected_tool_iterator->id) {
                selected_index = std::distance(iterator.begin(), selected_tool_iterator);
                break;
            }
        }

        result.selected_tools.push_back(selected_index);
    }

    return result;
}

void PresetInteractor::fill_tool_items(const Domain::Preset::HwPrinterConfig& hw_config)
{
    const ToolItems tool_items{get_tool_items(hw_config)};

    const std::vector<Domain::Preset::HwToolConfigDef>& items{tool_items.tool_defs};

    std::vector<ToolConfigItemObservableList> result;
    result.reserve(tool_items.selected_tools.size());
    for (std::size_t i{}; i < tool_items.selected_tools.size(); ++i) {
        const std::size_t& selected_index{tool_items.selected_tools[i]};

        ToolConfigItemObservableList& item = result.emplace_back();
        item.items().set_items(items);
        item.set_selected_index(selected_index);
    }
    m_tool_items.set_items(std::move(result));
}

PresetInteractor::SheetItems PresetInteractor::get_sheet_items(
    const Domain::Preset::HwPrinterConfig& hw_config)
{
    SheetItems result;

    HwConfigEvaluator config_eval;
    HwSheetConfigIterator iterator = config_eval.iterate_sheets(
        hw_config,
        get_vendor_bundle(m_selected_project_id, hw_config.vendor_id).first.get()
            .vendor_data.defs.at(hw_config.technology)
            .sheets
    );

    for (; iterator != std::end(iterator); ++iterator) {
        result.sheet_defs.push_back(*iterator);
        if (iterator->id == hw_config.sheet.id) {
            result.selected_sheet = std::distance(std::begin(iterator), iterator);
        }
    }

    return result;
}

void PresetInteractor::fill_sheet_items(const Domain::Preset::HwPrinterConfig& hw_config)
{
    const auto [items, selected_index]{get_sheet_items(hw_config)};
    m_sheet_items.items().set_items(items);
    // SLA printers have no sheets; do not keep the selection of the previous printer's sheets.
    m_sheet_items.set_selected_index(items.empty() ? Domain::INVALID_ID : selected_index);
}

void PresetInteractor::fill_selected_material_cbis(
    Domain::Preset::SelectedPreset& selected_preset,
    bool force_fill_originals
)
{
    // Remove previous material accessors
    m_material_accessors.clear();

    size_t material_index{0};

    std::vector<OverridableConfigBoxInteractor::ConfigBoxes> material_cbs;
    material_cbs.reserve(selected_preset.materials.size());
    std::transform(
        selected_preset.materials.begin(),
        selected_preset.materials.end(),
        std::back_inserter(material_cbs),
        [&](Domain::Preset::EvaluatedMaterialPreset::Preset& preset)
            -> OverridableConfigBoxInteractor::ConfigBoxes
        {
            const Domain::ConfigBox* original_config_box{nullptr};
            if (force_fill_originals) {
                const auto& [original_material_preset_ref, b] = get_material_preset(
                    selected_preset.hw_config.id,
                    selected_preset.printer.id,
                    selected_preset.print.id,
                    material_index,
                    preset.id
                );
                material_index++;
                original_config_box = &original_material_preset_ref.get().config_box();
            }
            return {&preset.config_box(), original_config_box};
        }
    );

    SetAccessorMap accessors =
        m_material_cbi_list.set_items(m_scene_interactor, m_slicing_interactor, material_cbs);
    m_material_accessors.insert(accessors.begin(), accessors.end());
}

void PresetInteractor::set_last_selection(const Domain::Preset::SelectedPreset& selected_preset)
{
    SelectedPresetIds ids = from_selected_preset(selected_preset);
    m_last_selection = IO::PresetSelectionState{
        .hw_config    = selected_preset.hw_config,
        .printer_id   = std::move(ids.printer_id),
        .print_id     = std::move(ids.print_id),
        .tool_ids     = std::move(ids.tool_ids),
        .material_ids = std::move(ids.material_ids),
    };
    if (m_bundle_paths.persist_last_selection) {
        IO::save_last_selection_state(m_bundle_paths, *m_last_selection);
    }
}

void PresetInteractor::select_printer_config_internal(
    const std::string& printer_hw_config_id,
    bool no_data_update,
    ListenerInvokeLaterBag& bag,
    const PreferredMaterialTypes& material_types
)
{
    auto& selected_preset = mutable_selected_printer_preset();
    if (!no_data_update)
        cache_selected_materials(selected_preset);
    auto [hw_cfg, runtime] = get_printer_config(m_selected_project_id, printer_hw_config_id);
    selected_preset.hw_config = hw_cfg.get();

    const bool found_and_selected = m_printer_configs.set_selected(
        [&printer_hw_config_id](const auto& hwc)
        { return hwc.hw_printer_config_id == printer_hw_config_id; }
    );

    ASSERT(found_and_selected);

    const std::string printer_preset_id = printer_preset_id_for_hw_config(printer_hw_config_id);
    // The hardware ID has already changed, so neither the nested selection nor the
    // final selection may cache the old materials under the new hardware ID.
    fill_printer_presets(no_data_update, bag, false);
    select_printer_preset_internal(
        printer_hw_config_id,
        printer_preset_id,
        no_data_update,
        bag,
        material_types,
        false
    );
}

std::string PresetInteractor::printer_preset_id_for_hw_config(const std::string& hw_config_id) const
{
    return printer_preset_id_for_hw_config(
        get_printer_presets_view(m_selected_project_id, hw_config_id)
    );
}

std::string PresetInteractor::printer_preset_id_for_hw_config(
    const PrinterPresetProjectView& printer_presets_view
) const
{
    const auto printer_short_name = selected_printer_preset().printer.short_name();
    auto printer_presets = printer_presets_view.items();
    // get first matching short name
    auto it = std::ranges::find_if(printer_presets, [&printer_short_name](const auto& p) { return p.first.get().short_name() == printer_short_name; });
    if (it == printer_presets.end()) {
        // get first system preset
        it = std::ranges::find_if(printer_presets, [](const auto& p) { return p.first.get().origin == Domain::Preset::PresetOrigin::System; });
    }
    if (it == printer_presets.end()) {
        // get first any preset
        it = printer_presets.begin();
    }
    ASSERT (it != printer_presets.end());
    return (*it).first.get().id;
}


void PresetInteractor::cache_selected_materials(
    const Domain::Preset::SelectedPreset& selected_preset,
    bool persist
)
{
    const auto& ccc = selected_config_container_context();
    auto& materials = m_material_selection_cache[{
        m_selected_project_id,
        ccc.config_container_id,
        selected_preset.hw_config.id,
        selected_preset.printer.id
    }];
    materials.clear();
    materials.reserve(selected_preset.materials.size());
    for (const auto& material : selected_preset.materials)
        materials.push_back(material.id);

    if (persist && m_material_selection_save_callback
        && selected_preset.printer.origin != Domain::Preset::PresetOrigin::Runtime)
        m_material_selection_save_callback(selected_preset.printer.id, materials);
}

void PresetInteractor::restore_cached_materials(
    Domain::Preset::SelectedPreset& selected_preset,
    ListenerInvokeLaterBag& bag
)
{
    const auto& ccc = selected_config_container_context();
    const MaterialSelectionCacheKey key{
        m_selected_project_id,
        ccc.config_container_id,
        selected_preset.hw_config.id,
        selected_preset.printer.id
    };
    std::vector<std::string> materials;
    if (const auto it = m_material_selection_cache.find(key);
        it != m_material_selection_cache.end()) {
        materials = it->second;
    } else if (m_material_selection_load_callback) {
        const auto saved = m_material_selection_load_callback(selected_preset.printer.id);
        if (saved)
            materials = *saved;
    }

    for (size_t slot = 0; slot < std::min(materials.size(), selected_preset.materials.size()); ++slot) {
        const auto& id = materials[slot];
        if (id.empty() || id == selected_preset.materials[slot].id)
            continue;
        const auto* preset = get_material_preset_unsafe(
            m_selected_project_id,
            selected_preset.hw_config.id,
            selected_preset.printer.id,
            selected_preset.print.id,
            slot,
            id
        ).first;
        if (preset != nullptr)
            select_material_preset_internal(slot, id, false, std::nullopt, bag);
    }
}

void PresetInteractor::select_printer_preset_internal(
    const std::string& printer_hw_config_id,
    const std::string printer_preset_id, // intentionally copied
    bool no_data_update,
    ListenerInvokeLaterBag& bag,
    const PreferredMaterialTypes& material_types,
    bool cache_outgoing_selection
)
{
    auto& project   = m_workbench.project(m_selected_project_id);
    const auto& ccc = selected_config_container_context();
    auto* cc        = project.find_config_container(ccc.config_container_id);
    ASSERT(cc != nullptr, ccc.config_container_id);
    get_or_fail_project_context(m_selected_project_id).invalid_hw_config = std::nullopt;

    if (!no_data_update) {
        if (cache_outgoing_selection)
            cache_selected_materials(cc->selected_preset());
        fill_config_container_with_selected_preset(*cc, printer_hw_config_id, printer_preset_id, true, bag);
        const std::string any_print;
        disable_uncombinable_extruders(m_selected_project_id, *cc, any_print, bag);
    }

    Domain::Preset::SelectedPreset& selected_preset = mutable_selected_printer_preset();

    fill_tool_items(selected_preset.hw_config);
    fill_sheet_items(selected_preset.hw_config);

    const auto& [original_printer_preset_ref, printer_is_runtime] =
        get_printer_preset(selected_preset.hw_config.id, selected_preset.printer.id);
    m_printer_cbi_accessor.set_config_box(
        &selected_preset.printer.config_box(),
        &original_printer_preset_ref.get().config_box()
    );

    m_printer_presets.set_selected(
        [printer_hw_config_id, printer_preset_id](const PresetItem& item)
        {
            return item.id == printer_preset_id
                && item.hw_printer_config_id == printer_hw_config_id;
        }
    );

    fill_print_presets(selected_preset, no_data_update, bag);
    fill_tools_presets(selected_preset, no_data_update, bag);
    fill_materials_presets(selected_preset, no_data_update, bag, material_types);
    if (!no_data_update) {
        restore_cached_materials(selected_preset, bag);
        drop_unmatched_matdb_links(selected_preset);
    }

    update_print_tool_cbi(selected_preset, ccc.config_container_id);

    if (m_printer_change_adapter != nullptr) {
        m_printer_change_adapter->adapt_to_printer(m_selected_project_id, cc->id().id, bag);
    }

    bag.add([this, project_id = m_selected_project_id, cc]{
        // notify on change
        invoke_listeners<IPresetChangedListener>(
            [&cc, project_id](auto* l)
            { l->on_preset_selection_changed(project_id, cc->id().id, PresetItemType::PrinterPreset); }
        );
    });
}

void PresetInteractor::drop_unmatched_matdb_links(Domain::Preset::SelectedPreset& selected_preset)
{
    // Called before the listeners are notified, so they see the final state.
    if (m_matdb_link_checker == nullptr) {
        return;
    }
    for (const size_t slot_index :
         m_matdb_link_checker->unmatched_matdb_link_slots(m_selected_project_id, selected_preset))
    {
        selected_preset.set_material_matdb_uuid(slot_index, "");
    }
}

void PresetInteractor::select_printer_config(
    const std::string& printer_hw_config_id,
    const PreferredMaterialTypes& material_types,
    bool user
)
{
    ListenerInvokeLaterBag bag;
    select_printer_config_internal(printer_hw_config_id, false, bag, material_types);
    bag.add([this] { invoke_slicing_input_changed(); });

    if (user) {
        m_backup_store.invalidate_backup(m_selected_project_id);
        set_last_selection(selected_printer_preset());
    }
}

void PresetInteractor::select_printer_preset(
    const std::string& printer_hw_config_id,
    const std::string& printer_preset_id,
    bool user
)
{
    ListenerInvokeLaterBag bag;
    select_printer_preset_internal(printer_hw_config_id, printer_preset_id, false, bag);
    bag.add([this] { invoke_slicing_input_changed(); });

    if (user) {
        m_backup_store.invalidate_backup(m_selected_project_id);
        set_last_selection(selected_printer_preset());
    }
}

void
PresetInteractor::select_print_preset_internal(
    const std::string id,  // intentionally copied
    bool no_data_update,
    ListenerInvokeLaterBag& bag
)
{
    Domain::Preset::SelectedPreset& selected_preset = mutable_selected_printer_preset();
    const auto& hw_config                           = selected_preset.hw_config;

    const Domain::Preset::PresetKind kind = Domain::Preset::print_kind(selected_preset.technology());
    process_all_save_changes(selected_preset, bag);

    // Fetch the presets after (!) the save operation perform
    // (which may modify the stored presets in vector, which will turn the `p` invalid).
    const auto& printer = get_printer_preset(hw_config.id, selected_preset.printer.id).first.get();
    const auto& p = get_print_preset(hw_config.id, printer.id, id).first.get();

    if (!no_data_update) {
        selected_preset.print = p;
        process_operation_from_unsaved_changes(selected_preset, PresetDiffOperation::Transfer, bag, kind);
    }

    m_print_presets.set_selected([&id](const PresetItem& item) { return item.id == id; });

    fill_tools_presets(selected_preset, no_data_update, bag);
    fill_materials_presets(selected_preset, no_data_update, bag);
    if (!no_data_update) {
        drop_unmatched_matdb_links(selected_preset);
    }

    const auto& ccc = selected_config_container_context();
    const Domain::SelectionId config_container_id{ccc.config_container_id};
    update_print_tool_cbi(selected_preset, config_container_id);

    bag.add([this, project_id = m_selected_project_id, config_container_id]{
        invoke_listeners<IPresetChangedListener>(
            [project_id, config_container_id](auto* l)
            {
                l->on_preset_selection_changed(
                    project_id,
                    config_container_id,
                    PresetItemType::PrintPreset
                );
            }
        );
    });
}

void PresetInteractor::select_print_preset(const std::string& id, bool user)
{
    ListenerInvokeLaterBag bag;
    select_print_preset_internal(id, false, bag);
    bag.add([this]{ invoke_slicing_input_changed(); });
    if (user) {
        m_backup_store.invalidate_backup(m_selected_project_id);
        set_last_selection(selected_printer_preset());
    }
}

void PresetInteractor::select_tool_print_preset_internal(
    size_t tool_index,
    const std::string id,  // intentionally copied
    bool no_data_update,
    ListenerInvokeLaterBag& bag
)
{
    auto& selected_preset = mutable_selected_printer_preset();

    const Domain::Preset::PresetKind kind = Domain::Preset::tool_print_kind(selected_preset.technology());
    if (!no_data_update) {
        process_all_save_changes(selected_preset, bag);
        const auto& t         = get_tool_print_preset(
            selected_preset.hw_config.id,
            selected_preset.printer.id,
            selected_preset.print.id,
            tool_index,
            id
        ).first.get();
        selected_preset.tools[tool_index] = t;
        process_operation_from_unsaved_changes(selected_preset, PresetDiffOperation::Transfer, bag, kind, tool_index);
    }

    m_tool_print_presets_writer.mutate_at(
        tool_index,
        [&id](auto& item)
        { item.set_selected([&id](const PresetItem& item) { return item.id == id; }); }
    );

    const auto& ccc = selected_config_container_context();
    const Domain::SelectionId config_container_id{ccc.config_container_id};

    bag.add([this, project_id = m_selected_project_id, config_container_id]{
        auto& selected_preset = mutable_selected_printer_preset();
        update_print_tool_cbi(selected_preset, config_container_id);
        invoke_listeners<IPresetChangedListener>(
            [project_id, config_container_id](auto* l)
            {
                l->on_preset_selection_changed(
                    project_id,
                    config_container_id,
                    PresetItemType::ToolPrintPreset
                );
            }
        );
    });
}

void PresetInteractor::select_tool_print_preset(size_t tool_index, const std::string& id, bool user)
{
    ListenerInvokeLaterBag bag;
    select_tool_print_preset_internal(tool_index, id, false, bag);
    bag.add([this] { invoke_slicing_input_changed(); });

    if (user) {
        m_backup_store.invalidate_backup(m_selected_project_id);
        set_last_selection(selected_printer_preset());
    }
}

void PresetInteractor::select_material_preset_internal(
    size_t material_index,
    const std::string id, // intentionally copied
    bool no_data_update,
    const std::optional<std::string>& matdb_uuid,
    ListenerInvokeLaterBag& bag
)
{
    auto& selected_preset = mutable_selected_printer_preset();

    const Domain::Preset::PresetKind kind = Domain::Preset::material_kind(selected_preset.technology());
    if (!no_data_update) {
        process_all_save_changes(selected_preset, bag);
        const auto& m         = get_material_preset(
            selected_preset.hw_config.id,
            selected_preset.printer.id,
            selected_preset.print.id,
            material_index,
            id
        ).first.get();
        selected_preset.materials[material_index] = m;
        process_operation_from_unsaved_changes(selected_preset, PresetDiffOperation::Transfer, bag, kind, material_index);
    }

    const auto& [original_material_preset_ref, is_runtime] = get_material_preset(
        selected_preset.hw_config.id,
        selected_preset.printer.id,
        selected_preset.print.id,
        material_index,
        selected_preset.materials[material_index].id
    );

    if (matdb_uuid.has_value()) {
        mutable_selected_printer_preset()
            .set_material_matdb_uuid(material_index, matdb_uuid.value());
    }

    m_material_accessors.at(&m_material_cbi_list.at(material_index))
        .set_config_box(
            &selected_preset.materials.at(material_index).config_box(),
            &original_material_preset_ref.get().config_box()
        );

    update_hw_config_tools_and_materials_features_from_preset(selected_preset);

    m_material_presets_writer.mutate_at(
        material_index,
        [&id](auto& item)
        { item.set_selected([&id](const PresetItem& item) { return item.id == id; }); }
    );

    const auto& ccc = selected_config_container_context();
    const Domain::SelectionId config_container_id{ccc.config_container_id};
    bag.add([this, project_id = m_selected_project_id, config_container_id]{
        invoke_listeners<IPresetChangedListener>(
            [project_id, config_container_id](auto* l)
            {
                l->on_preset_selection_changed(
                    project_id,
                    config_container_id,
                    PresetItemType::MaterialPreset
                );
            }
        );
    });
}

void PresetInteractor::select_material_preset(size_t material_index, const std::string& id, bool user, const std::optional<std::string>& matdb_uuid)
{
    ListenerInvokeLaterBag bag;
    select_material_preset_internal(material_index, id, false, matdb_uuid, bag);
    cache_selected_materials(selected_printer_preset(), user);
    bag.add([this] { invoke_slicing_input_changed(); });

    if (user) {
        m_backup_store.invalidate_backup(m_selected_project_id);
        set_last_selection(selected_printer_preset());
    }
}

size_t PresetInteractor::hw_config_use_count(const std::string& hw_config_id) const
{
    size_t count = 0;
    for (const auto& project : m_workbench.projects() | std::views::values) {
        count += std::ranges::count_if(
            project.config_containers(),
            [&](const auto& cc) { return cc->selected_preset().hw_config.id == hw_config_id; }
        );
    }
    return count;
}

bool PresetInteractor::duplicate_hw_config_if_needed_and_update(
    Domain::Preset::HwPrinterConfig& hw_config,
    ListenerInvokeLaterBag& bag
)
{
    auto& p = get_or_create_project_context(m_selected_project_id);
    bool is_runtime = p.runtime_presets.printer_configs.contains(hw_config.id);
    // a bundle hw config may be shared by config containers of other projects too
    const bool dup_needed = is_runtime || hw_config_use_count(hw_config.id) > 1;
    if (dup_needed) {
        auto new_config = hw_config;
        new_config.id   = generate_uuid();
        hw_config       = new_config;
    }
    // update hw config
    if (is_runtime) {
        p.runtime_presets.printer_configs[hw_config.id] = hw_config;
    } else {
        auto& preset_bundle = m_workbench.preset_bundle();
        preset_bundle.printer_configs[hw_config.id] = hw_config;
        if (dup_needed)
            preset_bundle.vendor_bundles[hw_config.vendor_id].printer_configs.push_back(hw_config);
    }
    fill_printer_configs(false, bag);
    fill_printer_presets(false, bag);
    return dup_needed;
}

bool PresetInteractor::select_printer_tool_item(size_t tool_index, const std::string& id, bool user)
{
    auto modifier = [&](Domain::Preset::HwPrinterConfig& hw_config)
    {
        const auto& vendor_data =
            get_vendor_bundle(m_selected_project_id, hw_config.vendor_id).first.get().vendor_data;
        const auto* tool_def = vendor_data.find_tool_config_def_by_id(id);
        ASSERT(tool_def != nullptr, id);
        hw_config.tools.at(tool_index) = from_def(vendor_data, *tool_def);
        hw_config.name       = Domain::Preset::suggest_name(hw_config, vendor_data, false);
        hw_config.short_name = Domain::Preset::suggest_name(hw_config, vendor_data, true);
    };

    const bool successfully_changed =
        change_hw_config_and_validate(m_selected_project_id, modifier);

    if (successfully_changed) {

        const auto& ccc = selected_config_container_context();
        const Domain::SelectionId config_container_id{ccc.config_container_id};
        invoke_listeners<IPresetChangedListener>(
            [project_id = m_selected_project_id, config_container_id](auto* l)
            {
                l->on_hw_item_selection_changed(
                    project_id,
                    config_container_id,
                    HwItemType::ToolItem
                );
            }
        );

        if (user) {
            m_backup_store.invalidate_backup(m_selected_project_id);
            set_last_selection(selected_printer_preset());
        }

        invoke_slicing_input_changed();
    }

    return successfully_changed;
}

bool PresetInteractor::select_printer_sheet(const std::string& id, bool user)
{
    auto modifier = [&](Domain::Preset::HwPrinterConfig& hw_config)
    {
        const auto& vendor_data =
            get_vendor_bundle(m_selected_project_id, hw_config.vendor_id).first.get().vendor_data;
        const auto* sheet_def = vendor_data.find_sheet_config_def_by_id(id);
        ASSERT(sheet_def != nullptr, id);

        hw_config.sheet = from_def(vendor_data, *sheet_def);
    };

    const bool successfully_changed =
        change_hw_config_and_validate(m_selected_project_id, modifier);
    if (successfully_changed) {
        const auto& ccc = selected_config_container_context();
        const Domain::SelectionId config_container_id{ccc.config_container_id};
        invoke_listeners<IPresetChangedListener>(
            [project_id = m_selected_project_id, config_container_id](auto* l)
            {
                l->on_hw_item_selection_changed(
                    project_id,
                    config_container_id,
                    HwItemType::SheetItem
                );
            }
        );

        if (user) {
            m_backup_store.invalidate_backup(m_selected_project_id);
            set_last_selection(selected_printer_preset());
        }
    }

    return successfully_changed;
}

void PresetInteractor::set_material_matdb_uuid(size_t material_index, const std::string& uuid)
{
    mutable_selected_printer_preset().set_material_matdb_uuid(material_index, uuid);
    const auto cc_id = m_project_contexts.at(m_selected_project_id).selected_config_container_id;
    invoke_listeners<IPresetChangedListener>(
        [&](auto* l)
        {
            l->on_preset_selection_changed(
                m_selected_project_id,
                cc_id,
                PresetItemType::MaterialPreset
            );
        }
    );
}

void PresetInteractor::set_enabled_extruders(const std::vector<bool>& enabled)
{
    ASSERT(std::ranges::any_of(enabled, std::identity{}) && has_common_print_preset(enabled));
    Domain::Preset::SelectedPreset& selected = mutable_selected_printer_preset();
    const std::optional<UnsavedChangesBeforeRefill> unsaved_changes =
        unsaved_changes_reverted_by_print_switch();
    const std::string print_id = selected.print.id;
    selected.enabled_extruders = enabled;

    ListenerInvokeLaterBag bag;
    fill_print_presets(selected, true, bag);
    if (selected.print.id != print_id && unsaved_changes) {
        resolve_unsaved_changes_after_refill(
            *unsaved_changes,
            _u8L("Enabling extruders: unsaved changes"),
            bag
        );
    } else if (selected.print.id != print_id) {
        bag.add([this] { invoke_slicing_input_changed(); });
    }
    const auto cc_id = m_project_contexts.at(m_selected_project_id).selected_config_container_id;
    bag.add(
        [this, project_id = m_selected_project_id, cc_id]
        {
            invoke_listeners<IPresetChangedListener>(
                [&](auto* l) { l->on_enabled_extruders_changed(project_id, cc_id); }
            );
        }
    );
    m_backup_store.invalidate_backup(m_selected_project_id);
}

bool PresetInteractor::has_common_print_preset(const std::vector<bool>& enabled) const
{
    return get_print_coverage_view(m_selected_project_id, selected_printer_preset())
        .has_common_print(enabled);
}

PrintCoverageProjectView PresetInteractor::get_print_coverage_view(
    Domain::SelectionId project_id,
    const Domain::Preset::SelectedPreset& selected
) const
{
    return {
        evaluated_presets(),
        get_or_fail_project_context(project_id).runtime_presets,
        selected.hw_config,
        selected.printer.id
    };
}

void PresetInteractor::disable_uncombinable_extruders(
    Domain::SelectionId project_id,
    Domain::ConfigContainer& cc,
    const std::string& preferred_print_id,
    ListenerInvokeLaterBag& bag
)
{
    Domain::Preset::SelectedPreset& selected = cc.mutable_selected_preset();
    const std::vector<bool> kept =
        get_print_coverage_view(project_id, selected)
            .combinable(selected.enabled_extruders, preferred_print_id);
    std::vector<size_t> disabled;
    for (size_t slot = 0; slot < kept.size(); ++slot) {
        if (selected.is_extruder_enabled(slot) && !kept[slot]) {
            disabled.push_back(slot);
        }
    }
    if (disabled.empty()) {
        return;
    }
    selected.enabled_extruders = kept;
    bag.add(
        [this, project_id, cc_id = cc.id().id, disabled]
        {
            invoke_listeners<IPresetChangedListener>(
                [&](auto* l) { l->on_extruders_disabled(project_id, cc_id, disabled); }
            );
        }
    );
}

void PresetInteractor::disable_uncombinable_extruders(Domain::SelectionId project_id)
{
    ListenerInvokeLaterBag bag;
    for (const auto& cc : m_workbench.project(project_id).config_containers()) {
        disable_uncombinable_extruders(project_id, *cc, cc->selected_preset().print.id, bag);
    }
}

bool PresetInteractor::change_hw_config_and_validate(
    Domain::SelectionId project_id,
    const std::function<void(Domain::Preset::HwPrinterConfig&)>& modifier
)
{
    // update_changed_selected_preset_hw_config() works on the selected project only
    ASSERT(project_id == m_selected_project_id);

    auto& p = get_or_fail_project_context(project_id);
    auto* cc =
        m_workbench.project(project_id).find_config_container(p.selected_config_container_id);

    ASSERT(cc != nullptr);
    auto& selected_preset = cc->mutable_selected_preset();

    auto hw_config = hw_config_to_change(project_id);

    modifier(hw_config);

    // p.invalid_hw_config is updated inside update_changed_selected_preset_hw_config()
    const bool successfully_changed = update_changed_selected_preset_hw_config(hw_config);
    if (successfully_changed) {
        selected_preset.hw_config = hw_config;
    }

    return successfully_changed;
}

Domain::Preset::PresetNames PresetInteractor::get_all_vendor_preset_names(
    Domain::Preset::PresetKind kind,
    const std::optional<std::string>& vendor_id
) const
{
    const auto& vendor_bundles     = m_workbench.preset_bundle().vendor_bundles;
    auto vendor_it =
        vendor_bundles.find(vendor_id.value_or(selected_printer_preset().hw_config.vendor_id));
    ASSERT(vendor_it != vendor_bundles.end());
    const auto& vendor_bundle = vendor_it->second;
    auto ret = vendor_bundle.preset_names.at(kind);

    IO::Details::PresetNamesMap runtime_names;

    const auto& runtime_presets =
        get_project_context(m_selected_project_id)->second.runtime_presets;

    auto append_names = [&runtime_names]<typename T>(const T& values)
    {
        for (const auto& v : values) {
            auto it = runtime_names.find(v.name);
            if (it != runtime_names.end()) {
                it->second.id.insert(v.id);
                it->second.root_id.insert(v.root_id);
            } else {
                runtime_names.emplace(
                    v.name,
                    Domain::Preset::PresetName{
                        v.name,
                        {v.id},
                        {v.root_id},
                        Domain::Preset::PresetOrigin::Runtime
                    }
                );
            }
        }
    };

    switch (kind) {
    case Domain::Preset::PresetKind::FdmPrinter:
    case Domain::Preset::PresetKind::SlaPrinter:
        append_names(runtime_presets.printer | std::views::values | std::views::join);
        break;

        case Domain::Preset::PresetKind::FdmPrint:
    case Domain::Preset::PresetKind::SlaPrint:
        append_names(runtime_presets.print | std::views::values | std::views::join);
        break;

    case Domain::Preset::PresetKind::FdmMaterial:
    case Domain::Preset::PresetKind::SlaMaterial:
        append_names(runtime_presets.material | std::views::values | std::views::join | std::views::join);
        break;

    case Domain::Preset::PresetKind::FdmToolPrint:
    case Domain::Preset::PresetKind::SlaToolPrint:
        append_names(runtime_presets.tool_print | std::views::values | std::views::join | std::views::join);
    }

    std::ranges::copy(runtime_names | std::views::values, std::back_inserter(ret));

    return ret;
}

boost::filesystem::path PresetInteractor::selected_user_preset_path(
    Domain::Preset::PresetKind kind,
    const std::string& preset_name
) const
{
    const auto& selected_preset = selected_printer_preset();

    return IO::preset_path(
        m_bundle_paths,
        kind,
        preset_name,
        selected_preset.hw_config.vendor_id,
        selected_preset.hw_config.repo_id
    );
}

void PresetInteractor::set_preset_value(
    Domain::ConfigLocation location,
    int element_idx,
    const std::string& name,
    ConfigItemModifyFn modify_fn
)
{
    auto& selected_preset = mutable_selected_printer_preset();
    std::optional<Domain::ConfigBox*> config_box_opt;
    if (selected_preset.technology() == Domain::PrinterTechnology::FFF) {
        auto loc = std::get<Domain::FDMConfigLocation>(location);

        switch (loc) {
        case Domain::FDMConfigLocation::Printer:
            config_box_opt = &std::get<Domain::PrinterSettings>(selected_preset.printer.values);
            break;

        case Domain::FDMConfigLocation::Print:
            config_box_opt = &std::get<Domain::PrintSettings>(selected_preset.print.values);
            break;

        case Domain::FDMConfigLocation::Tool:
            config_box_opt =
                &std::get<Domain::ToolPrintSettings>(selected_preset.tools[element_idx].values);
            break;

        case Domain::FDMConfigLocation::Filament:
            config_box_opt =
                &std::get<Domain::FilamentSettings>(selected_preset.materials[element_idx].values);
            break;

        default:
            PANIC("Unsupported location {}", loc);
        }
    } else {
        auto loc = std::get<Domain::SLAConfigLocation>(location);
        switch (loc) {
        case Domain::SLAConfigLocation::Printer:
            config_box_opt = &std::get<Domain::SLAPrinterSettings>(selected_preset.printer.values);
            break;

        case Domain::SLAConfigLocation::Print:
            config_box_opt = &std::get<Domain::SLAPrintSettings>(selected_preset.print.values);
            break;

        case Domain::SLAConfigLocation::Material:
            config_box_opt = &std::get<Domain::SLAMaterialSettings>(
                selected_preset.materials[element_idx].values
            );
            break;

        default:
            PANIC("Unsupported location {}", loc);
        }
    }

    ASSERT(config_box_opt.has_value());
    auto& config_box = *config_box_opt.value();
    auto it          = config_box.find(name);
    ASSERT(it.item != nullptr);
    modify_fn(*it.item);

    invoke_on_preset_value_changed(*it.item);
}

ConfigBoxInteractor& PresetInteractor::printer_cbi()
{
    return m_printer_cbi;
}

OverridableCBIObservableList& PresetInteractor::material_cbi_list()
{
    return m_material_cbi_list;
}

const OverridableCBIObservableList& PresetInteractor::material_cbi_list() const
{
    return m_material_cbi_list;
}

PrintToolConfigBoxInteractor& PresetInteractor::print_tool_cbi()
{
    return m_print_tool_cbi;
}

namespace {

// A local helper to route location logic, preventing header pollution.
// It takes lambdas for each specific operation type.
template <
    typename LocationVariant,
    typename PrinterOp,
    typename PrintOp,
    typename MaterialOp,
    typename ToolOp,
    typename ObjectOp>
auto apply_location_ops(
    const LocationVariant& loc_variant,
    PrinterOp printer_op,
    PrintOp print_op,
    MaterialOp material_op,
    ToolOp tool_op,
    ObjectOp object_op
)
{
    // Deduce the return type based on the first operation (PrinterOp)
    using ReturnType = std::invoke_result_t<PrinterOp>;

    return std::visit(
        [&](auto&& location) -> ReturnType
        {
            using T = std::decay_t<decltype(location)>;

            if constexpr (std::is_same_v<T, Domain::FDMConfigLocation>) {
                switch (location) {
                case Domain::FDMConfigLocation::Printer:
                    return printer_op();
                case Domain::FDMConfigLocation::Print:
                    return print_op();
                case Domain::FDMConfigLocation::Filament:
                    return material_op();
                case Domain::FDMConfigLocation::Tool:
                    return tool_op();
                case Domain::FDMConfigLocation::Object:
                case Domain::FDMConfigLocation::Volume:
                    return object_op();
                default:
                    break;
                }
            } else if constexpr (std::is_same_v<T, Domain::SLAConfigLocation>) {
                switch (location) {
                case Domain::SLAConfigLocation::Printer:
                    return printer_op();
                case Domain::SLAConfigLocation::Print:
                    return print_op();
                case Domain::SLAConfigLocation::Material:
                    return material_op();
                case Domain::SLAConfigLocation::Object:
                    return object_op();
                default:
                    break;
                }
            }

            // Handle the default fall-through case based on the expected return type
            if constexpr (std::is_void_v<ReturnType>) {
                return;
            } else if constexpr (std::is_same_v<ReturnType, bool>) {
                return false;
            } else {
                return nullptr;
            }
        },
        loc_variant
    );
}

} // anonymous namespace

const Domain::ConfigValue*
PresetInteractor::get_override_original_value(const Domain::ConfigItem& item, size_t index) const
{
    const std::string& name = item.name();

    return apply_location_ops(item.def().location,
        [&]() { return m_printer_cbi.find(name); },
        [&]() { return m_print_tool_cbi.find_print_value(name); },
        [&]() { return m_material_cbi_list.at(index).find(name); },
        [&]() { return m_print_tool_cbi.find_tool_value(name, index); },
        [&]() { return m_object_settings_interactor_accessor.find_object_value(name, index); }
    );
}

void PresetInteractor::set_from_original_value(const Domain::ConfigItem& item, size_t index)
{
    const std::string& name = item.name();

    apply_location_ops(item.location(),
        [&]() { m_printer_cbi_accessor.set_from_original_value(name); },
        [&]() { m_print_tool_cbi_accessor.set_from_original_print_value(name); },
        [&]() { m_material_accessors.at(&m_material_cbi_list.at(index)).set_from_original_value(name); },
        [&]() { m_print_tool_cbi_accessor.set_from_original_tool_value(name, index);},
        [&]() { /* m_object_settings_interactor_accessor.set_from_original_value(name, value); // TODO */ }
    );

    m_backup_store.invalidate_backup(m_selected_project_id);
    invoke_on_preset_value_changed(item);
    invoke_slicing_input_changed();
}

void PresetInteractor::discard_item_changes(const Domain::ConfigItem& item, size_t index)
{
    set_from_original_value(item, index);

    invoke_listeners<IPresetChangedListener>(
        [&](auto* l)
        {
            l->on_preset_item_discarded_changes(
                m_selected_project_id,
                selected_config_container_context().config_container_id,
                item
            );
        }
    );
}

void PresetInteractor::set_item_value(
    const Domain::ConfigItem& item,
    const Domain::ConfigValue& value,
    const std::vector<size_t>& indexes
)
{
    // This is a temporary dummy way how to set items, a whole dependency resolving with overrides needs
    // to be ported here from the Legacy code

    const std::string& name = item.name();
    apply_location_ops(
        item.location(),
        [&]() { m_printer_cbi_accessor.set_value(name, value); },
        [&]() { m_print_tool_cbi_accessor.set_print_value(name, value); },
        [&]()
        {
            for (size_t index : indexes) {
                m_material_accessors.at(&m_material_cbi_list.at(index)).set_value(name, value);
            }
        },
        [&]() { m_print_tool_cbi_accessor.set_tool_value(name, indexes, value); },
        [&]() { m_object_settings_interactor_accessor.set_value(name, value); }
    );
    m_backup_store.invalidate_backup(m_selected_project_id);
    invoke_on_preset_value_changed(item);
    invoke_slicing_input_changed();
}


void PresetInteractor::set_item_override(const Domain::ConfigItem& item, bool enable, size_t index)
{
    // This is a temporary dummy way how to set items, a whole dependency resolving with overrides needs
    // to be ported here from the Legacy code

    const std::string& name = item.name();
    apply_location_ops(
        item.location(),
        [&]()
        {
            PANIC(
                "Invalid state: attempting to set an override value for a printer without override support."
            );
        },
        [&]() {},
        [&]()
        { m_material_accessors.at(&m_material_cbi_list.at(index)).set_override(name, enable); },
        [&]() { m_print_tool_cbi_accessor.set_tool_override(name, index, enable); },
        [&]()
        {
            if (!enable) {
                // For Objects and Volumes, revert the overridden value to the original value
                // when removing the override.
                if (const auto* original_value = get_override_original_value(item, 0)) {
                    m_object_settings_interactor_accessor.set_value(item.name(), *original_value);
                }
            }
            m_object_settings_interactor_accessor.set_override(name, enable);
        }
    );

    m_backup_store.invalidate_backup(m_selected_project_id);
    invoke_on_preset_value_changed(item);
    invoke_slicing_input_changed();
}

void PresetInteractor::set_macro_overrides(
    const std::string& id,
    std::optional<Domain::MacroOverridesLayerFDM> layer
)
{
    Domain::Preset::SelectedPreset& selected_preset{mutable_selected_printer_preset()};
    auto* fdm_overrides{std::get_if<Domain::MacroOverridesMapFDM>(&selected_preset.macro_overrides)};
    ASSERT(fdm_overrides != nullptr);

    if (layer.has_value()) {
        *fdm_overrides ={std::pair{id, *layer}};
    } else {
        *fdm_overrides = {};
    }

    m_backup_store.invalidate_backup(m_selected_project_id);
    invoke_listeners<IMacroOverridesChangedListener>(
        [](auto* listener) { listener->on_macro_overrides_changed(); }
    );
    invoke_slicing_input_changed();
}

void PresetInteractor::invoke_slicing_input_changed()
{
    const auto& ccc     = selected_config_container_context();
    const auto& project = m_workbench.project(m_selected_project_id);
    for (const auto& instance :
         project.find_config_container(ccc.config_container_id)->bed_instances())
    {
        invoke_listeners<ISlicingInputChangedListener>(
            [&](auto listener)
            { listener->on_slicing_input_changed({ccc.config_container_id, instance->id().id}); }
        );
    }
}

void PresetInteractor::invoke_on_preset_value_changed(const Domain::ConfigItem& config_item)
{
    const auto& ccc = selected_config_container_context();
    invoke_listeners<IPresetChangedListener>(
        [&](auto listener)
        {
            listener->on_preset_value_changed(
                m_selected_project_id,
                ccc.config_container_id,
                config_item
            );
        }
    );
}

PresetsSwitchStates::iterator PresetInteractor::find_unsaved_change(
    PresetDiffOperation operation,
    Domain::Preset::PresetKind kind,
    std::optional<size_t> tool_id
)
{
    return std::find_if(
        m_unsaved_changes.begin(),
        m_unsaved_changes.end(),
        [&](const auto& item)
        {
            return item.first == Biz::Preset::PresetSwitchKindId(kind, tool_id)
                && item.second.operation == operation;
        }
    );
}

void PresetInteractor::process_all_save_changes(
    Domain::Preset::SelectedPreset& selected_preset,
    InvokeLaterBag& bag
)
{

    const auto& hw_config = selected_preset.hw_config;
    auto technology = hw_config.technology;
    process_operation_from_unsaved_changes(
        selected_preset,
        PresetDiffOperation::Save,
        bag,
        Domain::Preset::printer_kind(technology)
    );
    process_operation_from_unsaved_changes(
        selected_preset,
        PresetDiffOperation::Save,
        bag,
        Domain::Preset::print_kind(technology)
    );
    if (technology == Domain::PrinterTechnology::FFF) {
        for (size_t i = 0, n = hw_config.tool_count; i < n; i++) {
            process_operation_from_unsaved_changes(
                selected_preset,
                PresetDiffOperation::Save,
                bag,
                Domain::Preset::tool_print_kind(hw_config.technology),
                i
            );

        }
    }
    for (size_t i = 0, n = hw_config.materials.size(); i < n; i++) {
        process_operation_from_unsaved_changes(
            selected_preset,
            PresetDiffOperation::Save,
            bag,
            Domain::Preset::material_kind(hw_config.technology),
            i
        );
    }
}

void PresetInteractor::process_operation_from_unsaved_changes(
    Domain::Preset::SelectedPreset& selected_preset,
    PresetDiffOperation operation,
    ListenerInvokeLaterBag& bag,
    std::optional<Domain::Preset::PresetKind> kind /* = std::nullopt*/,
    std::optional<size_t> tool_id /* = std::nullopt*/
)
{
    auto process = [this, &bag](
                       Domain::Preset::SelectedPreset& selected_preset,
                       const Biz::Preset::PresetSwitchKindId& preset_id,
                       const PresetSwitchState& state
                   )
    {
        // Note:
        // For state.operation == Biz::Preset::PresetDiffOperation::Save,
        // we replace values of *unselected* parameters in the selected preset
        // with values from the original preset.
        // That is why process_operation_from_unsaved_changes() is called with
        // the Save operation *before* updating selected_preset.
        //
        // For state.operation == Biz::Preset::PresetDiffOperation::Transfer,
        // we replace values of *selected* parameters from the previously selected
        // preset into the newly selected preset.
        // That is why process_operation_from_unsaved_changes() is called with
        // the Transfer operation *after* updating selected_preset.

        if (preset_id.kind == Domain::Preset::printer_kind(selected_preset.technology())) {
            for (const auto& [key, item_val] : state.items) {
                selected_preset.printer.config_box().items.opt(key).set(item_val);
            }
            for (const auto& [key, override_val] : state.overrides) {
                // Printer-kind overrides are never disableable, so a disengaged value here is unexpected.
                ASSERT(override_val);
                selected_preset.printer.config_box().overrides.set(key, override_val.value());
            }
        }
        if (preset_id.kind == Domain::Preset::print_kind(selected_preset.technology())) {
            for (const auto& [key, item_val] : state.items) {
                selected_preset.print.config_box().items.opt(key).set(item_val);
            }
            for (const auto& [key, override_val] : state.overrides) {
                // Print-kind overrides are never disableable, so a disengaged value here is unexpected.
                ASSERT(override_val);
                selected_preset.print.config_box().overrides.set(key, override_val.value());
            }
        }
        if (preset_id.kind == Domain::Preset::material_kind(selected_preset.technology())
            && preset_id.id)
        {
            for (const auto& [key, item_val] : state.items) {
                selected_preset.materials[preset_id.id.value()].config_box().items.opt(key).set(
                    item_val
                );
            }
            for (const auto& [key, override_val] : state.overrides) {
                if (override_val) {
                    selected_preset.materials[preset_id.id.value()].config_box().overrides.set(
                        key,
                        override_val.value()
                    );
                } else {
                    selected_preset.materials[preset_id.id.value()].config_box().overrides.disable(
                        key
                    );
                }
            }
        }
        if (preset_id.kind == Domain::Preset::PresetKind::FdmToolPrint && preset_id.id) {
            for (const auto& [key, item_val] : state.items) {
                selected_preset.tools[preset_id.id.value()].config_box().items.opt(key).set(
                    item_val
                );
            }
            for (const auto& [key, override_val] : state.overrides) {
                if (override_val) {
                    selected_preset.tools[preset_id.id.value()].config_box().overrides.set(
                        key,
                        override_val.value()
                    );
                } else {
                    selected_preset.tools[preset_id.id.value()].config_box().overrides.disable(key);
                }
            }
        }

        if (state.operation == Biz::Preset::PresetDiffOperation::Save) {
            // save preset from selected_preset with state.new_preset_name
            KeySet items_to_omit;
            std::ranges::copy(
                state.items | std::views::keys,
                std::inserter(items_to_omit, items_to_omit.begin())
            );
            std::ranges::copy(
                state.overrides | std::views::keys,
                std::inserter(items_to_omit, items_to_omit.begin())
            );
            save_user_preset_internal(
                preset_id.kind,
                preset_id.id.value_or(0),
                items_to_omit,
                state.new_preset_name.value(),
                bag
            );
        }
    };

    if (kind) {
        PresetsSwitchStates::iterator it = find_unsaved_change(operation, kind.value(), tool_id);
        if (it != m_unsaved_changes.end()) {
            // Process current state
            process(selected_preset, it->first, it->second);
            // Remove it from the
            if (operation == PresetDiffOperation::Transfer) {
                bag.add(
                    [kind_val = kind.value(), tool_id, operation, this]()
                    {
                        PresetsSwitchStates::iterator it =
                            find_unsaved_change(operation, kind_val, tool_id);
                        if (it != m_unsaved_changes.end()) {
                            m_unsaved_changes.erase(it);
                        }
                    }
                );
            } else {
                m_unsaved_changes.erase(it);
            }
        }
        return;
    }

    // iterate the unsaved changes and remove them one by one just after completing the processing
    auto it = m_unsaved_changes.begin();
    while (it != m_unsaved_changes.end())
    {
        const auto& preset_id = it->first;
        const auto& state = it->second;
        if (state.operation == operation) {
            process(selected_preset, preset_id, state);
        }
        else {
            ++it;
        }
    }

    bag.add(
        [this, operation]()
        {
            auto it = m_unsaved_changes.begin();
            while (it != m_unsaved_changes.end()) {
                const auto& state = it->second;
                if (state.operation == operation) {
                    it = m_unsaved_changes.erase(it);
                }
                else {
                    ++it;
                }
            }
        }
    );
}


namespace {

bool contains_preset_id(const Domain::Preset::SelectedPreset& selected_preset, Domain::Preset::PresetKind kind, const std::string& preset_id)
{
    switch (kind) {
    case Domain::Preset::PresetKind::FdmPrinter:
    case Domain::Preset::PresetKind::SlaPrinter:
        return selected_preset.printer.id == preset_id;

    case Domain::Preset::PresetKind::FdmPrint:
    case Domain::Preset::PresetKind::SlaPrint:
        return selected_preset.print.id == preset_id;

    case Domain::Preset::PresetKind::FdmToolPrint:
    case Domain::Preset::PresetKind::SlaToolPrint:
        return std::ranges::any_of(selected_preset.tools, [&](const auto& p) -> bool { return p.id == preset_id; });

    case Domain::Preset::PresetKind::FdmMaterial:
    case Domain::Preset::PresetKind::SlaMaterial:
        return std::ranges::any_of(selected_preset.materials, [&](const auto& p) -> bool { return p.id == preset_id; });
    }
    return false;
}

bool contains_preset_id(const Domain::Project& project, Domain::Preset::PresetKind kind, const std::string& preset_id)
{
    return std::ranges::any_of(
        project.config_containers(),
        [&](const auto& cc) -> bool
        { return contains_preset_id(cc.get()->selected_preset(), kind, preset_id); }
    );
}

void drop_preset(
    Domain::Preset::EvaluatedPrinterPresets& presets,
    Domain::Preset::PresetKind kind,
    const std::string& preset_id
)
{
    const bool printer_selected = is_printer(kind);
    if (printer_selected) {
        for (auto& printers : presets | std::views::values) {
            auto it = std::ranges::remove_if(
                printers,
                [&preset_id](const auto& p) { return p.preset.id == preset_id; }
            );
            printers.erase(it.begin(), it.end());
        }
        return;
    }
    const bool print_selected      = is_print(kind);
    const bool tool_print_selected = is_tool_print(kind);
    const bool material_selected   = is_material(kind);
    for (auto& printer : presets | std::views::values | std::views::join) {
        if (print_selected) {
            auto it = std::ranges::remove_if(
                printer.prints,
                [&preset_id](const auto& p) { return p.preset.id == preset_id; }
            );
            printer.prints.erase(it.begin(), it.end());
        } else {
            for (auto& print : printer.prints) {
                if (tool_print_selected) {
                    for (auto& single_tool : print.tools) {
                        auto it = std::ranges::remove_if(
                            single_tool,
                            [&preset_id](const auto& p) { return p.preset.id == preset_id; }
                        );
                        single_tool.erase(it.begin(), it.end());
                    }
                } else if (material_selected) {
                    for (auto& single_tool : print.materials) {
                        auto it = std::ranges::remove_if(
                            single_tool,
                            [&preset_id](const auto& p) { return p.preset.id == preset_id; }
                        );
                        single_tool.erase(it.begin(), it.end());
                    }
                }
            }
        }
    }
}

}

void PresetInteractor::delete_preset(Domain::Preset::PresetKind kind, const std::string& preset_id)
{
    // 1. The config containers which still use the preset keep it as a project preset.
    detach_preset_usages(kind, preset_id);

    // 2. remove the preset from bundle
    drop_preset(m_workbench.preset_bundle().evaluated_presets, kind, preset_id);
}

bool PresetInteractor::is_preset_used(
    Domain::Preset::PresetKind kind,
    const std::string& preset_id,
    const Domain::Preset::SelectedPreset* skipped_preset
) const
{
    for (const auto& [project_id, project] : m_workbench.projects()) {
        for (const auto& cc : project.config_containers()) {
            const auto& selected_preset = cc->selected_preset();
            if (&selected_preset != skipped_preset
                && contains_preset_id(selected_preset, kind, preset_id))
            {
                return true;
            }
        }
    }
    return false;
}

bool PresetInteractor::detach_preset_usages(
    Domain::Preset::PresetKind kind,
    const std::string& preset_id,
    const Domain::Preset::SelectedPreset* skipped_preset
)
{
    bool detached = false;
    for (auto& [project_id, project] : m_workbench.projects()) {
        bool project_changed = false;
        for (auto& cc : project.config_containers()) {
            auto& selected_preset = cc->mutable_selected_preset();
            if (&selected_preset != skipped_preset
                && contains_preset_id(selected_preset, kind, preset_id))
            {
                detach_to_runtime_presets(project_id, selected_preset, kind, preset_id);
                project_changed = true;
            }
        }
        if (project_changed) {
            m_backup_store.invalidate_backup(project_id);
            detached = true;
        }
    }
    return detached;
}

void PresetInteractor::detach_to_runtime_presets(
    Domain::SelectionId project_id,
    Domain::Preset::SelectedPreset& selected_preset,
    Domain::Preset::PresetKind kind,
    const std::string& preset_id
)
{
    using Domain::Preset::PresetOrigin;

    auto& runtime_presets           = get_or_create_project_context(project_id).runtime_presets;
    const auto& hw_config           = selected_preset.hw_config;
    const std::string& hw_config_id = hw_config.id;
    const std::string& printer_id   = selected_preset.printer.id;
    const std::string& print_id     = selected_preset.print.id;
    const RuntimePresets::HwConfingPrinterPrintKey print_key{hw_config_id, printer_id, print_id};

    // reload_vendor_presets() keeps only the runtime presets which have the Runtime origin.
    const auto as_runtime = [](auto preset)
    {
        preset.origin = PresetOrigin::Runtime;
        return preset;
    };
    // The presets of a hw config which is stored in the project only (e.g. loaded from a 3mf)
    // are stored in the runtime presets with their original origin, so they are found there
    // as runtime ones. Such a preset is not copied, it is marked to be kept by the reload.
    const auto mark_as_runtime = [](auto& presets, const std::string& id)
    {
        const auto it =
            std::ranges::find_if(presets, [&id](const auto& preset) { return preset.id == id; });
        if (it != presets.end()) {
            it->origin = PresetOrigin::Runtime;
        }
    };

    // The presets below a detached printer (print) preset are evaluated under it in the bundle,
    // so they are removed together with it and have to be detached too.
    const bool detach_printer = Domain::Preset::is_printer(kind);
    const bool detach_print   = detach_printer || Domain::Preset::is_print(kind);

    // The bundle presets are found till reload_vendor_presets(), even if another config container
    // of the project detached them already, so the runtime presets are checked before adding.
    if (detach_printer) {
        const auto [printer, is_runtime] =
            get_printer_preset(project_id, hw_config_id, printer_id);
        if (is_runtime) {
            mark_as_runtime(runtime_presets.printer.at(hw_config_id), printer_id);
        } else if (runtime_presets.find_printer_preset_by_id(hw_config_id, printer_id) == nullptr) {
            runtime_presets.printer[hw_config_id].push_back(as_runtime(printer.get()));
        }
        selected_preset.printer.origin = PresetOrigin::Runtime;
    }

    if (detach_print) {
        const RuntimePresets::HwConfigPrinterKey printer_key{hw_config_id, printer_id};
        const auto [print, is_runtime] =
            get_print_preset(project_id, hw_config_id, printer_id, print_id);
        if (is_runtime) {
            mark_as_runtime(runtime_presets.print.at(printer_key), print_id);
        } else if (runtime_presets.find_print_preset_by_id(printer_key, print_id) == nullptr) {
            runtime_presets.print[printer_key].push_back(as_runtime(print.get()));
        }
        selected_preset.print.origin = PresetOrigin::Runtime;
    }

    if (hw_config.technology == Domain::PrinterTechnology::FFF) {
        const bool detach_tool_print = Domain::Preset::is_tool_print(kind);
        for (size_t tool_index = 0,
                    n = std::min<size_t>(selected_preset.tools.size(), hw_config.tool_count);
             tool_index < n; ++tool_index)
        {
            auto& tool_print = selected_preset.tools[tool_index];
            if (!selected_preset.has_tool_print_preset(tool_index)
                || (!detach_print && !(detach_tool_print && tool_print.id == preset_id)))
            {
                continue;
            }
            const auto [preset, is_runtime] = get_tool_print_preset(
                project_id,
                hw_config_id,
                printer_id,
                print_id,
                tool_index,
                tool_print.id
            );
            if (is_runtime) {
                mark_as_runtime(
                    runtime_presets.tool_print.at(print_key).at(tool_index),
                    tool_print.id
                );
            } else if (runtime_presets.find_tool_print_preset_by_id(
                           print_key,
                           tool_index,
                           tool_print.id
                       ) == nullptr)
            {
                runtime_presets
                    .add_tool_print(print_key, hw_config, tool_index, as_runtime(preset.get()));
            }
            tool_print.origin = PresetOrigin::Runtime;
        }
    }

    const bool detach_material = Domain::Preset::is_material(kind);
    for (size_t slot_index = 0,
                n = std::min(selected_preset.materials.size(), hw_config.material_slot_count());
         slot_index < n; ++slot_index)
    {
        auto& material = selected_preset.materials[slot_index];
        if (!detach_print && !(detach_material && material.id == preset_id)) {
            continue;
        }
        const auto [preset, is_runtime] = get_material_preset(
            project_id,
            hw_config_id,
            printer_id,
            print_id,
            slot_index,
            material.id
        );
        if (is_runtime) {
            mark_as_runtime(runtime_presets.material.at(print_key).at(slot_index), material.id);
        } else if (runtime_presets.find_material_preset_by_id(print_key, slot_index, material.id)
                   == nullptr)
        {
            runtime_presets
                .add_material(print_key, hw_config, slot_index, as_runtime(preset.get()));
        }
        material.origin = PresetOrigin::Runtime;
    }
}

PresetInteractorProjectContext& PresetInteractor::get_or_create_project_context(
    Domain::SelectionId project_id
)
{
    auto it = m_project_contexts.find(project_id);
    if (it != m_project_contexts.end())
        return it->second;

    bool _;
    std::tie(it, _) =
        m_project_contexts.emplace(project_id, PresetInteractorProjectContext{project_id});

    return it->second;
}

PresetInteractorConfigContainerContext& PresetInteractor::get_or_create_config_container_context(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id
)
{
    auto& project         = m_workbench.project(project_id);
    auto& project_context = get_or_create_project_context(project_id);
    auto it               = project_context.config_containers.find(config_container_id);
    if (it != project_context.config_containers.end())
        return it->second;

    PresetInteractorConfigContainerContext ccc{config_container_id};
    Domain::ConfigContainer& cc = *ASSERT_VAL(project.find_config_container(config_container_id));

    // TODO: initialize ConfigContainerContext here

    bool _;
    std::tie(it, _) =
        project_context.config_containers.emplace(config_container_id, std::move(ccc));
    return it->second;
}

namespace {
using Domain::Preset::HwPrinterConfig;
using Domain::Preset::HwPrinterConfigs;

const HwPrinterConfig*
find_same_config(const HwPrinterConfigs& bundle_configs, const HwPrinterConfig& hw_config)
{
    auto it = std::ranges::find_if(
        bundle_configs,
        [&hw_config](const HwPrinterConfig& cfg) { return hw_config.has_same_values(cfg); }
    );
    return &*it;
}

template <typename T>
concept HavingPresetWithId = requires(T a) {
    a.preset.id;

    requires std::same_as<std::string, std::remove_cvref_t<decltype(a.preset.id)>>;
};

template <HavingPresetWithId T>
const T* find_by_id(const std::vector<T>& data, const std::string& id)
{
    auto it =
        std::find_if(data.begin(), data.end(), [&id](const T& x) { return x.preset.id == id; });
    return it != data.end() ? &*it : nullptr;
}

bool update_features(const Domain::Preset::FeatureDefs& defs, Domain::Preset::FeatureValueMap& features)
{
    bool modified = false;
    for (const auto& [name, def] : defs) {
        if (features.find(name) == features.end()) {
            features[name] = def.default_value;
            modified = true;
        }
    }
    return modified;
}

} // namespace

tl::expected<bool, std::string> PresetInteractor::migrate_hw_config(
    const Domain::Preset::Bundle& preset_bundle,
    HwPrinterConfig& hw_config,
    bool missing_bundle_is_error
)
{
    const auto vendor_it = preset_bundle.vendor_bundles.find(hw_config.vendor_id);
    if (vendor_it == preset_bundle.vendor_bundles.end()) {
        if (missing_bundle_is_error) {
            return tl::unexpected(
                // TRN {} is the identifier of the printer vendor, e.g. "PrusaResearch"
                fmt::format(fmt::runtime(_u8L("Unknown vendor: {}")), hw_config.vendor_id)
            );
        } else {
            return false;
        }
    }
    const auto& vendor_bundle = vendor_it->second;

    bool modified = false;
    auto m = [&modified](bool m) { modified = m || modified; };

    m(update_deprecated_ids(vendor_bundle.vendor_data.info.deprecated_ids, hw_config));

    auto vendor_def_it        = vendor_bundle.vendor_data.defs.find(hw_config.technology);
    if (vendor_def_it == vendor_bundle.vendor_data.defs.end()) {
        return tl::unexpected(
            fmt::format(
                // TRN 1st {} is the printer technology ("FFF" or "SLA"), 2nd {} is the identifier
                // of the printer vendor
                fmt::runtime(_u8L("Unsupported technology {} for vendor: {}")),
                magic_enum::enum_name(hw_config.technology),
                hw_config.vendor_id
            )
        );
    }
    const auto& vendor_defs   = vendor_def_it->second;

    const auto printer_it = vendor_defs.printers.find(hw_config.printer_id);
    if (printer_it == vendor_defs.printers.end()) {
        return tl::unexpected(
            fmt::format(
                // TRN 1st {} is the identifier of the printer model, 2nd {} is the identifier of
                // the printer vendor
                fmt::runtime(_u8L("Unknown printer id \"{}\" in vendor: {}")),
                hw_config.printer_id,
                hw_config.vendor_id
            )
        );
    }
    const auto& printer_def = printer_it->second;
    m(update_features(printer_def.features, hw_config.features));
    m(update_features(vendor_bundle.vendor_data.info.features.printer, hw_config.features));

    for (auto& tool_cfg : hw_config.tools) {
        const auto tool_it = vendor_defs.tools.find(tool_cfg.id);
        if (tool_it == vendor_defs.tools.end()) {
            return tl::unexpected(
                fmt::format(
                    // TRN 1st {} is the identifier of the tool, 2nd {} is the identifier of
                    // the printer vendor
                    fmt::runtime(_u8L("Unknown tool id \"{}\" in vendor: {}")),
                    tool_cfg.id,
                    hw_config.vendor_id
                )
            );
        }
        const auto& tool_def = tool_it->second;
        m(update_features(tool_def.features, tool_cfg.features));
        m(update_features(vendor_bundle.vendor_data.info.features.tool, tool_cfg.features));
    }

    for (auto& feeder_cfg : hw_config.feeders | std::views::values) {
        const auto feeder_it = vendor_defs.feeders.find(feeder_cfg.id);
        if (feeder_it == vendor_defs.feeders.end()) {
            return tl::unexpected(
                fmt::format(
                    // TRN 1st {} is the identifier of the feeder, 2nd {} is the identifier of
                    // the printer vendor
                    fmt::runtime(_u8L("Unknown feeder id \"{}\" in vendor: {}")),
                    feeder_cfg.id,
                    hw_config.vendor_id
                )
            );
        }
        const auto& feeder_def = feeder_it->second;
        m(update_features(feeder_def.features, feeder_cfg.features));
        m(update_features(vendor_bundle.vendor_data.info.features.feeder, feeder_cfg.features));
    }
    return modified;
}

tl::expected<void, std::string>  PresetInteractor::load_selected_preset_from_3mf(
    Domain::SelectionId project_id,
    Domain::Preset::SelectedPreset& selected_preset
)
{
    using Domain::Preset::PresetOrigin;

    auto& pc              = get_or_create_project_context(project_id);
    auto& runtime_presets = pc.runtime_presets;

    if (!m_workbench.preset_bundle().vendor_bundles.contains(selected_preset.hw_config.vendor_id)) {
        new_scratch_vendor_bundle_for_config(selected_preset.hw_config, runtime_presets.vendor_bundles);
    }

    bool runtime_presets_evaluation_required = false;
    const auto& preset_bundle = m_workbench.preset_bundle();

    // update origin:
    selected_preset.printer.origin = PresetOrigin::Runtime;
    selected_preset.print.origin   = PresetOrigin::Runtime;
    for (auto& p : selected_preset.tools) {
        p.origin = PresetOrigin::Runtime;
    }
    for (auto& p : selected_preset.materials) {
        p.origin = PresetOrigin::Runtime;
    }

    // 0. Update features according to up-to-date definitions
    auto& hw_config = selected_preset.hw_config;
    auto update_result =
        migrate_hw_config(preset_bundle, hw_config, false);
    if (!update_result.has_value())
        return tl::unexpected{update_result.error()};

    // 1. Reconcile HwPrinterConfig
    // deduplicate existing hw configuration (same_values())
    const auto printer_configs_view = get_printer_configs_view(project_id);
    const auto* same_hw_config =
        printer_configs_view.find_with_same_values(selected_preset.hw_config);
    if (same_hw_config != nullptr) {
        selected_preset.hw_config = *same_hw_config;
    } else {
        // check for duplicate id, if conflict update to new ID and update selected_preset with that ID
        if (printer_configs_view.has_conflicting_id(selected_preset.hw_config.id))
            selected_preset.hw_config.id = generate_uuid();
        runtime_presets.printer_configs.emplace(
            std::pair{selected_preset.hw_config.id, selected_preset.hw_config}
        );
        runtime_presets_evaluation_required = true;
    }

    const auto& config_id = selected_preset.hw_config.id;

    // 2. Reconcile PrinterPreset
    // deduplicate existing printer preset (check for config box differences)
    const auto printer_presets_view = get_printer_presets_view(project_id, config_id);
    const Domain::Preset::EvaluatedPrinterPreset::Preset* ep_printer =
        printer_presets_view
            .find_with_same_values(selected_preset.printer);

    if (ep_printer != nullptr) {
        selected_preset.printer = *ep_printer;
    } else {
        // check for duplicate id, if conflict update to new ID and update selected_preset with that ID
        if (printer_presets_view.has_conflicting_id(selected_preset.printer.id)) {
            selected_preset.printer.id = generate_uuid();
        }
        runtime_presets.printer[config_id].push_back(selected_preset.printer);
    }
    const auto& printer_id = selected_preset.printer.id;

    // 3. Reconcile PrintPreset
    // deduplicate existing print preset (check for config box differences)
    const auto print_presets_view = get_print_presets_view(project_id, config_id, printer_id);
    const auto* ep_print = ep_printer == nullptr ?
        nullptr :
        print_presets_view.find_with_same_values(selected_preset.print);
    if (ep_print != nullptr) {
        selected_preset.print = *ep_print;
    } else {
        // check for duplicate id, if conflict update to new ID and update selected_preset with that ID
        if (print_presets_view.has_conflicting_id(selected_preset.print.id)) {
            selected_preset.print.id = generate_uuid();
        }
        const RuntimePresets::HwConfigPrinterKey printer_key{config_id, printer_id};
        runtime_presets.print[printer_key].push_back(selected_preset.print);
    }
    const auto& print_id = selected_preset.print.id;

    // 4. Reconcile ToolPrintPreset
    const RuntimePresets::HwConfingPrinterPrintKey printer_print_key{
        config_id,
        printer_id,
        print_id
    };

    if (selected_preset.hw_config.technology == Domain::PrinterTechnology::FFF) {
        for (size_t tool_index = 0; tool_index < selected_preset.hw_config.tool_count; ++tool_index) {
            auto& selected_tool_print = selected_preset.tools.at(tool_index);
            if (!selected_preset.has_tool_print_preset(tool_index)) {
                continue;
            }
            // deduplicate existing tool_print preset (check for config box differences)
            const auto tool_print_presets_view = get_tool_print_presets_view(
                project_id,
                config_id,
                printer_id,
                print_id,
                tool_index
            );
            const auto* ep_tool_print = ep_print == nullptr ?
                nullptr :
                tool_print_presets_view.find_with_same_values(selected_tool_print);

            if (ep_tool_print != nullptr) {
                selected_tool_print = *ep_tool_print;
            } else {
                // check for duplicate id, if conflict update to new ID and update selected_preset with that ID
                if (tool_print_presets_view.has_conflicting_id(selected_tool_print.id)) {
                    selected_tool_print.id = generate_uuid();
                }
                runtime_presets.add_tool_print(
                    printer_print_key,
                    selected_preset.hw_config,
                    tool_index,
                    selected_tool_print
                );
            }
        }
    }

    // 5. Reconcile ToolPrintPreset
    for (size_t n = selected_preset.hw_config.material_slot_count(), slot_index = 0; slot_index < n;
         ++slot_index)
    {
        auto& selected_material = selected_preset.materials.at(slot_index);

        // deduplicate existing tool_print preset (check for config box differences)
        const auto material_presets_view = get_material_presets_view(
            project_id,
            config_id,
            printer_id,
            print_id,
            slot_index
        );
        const auto* ep_material = ep_print == nullptr ?
            nullptr :
            material_presets_view.find_with_same_values(selected_material);
        if (ep_material != nullptr) {
            selected_material = *ep_material;
        } else {
            // check for duplicate id, if conflict update to new ID and update selected_preset with that ID
            if (material_presets_view.has_conflicting_id(selected_material.id)) {
                selected_material.id = generate_uuid();
            }
            runtime_presets.add_material(
                printer_print_key,
                selected_preset.hw_config,
                slot_index,
                selected_material
            );
        }
    }

    // 6. Insert evaluated presets to runtime
    if (runtime_presets_evaluation_required) {
        auto [vb_ptr, _] = get_vendor_bundle_unsafe(project_id, selected_preset.hw_config.vendor_id);
        if (vb_ptr != nullptr && !vb_ptr->presets.empty()) {
            const auto& vendor_bundle = *vb_ptr;
            PresetEvaluator preset_evaluator{vendor_bundle.presets, vendor_bundle.vendor_data.info};
            try {
                auto epps             = preset_evaluator.evaluate(selected_preset.hw_config);
                const auto& hw_config = selected_preset.hw_config;
                append_evaluated_presets_to_runtime(runtime_presets, hw_config, epps);
            } catch (const std::exception& e) {
                SPDLOG_ERROR("{}", e.what());
            }
        }
    }

    return {};
}

void PresetInteractor::load_vendor_bundle_from_3mf(
    Domain::SelectionId project_id,
    Domain::Preset::VendorBundles&& vendor_bundles
)
{
    auto& p = get_or_create_project_context(project_id);
    p.runtime_presets.vendor_bundles = std::move(vendor_bundles);
}

PresetInteractor::ConstPtrBoolPair<Domain::Preset::VendorBundle> PresetInteractor::
    get_vendor_bundle_unsafe(Domain::SelectionId project_id, const std::string& vendor_id) const
{
    const auto& vendor_bundles = m_workbench.preset_bundle().vendor_bundles;
    if (auto it = vendor_bundles.find(vendor_id); it != vendor_bundles.end())
        return {&it->second, false};
    const auto& p = get_or_fail_project_context(project_id);
    const auto it = p.runtime_presets.vendor_bundles.find(vendor_id);

    return {it == p.runtime_presets.vendor_bundles.end() ? nullptr : &it->second, true};
}

PresetInteractor::ConstRefBoolPair<Domain::Preset::VendorBundle> PresetInteractor::
    get_vendor_bundle(Domain::SelectionId project_id, const std::string& vendor_id) const
{
    auto [vendor_bundle, runtime] = get_vendor_bundle_unsafe(project_id, vendor_id);

    ASSERT(vendor_bundle != nullptr, vendor_id);
    return {std::cref(*vendor_bundle), runtime};
}

PresetInteractor::ConstPtrBoolPair<Domain::Preset::HwPrinterConfig>
PresetInteractor::get_printer_config_unsafe(Domain::SelectionId project_id, const std::string& hw_config_id) const
{
    const auto& printer_configs = m_workbench.preset_bundle().printer_configs;
    if (auto it = printer_configs.find(hw_config_id); it != printer_configs.end())
        return {&it->second, false};
    const auto& p   = get_or_fail_project_context(project_id);
    const auto* cfg = p.runtime_presets.find_printer_config_by_id(hw_config_id);

    return {cfg, true};

}

PresetInteractor::ConstRefBoolPair<Domain::Preset::HwPrinterConfig>
PresetInteractor::get_printer_config(
    Domain::SelectionId project_id,
    const std::string& hw_config_id
) const
{
    auto [cfg, runtime] = get_printer_config_unsafe(project_id, hw_config_id);

    ASSERT(cfg != nullptr, hw_config_id);
    return {std::cref(*cfg), runtime};
}

PresetInteractor::ConstPtrBoolPair<Domain::Preset::EvaluatedPrinterPreset::Preset>
PresetInteractor::get_printer_preset_unsafe(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id
) const
{
    const auto* printer_preset =
    m_workbench.preset_bundle().find_printer_preset(hw_config_id, printer_preset_id);
    if (printer_preset != nullptr)
        return {&printer_preset->preset, false};

    const auto& p = get_or_fail_project_context(project_id);
    const auto* runtime_printer_preset =
        p.runtime_presets.find_printer_preset_by_id(hw_config_id, printer_preset_id);
    return {runtime_printer_preset, true};
}

PresetInteractor::ConstRefBoolPair<Domain::Preset::EvaluatedPrinterPreset::Preset>
PresetInteractor::get_printer_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id
) const
{
    auto [printer_preset, runtime] =
        get_printer_preset_unsafe(project_id, hw_config_id, printer_preset_id);
    ASSERT(printer_preset != nullptr, std::tuple{hw_config_id, printer_preset_id});
    return {std::cref(*printer_preset), runtime};
}

PresetInteractor::ConstPtrBoolPair<Domain::Preset::EvaluatedPrintPreset::Preset>
PresetInteractor::get_print_preset_unsafe(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_id
) const
{
    const auto* printer_preset =
    m_workbench.preset_bundle().find_printer_preset(hw_config_id, printer_preset_id);
    if (printer_preset != nullptr) {
        const auto* print = find_by_id(printer_preset->prints, print_id);
        if (print != nullptr)
            return {&print->preset, false};
    }
    const auto& p = get_or_fail_project_context(project_id);
    const auto* print =
        p.runtime_presets.find_print_preset_by_id({hw_config_id, printer_preset_id}, print_id);
    return {print, true};
}

PresetInteractor::ConstRefBoolPair<Domain::Preset::EvaluatedPrintPreset::Preset>
PresetInteractor::get_print_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_id
) const
{
    const auto [print, runtime] =
        get_print_preset_unsafe(project_id, hw_config_id, printer_preset_id, print_id);
    ASSERT(print != nullptr, std::tuple{hw_config_id, printer_preset_id, print_id});
    return {std::cref(*print), runtime};
}

PresetInteractor::ConstPtrBoolPair<Domain::Preset::EvaluatedToolPrintPreset::Preset>
PresetInteractor::get_tool_print_preset_unsafe(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t tool_index,
    const std::string& tool_print_preset_id
) const
{
    const auto* printer_preset =
        m_workbench.preset_bundle().find_printer_preset(hw_config_id, printer_preset_id);
    if (printer_preset != nullptr) {
        const auto* print = find_by_id(printer_preset->prints, print_preset_id);
        if (print != nullptr) {
            const auto* tool_print = find_by_id(print->tools[tool_index], tool_print_preset_id);
            if (tool_print != nullptr) {
                return {&tool_print->preset, false};
            }
        }
    }
    const auto& p          = get_or_fail_project_context(project_id);
    const auto* tool_print = p.runtime_presets.find_tool_print_preset_by_id(
        {hw_config_id, printer_preset_id, print_preset_id},
        tool_index,
        tool_print_preset_id
    );
    return {tool_print, true};
}

PresetInteractor::ConstRefBoolPair<Domain::Preset::EvaluatedToolPrintPreset::Preset> PresetInteractor::get_tool_print_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t tool_index,
    const std::string& tool_print_preset_id
) const
{
    const auto [tool_print, runtime] = get_tool_print_preset_unsafe(
        project_id,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        tool_index,
        tool_print_preset_id
    );
    ASSERT(
        tool_print != nullptr,
        std::tuple{hw_config_id, printer_preset_id, print_preset_id, tool_print_preset_id}
    );
    return {std::cref(*tool_print), runtime};
}

PresetInteractor::ConstPtrBoolPair<Domain::Preset::EvaluatedMaterialPreset::Preset>
PresetInteractor::get_material_preset_unsafe(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t slot_index,
    const std::string& material_preset_id
) const
{
    const auto* printer_preset =
        m_workbench.preset_bundle().find_printer_preset(hw_config_id, printer_preset_id);
    if (printer_preset != nullptr) {
        const auto* print = find_by_id(printer_preset->prints, print_preset_id);
        if (print != nullptr) {
            const auto* material = find_by_id(print->materials[slot_index], material_preset_id);
            if (material != nullptr) {
                return {&material->preset, false};
            }
        }
    }
    const auto& p        = get_or_fail_project_context(project_id);
    const auto* material = p.runtime_presets.find_material_preset_by_id(
        {hw_config_id, printer_preset_id, print_preset_id},
        slot_index,
        material_preset_id
    );
    return {material, true};
}

PresetInteractor::ConstRefBoolPair<Domain::Preset::EvaluatedMaterialPreset::Preset>
PresetInteractor::get_material_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t slot_index,
    const std::string& material_preset_id
) const
{
    const auto [material, runtime] = get_material_preset_unsafe(
        project_id,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        slot_index,
        material_preset_id
    );
    ASSERT(
        material != nullptr,
        std::tuple{hw_config_id, printer_preset_id, print_preset_id, material_preset_id}
    );
    return {std::cref(*material), runtime};
}

const std::string* PresetInteractor::get_printer_system_preset_id(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id
) const
{
    return get_system_counterpart_id(
        get_printer_preset(project_id, hw_config_id, printer_preset_id).first.get()
    );
}

const std::string* PresetInteractor::get_print_system_preset_id(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_id
) const
{
    return get_system_counterpart_id(
        get_print_preset(project_id, hw_config_id, printer_preset_id, print_id).first.get()
    );
}

const std::string* PresetInteractor::get_tool_print_system_preset_id(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t tool_index,
    const std::string& tool_print_preset_id
) const
{
    const auto& p{get_tool_print_preset(
        project_id,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        tool_index,
        tool_print_preset_id
    )};
    return get_system_counterpart_id(p.first.get());
}

const std::string* PresetInteractor::get_material_system_preset_id(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t slot_index,
    const std::string& material_preset_id
    ) const
{
    const auto& p{get_material_preset(
        project_id,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        slot_index,
        material_preset_id
    )};
    return get_system_counterpart_id(p.first.get());
}

const Domain::Preset::EvaluatedPrinterPreset::Preset* PresetInteractor::get_printer_system_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id
) const
{
    const auto* system_preset_id =
        get_printer_system_preset_id(project_id, hw_config_id, printer_preset_id);
    if (system_preset_id == nullptr) {
        return nullptr;
    }

    return get_printer_preset_unsafe(project_id, hw_config_id, *system_preset_id).first;
}

const Domain::Preset::EvaluatedPrintPreset::Preset* PresetInteractor::get_print_system_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_id
) const
{
    const auto* system_preset_id =
        get_print_system_preset_id(project_id, hw_config_id, printer_preset_id, print_id);
    if (system_preset_id == nullptr) {
        return nullptr;
    }
    return get_print_preset_unsafe(project_id, hw_config_id, printer_preset_id, *system_preset_id)
        .first;
}

const Domain::Preset::EvaluatedToolPrintPreset::Preset* PresetInteractor::get_tool_print_system_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t tool_index,
    const std::string& tool_print_preset_id
) const
{
    const auto* system_preset_id = get_tool_print_system_preset_id(
        project_id,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        tool_index,
        tool_print_preset_id
    );
    if (system_preset_id == nullptr) {
        return nullptr;
    }
    return get_tool_print_preset_unsafe(
               project_id,
               hw_config_id,
               printer_preset_id,
               print_preset_id,
               tool_index,
               *system_preset_id
    )
        .first;
}

const Domain::Preset::EvaluatedMaterialPreset::Preset* PresetInteractor::get_material_system_preset(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t slot_index,
    const std::string& material_preset_id
    ) const
{
    const auto* system_preset_id = get_material_system_preset_id(
        project_id,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        slot_index,
        material_preset_id
    );
    if (system_preset_id == nullptr) {
        return nullptr;
    }
    return get_material_preset_unsafe(
               project_id,
               hw_config_id,
               printer_preset_id,
               print_preset_id,
               slot_index,
               *system_preset_id
    )
        .first;
}

HwPrinterConfigProjectView PresetInteractor::get_printer_configs_view(
    Domain::SelectionId project_id
) const
{
    return {
        m_workbench.preset_bundle(),
        get_or_fail_project_context(project_id).runtime_presets
    };
}

[[nodiscard]] PrinterPresetProjectView PresetInteractor::get_printer_presets_view(
    Domain::SelectionId project_id,
    const std::string& hw_config_id
) const
{
    return {
        m_workbench.preset_bundle(),
        get_or_fail_project_context(project_id).runtime_presets,
        hw_config_id
    };
}

PrintPresetProjectView PresetInteractor::get_print_presets_view(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id
) const
{
    return {
        m_workbench.preset_bundle(),
        get_or_fail_project_context(project_id).runtime_presets,
        hw_config_id,
        printer_preset_id
    };
}

ToolPrintPresetProjectView PresetInteractor::get_tool_print_presets_view(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t tool_index
) const
{
    return {
        m_workbench.preset_bundle(),
        get_or_fail_project_context(project_id).runtime_presets,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        tool_index
    };
}

MaterialPresetProjectView PresetInteractor::get_material_presets_view(
    Domain::SelectionId project_id,
    const std::string& hw_config_id,
    const std::string& printer_preset_id,
    const std::string& print_preset_id,
    size_t slot_index
) const
{
    return {
        m_workbench.preset_bundle(),
        get_or_fail_project_context(project_id).runtime_presets,
        hw_config_id,
        printer_preset_id,
        print_preset_id,
        slot_index
    };
}

void PresetInteractor::update_print_tool_cbi(
    Domain::Preset::SelectedPreset& selected_preset,
    Domain::SelectionId config_container_id
)
{
    std::vector<Domain::ConfigBox*> tool_cbs;
    tool_cbs.reserve(selected_preset.tools.size());
    std::transform(
        selected_preset.tools.begin(),
        selected_preset.tools.end(),
        std::back_inserter(tool_cbs),
        [](Domain::Preset::EvaluatedToolPrintPreset::Preset& preset)
        { return &preset.config_box(); }
    );

    const auto& [print_preset_ref, b] = get_print_preset(
        selected_preset.hw_config.id,
        selected_preset.printer.id,
        selected_preset.print.id
    );

    std::vector<const Domain::ConfigBox*> original_tool_cbs;
    original_tool_cbs.reserve(selected_preset.tools.size());
    std::vector<const Domain::Preset::EvaluatedToolPrintPreset::Preset*> tools;
    for (size_t i = 0, n = selected_preset.tools.size(); i < n; i++) {
        if (!selected_preset.has_tool_print_preset(i)) {
            original_tool_cbs.emplace_back(tool_cbs[i]);
            continue;
        }
        const auto& [tool_preset_ref, b] = get_tool_print_preset(
            selected_preset.hw_config.id,
            selected_preset.printer.id,
            selected_preset.print.id,
            i,
            selected_preset.tools[i].id
        );
        original_tool_cbs.emplace_back(&tool_preset_ref.get().config_box());
    }

    m_print_tool_cbi_accessor.set_sources(
        m_selected_project_id,
        config_container_id,
        selected_preset,
        tool_cbs,
        &print_preset_ref.get().config_box(),
        original_tool_cbs
    );
}

} // namespace Slic3r::Biz::Preset
