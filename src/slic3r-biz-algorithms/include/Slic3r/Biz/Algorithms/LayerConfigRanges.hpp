#pragma once

#include <optional>

#include "Slic3r/Domain/LayerHeightProfile.hpp"

/**
 * @brief Rules for the height ranges of an object, which the object stores in a map from the two
 * heights of a range to its settings.
 */
namespace Slic3r::Biz::Algorithms::LayerConfigRanges {

/**
 * @brief Why a range can not be added to the ranges of an object.
 */
enum class RangeError
{
    /// A height is not a finite number.
    NotFinite,
    /// The range starts below the bottom of the object.
    BelowZero,
    /// The range ends above the top of the object.
    AboveObject,
    /// The range is thinner than the thinnest layer.
    TooThin,
    /// The range overlaps another range.
    Overlaps
};

/**
 * @brief Finds a range by its two heights, which may differ by a rounding error.
 *
 * @return The end of the ranges when there is no such range.
 */
Domain::LayerConfigRanges::const_iterator
find_range(const Domain::LayerConfigRanges& ranges, const Domain::LayerHeightRange& range);

/**
 * @brief Finds why a new range can not be added to the ranges of an object. A range must lie
 * within the object, be at least as thick as the thinnest layer and must not overlap another
 * range, but two ranges may touch.
 *
 * @param object_height The height of the object, which is the upper limit of a range.
 * @param replaced_range A range of the object that the new range takes the place of, so the
 * new range may overlap it. It is given when a range gets new heights.
 */
std::optional<RangeError> find_range_error(
    const Domain::LayerConfigRanges& ranges,
    const Domain::LayerHeightRange& range,
    double object_height,
    const std::optional<Domain::LayerHeightRange>& replaced_range = std::nullopt
);

/**
 * @brief Gives a range new heights and keeps its settings, without the checks of find_range_error.
 *
 * @return False when there is no range with the current heights or when another range has
 * the new heights already. Nothing is changed then.
 */
[[nodiscard]] bool change_range_heights(
    Domain::LayerConfigRanges& ranges,
    const Domain::LayerHeightRange& current_range,
    const Domain::LayerHeightRange& new_range
);

} // namespace Slic3r::Biz::Algorithms::LayerConfigRanges
