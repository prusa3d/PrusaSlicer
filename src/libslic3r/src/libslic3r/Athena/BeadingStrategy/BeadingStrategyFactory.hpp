///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2022 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_BEADING_STRATEGY_FACTORY_HPP
#define SLIC3R_ATHENA_BEADING_STRATEGY_FACTORY_HPP

#include <cmath>

#include "BeadingStrategy.hpp"
#include "libslic3r/Point.hpp"

namespace Slic3r::Athena {

class BeadingStrategyFactory
{
public:
    static BeadingStrategyPtr makeStrategy(
        coord_t ext_perimeter_spacing                = scaled<coord_t>(0.0005),
        coord_t ext_perimeter_width                  = scaled<coord_t>(0.0005),
        coord_t perimeter_spacing                    = scaled<coord_t>(0.0005),
        coord_t perimeter_width                      = scaled<coord_t>(0.0005),
        coord_t preferred_transition_length          = scaled<coord_t>(0.0004),
        float   transitioning_angle                  = static_cast<float>(M_PI / 4.0),
        bool    print_thin_walls                     = false,
        coord_t min_bead_width                       = 0,
        coord_t min_feature_size                     = 0,
        double  wall_split_middle_threshold          = 0.5,
        double  wall_add_middle_threshold            = 0.5,
        coord_t max_bead_count                       = 0,
        coord_t outer_wall_offset                    = 0,
        int     inward_distributed_center_wall_count = 2,
        coord_t ext_to_first_internal_spacing        = 0,
        coord_t innermost_spacing                    = 0,
        coord_t actual_bead_count                    = 0,
        int     layer_id                             = -1,
        coord_t thin_wall_snap_precision             = 10000,
        coord_t nozzle_diameter                      = 0,
        coord_t max_bead_width_external              = 0,
        double  debug_print_z                        = 0.0);
};

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_BEADING_STRATEGY_FACTORY_HPP
