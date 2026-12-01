///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2022 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#include "WallToolPaths.hpp"

#include <Slic3r/Log.hpp>
#include <algorithm>
#include <cassert>
#include <cinttypes>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>

#include "SkeletalTrapezoidation.hpp"
#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/Line.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/PolygonsPointIndex.hpp"
#include "libslic3r/Athena/BeadingStrategy/BeadingStrategy.hpp"
#include "libslic3r/Athena/BeadingStrategy/BeadingStrategyFactory.hpp"
#include "libslic3r/Athena/utils/ExtrusionJunction.hpp"
#include "libslic3r/Athena/utils/ExtrusionLine.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/ConfigViews.hpp"
#include "libslic3r/Flow.hpp"
#include "libslic3r/Geometry.hpp"
#include "libslic3r/HwConfigUtils.hpp"
#include "libslic3r/Line.hpp"
#include "libslic3r/Polygon.hpp"
#include "utils/PolylineStitcher.hpp"
#include "utils/SparseLineGrid.hpp"
#include "utils/linearAlg2D.hpp"

using namespace Slic3r::Biz;

namespace Slic3r::Athena {

using Biz::Algorithms::PolygonsPointIndex;
using Biz::Algorithms::PolygonsPointIndexSegmentLocator;

namespace {

Polygons union_unknown_winding(const Polygons &loops)
{
    constexpr int64_t near_dup_tol = 100;
    const auto near_edge = [](int64_t a, int64_t b) {
        const int64_t d = a > b ? a - b : b - a;
        return d <= near_dup_tol;
    };

    Polygons                 canonical;
    std::vector<BoundingBox> bounds;
    std::vector<double>      areas;
    canonical.reserve(loops.size());
    bounds.reserve(loops.size());
    areas.reserve(loops.size());

    for (const Polygon &loop : loops) {
        if (loop.points.size() < 3)
            continue;
        Polygon poly = loop;
        Algorithms::Polygon::make_counter_clockwise(poly);
        auto mn = std::min_element(poly.points.begin(), poly.points.end(), [](const Point &a, const Point &b) {
            return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y());
        });
        std::rotate(poly.points.begin(), mn, poly.points.end());

        const BoundingBox poly_bounds = Algorithms::Polygon::get_extents(poly);
        const double      poly_area   = std::abs(poly.area());
        const double      max_area_drift =
            4.0 * double((int64_t(poly_bounds.max.x()) - int64_t(poly_bounds.min.x())) +
                         (int64_t(poly_bounds.max.y()) - int64_t(poly_bounds.min.y()))) *
            double(near_dup_tol);

        bool duplicate      = false;
        bool near_duplicate = false;
        for (size_t k = 0; k < canonical.size() && !duplicate && !near_duplicate; ++k) {
            if (canonical[k].points == poly.points) {
                duplicate = true;
            } else if (near_edge(poly_bounds.min.x(), bounds[k].min.x()) &&
                       near_edge(poly_bounds.max.x(), bounds[k].max.x()) &&
                       near_edge(poly_bounds.min.y(), bounds[k].min.y()) &&
                       near_edge(poly_bounds.max.y(), bounds[k].max.y()) &&
                       std::abs(poly_area - areas[k]) <= max_area_drift) {
                near_duplicate = true;
            }
        }
        if (!duplicate && !near_duplicate) {
            canonical.emplace_back(std::move(poly));
            bounds.emplace_back(poly_bounds);
            areas.emplace_back(poly_area);
        }
    }

    const auto contains_loop = [](const Polygon &outer, const Polygon &inner) {
        for (const Point &v : inner.points) {
            const bool in_inclusive = Algorithms::Polygon::contains(outer, v, true);
            const bool in_strict    = Algorithms::Polygon::contains(outer, v, false);
            if (in_inclusive != in_strict)
                continue; // On boundary
            return in_strict;
        }
        return false;
    };

    Polygons oriented;
    oriented.reserve(canonical.size());
    for (size_t i = 0; i < canonical.size(); ++i) {
        int depth = 0;
        for (size_t j = 0; j < canonical.size(); ++j) {
            if (i == j)
                continue;
            if (!bounds[j].contains(bounds[i]))
                continue;
            if (contains_loop(canonical[j], canonical[i]))
                ++depth;
        }
        Polygon poly = canonical[i];
        if (depth & 1)
            Algorithms::Polygon::make_clockwise(poly);
        oriented.emplace_back(std::move(poly));
    }

