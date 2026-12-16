#include "Slic3r/Biz/MatDb/MatDbInteractor.hpp"
#include "Slic3r/Log.hpp"
#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Preset/PresetSelectionCheck.hpp"
#include "Slic3r/Biz/ProjectInteractor.hpp"
#include "Slic3r/Biz/ProjectScoped.hpp"

#include <boost/filesystem/path.hpp>

#include <algorithm>

#ifndef MATDB_PRESET_MATCH_DEBUG
#define MATDB_PRESET_MATCH_DEBUG 0
#endif

#if MATDB_PRESET_MATCH_DEBUG
#define MATDB_PRESET_MATCH_LOG(...) SPDLOG_DEBUG(__VA_ARGS__)
#else
#define MATDB_PRESET_MATCH_LOG(...)
#endif

namespace Slic3r::Biz::MatDb {
struct QueryState
{
    MatDbClient::Query query;
    size_t slot_index;
    bool only_favorites;
    std::optional<std::string> loaded_uuid;
};

struct MatDbInteractorProjectContext
{
    Domain::SelectionId selected_config_container_id{Domain::INVALID_ID};
    std::optional<QueryState> query_state;
};

struct MatDbInteractorProjectContexts : ProjectScoped<MatDbInteractorProjectContext>
{
    using ProjectScoped::ProjectScoped;
};

MatDbInteractor::MatDbInteractor(
    Domain::Workbench& workbench,
    ProjectInteractor& project_interactor
) :
    m_workbench(workbench),
    m_project_interactor(project_interactor),
    m_preset_interactor(project_interactor.preset_interactor()),
    m_projects(std::make_unique<MatDbInteractorProjectContexts>(project_interactor))
{
    m_preset_interactor.add_listener<IPresetChangedListener>(this);
    m_preset_interactor.set_matdb_link_checker(this);
}

MatDbInteractor::~MatDbInteractor()
{
    m_preset_interactor.set_matdb_link_checker(nullptr);
    m_preset_interactor.remove_listener<IPresetChangedListener>(this);
}

bool MatDbInteractor::init_client()
{
    namespace fs = boost::filesystem;
    for (const auto& parent_dir : {data_dir(), resources_dir()}) {
        auto p = fs::path{parent_dir} / "matdb" / "matdb.zip";
        if (init_client(p.string())) {
            return true;
        }
    }
    return false;
}

bool MatDbInteractor::init_client(const std::string& matdb_path)
{
    return m_client.open(matdb_path);
}

const std::set<std::string>& MatDbInteractor::types() const
{
    return m_client.types();
}

void MatDbInteractor::query(
    size_t material_index,
    const std::string& q,
    const std::optional<std::string>& type,
    bool only_favorites,
    const std::optional<std::string>& loaded_uuid
)
{
    MatDbClient::Query query = {q};
    if (type.has_value()) {
        query.types.push_back(type.value());
    }
    m_projects->selected().query_state = {query, material_index, only_favorites, loaded_uuid};
    run_query(m_projects->selected_project_id());
}

bool MatDbInteractor::select_material_preset(
    size_t material_index,
    const Domain::MatDb::Material& mat,
    const std::string& preset_id
)
{
    if (!Preset::PresetSelectionCheck::can_select_material_preset(
            m_preset_interactor,
            material_index,
            preset_id
        ))
    {
        return false;
    }

    m_preset_interactor.select_material_preset(material_index, preset_id, true, mat.uuid);

    // The material from MDB carries its own color, which should replace the current one.
    // The reconcile step triggered by the preset change only fills empty slots, so the color
    // has to be reset explicitly. Note that ProjectSettingsInteractor is constructed after
    // this object, so it must not be accessed from the constructor.
    m_project_interactor.project_settings_interactor().reset_color_to_auto(
        m_project_interactor.selected_project_id(),
        m_project_interactor.selected_config_container_id(),
        static_cast<int>(material_index)
    );
    return true;
}

std::optional<std::string> MatDbInteractor::get_color(const std::string& uuid) const
{
    const auto mat = m_client.get_by_uuid(uuid);
    if (!mat.has_value() || !mat.value().primary_color.has_value()) {
        return std::nullopt;
    }
    const auto& color = mat.value().primary_color.value().color_rgba;
    ASSERT(color.size() == 7 || color.size() == 9);
    return std::string{color.substr(0, 7)};
}

std::optional<Domain::MatDb::Material> MatDbInteractor::get_material_by_uuid(
    const std::string& uuid
) const
{
    return m_client.get_by_uuid(uuid);
}

const Domain::Preset::SelectedPreset& MatDbInteractor::selected_preset() const
{
    auto cc_id = m_projects->selected().selected_config_container_id;
    auto* cc = m_workbench.project(m_projects->selected_project_id()).find_config_container(cc_id);
    ASSERT(cc != nullptr);
    return cc->selected_preset();
}

void MatDbInteractor::
    run_query_if_active(Domain::SelectionId project_id, Domain::SelectionId config_container_id)
{
    if (project_id == m_projects->selected_project_id()
        && m_projects->project(project_id).selected_config_container_id == config_container_id)
    {
        run_query(project_id);
    }
}

void MatDbInteractor::on_preset_selection_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id,
    Preset::PresetItemType type
)
{
    if (type == Preset::PresetItemType::PrintPreset
        || type == Preset::PresetItemType::MaterialPreset)
    {
        run_query_if_active(project_id, config_container_id);
    }
}

