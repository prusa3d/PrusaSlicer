///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_CENTER_ABSORB_BEADING_STRATEGY_HPP
#define SLIC3R_ATHENA_CENTER_ABSORB_BEADING_STRATEGY_HPP

#include <string>
#include <vector>

#include "BeadingStrategy.hpp"

namespace Slic3r::Athena {

class CenterAbsorbBeadingStrategy : public BeadingStrategy
{
public:
    CenterAbsorbBeadingStrategy(BeadingStrategyPtr parent, coord_t ext_perimeter_width, coord_t ext_perimeter_spacing);

    ~CenterAbsorbBeadingStrategy() override = default;

    Beading              compute(coord_t thickness, coord_t bead_count) const override;
    coord_t              getOptimalBeadCount(coord_t thickness) const override;
    coord_t              getTransitionThickness(coord_t lower_bead_count) const override;
    coord_t              getOptimalThickness(coord_t bead_count) const override;
    coord_t              getTransitioningLength(coord_t lower_bead_count) const override;
    float                getTransitionAnchorPos(coord_t lower_bead_count) const override;
    std::vector<coord_t> getNonlinearThicknesses(coord_t lower_bead_count) const override;
    std::string          toString() const override;

    void set_debug_context(double print_z, int layer_id)
    {
        debug_print_z  = print_z;
        debug_layer_id = layer_id;
    }

protected:
    void absorb(Beading &beading) const;

    BeadingStrategyPtr parent;
    coord_t            ext_perimeter_width;
    coord_t            ext_perimeter_spacing;
    double             debug_print_z  = 0.0;
    int                debug_layer_id = -1;
};

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_CENTER_ABSORB_BEADING_STRATEGY_HPP