    if (oriented.empty())
        return {};
    return union_(oriented, ClipperLib::PolyFillType::pftPositive);
}

void simplify_polygon(Polygon &thiss, const int64_t smallest_line_segment_squared, const int64_t allowed_error_distance_squared)
{
    if (thiss.size() < 3) {
        thiss.points.clear();
        return;
    }
    if (thiss.size() == 3)
        return;

    Polygon new_path;
    Point   previous          = thiss.points.back();
    Point   previous_previous = thiss.points.at(thiss.points.size() - 2);
    Point   current           = thiss.points.at(0);

    int64_t accumulated_area_removed = int64_t(previous.x()) * int64_t(current.y()) - int64_t(previous.y()) * int64_t(current.x());

    for (size_t point_idx = 0; point_idx < thiss.points.size(); ++point_idx) {
        current = thiss.points.at(point_idx % thiss.points.size());

        Point next;
        if (point_idx + 1 < thiss.points.size())
            next = thiss.points.at(point_idx + 1);
        else if (point_idx + 1 == thiss.points.size() && new_path.size() > 1)
            next = new_path[0];
        else
            next = thiss.points.at((point_idx + 1) % thiss.points.size());

        const int64_t removed_area_next     = int64_t(current.x()) * int64_t(next.y()) - int64_t(current.y()) * int64_t(next.x());
        const int64_t negative_area_closing = int64_t(next.x()) * int64_t(previous.y()) - int64_t(next.y()) * int64_t(previous.x());
        accumulated_area_removed += removed_area_next;

        const int64_t length2 = (current - previous).cast<int64_t>().squaredNorm();
        if (length2 < scaled<int64_t>(25.))
            continue;

        const int64_t area_removed_so_far = accumulated_area_removed + negative_area_closing;
        const int64_t base_length_2       = (next - previous).cast<int64_t>().squaredNorm();

        if (base_length_2 == 0)
            continue;

        const int64_t height_2 = int64_t(double(area_removed_so_far) * double(area_removed_so_far) / double(base_length_2));
        if (height_2 <= Slic3r::sqr(scaled<coord_t>(0.005)) &&
            Algorithms::Line::distance_to_infinite(Line{previous, next}, current) <= scaled<double>(0.005)) {
            continue;
        }

        if (length2 < smallest_line_segment_squared && height_2 <= allowed_error_distance_squared) {
            const int64_t next_length2 = (current - next).cast<int64_t>().squaredNorm();
            if (next_length2 > 4 * smallest_line_segment_squared) {
                Point      intersection_point;
                const bool has_intersection = Algorithms::Line::intersection_infinite(
                    Line(previous_previous, previous), Line(current, next), intersection_point);
                if (!has_intersection ||
                    Algorithms::Line::distance_to_infinite_squared(Line{previous, current}, intersection_point) > double(allowed_error_distance_squared) ||
                    (intersection_point - previous).cast<int64_t>().squaredNorm() > smallest_line_segment_squared ||
                    (intersection_point - next).cast<int64_t>().squaredNorm() > smallest_line_segment_squared) {
                    // Leave vertex in place.
                } else {
                    current = intersection_point;
                    if (!new_path.empty()) {
                        new_path.points.pop_back();
                        previous = previous_previous;
                    }
                }
            } else {
                continue;
            }
        }
        accumulated_area_removed = removed_area_next;
        previous_previous        = previous;
        previous                 = current;
        new_path.points.push_back(current);
    }

    thiss = std::move(new_path);
}

void simplify_polygons(Polygons     &thiss,
                       const int64_t smallest_line_segment  = scaled<coord_t>(0.01),
                       const int64_t allowed_error_distance = scaled<coord_t>(0.005))
{
    const int64_t allowed_error_distance_squared = allowed_error_distance * allowed_error_distance;
    const int64_t smallest_line_segment_squared  = smallest_line_segment * smallest_line_segment;
    for (Polygon &poly : thiss)
        simplify_polygon(poly, smallest_line_segment_squared, allowed_error_distance_squared);
    thiss.erase(std::remove_if(thiss.begin(), thiss.end(), [](const Polygon &p) { return p.size() < 3; }), thiss.end());
}

using LocToLineGrid = SparseLineGrid<PolygonsPointIndex, PolygonsPointIndexSegmentLocator>;
std::unique_ptr<LocToLineGrid> createLocToLineGrid(const Polygons &polygons, int square_size)
{
    unsigned int n_points = 0;
    for (const auto &poly : polygons)
        n_points += poly.size();

    auto ret = std::make_unique<LocToLineGrid>(square_size, n_points);
    for (unsigned int poly_idx = 0; poly_idx < polygons.size(); ++poly_idx)
        for (unsigned int point_idx = 0; point_idx < polygons[poly_idx].size(); ++point_idx)
            ret->insert(PolygonsPointIndex(&polygons, poly_idx, point_idx));
    return ret;
}

void fixSelfIntersections(const coord_t epsilon, Polygons &thiss)
{
    if (epsilon < 1) {
        ClipperLib::SimplifyPolygons(ClipperUtils::PolygonsProvider(thiss), ClipperLib::pftNonZero);
        return;
    }

    const int64_t     half_epsilon      = (epsilon + 1) / 2;
    constexpr coord_t grid_size         = scaled<coord_t>(2.);
    auto              query_grid        = createLocToLineGrid(thiss, grid_size);
    const auto        move_dist         = std::max<int64_t>(2L, half_epsilon - 2);
    const int64_t     half_epsilon_sqrd = half_epsilon * half_epsilon;

    const size_t n = thiss.size();
    for (size_t poly_idx = 0; poly_idx < n; ++poly_idx) {
        const size_t pathlen = thiss[poly_idx].size();
        for (size_t point_idx = 0; point_idx < pathlen; ++point_idx) {
            Point &pt = thiss[poly_idx][point_idx];
            for (const auto &line : query_grid->getNearby(pt, epsilon)) {
                const size_t line_next_idx = (line.point_idx + 1) % thiss[line.poly_idx].size();
                if (poly_idx == line.poly_idx && (point_idx == line.point_idx || point_idx == line_next_idx))
                    continue;

                const Line segment(thiss[line.poly_idx][line.point_idx], thiss[line.poly_idx][line_next_idx]);
                Point      segment_closest_point;
                Algorithms::Line::distance_to_squared(segment, pt, segment_closest_point);

                if (half_epsilon_sqrd >= (pt - segment_closest_point).cast<int64_t>().squaredNorm()) {
                    const Point          &other = thiss[poly_idx][(point_idx + 1) % pathlen];
                    const Domain::Vec2big vec   = (LinearAlg2D::pointIsLeftOfLine(other, segment.a, segment.b) > 0
                                                       ? segment.b - segment.a
                                                       : segment.a - segment.b)
                                                    .cast<int64_t>();
                    const int64_t len = vec.norm();
                    if (len > 0) {
                        pt.x() += (-vec.y() * move_dist) / len;
                        pt.y() += (vec.x() * move_dist) / len;
                    }
                }
            }
        }
    }

    ClipperLib::SimplifyPolygons(ClipperUtils::PolygonsProvider(thiss), ClipperLib::pftNonZero);
}

void removeDegenerateVerts(Polygons &thiss)
{
    auto isDegenerate = [](const Point &last, const Point &now, const Point &next) {
        Domain::Vec2big last_line = (now - last).cast<int64_t>();
        Domain::Vec2big next_line = (next - now).cast<int64_t>();
        return last_line.dot(next_line) == -1 * last_line.norm() * next_line.norm();
    };

    for (Polygon &poly : thiss) {
        Polygon result;
        bool    isChanged = false;
        for (size_t idx = 0; idx < poly.size(); ++idx) {
            const Point &last = (result.size() == 0) ? poly.back() : result.back();
            if (idx + 1 == poly.size() && result.size() == 0)
                break;

            const Point &next = (idx + 1 == poly.size()) ? result[0] : poly[idx + 1];
            if (isDegenerate(last, poly[idx], next)) {
                isChanged = true;
                while (result.size() > 1 && isDegenerate(result[result.size() - 2], result.back(), next))
                    result.points.pop_back();
            } else {
                result.points.emplace_back(poly[idx]);
            }
        }

        if (isChanged) {
            if (result.size() > 2)
                poly = std::move(result);
            else
                poly.points.clear();
        }
    }

    thiss.erase(std::remove_if(thiss.begin(), thiss.end(), [](const Polygon &p) { return p.size() < 3; }), thiss.end());
}

void removeSmallAreas(Polygons &thiss, const double min_area_size, const bool remove_holes)
{
    auto to_path = [](const Polygon &poly) -> ClipperLib::Path {
        ClipperLib::Path out;
        out.reserve(poly.points.size());
        for (const Point &pt : poly.points)
            out.emplace_back(ClipperLib::cInt(pt.x()), ClipperLib::cInt(pt.y()));
        return out;
    };

    auto new_end = thiss.end();
    if (remove_holes) {
        for (auto it = thiss.begin(); it < new_end;) {
            if (std::fabs(ClipperLib::Area(to_path(*it))) < min_area_size) {
                --new_end;
                *it = std::move(*new_end);
                continue;
            }
            ++it;
        }
    } else {
        Polygons small_holes;
        for (auto it = thiss.begin(); it < new_end;) {
            if (double area = ClipperLib::Area(to_path(*it)); std::fabs(area) < min_area_size) {
                if (area >= 0) {
                    --new_end;
                    if (it < new_end) {
                        std::swap(*new_end, *it);
                        continue;
                    } else {
                        break;
                    }
                } else {
                    small_holes.push_back(*it);
                }
            }
            ++it;
        }

        const auto removed_outlines_start = new_end;
        for (auto hole_it = small_holes.rbegin(); hole_it < small_holes.rend(); ++hole_it) {
            for (auto outline_it = removed_outlines_start; outline_it < thiss.end(); ++outline_it) {
                if (Algorithms::Polygon::contains(Polygon(*outline_it), *hole_it->begin())) {
                    --new_end;
                    *hole_it = std::move(*new_end);
                    break;
                }
            }
        }
    }
    thiss.resize(new_end - thiss.begin());
}

void removeColinearEdges(Polygon &poly, const double max_deviation_angle)
{
    size_t num_removed_in_iteration = 0;
    do {
        num_removed_in_iteration = 0;
        std::vector<bool> process_indices(poly.points.size(), true);

        bool go = true;
        while (go) {
            go = false;

            const auto  &rpath   = poly;
            const size_t pathlen = rpath.size();
            if (pathlen <= 3)
                return;

            std::vector<bool> skip_indices(poly.points.size(), false);
            Polygon           new_path;
            for (size_t point_idx = 0; point_idx < pathlen; ++point_idx) {
                if (!process_indices[point_idx]) {
                    new_path.points.push_back(rpath[point_idx]);
                    continue;
                }

                if (point_idx == (pathlen - 1) && skip_indices[0]) {
                    skip_indices[new_path.size()] = true;
                    go                            = true;
                    new_path.points.push_back(rpath[point_idx]);
                    break;
                }

                const Point &prev = rpath[(point_idx - 1 + pathlen) % pathlen];
                const Point &pt   = rpath[point_idx];
                const Point &next = rpath[(point_idx + 1) % pathlen];

                float angle = LinearAlg2D::getAngleLeft(prev, pt, next);
                if (angle >= float(M_PI))
                    angle -= float(M_PI);

                if (angle > max_deviation_angle && angle < M_PI - max_deviation_angle) {
                    new_path.points.push_back(pt);
                } else if (point_idx != (pathlen - 1)) {
                    skip_indices[new_path.size()] = true;
                    go                            = true;
                    new_path.points.push_back(next);
                    ++point_idx;
                }
            }
            poly = std::move(new_path);
            num_removed_in_iteration += pathlen - poly.points.size();

            process_indices.clear();
            process_indices.insert(process_indices.end(), skip_indices.begin(), skip_indices.end());
        }
    } while (num_removed_in_iteration > 0);
}

void removeColinearEdges(Polygons &thiss, const double max_deviation_angle = 0.0005)
{
    for (Polygon &poly : thiss)
        removeColinearEdges(poly, max_deviation_angle);
    thiss.erase(std::remove_if(thiss.begin(), thiss.end(), [](const Polygon &p) { return p.size() < 3; }), thiss.end());
}

} // namespace