void MatDbInteractor::on_config_container_selection_changed(
    Domain::SelectionId project_id,
    Domain::SelectionId config_container_id
)
{
    m_projects->project(project_id).selected_config_container_id = config_container_id;
    run_query_if_active(project_id, config_container_id);
}

void MatDbInteractor::on_preset_bundles_reloaded()
{
    run_query(m_projects->selected_project_id());
}

void MatDbInteractor::on_connect_favorite_materials_changed()
{
    const auto& query = m_projects->selected().query_state;
    if (query.has_value() && query->only_favorites) {
        run_query(m_projects->selected_project_id());
        return;
    }
    for (size_t i = 0; i < m_result.size(); ++i) {
        const bool favorite = is_favorite(m_result.at(i).material);
        if (m_result.at(i).is_favorite != favorite) {
            MatDbItem item   = m_result.at(i);
            item.is_favorite = favorite;
            m_result.set(std::move(item), i);
        }
    }
}

bool MatDbInteractor::is_favorite(const Domain::MatDb::Material& mat) const
{
    return m_project_interactor.connect_favorite_material_service().is_favorite(mat.uuid);
}

bool MatDbInteractor::select_material_by_uuid(
    size_t material_index,
    const std::string& uuid,
    const std::string& type,
    std::vector<std::string>* notices
)
{
    const auto mat = m_client.get_by_uuid(uuid);
    if (!mat.has_value() || material_index >= selected_preset().materials.size()) {
        SPDLOG_INFO(
            "MatDB select slot {}: material {} found: {}, slots: {}",
            material_index,
            uuid,
            mat.has_value(),
            selected_preset().materials.size()
        );
        return false;
    }
    const PresetMatches matches =
        resolve_preset_matches(
            m_projects->selected_project_id(),
            selected_preset(),
            material_index,
            *mat
        );
    if (!matches.empty() && !matches.front().is_generic) {
        const bool selected = select_material_preset(material_index, *mat, matches.front().preset_id);
        SPDLOG_INFO(
            "MatDB select slot {}: '{}' -> preset '{}' ({} matches), selected: {}",
            material_index,
            mat->name,
            matches.front().preset_name,
            matches.size(),
            selected
        );
        return selected;
    }

    // No dedicated preset, use or create "{brand} {type}".
    const auto brand_preset =
        m_preset_interactor.ensure_brand_material_preset(
        material_index, mat->brand.name, mat->brand.slug, type, true);
    if (!brand_preset.has_value()) {
        SPDLOG_INFO("MatDB select slot {}: no preset matches '{}'", material_index, mat->name);
        return false;
    }
    if (brand_preset->created && notices != nullptr) {
        // TRN First {} is the new material profile name, second {} the profile it was copied from.
        notices->push_back(fmt::format(
            fmt::runtime(Biz::_u8L("Created the material profile '{}'. Its settings were copied from '{}', check them before printing.")),
            brand_preset->name,
            brand_preset->copied_from
        ));
    }
    return select_material_preset(material_index, *mat, brand_preset->id);
}

