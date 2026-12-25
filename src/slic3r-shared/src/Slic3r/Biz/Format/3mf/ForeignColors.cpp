#include "ForeignColors.hpp"

#include "Slic3r/Biz/Algorithms/Color.hpp"
#include "Slic3r/Biz/Algorithms/TriangleSelector.hpp"
#include "Slic3r/Domain/Model.hpp"
#include "Slic3r/Domain/ModelObject.hpp"
#include "Slic3r/Domain/ModelVolume.hpp"
#include "Slic3r/Domain/TriangleSelector.hpp"
#include "Slic3r/Log.hpp"

#include <nlohmann/json.hpp>
#include <pugixml.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <string_view>
#include <utility>

namespace Slic3r::Biz::Format {

using Domain::TriangleSelector::TRIANGLE_STATE_TYPE_COUNT;
using Domain::TriangleSelector::TriangleStateType;
using format_3MF::CT_Base;
using format_3MF::CT_BaseMaterial;
using format_3MF::CT_BaseMaterials;
using format_3MF::CT_Object;
using format_3MF::ST_ColorValue;
using format_3MF::ST_ResourceID;

namespace {

constexpr size_t MAX_COLORS = TRIANGLE_STATE_TYPE_COUNT - 1; // the state 0 is not painted

std::string read_text_file(Algorithms::ZipArchive& archive, const std::string& path)
{
    const int index = archive.locate_file(path);
    mz_zip_archive_file_stat stat;
    if (index < 0 || !archive.stat_file(index, stat)) {
        return {};
    }
    std::string text(static_cast<size_t>(stat.m_uncomp_size), '\0');
    if (!archive.extract_entry_to(static_cast<mz_uint>(index), text.data(), text.size())) {
        return {};
    }
    return text;
}

int extruder_metadata(const pugi::xml_node& node)
{
    return node.find_child_by_attribute("metadata", "key", "extruder").attribute("value").as_int();
}

void set_extruder(ModelVolume& volume, int extruder)
{
    volume.volume_settings.overrides.set("extruder", extruder);
}

std::optional<int> own_extruder(const ModelVolume& volume)
{
    const std::optional<Domain::ConfigItem> item = volume.volume_settings.overrides.get("extruder");
    return item.has_value() ? std::optional{item->get<int>()} : std::nullopt;
}

unsigned int packed_rgb(const ST_ColorValue& color)
{
    return (unsigned(color[0]) << 16) | (unsigned(color[1]) << 8) | unsigned(color[2]);
}

/**
 * @brief Checks the painting of one triangle, FacetsAnnotation accepts only a valid one.
 *
 * The digits are read from the last one. Some files lack the last read ones when they are zeros,
 * that is not painted parts of the triangle, so they are added.
 *
 * @return std::nullopt when the painting is damaged.
 */
std::optional<std::string> checked_painting(std::string_view text)
{
    std::string digits;
    bool valid            = true;
    const auto next_digit = [&]() -> int
    {
        const char ch = digits.size() < text.size() ? text[text.size() - 1 - digits.size()] : '0';
        digits.push_back(ch >= 'a' && ch <= 'f' ? static_cast<char>(ch - 'a' + 'A') : ch);
        if (ch >= '0' && ch <= '9') {
            return ch - '0';
        }
        if (digits.back() >= 'A' && digits.back() <= 'F') {
            return digits.back() - 'A' + 10;
        }
        valid = false;
        return 0;
    };

    // Depth-first list of the triangle and of the triangles it is split into.
    for (size_t triangles = 1; triangles > 0 && valid; --triangles) {
        const int code = next_digit();
        if (const int split_sides = code & 0b11; split_sides != 0) {
            triangles += split_sides + 1;
        } else {
            Domain::TriangleSelector::decode_leaf_state(code, next_digit);
        }
    }
    if (!valid || digits.size() < text.size()) {
        return std::nullopt;
    }
    std::ranges::reverse(digits);
    return digits;
}

void apply_painting(const std::vector<std::string>& paintings, ModelVolume& volume)
{
    if (paintings.empty()) {
        return;
    }
    Domain::FacetsAnnotation& facets = volume.mm_segmentation_facets;
    const size_t triangle_count      = volume.mesh().its.indices.size();
    size_t damaged_count             = 0;
    facets.reserve(static_cast<int>(triangle_count));
    for (size_t i = 0; i < triangle_count; ++i) {
        std::string painting;
        if (i < paintings.size() && !paintings[i].empty()) {
            if (std::optional<std::string> checked = checked_painting(paintings[i])) {
                painting = std::move(*checked);
            } else {
                ++damaged_count;
            }
        }
        facets.set_triangle_from_string(static_cast<int>(i), painting);
    }
    facets.shrink_to_fit();
    if (damaged_count > 0) {
        SPDLOG_WARN(
            "Damaged painting of {} triangles of \"{}\" was not loaded.",
            damaged_count,
            volume.name
        );
    }
}

} // namespace

ForeignColors::ForeignColors(Algorithms::ZipArchive& archive, const LoadedModel& loaded_model)
{
    read_filaments(archive);
    if (!m_has_filaments && loaded_model.model.has_value()) {
        add_materials(loaded_model.model->resource.base_materials);
        std::map<std::string_view, const CT_BaseMaterials*> sub_model_materials;
        for (const auto& [path, sub_model] : loaded_model.sub_models) {
            sub_model_materials.emplace(path, &sub_model.resource.base_materials);
        }
        for (const auto& [path, materials] : sub_model_materials) {
            add_materials(*materials);
        }
    }
    if (m_colors.size() < 2) {
        m_colors.clear();
    }
}

void ForeignColors::read_filaments(Algorithms::ZipArchive& archive)
{
    const nlohmann::json settings = nlohmann::json::
        parse(read_text_file(archive, "Metadata/project_settings.config"), nullptr, false);
    if (!settings.is_object()) {
        return;
    }
    const auto colors = settings.find("filament_colour");
    if (colors == settings.end() || !colors->is_array()) {
        return;
    }
    m_has_filaments = true;
    for (const nlohmann::json& item : *colors) {
        // A color that cannot be read is black, the filament keeps its number.
        Domain::ColorRGBA color = Domain::ColorRGBA::BLACK();
        if (item.is_string()) {
            Algorithms::Color::decode_color(item.get<std::string>(), color);
        }
        m_colors.push_back(Algorithms::Color::to_rgb(color));
    }

    const std::string model_settings = read_text_file(archive, "Metadata/model_settings.config");
    pugi::xml_document document;
    document.load_buffer(model_settings.data(), model_settings.size());
    for (const pugi::xml_node& object : document.child("config").children("object")) {
        if (const int extruder = extruder_metadata(object); extruder > 0) {
            m_object_extruders[object.attribute("id").as_uint()] = extruder;
        }
        for (const pugi::xml_node& part : object.children("part")) {
            if (const int extruder = extruder_metadata(part); extruder > 0) {
                m_part_extruders[part.attribute("id").as_uint()] = extruder;
            }
        }
    }
}

void ForeignColors::add_materials(const CT_BaseMaterials& materials)
{
    for (const CT_BaseMaterial& group : materials) {
        for (const CT_Base& material : group.base) {
            if (m_colors.size() == MAX_COLORS) {
                return;
            }
            const auto [it, inserted] = m_extruder_of_material_color.try_emplace(
                packed_rgb(material.display_color),
                static_cast<int>(m_colors.size() + 1)
            );
            if (inserted) {
                const auto& [r, g, b, a] = material.display_color;
                m_colors.emplace_back(r, g, b);
            }
        }
    }
}

int ForeignColors::extruder_of(const ST_ColorValue& color) const
{
    const auto it = m_extruder_of_material_color.find(packed_rgb(color));
    if (it != m_extruder_of_material_color.end()) {
        return it->second;
    }
    // Only a file with more than MAX_COLORS colors gets here.
    const auto distance = [&color](const Domain::ColorRGB& other)
    {
        const int r = color[0] - other.r_uchar();
        const int g = color[1] - other.g_uchar();
        const int b = color[2] - other.b_uchar();
        return r * r + g * g + b * b;
    };
    return static_cast<int>(std::ranges::min_element(m_colors, {}, distance) - m_colors.begin())
        + 1;
}

void ForeignColors::
    apply(const CT_Object& object, const CT_BaseMaterials& materials, ModelVolume& volume) const
{
    if (m_colors.empty()) {
        return;
    }
    if (!m_has_filaments) {
        apply_materials(object, materials, volume);
        return;
    }
    apply_painting(object.mesh.paint_colors, volume);
    if (const auto it = m_part_extruders.find(object.id); it != m_part_extruders.end()) {
        set_extruder(volume, it->second);
    }
}

void ForeignColors::apply_materials(
    const CT_Object& object,
    const CT_BaseMaterials& materials,
    ModelVolume& volume
) const
{
    std::unordered_map<ST_ResourceID, const CT_BaseMaterial*> groups;
    for (const CT_BaseMaterial& group : materials) {
        groups.emplace(group.id, &group);
    }

    // Extruder of every triangle, 0 for a triangle without a color.
    std::vector<int> extruders(volume.mesh().its.indices.size(), 0);
    std::map<int, size_t> triangle_counts;
    for (size_t i = 0; i < extruders.size(); ++i) {
        ST_ResourceID group_id = object.pid;
        size_t index           = object.pindex;
        if (i < object.mesh.triangle_props.size()) {
            const format_3MF::CT_TriangleProps& props = object.mesh.triangle_props[i];
            // The group of the object is used when the triangle has only the index.
            if (props.p1 >= 0) {
                group_id = props.pid != 0 ? props.pid : object.pid;
                index    = static_cast<size_t>(props.p1);
            }
        }
        const auto group = groups.find(group_id);
        if (group != groups.end() && index < group->second->base.size()) {
            extruders[i] = extruder_of(group->second->base[index].display_color);
            ++triangle_counts[extruders[i]];
        }
    }
    if (triangle_counts.empty()) {
        return;
    }

    // The extruder of the volume prints the most triangles, the other ones are painted.
    const int main_extruder =
        std::ranges::max_element(triangle_counts, {}, &std::pair<const int, size_t>::second)->first;
    set_extruder(volume, main_extruder);
    if (triangle_counts.size() == 1) {
        return;
    }
    Algorithms::TriangleSelector selector(volume.mesh());
    for (size_t i = 0; i < extruders.size(); ++i) {
        if (extruders[i] != 0 && extruders[i] != main_extruder) {
            selector.set_facet(static_cast<int>(i), static_cast<TriangleStateType>(extruders[i]));
        }
    }
    volume.mm_segmentation_facets.set_data(selector.serialize());
}

void ForeignColors::apply_to_objects(const BuildMap& build) const
{
    if (m_colors.empty() || !m_has_filaments) {
        return;
    }
    for (const auto& [path_id, objects] : build) {
        const auto it      = m_object_extruders.find(path_id.id);
        const int extruder = it != m_object_extruders.end() ? it->second : 1;
        for (ModelObject* object : objects) {
            for (ModelVolume* volume : object->volumes) {
                if (!own_extruder(*volume).has_value()) {
                    set_extruder(*volume, extruder);
                }
            }
        }
    }
}

std::vector<Loaded3MF::FileColor> ForeignColors::palette(const Domain::Model& model) const
{
    if (m_colors.empty()) {
        return {};
    }
    std::vector<Loaded3MF::FileColor> result;
    for (const Domain::ColorRGB& color : m_colors) {
        result.push_back({color, false});
    }
    const auto set_used = [&result](size_t extruder)
    {
        if (extruder == 0) {
            return;
        }
        if (extruder > result.size()) {
            // The file uses more filaments than it has colors for.
            result.resize(extruder, {Domain::ColorRGB::GRAY(), false});
        }
        result[extruder - 1].used = true;
    };
    for (const ModelObject* object : model.objects) {
        for (const ModelVolume* volume : object->volumes) {
            set_used(static_cast<size_t>(own_extruder(*volume).value_or(0)));
            const std::vector<bool>& states = volume->mm_segmentation_facets.get_data().used_states;
            for (size_t state = 1; state < states.size(); ++state) {
                if (states[state]) {
                    set_used(state);
                }
            }
        }
    }
    return std::ranges::any_of(result, &Loaded3MF::FileColor::used) ?
        result :
        std::vector<Loaded3MF::FileColor>{};
}

} // namespace Slic3r::Biz::Format