WallToolPaths::WallToolPaths(const Polygons              &outline,
                             const coord_t                bead_width_0,
                             const coord_t                bead_width_x,
                             const size_t                 inset_count,
                             const coord_t                wall_0_inset,
                             const double                 layer_height,
                             const PrintRegionConfigView &print_region_config,
                             unsigned                     extruder_id,
                             int                          layer_id,
                             double                       min_bead_width_factor,
                             coord_t                      max_perimeter_width)
    : WallToolPaths(outline,
                    bead_width_0,
                    bead_width_x,
                    inset_count,
                    wall_0_inset,
                    layer_height,
                    print_region_config,
                    extruder_id,
                    /*fixed_width_0=*/0,
                    /*fixed_width_x=*/0,
                    /*spacing_0=*/0,
                    /*spacing_x=*/0,
                    /*spacing_innermost=*/0,
                    layer_id,
                    min_bead_width_factor,
                    /*thin_wall_snap_precision=*/10000,
                    max_perimeter_width)
{
}

WallToolPaths::WallToolPaths(const Polygons              &outline,
                             const coord_t                bead_width_0,
                             const coord_t                bead_width_x,
                             const size_t                 inset_count,
                             const coord_t                wall_0_inset,
                             const double                 layer_height,
                             const PrintRegionConfigView &print_region_config,
                             unsigned                     extruder_id,
                             coord_t                      fixed_width_0,
                             coord_t                      fixed_width_x,
                             coord_t                      spacing_0,
                             coord_t                      spacing_x,
                             coord_t                      spacing_innermost,
                             int                          layer_id,
                             double                       min_bead_width_factor,
                             coord_t                      thin_wall_snap_precision,
                             coord_t                      max_perimeter_width)
    : outline(outline)
    , bead_width_0(bead_width_0)
    , bead_width_x(bead_width_x)
    , inset_count(inset_count)
    , wall_0_inset(wall_0_inset)
    , layer_height(layer_height)
    , print_thin_walls(Slic3r::Athena::fill_outline_gaps)
    , min_feature_size(0)
    , min_bead_width(std::min(bead_width_0, bead_width_x))
    , max_bead_width_external(0)
    , max_bead_width_internal(0)
    , small_area_length(static_cast<double>(bead_width_0) / 2.)
    , wall_transition_filter_deviation(0)
    , wall_transition_length(0)
    , min_nozzle_diameter(0.4f)
    , toolpaths_generated(false)
    , print_region_config(print_region_config)
    , extruder_id(extruder_id)
    , fixed_width_external(fixed_width_0)
    , fixed_width_internal(fixed_width_x)
    , spacing_override_external(spacing_0)
    , spacing_override_internal(spacing_x)
    , spacing_override_innermost(spacing_innermost)
    , debug_layer_id(layer_id)
    , thin_wall_snap_precision(thin_wall_snap_precision)
    , m_original_inset_count(inset_count)
{
    ASSERT(extruder_id < std::numeric_limits<unsigned>::max());
    const auto nozzle_diameters{Biz::Slicing::get_nozzle_diameters(print_region_config.hw_config())};
    assert(!nozzle_diameters.empty());
    this->min_nozzle_diameter = float(*std::min_element(nozzle_diameters.begin(), nozzle_diameters.end()));

    const auto min_feature_size_opt =
        print_region_config.get<std::vector<Domain::FloatOrPercentage>>("min_feature_size").at(extruder_id);
    this->min_feature_size = scaled<coord_t>(min_feature_size_opt.get_abs_value(this->min_nozzle_diameter));

    {
        const coord_t floor      = scaled<coord_t>(this->min_nozzle_diameter / 3.0);
        const coord_t base_width = std::min(bead_width_0, bead_width_x);
        if (min_bead_width_factor < 1.0 && min_bead_width_factor > 0.0) {
            const coord_t target_min_bead = coord_t(double(base_width) * min_bead_width_factor);
            this->min_bead_width          = std::max(target_min_bead, floor);
        } else {
            this->min_bead_width = base_width;
        }
    }

    {
        const coord_t cap             = (max_perimeter_width > 0) ? max_perimeter_width : scaled<coord_t>(this->min_nozzle_diameter * 1.5);
        const coord_t w0              = (fixed_width_0 > 0) ? fixed_width_0 : bead_width_0;
        const coord_t wx              = (fixed_width_x > 0) ? fixed_width_x : bead_width_x;
        this->max_bead_width_external = std::max(w0, cap);
        this->max_bead_width_internal = std::max(wx, cap);
    }

    const auto wall_transition_filter_deviation_opt =
        print_region_config.get<std::vector<Domain::FloatOrPercentage>>("wall_transition_filter_deviation").at(extruder_id);
    this->wall_transition_filter_deviation =
        scaled<coord_t>(wall_transition_filter_deviation_opt.get_abs_value(this->min_nozzle_diameter));

    const auto wall_transition_length_opt =
        print_region_config.get<std::vector<Domain::FloatOrPercentage>>("wall_transition_length").at(extruder_id);
    this->wall_transition_length =
        scaled<coord_t>(wall_transition_length_opt.get_abs_value(this->min_nozzle_diameter));
}

