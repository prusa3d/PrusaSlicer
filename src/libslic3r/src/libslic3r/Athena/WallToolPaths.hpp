///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2020 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_WALL_TOOL_PATHS_HPP
#define SLIC3R_ATHENA_WALL_TOOL_PATHS_HPP

#include <ankerl/unordered_dense.h>
#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

#include "BeadingStrategy/BeadingStrategyFactory.hpp"
#include "MinWallLength.hpp"
#include "libslic3r/ConfigViews.hpp"
#include "libslic3r/Point.hpp"
#include "libslic3r/Polygon.hpp"
#include "libslic3r/libslic3r.h"
#include "utils/ExtrusionLine.hpp"

namespace boost {
template<class T> struct hash;
} // namespace boost

namespace Slic3r::Athena {

constexpr bool    fill_outline_gaps                        = true;
constexpr coord_t meshfix_maximum_resolution               = scaled<coord_t>(0.5);
constexpr coord_t meshfix_maximum_deviation                = scaled<coord_t>(0.025);
constexpr coord_t meshfix_maximum_extrusion_area_deviation = scaled<coord_t>(2.);

class WallToolPaths
{
public:
    WallToolPaths(const Polygons              &outline,
                  coord_t                      bead_width_0,
                  coord_t                      bead_width_x,
                  size_t                       inset_count,
                  coord_t                      wall_0_inset,
                  double                       layer_height,
                  const PrintRegionConfigView &print_region_config,
                  unsigned                     extruder_id,
                  int                          layer_id              = -1,
                  double                       min_bead_width_factor = 1.0,
                  coord_t                      max_perimeter_width   = 0);

    WallToolPaths(const Polygons              &outline,
                  coord_t                      bead_width_0,
                  coord_t                      bead_width_x,
                  size_t                       inset_count,
                  coord_t                      wall_0_inset,
                  double                       layer_height,
                  const PrintRegionConfigView &print_region_config,
                  unsigned                     extruder_id,
                  coord_t                      fixed_width_0,
                  coord_t                      fixed_width_x,
                  coord_t                      spacing_0,
                  coord_t                      spacing_x,
                  coord_t                      spacing_innermost        = 0,
                  int                          layer_id                 = -1,
                  double                       min_bead_width_factor    = 1.0,
                  coord_t                      thin_wall_snap_precision = 10000,
                  coord_t                      max_perimeter_width      = 0);

    void skip_thin_contour_regeneration() { m_thin_contour_regeneration_attempted = true; }

    const std::vector<VariableWidthLines> &generate();
    const std::vector<VariableWidthLines> &getToolPaths();
    void                                   separateOutInnerContour();
    const Polygons                        &getInnerContour();
    static bool                            removeEmptyToolPaths(std::vector<VariableWidthLines> &toolpaths);

    void set_debug_print_z(double z) { debug_print_z = z; }
    void set_min_wall_length(const MinWallLength &floor) { min_wall_length = floor; }

    using ExtrusionLineSet = ankerl::unordered_dense::set<
        std::pair<const ExtrusionLine *, const ExtrusionLine *>,
        boost::hash<std::pair<const ExtrusionLine *, const ExtrusionLine *>>>;

protected:
    static void stitchToolPaths(std::vector<VariableWidthLines> &toolpaths, coord_t bead_width_x);
    void        removeSmallLines(std::vector<VariableWidthLines> &toolpaths);
    static void simplifyToolPaths(std::vector<VariableWidthLines> &toolpaths);

private:
    Polygons                        outline;
    coord_t                         bead_width_0;
    coord_t                         bead_width_x;
    size_t                          inset_count;
    coord_t                         wall_0_inset;
    double                          layer_height;
    bool                            print_thin_walls;
    coord_t                         min_feature_size;
    coord_t                         min_bead_width;
    coord_t                         max_bead_width_external;
    coord_t                         max_bead_width_internal;
    double                          small_area_length;
    coord_t                         wall_transition_filter_deviation;
    coord_t                         wall_transition_length;
    float                           min_nozzle_diameter;
    bool                            toolpaths_generated;
    std::vector<VariableWidthLines> toolpaths;
    Polygons                        inner_contour;
    PrintRegionConfigView           print_region_config;
    unsigned                        extruder_id;
    coord_t                         fixed_width_external;
    coord_t                         fixed_width_internal;
    coord_t                         spacing_override_external;
    coord_t                         spacing_override_internal;
    coord_t                         spacing_override_innermost;
    int                             debug_layer_id;
    double                          debug_print_z{0.0};
    coord_t                         thin_wall_snap_precision;
    bool                            m_thin_contour_regeneration_attempted{false};
    size_t                          m_original_inset_count{0};
    MinWallLength                   min_wall_length;
};

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_WALL_TOOL_PATHS_HPP
