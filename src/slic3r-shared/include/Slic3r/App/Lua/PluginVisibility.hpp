#pragma once

#include "Slic3r/App/Lua/Plugin.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include <tl/expected.hpp>

namespace Slic3r::App::Lua {

/// @brief Run of consecutive params: one section, or the params between two sections.
struct PluginParamBlock
{
    /// Index into `PluginMeta::sections`, empty for params outside of sections.
    std::optional<std::size_t> section;
    /// Indices into `PluginMeta::params`.
    std::vector<std::size_t> params;
};

/// @brief What to show of a `PluginParamBlock`.
struct PluginBlockVisibility
{
    bool visible{true};
    /// Whether the block is divided from the visible block above it.
    bool separator{false};
    /// Parallel to `PluginParamBlock::params`. Considers only the condition of the param itself.
    std::vector<bool> params;
};

/// @brief Splits the params into blocks, in the written order. Sections without params are left out.
std::vector<PluginParamBlock> param_blocks(const PluginMeta& meta);

/**
 * @brief Checks that every condition can be evaluated for all possible values.
 * @return error for a condition that refers to an unknown param, calls a function, matches a
 * pattern, uses an operator on wrong types or does not result in a bool
 */
tl::expected<void, std::string> check_conditions(const PluginMeta& meta);

/**
 * @brief Evaluates the conditions of all params and sections.
 * @param blocks result of `param_blocks` for the same `meta`
 * @param values value of every param
 * @return visibility of every block
 */
std::vector<PluginBlockVisibility> evaluate_visibility(
    const PluginMeta& meta,
    const std::vector<PluginParamBlock>& blocks,
    const PluginParamValueMap& values
);

} // namespace Slic3r::App::Lua