const std::vector<VariableWidthLines> &WallToolPaths::generate()
{
    if (this->inset_count < 1)
        return toolpaths;

    const coord_t smallest_segment = Slic3r::Athena::meshfix_maximum_resolution;
    const coord_t allowed_distance = Slic3r::Athena::meshfix_maximum_deviation;
    const coord_t epsilon_offset   = (allowed_distance / 2) - 1;
    const double  transitioning_angle =
        deg2rad(this->print_region_config.get<std::vector<double>>("wall_transition_angle").at(extruder_id));
    constexpr coord_t discretization_step_size = scaled<coord_t>(0.8);

    Polygons prepared_outline = offset(offset(offset(outline, -epsilon_offset), epsilon_offset * 2), -epsilon_offset);
    simplify_polygons(prepared_outline, smallest_segment, allowed_distance);
    fixSelfIntersections(epsilon_offset, prepared_outline);
    removeDegenerateVerts(prepared_outline);
    removeColinearEdges(prepared_outline, 0.005);
    fixSelfIntersections(epsilon_offset, prepared_outline);
    removeDegenerateVerts(prepared_outline);
    removeSmallAreas(prepared_outline, small_area_length * small_area_length, false);

    prepared_outline = union_(prepared_outline);

    Polygons filtered_outline;
    filtered_outline.reserve(prepared_outline.size());
    constexpr double min_area = 100.0;
    for (Polygon &poly : prepared_outline) {
        Algorithms::Polygon::remove_consecutive_duplicate_points(poly);
        if (poly.size() < 3)
            continue;
        if (std::abs(poly.area()) < min_area)
            continue;
        filtered_outline.push_back(std::move(poly));
    }
    prepared_outline = std::move(filtered_outline);

    if (prepared_outline.empty() || Algorithms::Polygon::area(prepared_outline) <= 0) {
        assert(toolpaths.empty());
        return toolpaths;
    }

    bool   use_thin_wall_path = false;
    double total_area_tw      = 0;
    double total_perim_tw     = 0;
    for (const Polygon &poly : prepared_outline) {
        const double a = std::abs(poly.area());
        const double p = poly.length();
        if (a > 0 && p > 0) {
            total_area_tw  += a;
            total_perim_tw += p;
        }
    }
    const double     effective_width_tw           = (total_perim_tw > 0) ? (2.0 * total_area_tw / total_perim_tw) : 0;
    constexpr double MAX_THIN_WALL_PERIMETER_FACTOR = 12.0;
    const double     max_thin_wall_perimeter      = double(bead_width_0) * MAX_THIN_WALL_PERIMETER_FACTOR;
    if (effective_width_tw > 0 && effective_width_tw <= double(bead_width_0) && total_perim_tw <= max_thin_wall_perimeter)
        use_thin_wall_path = true;

    if (use_thin_wall_path) {
        coord_t bead_w = std::max(coord_t(effective_width_tw), min_feature_size);
        bead_w         = std::min(bead_w, (fixed_width_external > 0) ? fixed_width_external : bead_width_0);

        coord_t  inward      = bead_w / 2;
        Polygons centerlines = offset(prepared_outline, -float(inward));
        if (centerlines.empty() && bead_w > min_feature_size) {
            bead_w      = min_feature_size;
            inward      = bead_w / 2;
            centerlines = offset(prepared_outline, -float(inward));
        }

        if (!centerlines.empty()) {
            VariableWidthLines thin_wall_lines;
            for (const Polygon &cl : centerlines) {
                if (cl.size() < 3)
                    continue;
                ExtrusionLine line(0, false, true);
                line.junctions.reserve(cl.size() + 1);
                for (const Point &pt : cl.points)
                    line.junctions.push_back({pt, bead_w, 0});
                line.junctions.push_back({cl.points.front(), bead_w, 0});
                thin_wall_lines.push_back(std::move(line));
            }
            if (!thin_wall_lines.empty())
                toolpaths.push_back(std::move(thin_wall_lines));
        }
    } else {
        const float external_perimeter_extrusion_width =
            Flow::rounded_rectangle_extrusion_width_from_spacing(unscale<float>(bead_width_0), float(this->layer_height));
        const float perimeter_extrusion_width =
            Flow::rounded_rectangle_extrusion_width_from_spacing(unscale<float>(bead_width_x), float(this->layer_height));

        const double min_viable_threshold =
            (bead_width_x > 0) ? std::clamp(unscaled<double>(this->min_bead_width) / unscaled<double>(bead_width_x), 0.01, 0.99)
                               : 0.01;

        const double wall_split_middle_threshold =
            std::clamp(2. * unscaled<double>(this->min_bead_width) / external_perimeter_extrusion_width - 1.,
                       min_viable_threshold, 0.99);
        double wall_add_middle_threshold =
            std::clamp(unscaled<double>(this->min_bead_width) / perimeter_extrusion_width,
                       min_viable_threshold, 0.99);

        if (this->max_bead_width_internal > 0) {
            const coord_t nominal_spacing = bead_width_x;
            const coord_t nominal_width   = (fixed_width_internal > 0) ? fixed_width_internal : bead_width_x;
            const double  max_expansion   = unscaled<double>(this->max_bead_width_internal) - unscaled<double>(nominal_width);

            if (max_expansion <= 0) {
                wall_add_middle_threshold = min_viable_threshold;
            } else {
                const double adjustment_factor  = (nominal_spacing > 0) ? (double(nominal_width) / double(nominal_spacing)) : 1.0;
                const double max_leftover_even  = 2.0 * max_expansion / adjustment_factor;
                const double max_threshold_even = (nominal_spacing > 0) ? (max_leftover_even / unscaled<double>(nominal_spacing)) : 0.99;
                wall_add_middle_threshold = std::clamp(std::min(wall_add_middle_threshold, max_threshold_even),
                                                       min_viable_threshold, 0.99);
            }
        }

        const int    wall_distribution_count = 1;
        const size_t max_bead_count          = (inset_count < size_t(std::numeric_limits<coord_t>::max() / 2))
                                                   ? 2 * inset_count
                                                   : size_t(std::numeric_limits<coord_t>::max());
        const auto beading_strat = BeadingStrategyFactory::makeStrategy(
            bead_width_0, fixed_width_external, bead_width_x, fixed_width_internal, wall_transition_length,
            float(transitioning_angle), print_thin_walls, min_bead_width, min_feature_size,
            wall_split_middle_threshold, wall_add_middle_threshold, coord_t(max_bead_count), wall_0_inset,
            wall_distribution_count, spacing_override_external, spacing_override_innermost,
            coord_t(m_original_inset_count), debug_layer_id, thin_wall_snap_precision,
            scaled<coord_t>(this->min_nozzle_diameter), this->max_bead_width_external, debug_print_z);

        const coord_t transition_filter_dist   = scaled<coord_t>(100.f);
        const coord_t allowed_filter_deviation = wall_transition_filter_deviation;
        const coord_t ext_s                    = bead_width_0;

        SkeletalTrapezoidation wall_maker(
            prepared_outline, *beading_strat, beading_strat->getTransitioningAngle(),
            discretization_step_size, transition_filter_dist, allowed_filter_deviation,
            wall_transition_length, this->max_bead_width_external, this->max_bead_width_internal,
            ext_s, debug_print_z, debug_layer_id);

        wall_maker.generateToolpaths(toolpaths);
    }

    stitchToolPaths(toolpaths, this->bead_width_x);
    removeSmallLines(toolpaths);
    separateOutInnerContour();

    if (toolpaths_generated)
        return toolpaths;

    simplifyToolPaths(toolpaths);
    removeEmptyToolPaths(toolpaths);

    for (VariableWidthLines &inset : toolpaths) {
        if (inset.size() < 2)
            continue;
        for (size_t i = 0; i < inset.size(); ++i) {
            if (!inset[i].is_closed || inset[i].junctions.size() < 3 || inset[i].junctions.front().w == 0)
                continue;
            const Polygon         poly_i   = inset[i].toPolygon();
            const BoundingBox     bb_i     = Algorithms::Polygon::get_extents(poly_i);
            const Domain::Vec2big center_i = (bb_i.min.cast<int64_t>() + bb_i.max.cast<int64_t>()) / 2;
            const Domain::Vec2big size_i   = bb_i.max.cast<int64_t>() - bb_i.min.cast<int64_t>();
            const double          area_i   = std::abs(poly_i.area());
            const coord_t         w_i      = inset[i].junctions.front().w;

            for (size_t j = i + 1; j < inset.size(); ++j) {
                if (!inset[j].is_closed || inset[j].junctions.size() < 3 || inset[j].junctions.front().w == 0)
                    continue;
                if (std::abs(int(inset[i].junctions.size()) - int(inset[j].junctions.size())) >
                    int(inset[i].junctions.size()) / 5) {
                    continue;
                }
                const coord_t w_j = inset[j].junctions.front().w;
                if (std::abs(w_i - w_j) > scaled<coord_t>(0.05))
                    continue;

                const Polygon         poly_j   = inset[j].toPolygon();
                const BoundingBox     bb_j     = Algorithms::Polygon::get_extents(poly_j);
                const Domain::Vec2big center_j = (bb_j.min.cast<int64_t>() + bb_j.max.cast<int64_t>()) / 2;
                const Domain::Vec2big size_j   = bb_j.max.cast<int64_t>() - bb_j.min.cast<int64_t>();
                const double          area_j   = std::abs(poly_j.area());

                if ((center_i - center_j).norm() < scaled<coord_t>(0.01) &&
                    std::abs(size_i.x() - size_j.x()) < scaled<coord_t>(0.05) &&
                    std::abs(size_i.y() - size_j.y()) < scaled<coord_t>(0.05) &&
                    std::abs(area_i - area_j) < area_i * 0.05) {
                    if (j == inset.size() - 1) {
                        inset.pop_back();
                    } else {
                        inset[j] = std::move(inset.back());
                        inset.pop_back();
                    }
                    --j;
                }
            }
        }
    }

    assert(std::is_sorted(toolpaths.cbegin(), toolpaths.cend(),
                          [](const VariableWidthLines &l, const VariableWidthLines &r) {
                              return l.front().inset_idx < r.front().inset_idx;
                          }) &&
           "WallToolPaths should be sorted from the outer 0th to inner_walls");
    toolpaths_generated = true;
    return toolpaths;
}

