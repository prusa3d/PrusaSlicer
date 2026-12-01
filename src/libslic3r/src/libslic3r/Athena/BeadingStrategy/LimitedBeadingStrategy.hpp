///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2022 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_LIMITED_BEADING_STRATEGY_HPP
#define SLIC3R_ATHENA_LIMITED_BEADING_STRATEGY_HPP

#include <string>

#include "BeadingStrategy.hpp"

namespace Slic3r::Athena {

class LimitedBeadingStrategy : public BeadingStrategy
{
public:
    LimitedBeadingStrategy(coord_t max_bead_count, BeadingStrategyPtr parent, int layer_id = -1);

    ~LimitedBeadingStrategy() override = default;

    Beading     compute(coord_t thickness, coord_t bead_count) const override;
    coord_t     getOptimalThickness(coord_t bead_count) const override;
    coord_t     getTransitionThickness(coord_t lower_bead_count) const override;
    coord_t     getOptimalBeadCount(coord_t thickness) const override;
    std::string toString() const override;
    coord_t     getTransitioningLength(coord_t lower_bead_count) const override;
    float       getTransitionAnchorPos(coord_t lower_bead_count) const override;

protected:
    const coord_t            max_bead_count;
    const BeadingStrategyPtr parent;
    int                      debug_layer_id;
};

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_LIMITED_BEADING_STRATEGY_HPP
