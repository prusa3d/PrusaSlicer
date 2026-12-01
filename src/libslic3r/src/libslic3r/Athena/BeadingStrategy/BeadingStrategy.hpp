///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2022 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_BEADING_STRATEGY_HPP
#define SLIC3R_ATHENA_BEADING_STRATEGY_HPP

#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "libslic3r/libslic3r.h"

namespace Slic3r::Athena {

template<typename T>
constexpr T pi_div(const T div)
{
    return static_cast<T>(M_PI) / div;
}

/*!
 * Mostly virtual base class.
 *
 * Strategy for covering a given (constant) horizontal model thickness with a number of beads.
 * In Athena, outer and internal perimeter bead widths remain fixed to their configured extrusion widths,
 * while centerline placement respects independent overlap spacing and center gap absorption.
 */
class BeadingStrategy
{
public:
    struct Beading
    {
        coord_t              total_thickness;
        std::vector<coord_t> bead_widths;        //! The line width of each bead from the outer inset inward
        std::vector<coord_t> toolpath_locations; //! The distance of the toolpath location of each bead from the outline
        coord_t              left_over;          //! The distance not covered by any bead; gap area.
        bool                 preserve_innermost_position = false;
    };

    BeadingStrategy(coord_t bead_spacing,
                    coord_t extrusion_width,
                    double  wall_split_middle_threshold,
                    double  wall_add_middle_threshold,
                    coord_t default_transition_length,
                    float   transitioning_angle = pi_div(3));

    BeadingStrategy(const BeadingStrategy &other);

    virtual ~BeadingStrategy() = default;

    virtual Beading compute(coord_t thickness, coord_t bead_count) const = 0;

    virtual coord_t getOptimalThickness(coord_t bead_count) const;
    virtual coord_t getTransitionThickness(coord_t lower_bead_count) const;
    virtual coord_t getOptimalBeadCount(coord_t thickness) const = 0;
    virtual coord_t getTransitioningLength(coord_t lower_bead_count) const;
    virtual float   getTransitionAnchorPos(coord_t lower_bead_count) const;
    virtual std::vector<coord_t> getNonlinearThicknesses(coord_t lower_bead_count) const;
    virtual std::string          toString() const;

    double  getSplitMiddleThreshold() const;
    double  getAddMiddleThreshold() const;
    double  getTransitioningAngle() const;

    coord_t getBeadSpacing() const { return bead_spacing; }
    coord_t getExtrusionWidth() const { return extrusion_width; }

protected:
    std::string name;
    coord_t     bead_spacing;    //! Spacing between bead centerlines (controls path placement)
    coord_t     extrusion_width; //! Actual extrusion width (controls material output)
    double      wall_split_middle_threshold;
    double      wall_add_middle_threshold;
    coord_t     default_transition_length;
    double      transitioning_angle;
};

using BeadingStrategyPtr = std::unique_ptr<BeadingStrategy>;

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_BEADING_STRATEGY_HPP