void WallToolPaths::stitchToolPaths(std::vector<VariableWidthLines> &toolpaths, const coord_t bead_width_x)
{
    const coord_t stitch_distance = std::max<coord_t>(1, bead_width_x - 1);

    for (unsigned int wall_idx = 0; wall_idx < toolpaths.size(); ++wall_idx) {
        VariableWidthLines &wall_lines = toolpaths[wall_idx];

        VariableWidthLines stitched_polylines;
        VariableWidthLines closed_polygons;
        PolylineStitcher<VariableWidthLines, ExtrusionLine, ExtrusionJunction>::stitch(
            wall_lines, stitched_polylines, closed_polygons, stitch_distance);

        wall_lines = std::move(stitched_polylines);

        for (ExtrusionLine &wall_polygon : closed_polygons) {
            if (wall_polygon.junctions.empty())
                continue;
            if (wall_polygon.junctions.front().p != wall_polygon.junctions.back().p &&
                (wall_polygon.junctions.back().p - wall_polygon.junctions.front().p).cast<double>().norm() < stitch_distance) {
                wall_polygon.junctions.emplace_back(wall_polygon.junctions.front());
            }
            wall_polygon.is_closed = true;
            wall_lines.emplace_back(std::move(wall_polygon));
        }
    }
}

template<typename T>
static bool shorterThan(const T &shape, const coord_t check_length)
{
    if (shape.empty())
        return true;
    const auto *p0     = &shape.back();
    int64_t     length = 0;
    for (const auto &p1 : shape) {
        length += (*p0 - p1).template cast<int64_t>().norm();
        if (length >= check_length)
            return false;
        p0 = &p1;
    }
    return true;
}

