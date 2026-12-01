///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_VASE_WALL_HPP
#define SLIC3R_ATHENA_VASE_WALL_HPP

#include <vector>

#include "libslic3r/Athena/utils/ExtrusionLine.hpp"

namespace Slic3r::Athena::VaseWall {

inline constexpr double fin_attach_tolerance_widths = 1.5;

struct FinReport
{
    enum class Outcome {
        Spliced,
        Slot,
        DroppedFar,
        DroppedCrossing
    };
    Outcome outcome   = Outcome::Spliced;
    coord_t length    = 0;
    coord_t min_width = 0;
    coord_t max_width = 0;
    coord_t gap       = 0;
    bool    odd       = false;
};

struct Report
{
    size_t                 loops = 0;
    std::vector<FinReport> fins;
    bool                   changed         = false;
    bool                   degenerate_loop = false;
};

Report make_single_loop(Athena::Perimeters &perimeters, coord_t attach_tolerance, coord_t min_pass_width);

} // namespace Slic3r::Athena::VaseWall

#endif // SLIC3R_ATHENA_VASE_WALL_HPP
