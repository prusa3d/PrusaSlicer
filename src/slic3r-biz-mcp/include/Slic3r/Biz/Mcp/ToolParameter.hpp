#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <tl/expected.hpp>

namespace Slic3r::Biz::Mcp {

enum class ToolValueType
{
    Boolean,
    Integer,
    Number,
    String,
    Array,
    /// An object with any members. The tool that declares it checks the members itself.
    Object
};

/**
 * @brief Describes the values that an argument or an array element accepts.
 */
struct ToolValueSchema
{
    ToolValueType type{ToolValueType::String};
    std::optional<double> minimum;
    std::optional<double> maximum;
    /// Not empty for a string that is limited to these values.
    std::vector<std::string> allowed_values;
    /// Used by an array only, like the item counts that follow.
    std::shared_ptr<const ToolValueSchema> element_schema;
    std::optional<std::size_t> minimum_item_count;
    std::optional<std::size_t> maximum_item_count;
};

ToolValueSchema boolean_value();
ToolValueSchema integer_value(
    std::optional<double> minimum = std::nullopt,
    std::optional<double> maximum = std::nullopt
);
ToolValueSchema number_value(
    std::optional<double> minimum = std::nullopt,
    std::optional<double> maximum = std::nullopt
);
ToolValueSchema string_value();
ToolValueSchema enumeration_value(std::vector<std::string> allowed_values);
ToolValueSchema array_value(
    ToolValueSchema element_schema,
    std::optional<std::size_t> minimum_item_count = std::nullopt,
    std::optional<std::size_t> maximum_item_count = std::nullopt
);
ToolValueSchema object_value();

/**
 * @brief Declares one argument of a tool. The JSON schema and the validation are both made from it.
 */
struct ToolParameter
{
    std::string name;
    std::string description;
    ToolValueSchema value_schema;
    bool required{false};
    /// Used when the argument is missing. Null means that there is no default value.
    nlohmann::json default_value;
};

using ToolParameters = std::vector<ToolParameter>;

/**
 * @brief Builds the JSON schema of the tool arguments.
 */
nlohmann::json build_input_schema(const ToolParameters& parameters);

/**
 * @brief Checks the arguments against the parameters and fills in the default values.
 *
 * @return The arguments for the tool handler or a message for the client.
 */
tl::expected<nlohmann::json, std::string>
validate_arguments(const ToolParameters& parameters, const nlohmann::json& arguments);

} // namespace Slic3r::Biz::Mcp
