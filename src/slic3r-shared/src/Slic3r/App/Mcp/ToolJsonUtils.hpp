#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>
#include <tl/expected.hpp>

#include "Slic3r/Biz/IUndoProvider.hpp"
#include "Slic3r/Domain/BoundingBox.hpp"
#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/Domain/FacetsAnnotation.hpp"
#include "Slic3r/Domain/Forward.hpp"
#include "Slic3r/Domain/Point.hpp"
#include "Slic3r/Domain/TriangleSelector.hpp"

namespace Slic3r::App::Mcp {

/**
 * @brief Lists the member name of each item of a table in the order of the table.
 */
template <typename NamedItems>
std::vector<std::string> collect_item_names(const NamedItems& named_items)
{
    std::vector<std::string> names;
    for (const typename NamedItems::value_type& named_item : named_items) {
        names.emplace_back(named_item.name);
    }

    return names;
}

nlohmann::json vector_to_json(const Domain::Vec3d& vector);

/**
 * @brief Reads a vector from an argument that passed the validation as an array of three numbers.
 */
Domain::Vec3d vector_from_json(const nlohmann::json& array);

nlohmann::json bounding_box_to_json(const Domain::BoundingBox3d& bounding_box);

/**
 * @brief Writes the value of a config item in the form that the project files use.
 */
nlohmann::json config_value_to_json(const Domain::ConfigItem& item);

/**
 * @brief Reads a new value of an option and checks its type, limits and list length, because the
 * interactors take any value and a wrong one ends the application when the project is sliced.
 *
 * @param scratch_box A new box of the kind that the value is going to be written to.
 * @return The value with the type of the option, or a message for the client.
 */
tl::expected<Domain::ConfigValue, std::string> read_new_option_value(
    Domain::ConfigBox scratch_box,
    const Domain::ConfigItemDef& definition,
    const Domain::ConfigValue& current_value,
    const nlohmann::json& value
);

/**
 * @brief Writes the items of a box and the overrides that are turned on in it.
 */
nlohmann::json config_box_to_json(const Domain::ConfigBox& box);

/**
 * @brief Lists the height ranges of an object with their heights and settings.
 */
nlohmann::json height_ranges_to_json(const Domain::ModelObject& object);

/**
 * @brief A kind of painting with the name that the tools use for it.
 */
struct PaintingKind
{
    std::string_view name;
    Domain::FacetsAnnotationKind kind;
    /// The step of the undo history that a painting gizmo takes for a stroke of this kind.
    Biz::UndoSnapshotType snapshot_type;
};

std::vector<std::string> painting_kind_names();

/**
 * @brief Finds a kind by its name. Nothing for an unknown name.
 */
std::optional<PaintingKind> find_painting_kind(std::string_view name);

const PaintingKind& painting_kind_of(Domain::FacetsAnnotationKind kind);

/**
 * @brief Writes a state of a painted triangle for a client as the name of the state, or for multi
 * material painting as the number of the extruder.
 */
nlohmann::json painting_state_to_json(
    Domain::FacetsAnnotationKind kind,
    Domain::TriangleSelector::TriangleStateType state
);

/**
 * @brief Lists for each kind the states that a volume is painted with. Empty without painting.
 * It reads only the flags stored with the painting, so it is cheap for any mesh.
 */
nlohmann::json painted_states_to_json(const Domain::ModelVolume& volume);

/**
 * @brief Lists the names of the volume types that add_volume takes and get_objects reports.
 */
std::vector<std::string> volume_type_names();

/**
 * @brief Finds the volume type by its name, which passed the validation against the names.
 */
Domain::ModelVolumeType volume_type_from_name(std::string_view name);

std::string_view volume_type_name(Domain::ModelVolumeType type);

} // namespace Slic3r::App::Mcp
