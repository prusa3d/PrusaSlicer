///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2022 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_DISTRIBUTED_BEADING_STRATEGY_HPP
#define SLIC3R_ATHENA_DISTRIBUTED_BEADING_STRATEGY_HPP

#include "BeadingStrategy.hpp"

namespace Slic3r::Athena {

class DistributedBeadingStrategy : public BeadingStrategy
{
protected:
    float one_over_distribution_radius_squared;

public:
    DistributedBeadingStrategy(coord_t perimeter_spacing,
                               coord_t perimeter_width,
                               coord_t default_transition_length,
                               double  transitioning_angle,
                               double  wall_split_middle_threshold,
                               double  wall_add_middle_threshold,
                               int     distribution_radius);

    ~DistributedBeadingStrategy() override = default;

    Beading compute(coord_t thickness, coord_t bead_count) const override;
    coord_t getOptimalBeadCount(coord_t thickness) const override;
    coord_t getTransitionThickness(coord_t lower_bead_count) const override;

private:
    std::vector<float> calc_normalized_weights(coord_t to_be_divided, coord_t bead_count) const;
};

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_DISTRIBUTED_BEADING_STRATEGY_HPP
