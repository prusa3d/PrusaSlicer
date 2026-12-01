///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2022 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#include "BeadingStrategyFactory.hpp"

#include <Slic3r/Log.hpp>
#include <memory>
#include <utility>

#include "BeadingStrategy.hpp"
#include "CenterAbsorbBeadingStrategy.hpp"
#include "DistributedBeadingStrategy.hpp"
#include "LimitedBeadingStrategy.hpp"
#include "RedistributeBeadingStrategy.hpp"
#include "SplitPromotionBeadingStrategy.hpp"
#include "WideningBeadingStrategy.hpp"

namespace Slic3r::Athena {

BeadingStrategyPtr BeadingStrategyFactory::makeStrategy(
    const coord_t ext_perimeter_spacing,
    const coord_t ext_perimeter_width,
    const coord_t perimeter_spacing,
    const coord_t perimeter_width,
    const coord_t preferred_transition_length,
    const float   transitioning_angle,
    const bool    print_thin_walls,
    const coord_t min_bead_width,
    const coord_t min_feature_size,
    const double  wall_split_middle_threshold,
    const double  wall_add_middle_threshold,
    const coord_t max_bead_count,
    const coord_t /*outer_wall_offset*/,
    const int     inward_distributed_center_wall_count,
    const coord_t ext_to_first_internal_spacing,
    const coord_t innermost_spacing,
    const coord_t actual_bead_count,
    const int     layer_id,
    const coord_t thin_wall_snap_precision,
    const coord_t nozzle_diameter,
    const coord_t max_bead_width_external,
    const double  debug_print_z)
{
    const coord_t use_spacing = max_bead_count <= 1 ? ext_perimeter_spacing : perimeter_spacing;
    const coord_t use_width   = max_bead_count <= 1 ? ext_perimeter_width : perimeter_width;
    BeadingStrategyPtr ret = std::make_unique<DistributedBeadingStrategy>(
        use_spacing, use_width, preferred_transition_length, transitioning_angle,
        wall_split_middle_threshold, wall_add_middle_threshold, inward_distributed_center_wall_count);

    std::unique_ptr<RedistributeBeadingStrategy> redistribute;
    if (innermost_spacing > 0) {
        SPDLOG_TRACE("Athena Redistribute: ext_spacing={}, ext_width={}, ext_to_first={}, innermost={}, actual={}",
                     ext_perimeter_spacing, ext_perimeter_width, ext_to_first_internal_spacing, innermost_spacing, actual_bead_count);
        redistribute = std::make_unique<RedistributeBeadingStrategy>(
            ext_perimeter_spacing, ext_perimeter_width, ext_to_first_internal_spacing,
            innermost_spacing, actual_bead_count, std::move(ret), layer_id);
    } else if (ext_to_first_internal_spacing > 0) {
        SPDLOG_TRACE("Athena Redistribute: ext_spacing={}, ext_width={}, ext_to_first={}",
                     ext_perimeter_spacing, ext_perimeter_width, ext_to_first_internal_spacing);
        redistribute = std::make_unique<RedistributeBeadingStrategy>(
            ext_perimeter_spacing, ext_perimeter_width, ext_to_first_internal_spacing, std::move(ret), layer_id);
    } else {
        SPDLOG_TRACE("Athena Redistribute: ext_spacing={}, ext_width={}", ext_perimeter_spacing, ext_perimeter_width);
        redistribute = std::make_unique<RedistributeBeadingStrategy>(
            ext_perimeter_spacing, ext_perimeter_width, std::move(ret), layer_id);
    }
    redistribute->set_nozzle_diameter(nozzle_diameter);
    ret = std::move(redistribute);

    if (print_thin_walls) {
        SPDLOG_TRACE("Athena Widening: min_input={}, min_output={}", min_feature_size, min_bead_width);
        ret = std::make_unique<WideningBeadingStrategy>(
            std::move(ret), min_feature_size, min_bead_width,
            thin_wall_snap_precision, ext_perimeter_width, ext_perimeter_spacing);
    }

    {
        const coord_t split_ext_width    = (ext_perimeter_width > 0) ? ext_perimeter_width : ext_perimeter_spacing;
        const coord_t split_pair_spacing = (ext_to_first_internal_spacing > 0) ? ext_to_first_internal_spacing : ext_perimeter_spacing;
        auto split_promotion = std::make_unique<SplitPromotionBeadingStrategy>(
            std::move(ret), split_ext_width, ext_perimeter_spacing, split_pair_spacing, max_bead_width_external);
        split_promotion->set_debug_context(debug_print_z, layer_id);
        ret = std::move(split_promotion);
    }

    SPDLOG_TRACE("Athena Limited: max_bead_count={}", max_bead_count);
    ret = std::make_unique<LimitedBeadingStrategy>(max_bead_count, std::move(ret), layer_id);

    {
        const coord_t absorb_ext_width = (ext_perimeter_width > 0) ? ext_perimeter_width : ext_perimeter_spacing;
        auto absorb = std::make_unique<CenterAbsorbBeadingStrategy>(
            std::move(ret), absorb_ext_width, ext_perimeter_spacing);
        absorb->set_debug_context(debug_print_z, layer_id);
        ret = std::move(absorb);
    }
    return ret;
}

} // namespace Slic3r::Athena
