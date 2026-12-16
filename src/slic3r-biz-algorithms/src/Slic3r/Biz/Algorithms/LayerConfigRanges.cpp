#include "Slic3r/Biz/Algorithms/LayerConfigRanges.hpp"

#include <algorithm>
#include <cmath>

#include "Slic3r/Domain/Constants.hpp"

namespace Slic3r::Biz::Algorithms::LayerConfigRanges {

using Domain::EPSILON;

Domain::LayerConfigRanges::const_iterator
find_range(const Domain::LayerConfigRanges& ranges, const Domain::LayerHeightRange& range)
{
    return std::ranges::find_if(
        ranges,
        [&range](const Domain::LayerConfigRanges::value_type& other_range)
        {
            return std::abs(other_range.first.first - range.first) < EPSILON
                && std::abs(other_range.first.second - range.second) < EPSILON;
        }
    );
}

std::optional<RangeError> find_range_error(
    const Domain::LayerConfigRanges& ranges,
    const Domain::LayerHeightRange& range,
    const double object_height,
    const std::optional<Domain::LayerHeightRange>& replaced_range
)
{
    const double range_bottom = range.first;
    const double range_top    = range.second;
    if (!std::isfinite(range_bottom) || !std::isfinite(range_top)) {
        return RangeError::NotFinite;
    }

    if (range_bottom < 0.) {
        return RangeError::BelowZero;
    }

    if (range_top > object_height + EPSILON) {
        return RangeError::AboveObject;
    }

    if (range_top - range_bottom < Domain::MIN_LAYER_HEIGHT) {
        return RangeError::TooThin;
    }

    // Two ranges that only touch do not overlap.
    const bool overlaps_another_range = std::ranges::any_of(
        ranges,
        [range_bottom,
         range_top,
         &replaced_range](const Domain::LayerConfigRanges::value_type& other_range)
        {
            return replaced_range != other_range.first
                && range_bottom < other_range.first.second - EPSILON
                && other_range.first.first < range_top - EPSILON;
        }
    );
    return overlaps_another_range ? std::optional<RangeError>(RangeError::Overlaps) : std::nullopt;
}

bool change_range_heights(
    Domain::LayerConfigRanges& ranges,
    const Domain::LayerHeightRange& current_range,
    const Domain::LayerHeightRange& new_range
)
{
    const Domain::LayerConfigRanges::iterator current_range_position = ranges.find(current_range);
    if (current_range_position == ranges.end()) {
        return false;
    }

    if (new_range == current_range) {
        return true;
    }

    if (ranges.contains(new_range)) {
        return false;
    }

    // The two heights are the key of the map, so the settings move under a new key.
    Domain::LayerConfigRanges::node_type range_node = ranges.extract(current_range_position);
    range_node.key()                                = new_range;
    ranges.insert(std::move(range_node));
    return true;
}

} // namespace Slic3r::Biz::Algorithms::LayerConfigRanges