void MatDbInteractor::run_query(Domain::SelectionId project_id)
{
    auto& project_query = m_projects->project(project_id).query_state;
    // The slot of the query doesn't exist anymore, e.g. after switching to a printer with fewer
    // material slots, so the query is no longer valid.
    if (project_query.has_value()
        && project_query->slot_index >= selected_preset().materials.size())
    {
        project_query.reset();
    }
    if (!project_query.has_value()) {
        m_result.reset({});
        return;
    }

    auto& query = project_query->query;
    const auto material_index = project_query->slot_index;
    if (project_query->only_favorites) {
        query.uuids = m_project_interactor.connect_favorite_material_service()
                          .favorite_material_uuids();
    } else {
        query.uuids.reset();
    }
    auto result = m_client.query(query, 64, 0);
    const auto& sp    = selected_preset();
    bool has_selected = false;
    if (const std::string selected_uuid{sp.material_matdb_uuid(material_index)};
        !selected_uuid.empty())
    {
        std::erase_if(result, [&selected_uuid](const auto& mat) { return mat.uuid == selected_uuid; });
        if (auto selected = m_client.get_by_uuid(selected_uuid)) {
            result.insert(result.begin(), std::move(*selected));
            has_selected = true;
        }
    }
    const std::optional<std::string>& loaded_uuid = project_query->loaded_uuid;
    if (loaded_uuid.has_value()
        && *loaded_uuid != selected_preset().material_matdb_uuid(material_index))
    {
        std::erase_if(result, [&loaded_uuid](const auto& mat) { return mat.uuid == loaded_uuid; });
        if (auto loaded = m_client.get_by_uuid(*loaded_uuid)) {
            result.insert(result.begin() + (has_selected ? 1 : 0), std::move(*loaded));
        }
    }
    std::vector<MatDbItem> items;
    std::ranges::copy(
        result
            | std::views::transform(
                [&](const Domain::MatDb::Material& mat)
                {
                    return MatDbItem{
                        mat,
                        resolve_preset_matches(project_id, sp, material_index, mat),
                        is_favorite(mat),
                        false,
                        mat.uuid == loaded_uuid
                    };
                }
            ),
        std::back_inserter(items)
    );
    if (has_selected) {
        items.front().is_selected = true;
    }
    m_result.reset(std::move(items));

}

PresetMatches MatDbInteractor::resolve_preset_matches(
    Domain::SelectionId project_id,
    const Domain::Preset::SelectedPreset& selected_preset,
    size_t material_index,
    const Domain::MatDb::Material& mat
) const
{
    auto mpv = m_preset_interactor.get_material_presets_view(
        project_id,
        selected_preset.hw_config.id,
        selected_preset.printer.id,
        selected_preset.print.id,
        material_index
    );
    MATDB_PRESET_MATCH_LOG("=================================================");
    MATDB_PRESET_MATCH_LOG("Resolve presets for MatDB Item {}", mat.slug);
    PresetMatches ret;
    for (const auto& [preset, mr] : mpv.match_rules()) {
        if (auto rank = mr.match(mat); rank > 0) {
            MATDB_PRESET_MATCH_LOG(
                "Match ranked {} with {} ({}:{}:{})",
                rank,
                preset.short_name(),
                preset.last_node_location.file,
                preset.last_node_location.line,
                preset.last_node_location.column
            );
            MATDB_PRESET_MATCH_LOG("Rule: {}", to_string(mr));
            ret.emplace_back(
                preset.id,
                std::string{preset.short_name()},
                rank,
                Domain::Preset::get_feature<bool>(preset.features, "generic").value_or(false)
            );
        }
    }
    MATDB_PRESET_MATCH_LOG("----Sorted results-------------------------------");
    std::ranges::stable_sort(ret, std::ranges::greater(), [](const auto& v) { return v.rank; });
#if MATDB_PRESET_MATCH_DEBUG
    for (const auto& r : ret) {
        MATDB_PRESET_MATCH_LOG("{}: {}", r.rank, r.preset_name);
    }
#endif
    MATDB_PRESET_MATCH_LOG("=================================================");
    return ret;
}

std::vector<size_t> MatDbInteractor::unmatched_matdb_link_slots(
    Domain::SelectionId project_id,
    const Domain::Preset::SelectedPreset& selected_preset
) const
{
    std::vector<size_t> unmatched_slots;
    for (size_t slot = 0; slot < selected_preset.materials.size(); ++slot) {
        const std::string uuid{selected_preset.material_matdb_uuid(slot)};
        if (uuid.empty()) {
            continue;
        }
        // Unknown material (e.g. MatDB isn't available) can't prove the link is wrong.
        const auto mat = m_client.get_by_uuid(uuid);
        if (!mat.has_value()) {
            continue;
        }
        const std::string_view short_name = selected_preset.materials[slot].short_name();
        if (std::ranges::none_of(
                resolve_preset_matches(project_id, selected_preset, slot, *mat),
                [short_name](const PresetMatch& match) { return match.preset_name == short_name; }
            ))
        {
            unmatched_slots.push_back(slot);
        }
    }
    return unmatched_slots;
}

} // namespace Slic3r::Biz::MatDb
