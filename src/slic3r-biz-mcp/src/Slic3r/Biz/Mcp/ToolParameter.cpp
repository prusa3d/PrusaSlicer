#include "Slic3r/Biz/Mcp/ToolParameter.hpp"

#include <algorithm>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include "TextUtils.hpp"

namespace Slic3r::Biz::Mcp {

namespace {

std::string_view json_type_name(const ToolValueType type)
{
    switch (type) {
    case ToolValueType::Boolean:
        return "boolean";
    case ToolValueType::Integer:
        return "integer";
    case ToolValueType::Number:
        return "number";
    case ToolValueType::String:
        return "string";
    case ToolValueType::Array:
        return "array";
    case ToolValueType::Object:
        return "object";
    }

    return "string";
}

bool has_value_type(const nlohmann::json& value, const ToolValueType type)
{
    switch (type) {
    case ToolValueType::Boolean:
        return value.is_boolean();
    case ToolValueType::Integer:
        return value.is_number_integer();
    case ToolValueType::Number:
        return value.is_number();
    case ToolValueType::String:
        return value.is_string();
    case ToolValueType::Array:
        return value.is_array();
    case ToolValueType::Object:
        return value.is_object();
    }

    return false;
}

nlohmann::json build_value_schema(const ToolValueSchema& value_schema)
{
    nlohmann::json schema = nlohmann::json::object();
    schema["type"]        = json_type_name(value_schema.type);
    if (value_schema.minimum.has_value()) {
        schema["minimum"] = *value_schema.minimum;
    }

    if (value_schema.maximum.has_value()) {
        schema["maximum"] = *value_schema.maximum;
    }

    if (!value_schema.allowed_values.empty()) {
        schema["enum"] = value_schema.allowed_values;
    }

    if (value_schema.element_schema != nullptr) {
        schema["items"] = build_value_schema(*value_schema.element_schema);
    }

    if (value_schema.minimum_item_count.has_value()) {
        schema["minItems"] = *value_schema.minimum_item_count;
    }

    if (value_schema.maximum_item_count.has_value()) {
        schema["maxItems"] = *value_schema.maximum_item_count;
    }

    return schema;
}

/**
 * @brief Finds what is wrong with a value.
 *
 * @param value_name Name of the argument or of the array element, used in the message.
 */
std::optional<std::string> find_value_error(
    const std::string& value_name,
    const ToolValueSchema& value_schema,
    const nlohmann::json& value
)
{
    if (!has_value_type(value, value_schema.type)) {
        return fmt::format(
            "Argument '{}' must be of type {}.",
            value_name,
            json_type_name(value_schema.type)
        );
    }

    if (value.is_number()) {
        const double number = value.get<double>();
        if (value_schema.minimum.has_value() && number < *value_schema.minimum) {
            return fmt::
                format("Argument '{}' must be at least {}.", value_name, *value_schema.minimum);
        }

        if (value_schema.maximum.has_value() && number > *value_schema.maximum) {
            return fmt::
                format("Argument '{}' must be at most {}.", value_name, *value_schema.maximum);
        }
    }

    if (value.is_string()
        && !value_schema.allowed_values.empty()
        && std::ranges::find(value_schema.allowed_values, value.get_ref<const std::string&>())
            == value_schema.allowed_values.end())
    {
        return fmt::format(
            "Argument '{}' must be one of {}.",
            value_name,
            fmt::join(value_schema.allowed_values, ", ")
        );
    }

    if (value.is_array()) {
        if (value_schema.minimum_item_count.has_value()
            && value.size() < *value_schema.minimum_item_count)
        {
            return fmt::format(
                "Argument '{}' must have at least {} items.",
                value_name,
                *value_schema.minimum_item_count
            );
        }

        if (value_schema.maximum_item_count.has_value()
            && value.size() > *value_schema.maximum_item_count)
        {
            return fmt::format(
                "Argument '{}' must have at most {} items.",
                value_name,
                *value_schema.maximum_item_count
            );
        }

        if (value_schema.element_schema != nullptr) {
            for (std::size_t item_index = 0; item_index < value.size(); ++item_index) {
                std::optional<std::string> item_error = find_value_error(
                    fmt::format("{}[{}]", value_name, item_index),
                    *value_schema.element_schema,
                    value[item_index]
                );
                if (item_error.has_value()) {
                    return item_error;
                }
            }
        }
    }

    return std::nullopt;
}

} // namespace

ToolValueSchema boolean_value()
{
    return ToolValueSchema{.type = ToolValueType::Boolean};
}

ToolValueSchema
integer_value(const std::optional<double> minimum, const std::optional<double> maximum)
{
    return ToolValueSchema{.type = ToolValueType::Integer, .minimum = minimum, .maximum = maximum};
}

ToolValueSchema
number_value(const std::optional<double> minimum, const std::optional<double> maximum)
{
    return ToolValueSchema{.type = ToolValueType::Number, .minimum = minimum, .maximum = maximum};
}

ToolValueSchema string_value()
{
    return ToolValueSchema{.type = ToolValueType::String};
}

ToolValueSchema enumeration_value(std::vector<std::string> allowed_values)
{
    return ToolValueSchema{
        .type           = ToolValueType::String,
        .allowed_values = std::move(allowed_values)
    };
}

ToolValueSchema array_value(
    ToolValueSchema element_schema,
    const std::optional<std::size_t> minimum_item_count,
    const std::optional<std::size_t> maximum_item_count
)
{
    return ToolValueSchema{
        .type               = ToolValueType::Array,
        .element_schema     = std::make_shared<const ToolValueSchema>(std::move(element_schema)),
        .minimum_item_count = minimum_item_count,
        .maximum_item_count = maximum_item_count,
    };
}

ToolValueSchema object_value()
{
    return ToolValueSchema{.type = ToolValueType::Object};
}

nlohmann::json build_input_schema(const ToolParameters& parameters)
{
    nlohmann::json properties     = nlohmann::json::object();
    nlohmann::json required_names = nlohmann::json::array();

    for (const ToolParameter& parameter : parameters) {
        nlohmann::json property = build_value_schema(parameter.value_schema);
        property["description"] = parameter.description;
        if (!parameter.default_value.is_null()) {
            property["default"] = parameter.default_value;
        }

        properties[parameter.name] = std::move(property);
        if (parameter.required) {
            required_names.push_back(parameter.name);
        }
    }

    nlohmann::json schema{{"type", "object"}, {"additionalProperties", false}};
    if (!properties.empty()) {
        schema["properties"] = std::move(properties);
    }

    if (!required_names.empty()) {
        schema["required"] = std::move(required_names);
    }

    return schema;
}

tl::expected<nlohmann::json, std::string>
validate_arguments(const ToolParameters& parameters, const nlohmann::json& arguments)
{
    for (const auto& [argument_name, argument_value] : arguments.items()) {
        const bool is_declared = std::ranges::any_of(
            parameters,
            [&argument_name](const ToolParameter& parameter)
            { return parameter.name == argument_name; }
        );
        if (!is_declared) {
            return tl::unexpected(
                fmt::format("Unknown argument '{}'.", shorten_echoed_text(argument_name))
            );
        }
    }

    nlohmann::json validated_arguments = nlohmann::json::object();
    for (const ToolParameter& parameter : parameters) {
        const nlohmann::json::const_iterator argument_iterator = arguments.find(parameter.name);
        if (argument_iterator == arguments.end()) {
            if (parameter.required) {
                return tl::unexpected(
                    fmt::format("Missing required argument '{}'.", parameter.name)
                );
            }

            if (!parameter.default_value.is_null()) {
                validated_arguments[parameter.name] = parameter.default_value;
            }

            continue;
        }

        if (std::optional<std::string> value_error =
                find_value_error(parameter.name, parameter.value_schema, *argument_iterator))
        {
            return tl::unexpected(std::move(*value_error));
        }

        validated_arguments[parameter.name] = *argument_iterator;
    }

    return validated_arguments;
}

} // namespace Slic3r::Biz::Mcp
