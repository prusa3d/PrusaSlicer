///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2022 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_REDISTRIBUTE_BEADING_STRATEGY_HPP
#define SLIC3R_ATHENA_REDISTRIBUTE_BEADING_STRATEGY_HPP

#include <string>

#include "BeadingStrategy.hpp"

namespace Slic3r::Athena {

class RedistributeBeadingStrategy : public BeadingStrategy
{
public:
    RedistributeBeadingStrategy(coord_t            ext_perimeter_spacing,
                                coord_t            ext_perimeter_width,
                                BeadingStrategyPtr parent,
                                int                layer_id = -1);

    RedistributeBeadingStrategy(coord_t            ext_perimeter_spacing,
                                coord_t            ext_perimeter_width,
                                coord_t            ext_to_first_internal_spacing,
                                BeadingStrategyPtr parent,
                                int                layer_id = -1);

    RedistributeBeadingStrategy(coord_t            ext_perimeter_spacing,
                                coord_t            ext_perimeter_width,
                                coord_t            ext_to_first_internal_spacing,
                                coord_t            innermost_spacing,
                                coord_t            max_bead_count,
                                BeadingStrategyPtr parent,
                                int                layer_id = -1);

    ~RedistributeBeadingStrategy() override = default;

    Beading compute(coord_t thickness, coord_t bead_count) const override;

    coord_t     getOptimalThickness(coord_t bead_count) const override;
    coord_t     getTransitionThickness(coord_t lower_bead_count) const override;
    coord_t     getOptimalBeadCount(coord_t thickness) const override;
    coord_t     getTransitioningLength(coord_t lower_bead_count) const override;
    float       getTransitionAnchorPos(coord_t lower_bead_count) const override;
    std::string toString() const override;

    void set_nozzle_diameter(coord_t diameter) { nozzle_diameter = diameter; }

protected:
    coord_t singleBeadUpperBoundary() const;

    BeadingStrategyPtr parent;
    coord_t            ext_perimeter_spacing;
    coord_t            ext_perimeter_width;
    coord_t            ext_to_first_internal_spacing;
    coord_t            innermost_spacing;
    coord_t            max_bead_count;
    int                debug_layer_id;
    coord_t            nozzle_diameter = 0;
};

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_REDISTRIBUTE_BEADING_STRATEGY_HPP