void WallToolPaths::removeSmallLines(std::vector<VariableWidthLines> &toolpaths)
{
    for (VariableWidthLines &inset : toolpaths) {
        for (size_t line_idx = 0; line_idx < inset.size(); ++line_idx) {
            ExtrusionLine &line      = inset[line_idx];
            coord_t        min_width = std::numeric_limits<coord_t>::max();
            for (const ExtrusionJunction &j : line)
                min_width = std::min(min_width, j.w);

            if (line.is_odd && !line.is_closed && shorterThan(line, min_wall_length.threshold(min_width))) {
                line = std::move(inset.back());
                inset.erase(--inset.end());
                --line_idx;
                continue;
            }

            if (!line.is_odd && !line.is_closed && !line.junctions.empty()) {
                Point pmin = line.junctions.front().p;
                Point pmax = pmin;
                for (const ExtrusionJunction &j : line.junctions) {
                    pmin.x() = std::min(pmin.x(), j.p.x());
                    pmin.y() = std::min(pmin.y(), j.p.y());
                    pmax.x() = std::max(pmax.x(), j.p.x());
                    pmax.y() = std::max(pmax.y(), j.p.y());
                }
                const int64_t bb_max_dim = std::max(int64_t(pmax.x()) - int64_t(pmin.x()),
                                                    int64_t(pmax.y()) - int64_t(pmin.y()));
                if (bb_max_dim < int64_t(min_width)) {
                    line = std::move(inset.back());
                    inset.erase(--inset.end());
                    --line_idx;
                    continue;
                }
            }
        }
    }
}

