///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#include "CenterAbsorbBeadingStrategy.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "libslic3r/Point.hpp"

namespace Slic3r::Athena {

CenterAbsorbBeadingStrategy::CenterAbsorbBeadingStrategy(BeadingStrategyPtr parent,
                                                         const coord_t      ext_perimeter_width,
                                                         const coord_t      ext_perimeter_spacing)
    : BeadingStrategy(*parent)
    , parent(std::move(parent))
    , ext_perimeter_width(ext_perimeter_width)
    , ext_perimeter_spacing(ext_perimeter_spacing)
{
    name = "CenterAbsorbBeadingStrategy";
}

CenterAbsorbBeadingStrategy::Beading CenterAbsorbBeadingStrategy::compute(const coord_t thickness,
                                                                          const coord_t bead_count) const
{
    Beading ret = parent->compute(thickness, bead_count);
    absorb(ret);
    return ret;
}

void CenterAbsorbBeadingStrategy::absorb(Beading &beading) const
{
    if (beading.bead_widths.empty())
        return;

    const coord_t nominal_spacing = bead_spacing;
    const coord_t nominal_width   = extrusion_width;

    if (nominal_spacing <= 0 || nominal_width <= 0) {
        beading.left_over = 0;
        return;
    }

    if (beading.preserve_innermost_position) {
        beading.left_over = 0;
        return;
    }

    if (beading.bead_widths.size() >= 2 && beading.bead_widths.size() % 2 == 0 && beading.left_over != 0) {
        const size_t  mid_idx       = beading.bead_widths.size() / 2;
        const coord_t current_width = beading.bead_widths[mid_idx - 1];

        if (beading.bead_widths[mid_idx - 1] == 0 || beading.bead_widths[mid_idx] == 0) {
            beading.left_over = 0;
            return;
        }

        const double overlap_pct       = double(nominal_width - nominal_spacing) / double(nominal_width);
        const double adjustment_factor = 1.0 / (1.0 - overlap_pct);

        coord_t new_width;
        coord_t centerline_adjustment;
        bool    is_expand;

        if (beading.left_over > 0) {
            is_expand                      = true;
            const coord_t gap_per_bead     = beading.left_over / 2;
            const coord_t additional_width = coord_t(double(gap_per_bead) * adjustment_factor);
            new_width                      = current_width + additional_width;

            const coord_t target_spacing       = coord_t(double(new_width) * (1.0 - overlap_pct));
            const coord_t overlap_distance     = new_width - target_spacing;
            const coord_t gap_to_close_per_bead = gap_per_bead - (overlap_distance / 2);
            centerline_adjustment              = gap_to_close_per_bead / 2;
            if (overlap_pct < 0) {
                new_width             = current_width;
                centerline_adjustment = 0;
            }
        } else {
            is_expand                         = false;
            const coord_t reduction_per_bead  = -beading.left_over / 2;
            const coord_t width_reduction     = coord_t(double(reduction_per_bead) * adjustment_factor);
            new_width                         = current_width - width_reduction;

            const coord_t internal_floor = std::min(nominal_spacing, nominal_width);
            if (beading.bead_widths.size() > 2 && new_width < internal_floor)
                new_width = internal_floor;

            centerline_adjustment = reduction_per_bead / 2;
        }

        const coord_t min_safe_width = nominal_width / 3;
        if (new_width < min_safe_width) {
            beading.left_over = 0;
            return;
        }

        if (mid_idx > 0 && mid_idx < beading.bead_widths.size() && new_width > 0) {
            beading.bead_widths[mid_idx - 1] = new_width;
            beading.bead_widths[mid_idx]     = new_width;

            if (is_expand) {
                beading.toolpath_locations[mid_idx - 1] += centerline_adjustment;
                beading.toolpath_locations[mid_idx]     -= centerline_adjustment;
            } else {
                beading.toolpath_locations[mid_idx - 1] -= centerline_adjustment;
                beading.toolpath_locations[mid_idx]     += centerline_adjustment;
            }
            beading.left_over = 0;
        }
    } else if (beading.bead_widths.size() % 2 == 1) {
        const size_t  center_idx           = beading.bead_widths.size() / 2;
        const coord_t current_center_width = beading.bead_widths[center_idx];

        if (current_center_width == 0 && beading.bead_widths.size() >= 3 && beading.left_over != 0) {
            const size_t  left_idx      = center_idx - 1;
            const size_t  right_idx     = center_idx + 1;
            const coord_t current_width = beading.bead_widths[left_idx];

            if (current_width == 0 || beading.bead_widths[right_idx] == 0) {
                beading.left_over = 0;
                return;
            }

            const double overlap_pct       = double(nominal_width - nominal_spacing) / double(nominal_width);
            const double adjustment_factor = 1.0 / (1.0 - overlap_pct);

            coord_t new_width;
            coord_t centerline_adjustment;
            bool    is_expand;

            if (beading.left_over > 0) {
                is_expand                           = true;
                const coord_t gap_per_bead          = beading.left_over / 2;
                const coord_t additional_width      = coord_t(double(gap_per_bead) * adjustment_factor);
                new_width                           = current_width + additional_width;

                const coord_t target_spacing        = coord_t(double(new_width) * (1.0 - overlap_pct));
                const coord_t overlap_distance      = new_width - target_spacing;
                const coord_t gap_to_close_per_bead = gap_per_bead - (overlap_distance / 2);
                centerline_adjustment               = gap_to_close_per_bead / 2;
                if (overlap_pct < 0) {
                    new_width             = current_width;
                    centerline_adjustment = 0;
                }
            } else {
                is_expand                        = false;
                const coord_t reduction_per_bead = -beading.left_over / 2;
                const coord_t width_reduction    = coord_t(double(reduction_per_bead) * adjustment_factor);
                new_width                        = current_width - width_reduction;
                const coord_t internal_floor     = std::min(nominal_spacing, nominal_width);
                if (new_width < internal_floor)
                    new_width = internal_floor;
                centerline_adjustment = reduction_per_bead / 2;
            }

            const coord_t min_safe_width = nominal_width / 3;
            if (new_width < min_safe_width) {
                beading.left_over = 0;
                return;
            }

            if (new_width > 0) {
                beading.bead_widths[left_idx]  = new_width;
                beading.bead_widths[right_idx] = new_width;

                if (is_expand) {
                    beading.toolpath_locations[left_idx]  += centerline_adjustment;
                    beading.toolpath_locations[right_idx] -= centerline_adjustment;
                } else {
                    beading.toolpath_locations[left_idx]  -= centerline_adjustment;
                    beading.toolpath_locations[right_idx] += centerline_adjustment;
                }
                beading.left_over = 0;
            }
            return;
        }

        const double overlap_pct       = double(nominal_width - nominal_spacing) / double(nominal_width);
        const double adjustment_factor = 1.0 / (1.0 - overlap_pct);
        coord_t      new_center_width;

        if (beading.left_over > 0) {
            const coord_t width_adjustment = coord_t(double(beading.left_over) * adjustment_factor);
            new_center_width               = current_center_width + width_adjustment;
        } else {
            const coord_t width_reduction = coord_t(double(-beading.left_over) * adjustment_factor);
            new_center_width              = current_center_width - width_reduction;
        }

        if (beading.bead_widths.size() == 1 && ext_perimeter_width > 0 && ext_perimeter_spacing > 0) {
            const coord_t actual_wall = beading.total_thickness + (ext_perimeter_width - ext_perimeter_spacing);
            if (new_center_width > actual_wall)
                new_center_width = actual_wall;
        }

        const coord_t min_safe_width = nominal_width / 3;
        if (new_center_width < min_safe_width) {
            beading.left_over = 0;
            return;
        }

        if (new_center_width > 0) {
            beading.bead_widths[center_idx]        = new_center_width;
            beading.toolpath_locations[center_idx] = beading.total_thickness / 2;
            beading.left_over                      = 0;
        }
    }

    {
        const size_t n = beading.bead_widths.size();
        for (size_t i = 0; i < n; ++i) {
            if (n > 1 && beading.total_thickness > 0 && beading.bead_widths[i] > beading.total_thickness)
                beading.bead_widths[i] = beading.total_thickness;
        }
    }
}

coord_t CenterAbsorbBeadingStrategy::getOptimalBeadCount(const coord_t thickness) const
{
    return parent->getOptimalBeadCount(thickness);
}

coord_t CenterAbsorbBeadingStrategy::getTransitionThickness(const coord_t lower_bead_count) const
{
    return parent->getTransitionThickness(lower_bead_count);
}

coord_t CenterAbsorbBeadingStrategy::getOptimalThickness(const coord_t bead_count) const
{
    return parent->getOptimalThickness(bead_count);
}

coord_t CenterAbsorbBeadingStrategy::getTransitioningLength(const coord_t lower_bead_count) const
{
    return parent->getTransitioningLength(lower_bead_count);
}

float CenterAbsorbBeadingStrategy::getTransitionAnchorPos(const coord_t lower_bead_count) const
{
    return parent->getTransitionAnchorPos(lower_bead_count);
}

std::vector<coord_t> CenterAbsorbBeadingStrategy::getNonlinearThicknesses(const coord_t lower_bead_count) const
{
    return parent->getNonlinearThicknesses(lower_bead_count);
}

std::string CenterAbsorbBeadingStrategy::toString() const
{
    return std::string("CenterAbsorb+") + parent->toString();
}

} // namespace Slic3r::Athena
