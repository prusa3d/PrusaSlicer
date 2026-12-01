///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2022 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_WIDENING_BEADING_STRATEGY_HPP
#define SLIC3R_ATHENA_WIDENING_BEADING_STRATEGY_HPP

#include <string>
#include <vector>

#include "BeadingStrategy.hpp"

namespace Slic3r::Athena {

class WideningBeadingStrategy : public BeadingStrategy
{
public:
    WideningBeadingStrategy(BeadingStrategyPtr parent,
                            coord_t            min_input_width,
                            coord_t            min_output_width,
                            coord_t            thin_wall_snap_precision = 10000,
                            coord_t            ext_perimeter_width      = 0,
                            coord_t            ext_perimeter_spacing    = 0);

    ~WideningBeadingStrategy() override = default;

    Beading              compute(coord_t thickness, coord_t bead_count) const override;
    coord_t              getOptimalThickness(coord_t bead_count) const override;
    coord_t              getTransitionThickness(coord_t lower_bead_count) const override;
    coord_t              getOptimalBeadCount(coord_t thickness) const override;
    coord_t              getTransitioningLength(coord_t lower_bead_count) const override;
    float                getTransitionAnchorPos(coord_t lower_bead_count) const override;
    std::vector<coord_t> getNonlinearThicknesses(coord_t lower_bead_count) const override;
    std::string          toString() const override;

protected:
    BeadingStrategyPtr parent;
    const coord_t      min_input_width;
    const coord_t      min_output_width;
    const coord_t      thin_wall_snap_precision;
    const coord_t      m_ext_perimeter_width;
    const coord_t      m_ext_perimeter_spacing;
};

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_WIDENING_BEADING_STRATEGY_HPP