void WallToolPaths::simplifyToolPaths(std::vector<VariableWidthLines> &toolpaths)
{
    for (size_t toolpaths_idx = 0; toolpaths_idx < toolpaths.size(); ++toolpaths_idx) {
        const int64_t maximum_resolution               = Slic3r::Athena::meshfix_maximum_resolution;
        const int64_t maximum_deviation                = Slic3r::Athena::meshfix_maximum_deviation;
        const int64_t maximum_extrusion_area_deviation = Slic3r::Athena::meshfix_maximum_extrusion_area_deviation;
        for (auto &line : toolpaths[toolpaths_idx])
            line.simplify(maximum_resolution * maximum_resolution, maximum_deviation * maximum_deviation, maximum_extrusion_area_deviation);
    }
}

const std::vector<VariableWidthLines> &WallToolPaths::getToolPaths()
{
    if (!toolpaths_generated)
        return generate();
    return toolpaths;
}

void WallToolPaths::separateOutInnerContour()
{
    std::vector<VariableWidthLines> actual_toolpaths;
    actual_toolpaths.reserve(toolpaths.size());
    inner_contour.clear();

    bool marker_lost = false;
    const auto open_marker = [&](const ExtrusionLine &line) {
        double len = 0.;
        for (size_t i = 1; i < line.junctions.size(); ++i)
            len += (line.junctions[i].p - line.junctions[i - 1].p).cast<double>().norm();
        if (len >= 3. * double(bead_width_x))
            marker_lost = true;
    };

    for (const VariableWidthLines &inset : toolpaths) {
        if (inset.empty())
            continue;

        VariableWidthLines kept_lines;
        kept_lines.reserve(inset.size());

        for (const ExtrusionLine &line : inset) {
            if (line.junctions.empty())
                continue;

            bool has_zero    = false;
            bool has_nonzero = false;
            for (const ExtrusionJunction &j : line.junctions) {
                if (j.w == 0)
                    has_zero = true;
                else
                    has_nonzero = true;
                if (has_zero && has_nonzero)
                    break;
            }

            if (has_zero && !has_nonzero) {
                if (!line.is_odd && line.is_closed)
                    inner_contour.emplace_back(line.toPolygon());
                else if (!line.is_odd)
                    open_marker(line);
            } else if (!has_zero && has_nonzero) {
                kept_lines.emplace_back(line);
            } else {
                if (!line.is_odd && line.is_closed)
                    inner_contour.emplace_back(line.toPolygon());
                else if (!line.is_odd)
                    open_marker(line);

                if (inset_count == 1) {
                    const auto  &junctions = line.junctions;
                    const size_t n         = junctions.size();

                    if (line.is_closed) {
                        size_t zero_start = 0;
                        for (size_t i = 0; i < n; ++i) {
                            if (junctions[i].w == 0) {
                                zero_start = i;
                                break;
                            }
                        }
                        ExtrusionLine segment(line.inset_idx, line.is_odd, false);
                        for (size_t i = 0; i < n; ++i) {
                            const ExtrusionJunction &j = junctions[(zero_start + i) % n];
                            if (j.w > 0) {
                                segment.junctions.emplace_back(j);
                            } else {
                                if (segment.junctions.size() >= 2)
                                    kept_lines.emplace_back(std::move(segment));
                                segment = ExtrusionLine(line.inset_idx, line.is_odd, false);
                            }
                        }
                        if (segment.junctions.size() >= 2)
                            kept_lines.emplace_back(std::move(segment));
                    } else {
                        ExtrusionLine segment(line.inset_idx, line.is_odd, false);
                        for (size_t i = 0; i < n; ++i) {
                            const ExtrusionJunction &j = junctions[i];
                            if (j.w > 0) {
                                segment.junctions.emplace_back(j);
                            } else {
                                if (segment.junctions.size() >= 2)
                                    kept_lines.emplace_back(std::move(segment));
                                segment = ExtrusionLine(line.inset_idx, line.is_odd, false);
                            }
                        }
                        if (segment.junctions.size() >= 2)
                            kept_lines.emplace_back(std::move(segment));
                    }

                    for (size_t li = 0; li < kept_lines.size();) {
                        ExtrusionLine &seg = kept_lines[li];
                        if (!seg.is_closed && seg.inset_idx == line.inset_idx && !seg.junctions.empty()) {
                            coord_t min_w = std::numeric_limits<coord_t>::max();
                            Point   pmin  = seg.junctions.front().p;
                            Point   pmax  = pmin;
                            for (const ExtrusionJunction &j : seg.junctions) {
                                min_w    = std::min(min_w, j.w);
                                pmin.x() = std::min(pmin.x(), j.p.x());
                                pmin.y() = std::min(pmin.y(), j.p.y());
                                pmax.x() = std::max(pmax.x(), j.p.x());
                                pmax.y() = std::max(pmax.y(), j.p.y());
                            }
                            if (std::max(int64_t(pmax.x()) - int64_t(pmin.x()),
                                         int64_t(pmax.y()) - int64_t(pmin.y())) < int64_t(min_w)) {
                                seg = std::move(kept_lines.back());
                                kept_lines.pop_back();
                                continue;
                            }
                        }
                        ++li;
                    }
                }
            }
        }

        if (!kept_lines.empty())
            actual_toolpaths.emplace_back(std::move(kept_lines));
    }

    if (!actual_toolpaths.empty())
        toolpaths = std::move(actual_toolpaths);
    else
        toolpaths.clear();

    inner_contour = union_unknown_winding(inner_contour);

    if (!inner_contour.empty() && !toolpaths.empty()) {
        int innermost_inset = -1;
        for (const VariableWidthLines &inset : toolpaths)
            for (const ExtrusionLine &line : inset)
                if (!line.junctions.empty() && line.junctions.front().w > 0)
                    innermost_inset = std::max(innermost_inset, int(line.inset_idx));

        if (innermost_inset >= 0) {
            Polygons bead_coverage;
            for (const VariableWidthLines &inset : toolpaths) {
                for (const ExtrusionLine &line : inset) {
                    if (int(line.inset_idx) != innermost_inset || line.junctions.size() < 2)
                        continue;
                    for (size_t i = 0; i + 1 < line.junctions.size(); ++i) {
                        const auto   &j0     = line.junctions[i];
                        const auto   &j1     = line.junctions[i + 1];
                        const coord_t half_w = (j0.w + j1.w) / 4;
                        if (half_w <= 0)
                            continue;
                        Polyline seg;
                        seg.points = {j0.p, j1.p};
                        append(bead_coverage, offset(seg, float(half_w)));
                    }
                }
            }
            if (!bead_coverage.empty()) {
                bead_coverage = union_(bead_coverage);
                inner_contour = diff(inner_contour, bead_coverage);
            }
        }
    }

    if (marker_lost && !outline.empty() && !toolpaths.empty()) {
        Polygons footprints;
        for (const VariableWidthLines &inset : toolpaths) {
            for (const ExtrusionLine &line : inset) {
                for (size_t i = 0; i + 1 < line.junctions.size(); ++i) {
                    const auto   &j0     = line.junctions[i];
                    const auto   &j1     = line.junctions[i + 1];
                    const coord_t half_w = (j0.w + j1.w) / 4;
                    if (half_w <= 0)
                        continue;
                    Polyline seg;
                    seg.points = {j0.p, j1.p};
                    append(footprints, offset(seg, float(half_w)));
                }
            }
        }
        const float      closing_radius = float(bead_width_x) / 2.f;
        const ExPolygons band           = offset_ex(offset_ex(union_ex(footprints), closing_radius), -closing_radius);
        coord_t          nominal_depth  = bead_width_0 / 2;
        for (size_t i = 1; i < inset_count; ++i) {
            coord_t spacing = bead_width_x;
            if (i == 1 && spacing_override_external > 0)
                spacing = spacing_override_external;
            else if (i + 1 == inset_count && spacing_override_innermost > 0)
                spacing = spacing_override_innermost;
            else if (spacing_override_internal > 0)
                spacing = spacing_override_internal;
            nominal_depth += spacing;
        }
        nominal_depth += (inset_count == 1 ? bead_width_0 : (fixed_width_internal > 0 ? fixed_width_internal : bead_width_x)) / 2;

        const float sliver    = float(bead_width_x) / 4.f;
        ExPolygons  geometric = offset_ex(offset_ex(diff_ex(offset_ex(union_ex(outline), -float(nominal_depth)), band), -sliver), sliver);
        inner_contour.clear();
        Algorithms::Polygon::append(inner_contour, std::move(geometric));
    }

    const int bead_count    = int(toolpaths.size());
    const int contour_count = inner_contour.empty() ? 0 : 1;
    if (bead_count > int(inset_count) && contour_count == 0 && !toolpaths.empty()) {
        int innermost_idx = int(toolpaths.size()) - 1;
        while (innermost_idx >= 0) {
            bool has_closed = false;
            for (const ExtrusionLine &line : toolpaths[innermost_idx]) {
                if (line.is_closed) {
                    has_closed = true;
                    break;
                }
            }
            if (has_closed)
                break;
            --innermost_idx;
        }

        if (innermost_idx >= 0) {
            for (const ExtrusionLine &line : toolpaths[innermost_idx]) {
                if (line.is_closed && !line.junctions.empty()) {
                    Polygon contour_poly;
                    contour_poly.points.reserve(line.junctions.size());
                    for (const ExtrusionJunction &junction : line.junctions)
                        contour_poly.points.emplace_back(junction.p);
                    inner_contour.emplace_back(std::move(contour_poly));
                }
            }
        }
    }

    if (!inner_contour.empty() && inset_count > 0 && !m_thin_contour_regeneration_attempted) {
        const coord_t  fill_bead      = fixed_width_internal > 0 ? std::min(fixed_width_internal, bead_width_x) : bead_width_x;
        const coord_t  thin_threshold = coord_t(fill_bead * 2.0);
        const coord_t  test_offset    = thin_threshold / 2;
        const Polygons eroded         = offset(inner_contour, -float(test_offset));

        if (eroded.empty()) {
            const coord_t  min_sensible_width = fill_bead / 2;
            const Polygons min_eroded         = offset(inner_contour, -float(min_sensible_width / 2));

            if (!min_eroded.empty()) {
                m_thin_contour_regeneration_attempted = true;
                toolpaths.clear();
                inner_contour.clear();
                toolpaths_generated = false;
                inset_count++;
                generate();
                return;
            }
        }
    }
}

const Polygons &WallToolPaths::getInnerContour()
{
    if (!toolpaths_generated && inset_count > 0)
        generate();
    else if (inset_count == 0)
        return outline;
    return inner_contour;
}

bool WallToolPaths::removeEmptyToolPaths(std::vector<VariableWidthLines> &toolpaths)
{
    toolpaths.erase(std::remove_if(toolpaths.begin(), toolpaths.end(),
                                   [](const VariableWidthLines &lines) { return lines.empty(); }),
                    toolpaths.end());
    return toolpaths.empty();
}

} // namespace Slic3r::Athena
