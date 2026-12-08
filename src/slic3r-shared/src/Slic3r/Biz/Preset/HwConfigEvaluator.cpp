#include "Slic3r/Biz/Preset/HwConfigEvaluator.hpp"
#include "Slic3r/Biz/Preset/ValueMapBuilder.hpp"
#include "Slic3r/Uuid.hpp"

#include <ranges>

namespace Slic3r::Biz::Preset {

HwToolConfigIterator HwConfigEvaluator::iterate_tools(
    const Domain::Preset::HwPrinterConfig& printer,
    const HwToolConfigIterator::Container& tools
) const
{
    Expr::ValueMap values;
    append_printer_values(values, printer);
    return HwToolConfigIterator{tools, m_eval, std::move(values)};
}

HwFeederConfigIterator HwConfigEvaluator::iterate_feeders(
    const Domain::Preset::HwPrinterConfig& printer,
    const Domain::Preset::HwToolConfig& tool,
    const HwFeederConfigIterator::Container& feeders
) const
{
    Expr::ValueMap values;
    append_printer_values(values, printer);
    append_tool_values(values, tool);
    return HwFeederConfigIterator{feeders, m_eval, std::move(values)};
}

HwSheetConfigIterator HwConfigEvaluator::iterate_sheets(
    const Domain::Preset::HwPrinterConfig& printer,
    const HwSheetConfigIterator::Container& sheets
) const
{
    Expr::ValueMap values;
    append_printer_values(values, printer);
    return HwSheetConfigIterator{sheets, m_eval, std::move(values)};
}

Domain::Preset::HwPrinterConfig from_def(
    const Domain::Preset::VendorData& vendor_data,
    const Domain::Preset::HwPrinterConfigDef& printer_def,
    const Domain::Preset::HwPrinterConfigTemplate* templ
)
{
    auto features = build_features(vendor_data.info.features.printer);
    Domain::Preset::override_features(features, printer_def.features);
    if (templ)
        Domain::Preset::override_features(features, templ->features);

    Domain::Preset::VisualRepresentation visual = printer_def.visual;
    if (templ)
        Domain::Preset::override_visual(visual, templ->visual);

    Domain::Preset::HwPrinterConfig printer_config = {
        .id           = generate_uuid(),
        .printer_id   = printer_def.id,
        .template_id  = templ == nullptr ? std::nullopt : std::optional{templ->id},
        .vendor_id    = vendor_data.info.id,
        .repo_id      = vendor_data.info.repo_id,
        .repo_version = vendor_data.info.version,
        .name         = templ == nullptr || templ->name.empty() ? printer_def.name : templ->name,
        .short_name   = templ == nullptr || templ->name.empty() ? printer_def.name : templ->name,
        .technology   = printer_def.technology,
        .model        = printer_def.model,
        .tool_count =
            templ && templ->tool_count.has_value() ? templ->tool_count.value() : printer_def.tool_count,
        .features = features,
        .visual   = visual
    };
    if (templ != nullptr && !templ->legacy_printer_model.empty()) {
        printer_config.legacy_printer_model = templ->legacy_printer_model.front();
    }
    else if (!printer_def.legacy_printer_model.empty()) {
        printer_config.legacy_printer_model = printer_def.legacy_printer_model.front();
    }

    return printer_config;
}

Domain::Preset::HwPrinterConfig HwConfigEvaluator::create_printer_config(
    const Domain::Preset::HwPrinterConfigTemplate& templ,
    const Domain::Preset::VendorData& vendor_data
) const
{
    const auto* printer_def = vendor_data.find_printer_config_def_by_id(templ.printer);
    ASSERT(printer_def != nullptr, "Printer config not found", templ.printer);

    Domain::Preset::HwPrinterConfig printer_config = from_def(vendor_data, *printer_def, &templ);

    ASSERT(templ.tools.size() == templ.tool_count || templ.tools.size() == 1, templ.id);
    for (const auto& tool_templ : templ.tools) {
        const auto* tool_def = vendor_data.find_tool_config_def_by_id(tool_templ.id);
        ASSERT(tool_def != nullptr, tool_templ.id);
        ASSERT(tool_def->technology == printer_def->technology, tool_templ.id);

        Domain::Preset::HwToolConfig tool_config = from_def(vendor_data, *tool_def, tool_templ.features);
        printer_config.tools.emplace_back(std::move(tool_config));
    }

    // If only single tool provided, fill the rest slots with same tool-config
    while (printer_config.tools.size() < printer_config.tool_count)
        printer_config.tools.push_back(printer_config.tools.front());

    for (const auto& feeder_templ : templ.feeders) {
        const auto* feeder_def = vendor_data.find_feeder_config_def_by_id(feeder_templ.id);
        ASSERT(feeder_def != nullptr, feeder_templ.id);
        auto feeder_features = build_features(vendor_data.info.features.feeder);
        Domain::Preset::override_features(feeder_features, feeder_def->features);
        Domain::Preset::override_features(feeder_features, feeder_templ.features);
        Domain::Preset::HwFeederConfig feeder_config{
            .id         = feeder_def->id,
            .type       = feeder_def->type,
            .model      = feeder_def->model,
            .slot_count = feeder_def->slot_count,
            .features   = feeder_features,
        };
        printer_config.feeders.emplace(std::make_pair(feeder_templ.address, std::move(feeder_config)));
    }

    if (printer_config.technology == Domain::PrinterTechnology::FFF) {
        const auto* sheet_def = templ.sheet.has_value() ?
            vendor_data.find_sheet_config_def_by_id(*templ.sheet) :
            first_compatible_sheet(
                printer_config,
                vendor_data.defs.find(Domain::PrinterTechnology::FFF)->second.sheets
            );
        ASSERT(sheet_def != nullptr, sheet_def->id);
        printer_config.sheet = from_def(vendor_data, *sheet_def);
    }

    printer_config.name       = Domain::Preset::suggest_name(printer_config, vendor_data, false);
    printer_config.short_name = Domain::Preset::suggest_name(printer_config, vendor_data, true);

    return printer_config;
}

void HwConfigEvaluator::set_debug_output(const Expr::Eval::Logger& logger)
{
    m_eval.set_debug_output(logger);
}

const Domain::Preset::HwSheetConfigDef* HwConfigEvaluator::first_compatible_sheet(
    const Domain::Preset::HwPrinterConfig& printer,
    const HwSheetConfigIterator::Container& sheets
) const
{
    auto it = iterate_sheets(printer, sheets);
    return it == std::end(it) ? nullptr : &*it;
}

Domain::Preset::HwToolConfig
from_def(const Domain::Preset::VendorData& vendor_data, const Domain::Preset::HwToolConfigDef& def, std::optional<Domain::Preset::FeatureValueMap> template_overrides)
{
    auto tool_features = build_features(vendor_data.info.features.tool);
    Domain::Preset::override_features(tool_features, def.features);
    if (template_overrides.has_value()) {
        Domain::Preset::override_features(tool_features, *template_overrides);
    }
    return Domain::Preset::HwToolConfig{
        .id       = def.id,
        .name     = def.name,
        .features = tool_features,
    };
}

Domain::Preset::HwSheetConfig
from_def(const Domain::Preset::VendorData& vendor_data, const Domain::Preset::HwSheetConfigDef& def)
{
    auto sheet_features = build_features(vendor_data.info.features.sheet);
    Domain::Preset::override_features(sheet_features, def.features);
    return Domain::Preset::HwSheetConfig{
        .id       = def.id,
        .name     = def.name,
        .type     = def.type,
        .features = sheet_features,
    };

}

Domain::Preset::HwPrinterConfig from_def(
    const Domain::Preset::VendorData& vendor_data,
    const Domain::Preset::HwPrinterConfigDef& printer_def
)
{
    auto config = from_def(vendor_data, printer_def, nullptr);

    config.tools.resize(config.tool_count, {});

    if (!printer_def.legacy_printer_model.empty()) {
        config.legacy_printer_model = printer_def.legacy_printer_model.front();
    }
    return config;
}

Domain::Preset::HwFeederConfig from_def(
    const Domain::Preset::VendorData& vendor_data,
    const Domain::Preset::HwFeederConfigDef& feeder_def
)
{
    auto feeder_features = build_features(vendor_data.info.features.feeder);
    Domain::Preset::override_features(feeder_features, feeder_def.features);
    Domain::Preset::HwFeederConfig feeder_config{
        .id         = feeder_def.id,
        .type       = feeder_def.type,
        .model      = feeder_def.model,
        .slot_count = feeder_def.slot_count,
        .features   = feeder_features,
    };
    return feeder_config;
}

Domain::Preset::HwPrinterConfig
new_scratch_config_from_legacy(const LegacyPresetMetadata& preset_metadata, Domain::Preset::VendorData& project_vendor_data)
{
    struct ScratchVendorFactory
    {
        explicit ScratchVendorFactory(Domain::Preset::VendorData& vendor_data) :
            vendor_data(vendor_data)
        {}

        const Domain::Preset::HwPrinterConfigDef& create_printer_def(const LegacyPresetMetadata& preset_metadata)
        {
            Domain::Preset::HwPrinterConfigDef printer_def{
                .id         = preset_metadata.printer_model,
                .name       = preset_metadata.printer_settings_id,
                .technology = preset_metadata.technology,
                .model =
                    {.model      = preset_metadata.printer_model,
                     .base_model = preset_metadata.printer_model},
                .legacy_printer_model = {{preset_metadata.printer_model}},
                .tool_count           = std::max<uint8_t>(1, preset_metadata.tools.size())
            };

            if (printer_def.technology == Domain::PrinterTechnology::FFF) {
                printer_def.features["multi_extruder"] =
                    Domain::Preset::FeatureDef{.default_value = preset_metadata.tools.size() > 1, .user_editable = false};
            }

            auto& defs = vendor_data.defs[preset_metadata.technology];
            defs.technology = preset_metadata.technology;
            defs.printers.emplace(printer_def.id, printer_def);
            const auto& ret = defs.printers.at(printer_def.id);
            ensure_feature_defs(vendor_data.info.features.printer, ret.features);
            return ret;
        }

        const Domain::Preset::HwToolConfigDef& get_or_create_tool(const LegacyPresetMetadata& preset_metadata, uint8_t tool_idx)
        {
            constexpr static LegacyHwToolConfig DEFAULT_TOOL;
            const auto& tool = tool_idx < preset_metadata.tools.size() ? preset_metadata.tools.at(tool_idx) : DEFAULT_TOOL;
            std::string id   = preset_metadata.technology == Domain::PrinterTechnology::SLA ? "no-tool" : fmt::format(
                "{}{}",
                tool.nozzle_diameter.value_or(0.4),
                tool.nozzle_high_flow.value_or(false) ? "HF" : ""
            );
            auto& tool_defs = vendor_data.defs[preset_metadata.technology].tools;
            if (auto it = tool_defs.find(id); it != tool_defs.end()) {
                return it->second;
            }
            auto [it, _] = tool_defs.emplace(
                id,
                Domain::Preset::HwToolConfigDef{
                    .id         = id,
                    .name       = id,
                    .technology = preset_metadata.technology,
                    .features   = preset_metadata.technology == Domain::PrinterTechnology::SLA ?
                          Domain::Preset::FeatureDefs{} :
                          Domain::Preset::FeatureDefs{
                              {"nozzle_diameter",
                               {.default_value = tool.nozzle_diameter.value_or(0.4)}},
                              {"nozzle_high_flow",
                               {.default_value = tool.nozzle_high_flow.value_or(false)}},
                        }
                }
            );
            ensure_feature_defs(vendor_data.info.features.tool, it->second.features);
            return it->second;
        }

        const Domain::Preset::HwSheetConfigDef& get_or_create_sheet(const LegacyPresetMetadata& preset_metadata)
        {
            constexpr auto ID{"sheet"};

            auto& sheets = vendor_data.defs[preset_metadata.technology].sheets;
            if (sheets.empty()) {
                Domain::Preset::HwSheetConfigDef def{
                    .id = ID,
                    .name = "A Sheet",
                    .type = "unknown"
                };
                sheets.emplace(def.id, std::move(def));
            };
            return sheets.at(ID);
        }

        static void ensure_feature_defs(Domain::Preset::FeatureDefs& dest, const Domain::Preset::FeatureDefs& src)
        {
            for (const auto& [k, v] : src) {
                if (!dest.contains(k)) {
                    dest[k] = v;
                }
            }
        }

        Domain::Preset::VendorData& vendor_data;
    };

    ScratchVendorFactory factory{project_vendor_data};

    const auto& printer_def = factory.create_printer_def(preset_metadata);
    auto config = from_def(project_vendor_data, printer_def);

    for (size_t i = 0; i < std::max<size_t>(1, preset_metadata.tools.size()); ++i) {
        const auto& tool_def = factory.get_or_create_tool(preset_metadata, i);
        config.tools[i] = from_def(project_vendor_data, tool_def);
    }
    if (preset_metadata.technology == Domain::PrinterTechnology::FFF) {
        config.sheet = from_def(project_vendor_data, factory.get_or_create_sheet(preset_metadata));
    }
    config.name = preset_metadata.printer_settings_id;

    return config;
}


namespace {

void ensure_id(std::string& id)
{
    if (id.empty()) {
        id = generate_uuid();
    }
}


}
bool new_scratch_vendor_bundle_for_config(
    Domain::Preset::HwPrinterConfig& hw_config,
    Domain::Preset::VendorBundles& project_vendor_bundles
)
{
    struct VendorBundleUpdater
    {
        static void update_feature_defs(const Domain::Preset::FeatureValueMap& feature_values, Domain::Preset::FeatureDefs& features)
        {
            for (const auto& [k, v] : feature_values) {
                if (!features.contains(k)) {
                    features.emplace(k, Domain::Preset::FeatureDef{.default_value = v, .user_editable = false});
                }
            }
        }

        static void update_tool_def(Domain::Preset::HwToolConfig& tool_config, Domain::Preset::HwPrinterTechnologyDefs& defs, Domain::PrinterTechnology technology)
        {
            ensure_id(tool_config.id);
            auto it = defs.tools.find(tool_config.id);
            if (it == defs.tools.end()) {
                auto [iit, _] = defs.tools.emplace(
                    tool_config.id,
                    Domain::Preset::HwToolConfigDef{
                        .id         = tool_config.id,
                        .name       = tool_config.name,
                        .technology = technology
                    }
                );
                it = iit;
            }

            update_feature_defs(tool_config.features, it->second.features);
        }

        static void update_feeder_def(Domain::Preset::HwFeederConfig& feeder_config, Domain::Preset::HwPrinterTechnologyDefs& defs, Domain::PrinterTechnology technology)
        {
            ensure_id(feeder_config.id);
            auto it = defs.feeders.find(feeder_config.id);
            if (it == defs.feeders.end()) {
                auto [iit, _] = defs.feeders.emplace(
                    feeder_config.id,
                    Domain::Preset::HwFeederConfigDef{
                        .id         = feeder_config.id,
                        .name       = feeder_config.model.base_model,
                        .technology = technology,
                        .type       = feeder_config.type,
                        .model      = feeder_config.model,
                        .slot_count = static_cast<uint8_t>(feeder_config.slot_count)
                    }
                );
                it = iit;
            }
            update_feature_defs(feeder_config.features, it->second.features);
        }

        static void update_sheet_def(Domain::Preset::HwSheetConfig& sheet_config, Domain::Preset::HwPrinterTechnologyDefs& defs)
        {
            ensure_id(sheet_config.id);
            auto it = defs.sheets.find(sheet_config.id);
            if (it == defs.sheets.end()) {
                auto [iit, _] = defs.sheets.emplace(
                    sheet_config.id,
                    Domain::Preset::HwSheetConfigDef{
                        .id   = sheet_config.id,
                        .name = sheet_config.name,
                        .type = sheet_config.type
                    }
                );
                it = iit;
            }
            update_feature_defs(sheet_config.features, it->second.features);
        }

        void update_printer_def(Domain::Preset::HwPrinterConfig& hw_config)
        {
            auto it = vendor_bundle.vendor_data.defs.find(hw_config.technology);
            if (it == vendor_bundle.vendor_data.defs.end()) {
                auto [iit, _] = vendor_bundle.vendor_data.defs.emplace(
                    hw_config.technology,
                    Domain::Preset::HwPrinterTechnologyDefs{.technology = hw_config.technology}
                );
                it = iit;
            }
            auto& defs = it->second;

            ensure_id(hw_config.printer_id);

            auto pit = defs.printers.find(hw_config.printer_id);
            if (pit == defs.printers.end()) {
                auto [ipit, _] = defs.printers.emplace(
                    hw_config.printer_id,
                    Domain::Preset::HwPrinterConfigDef{
                        .id         = hw_config.printer_id,
                        .name       = hw_config.name,
                        .technology = hw_config.technology,
                        .model      = hw_config.model,
                        .tool_count = hw_config.tool_count,
                        .visual     = hw_config.visual
                    }
                );
                pit = ipit;
            }

            if (hw_config.technology == Domain::PrinterTechnology::FFF) {
                auto& pf = pit->second.features;
                if (!pf.contains("multi_extruder")) {
                    pf.emplace(
                        "multi_extruder",
                        Domain::Preset::FeatureDef{
                            .default_value = hw_config.tool_count > 1,
                            .user_editable = false
                        }
                    );
                }

                if (!hw_config.features.contains("multi_extruder")) {
                    hw_config.features.emplace("multi_extruder", hw_config.tool_count > 1);
                }
            }

            update_feature_defs(hw_config.features, pit->second.features);

            for (auto& tool_config : hw_config.tools) {
                update_tool_def(tool_config, defs, hw_config.technology);
            }

            for (auto& feeder_config : hw_config.feeders | std::views::values) {
                update_feeder_def(feeder_config, defs, hw_config.technology);
            }

            if (hw_config.technology == Domain::PrinterTechnology::FFF) {
                update_sheet_def(hw_config.sheet, defs);
            }
        }

        Domain::Preset::VendorBundle& vendor_bundle;
    };

    bool inserted = false;
    ensure_id(hw_config.vendor_id);
    auto vb_it = project_vendor_bundles.find(hw_config.vendor_id);
    if (vb_it == project_vendor_bundles.end()) {
        auto [iit, _] = project_vendor_bundles.emplace(
            hw_config.vendor_id,
            Domain::Preset::VendorBundle{
                .vendor_data =
                    {.info =
                         {.id      = hw_config.vendor_id,
                          .repo_id = hw_config.repo_id,
                          .name    = hw_config.vendor_id,
                          .version = "0.0.0"}}
            }
        );
        vb_it = iit;
    }

    VendorBundleUpdater updater{vb_it->second};
    updater.update_printer_def(hw_config);
    return inserted;
}

namespace {
bool update_deprecated_id(const Domain::Preset::IdMap& id_map, std::string& id)
{
    if (auto it = id_map.find(id); it != id_map.end()) {
        id = it->second;
        return true;
    }
    return false;
}

bool update_deprecated_ids(
    const Domain::Preset::ModelIdMapping& id_mapping,
    Domain::Preset::HwModel& model
)
{
    bool modified = false;
    modified = update_deprecated_id(id_mapping.model, model.model) || modified;
    modified = update_deprecated_id(id_mapping.base_model, model.base_model) || modified;
    return modified;
}
} // namespace

bool update_deprecated_ids(
    const Domain::Preset::DeprecatedIdMapping& deprecated_ids,
    Domain::Preset::HwPrinterConfig& config
)
{
    bool modified = false;
    auto m = [&modified](bool m) { modified = modified || m; };

    m(update_deprecated_ids(deprecated_ids.printer.model, config.model));
    m(update_deprecated_id(deprecated_ids.printer.id, config.printer_id));
    for (auto& tool : config.tools) {
        m(update_deprecated_id(deprecated_ids.tool.id, tool.id));
    }
    for (auto& feeder : config.feeders | std::views::values) {
        m(update_deprecated_ids(deprecated_ids.feeder.model, feeder.model));
        m(update_deprecated_id(deprecated_ids.feeder.id, feeder.id));
    }
    return modified;
}
} // namespace Slic3r::Biz::Preset
