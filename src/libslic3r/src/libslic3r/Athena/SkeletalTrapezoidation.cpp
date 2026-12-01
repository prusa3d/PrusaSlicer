///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2021 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#include "SkeletalTrapezoidation.hpp"

#include <Slic3r/Log.hpp>
#include <ankerl/unordered_dense.h>
#include <boost/polygon/polygon.hpp>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <queue>
#include <utility>

#include "Slic3r/Biz/Algorithms/Point.hpp"
#include "Slic3r/Biz/CGAL/Algorithms/VoronoiUtils.hpp"
#include "libslic3r/Athena/SkeletalTrapezoidationEdge.hpp"
#include "libslic3r/Athena/SkeletalTrapezoidationJoint.hpp"
#include "libslic3r/Athena/utils/ExtrusionJunction.hpp"
#include "libslic3r/Athena/utils/ExtrusionLine.hpp"
#include "libslic3r/Polygon.hpp"

#ifndef NDEBUG
#include "libslic3r/EdgeGrid.hpp"
#endif

#define SKELETAL_TRAPEZOIDATION_BEAD_SEARCH_MAX 1000

namespace Slic3r::Athena {

using Slic3r::Biz::CGAL::Algorithms::PointCellRange;
using Slic3r::Biz::CGAL::Algorithms::SegmentCellRange;
using Slic3r::Biz::CGAL::Algorithms::VoronoiUtils;

SkeletalTrapezoidation::node_t &SkeletalTrapezoidation::makeNode(const VD::vertex_type &vd_node, Point p)
{
    auto he_node_it = vd_node_to_he_node.find(&vd_node);
    if (he_node_it == vd_node_to_he_node.end()) {
        graph.nodes.emplace_front(SkeletalTrapezoidationJoint(), p);
        node_t &node = graph.nodes.front();
        vd_node_to_he_node.emplace(&vd_node, &node);
        return node;
    }
    return *he_node_it->second;
}

void SkeletalTrapezoidation::transferEdge(const Point                &from,
                                          const Point                &to,
                                          const VD::edge_type        &vd_edge,
                                          edge_t                    *&prev_edge,
                                          const Point                &start_source_point,
                                          const Point                &end_source_point,
                                          const std::vector<Segment> &segments)
{
    auto he_edge_it = vd_edge_to_he_edge.find(vd_edge.twin());
    if (he_edge_it != vd_edge_to_he_edge.end()) {
        edge_t *source_twin = he_edge_it->second;
        assert(source_twin);
        auto end_node_it = vd_node_to_he_node.find(vd_edge.vertex1());
        assert(end_node_it != vd_node_to_he_node.end());
        node_t *end_node = end_node_it->second;
        for (edge_t *twin = source_twin;; twin = twin->prev->twin->prev) {
            if (!twin) {
                SPDLOG_WARN("Encountered a voronoi edge without twin.");
                return;
            }
            graph.edges.emplace_front(SkeletalTrapezoidationEdge());
            edge_t *edge              = &graph.edges.front();
            edge->from                = twin->to;
            edge->to                  = twin->from;
            edge->twin                = twin;
            twin->twin                = edge;
            edge->from->incident_edge = edge;

            if (prev_edge) {
                edge->prev      = prev_edge;
                prev_edge->next = edge;
            }

            prev_edge = edge;

            if (prev_edge->to == end_node)
                return;

            if (!twin->prev || !twin->prev->twin || !twin->prev->twin->prev) {
                SPDLOG_ERROR("Discretized segment behaves oddly!");
                return;
            }

            graph.makeRib(prev_edge, start_source_point, end_source_point);
        }
    } else {
        Points discretized = discretize(vd_edge, segments);
        assert(discretized.size() >= 2);
        if (discretized.size() < 2)
            SPDLOG_WARN("Discretized Voronoi edge is degenerate.");

        assert(!prev_edge || prev_edge->to);
        if (prev_edge && !prev_edge->to)
            SPDLOG_WARN("Previous edge doesn't go anywhere.");

        node_t *v0 = prev_edge ? prev_edge->to : &makeNode(*vd_edge.vertex0(), from);
        for (size_t p1_idx = 1; p1_idx < discretized.size(); ++p1_idx) {
            Point   p1 = discretized[p1_idx];
            node_t *v1;
            if (p1_idx < discretized.size() - 1) {
                graph.nodes.emplace_front(SkeletalTrapezoidationJoint(), p1);
                v1 = &graph.nodes.front();
            } else {
                v1 = &makeNode(*vd_edge.vertex1(), to);
            }

            graph.edges.emplace_front(SkeletalTrapezoidationEdge());
            edge_t *edge              = &graph.edges.front();
            edge->from                = v0;
            edge->to                  = v1;
            edge->from->incident_edge = edge;

            if (prev_edge) {
                edge->prev      = prev_edge;
                prev_edge->next = edge;
            }

            prev_edge = edge;
            v0        = v1;

            if (p1_idx < discretized.size() - 1)
                graph.makeRib(prev_edge, start_source_point, end_source_point);
        }
        assert(prev_edge);
        vd_edge_to_he_edge.emplace(&vd_edge, prev_edge);
    }
}

Points SkeletalTrapezoidation::discretize(const VD::edge_type &vd_edge, const std::vector<Segment> &segments)
{
    assert(VoronoiUtils::is_in_range<coord_t>(vd_edge));

    const VD::cell_type *left_cell  = vd_edge.cell();
    const VD::cell_type *right_cell = vd_edge.twin()->cell();

    Point start = VoronoiUtils::to_point(vd_edge.vertex0()).cast<coord_t>();
    Point end   = VoronoiUtils::to_point(vd_edge.vertex1()).cast<coord_t>();

    const bool point_left  = left_cell->contains_point();
    const bool point_right = right_cell->contains_point();
    if ((!point_left && !point_right) || vd_edge.is_secondary()) {
        return Points({start, end});
    } else if (point_left != point_right) {
        Point          p = VoronoiUtils::get_source_point(*(point_left ? left_cell : right_cell), segments.begin(), segments.end());
        const Segment &s = VoronoiUtils::get_source_segment(*(point_left ? right_cell : left_cell), segments.begin(), segments.end());
        return VoronoiUtils::discretize_parabola(p, s, start, end, discretization_step_size, transitioning_angle);
    } else {
        Point   left_point    = VoronoiUtils::get_source_point(*left_cell, segments.begin(), segments.end());
        Point   right_point   = VoronoiUtils::get_source_point(*right_cell, segments.begin(), segments.end());
        coord_t d             = (right_point - left_point).cast<int64_t>().norm();
        Point   middle        = (left_point + right_point) / 2;
        Point   x_axis_dir    = perp(Point(right_point - left_point));
        coord_t x_axis_length = x_axis_dir.cast<int64_t>().norm();

        const auto projected_x = [x_axis_dir, x_axis_length, middle](Point from) {
            Point vec = from - middle;
            assert((vec.cast<int64_t>().dot(x_axis_dir.cast<int64_t>()) / int64_t(x_axis_length)) <= std::numeric_limits<coord_t>::max());
            return coord_t(vec.cast<int64_t>().dot(x_axis_dir.cast<int64_t>()) / int64_t(x_axis_length));
        };

        coord_t start_x = projected_x(start);
        coord_t end_x   = projected_x(end);

        float   bound           = 0.5f / std::tan((float(M_PI) - float(transitioning_angle)) * 0.5f);
        int64_t marking_start_x = -int64_t(d) * bound;
        int64_t marking_end_x   = int64_t(d) * bound;

        Point   marking_start = middle + (x_axis_dir.cast<int64_t>() * marking_start_x / int64_t(x_axis_length)).cast<coord_t>();
        Point   marking_end   = middle + (x_axis_dir.cast<int64_t>() * marking_end_x / int64_t(x_axis_length)).cast<coord_t>();
        int64_t direction     = 1;

        if (start_x > end_x) {
            direction = -1;
            std::swap(marking_start, marking_end);
            std::swap(marking_start_x, marking_end_x);
        }

        Point  a = start;
        Point  b = end;
        Points ret;
        ret.emplace_back(a);

        bool add_marking_start = marking_start_x * direction > int64_t(start_x) * direction;
        bool add_marking_end   = marking_end_x * direction > int64_t(start_x) * direction;

        Point   ab         = b - a;
        coord_t ab_size    = ab.cast<int64_t>().norm();
        coord_t step_count = (ab_size + discretization_step_size / 2) / discretization_step_size;
        if (step_count % 2 == 1)
            step_count++;
        for (coord_t step = 1; step < step_count; ++step) {
            Point   here   = a + (ab.cast<int64_t>() * int64_t(step) / int64_t(step_count)).cast<coord_t>();
            coord_t x_here = projected_x(here);
            if (add_marking_start && marking_start_x * direction < int64_t(x_here) * direction) {
                ret.emplace_back(marking_start);
                add_marking_start = false;
            }
            if (add_marking_end && marking_end_x * direction < int64_t(x_here) * direction) {
                ret.emplace_back(marking_end);
                add_marking_end = false;
            }
            ret.emplace_back(here);
        }
        if (add_marking_end && marking_end_x * direction < int64_t(end_x) * direction)
            ret.emplace_back(marking_end);
        ret.emplace_back(b);
        return ret;
    }
}

SkeletalTrapezoidation::SkeletalTrapezoidation(const Polygons        &polys,
                                               const BeadingStrategy &beading_strategy,
                                               double                 transitioning_angle,
                                               coord_t                discretization_step_size,
                                               coord_t                transition_filter_dist,
                                               coord_t                allowed_filter_deviation,
                                               coord_t                beading_propagation_transition_dist,
                                               coord_t                max_bead_width_external,
                                               coord_t                max_bead_width_internal,
                                               coord_t                ext_perimeter_spacing,
                                               double                 debug_print_z,
                                               int                    debug_layer_id)
    : transitioning_angle(transitioning_angle)
    , discretization_step_size(discretization_step_size)
    , transition_filter_dist(transition_filter_dist)
    , allowed_filter_deviation(allowed_filter_deviation)
    , beading_propagation_transition_dist(beading_propagation_transition_dist)
    , max_bead_width_external(max_bead_width_external)
    , max_bead_width_internal(max_bead_width_internal)
    , ext_perimeter_spacing(ext_perimeter_spacing)
    , debug_print_z(debug_print_z)
    , debug_layer_id(debug_layer_id)
    , beading_strategy(beading_strategy)
{
    constructFromPolygons(polys);
}

void SkeletalTrapezoidation::constructFromPolygons(const Polygons &polys)
{
    assert([&polys]() -> bool {
        EdgeGrid::Grid grid;
        grid.set_bbox(Slic3r::get_extents(polys));
        grid.create(polys, scaled<coord_t>(10.));
        return !grid.has_intersecting_edges();
    }());

    constexpr int64_t squared_min_vertex_dist = int64_t(5) * int64_t(5);
    Polygons          clean_polys;
    clean_polys.reserve(polys.size());
    for (const Polygon &poly : polys) {
        Polygon clean;
        clean.points.reserve(poly.points.size());
        for (const Point &p : poly.points) {
            if (clean.points.empty() ||
                (p - clean.points.back()).cast<int64_t>().squaredNorm() > squared_min_vertex_dist) {
                clean.points.emplace_back(p);
            }
        }
        while (clean.points.size() > 2 &&
               (clean.points.back() - clean.points.front()).cast<int64_t>().squaredNorm() <= squared_min_vertex_dist) {
            clean.points.pop_back();
        }
        if (clean.points.size() >= 3)
            clean_polys.emplace_back(std::move(clean));
    }

    vd_edge_to_he_edge.clear();
    vd_node_to_he_node.clear();

    if (clean_polys.empty())
        return;

    std::vector<Segment> segments;
    for (size_t poly_idx = 0; poly_idx < clean_polys.size(); ++poly_idx)
        for (size_t point_idx = 0; point_idx < clean_polys[poly_idx].size(); ++point_idx)
            segments.emplace_back(&clean_polys, poly_idx, point_idx);

    VD voronoi_diagram;
    voronoi_diagram.construct_voronoi(segments.cbegin(), segments.cend());

    assert(this->graph.edges.empty() && this->graph.nodes.empty() && this->vd_edge_to_he_edge.empty() &&
           this->vd_node_to_he_node.empty());

    for (const VD::cell_type &cell : voronoi_diagram.cells()) {
        if (!cell.incident_edge())
            continue;

        Point                start_source_point;
        Point                end_source_point;
        const VD::edge_type *starting_voronoi_edge = nullptr;
        const VD::edge_type *ending_voronoi_edge   = nullptr;

        if (cell.contains_point()) {
            PointCellRange<Point> cell_range = VoronoiUtils::compute_point_cell_range(cell, segments.cbegin(), segments.cend());
            start_source_point               = cell_range.source_point;
            end_source_point                 = cell_range.source_point;
            starting_voronoi_edge            = cell_range.edge_begin;
            ending_voronoi_edge              = cell_range.edge_end;
            if (!cell_range.is_valid())
                continue;
        } else {
            assert(cell.contains_segment());
            SegmentCellRange<Point> cell_range = VoronoiUtils::compute_segment_cell_range(cell, segments.cbegin(), segments.cend());
            if (!cell_range.is_valid())
                continue;
            start_source_point    = cell_range.source_segment_start_point;
            end_source_point      = cell_range.source_segment_end_point;
            starting_voronoi_edge = cell_range.edge_begin;
            ending_voronoi_edge   = cell_range.edge_end;
        }

        if (!starting_voronoi_edge || !ending_voronoi_edge) {
            assert(false && "Each cell should start / end in a polygon vertex");
            continue;
        }

        assert(VoronoiUtils::is_in_range<coord_t>(*starting_voronoi_edge));
        const int cell_source_poly_id = static_cast<int>(segments[cell.source_index()].poly_idx);

        edge_t *prev_edge = nullptr;
        transferEdge(start_source_point,
                     VoronoiUtils::to_point(starting_voronoi_edge->vertex1()).cast<coord_t>(),
                     *starting_voronoi_edge, prev_edge, start_source_point, end_source_point, segments);
        node_t *starting_node                    = vd_node_to_he_node[starting_voronoi_edge->vertex0()];
        starting_node->data.distance_to_boundary = 0;
        starting_node->data.source_poly_id       = cell_source_poly_id;

        graph.makeRib(prev_edge, start_source_point, end_source_point);
        prev_edge->from->data.source_poly_id = cell_source_poly_id;
        for (const VD::edge_type *vd_edge = starting_voronoi_edge->next(); vd_edge != ending_voronoi_edge; vd_edge = vd_edge->next()) {
            assert(vd_edge->is_finite());
            assert(VoronoiUtils::is_in_range<coord_t>(*vd_edge));

            Point v1 = VoronoiUtils::to_point(vd_edge->vertex0()).cast<coord_t>();
            Point v2 = VoronoiUtils::to_point(vd_edge->vertex1()).cast<coord_t>();
            transferEdge(v1, v2, *vd_edge, prev_edge, start_source_point, end_source_point, segments);
            graph.makeRib(prev_edge, start_source_point, end_source_point);
            prev_edge->from->data.source_poly_id = cell_source_poly_id;
        }

        transferEdge(VoronoiUtils::to_point(ending_voronoi_edge->vertex0()).cast<coord_t>(),
                     end_source_point, *ending_voronoi_edge, prev_edge, start_source_point, end_source_point, segments);
        prev_edge->to->data.distance_to_boundary = 0;
        prev_edge->to->data.source_poly_id       = cell_source_poly_id;
    }

    for (const edge_t &edge : graph.edges) {
        if (!edge.twin) {
            SPDLOG_ERROR("Athena skeletal trapezoidation graph has edges without twins; skipping degenerate region.");
            graph.edges.clear();
            graph.nodes.clear();
            vd_edge_to_he_edge.clear();
            vd_node_to_he_node.clear();
            return;
        }
    }

    separatePointyQuadEndNodes();
    graph.collapseSmallEdges();

    for (edge_t &edge : graph.edges)
        if (!edge.prev)
            edge.from->incident_edge = &edge;
}

using NodeSet = SkeletalTrapezoidation::NodeSet;

void SkeletalTrapezoidation::separatePointyQuadEndNodes()
{
    NodeSet visited_nodes;
    for (edge_t &edge : graph.edges) {
        if (edge.prev)
            continue;
        edge_t *quad_start = &edge;
        if (visited_nodes.find(quad_start->from) == visited_nodes.end()) {
            visited_nodes.emplace(quad_start->from);
        } else {
            graph.nodes.emplace_back(*quad_start->from);
            node_t *new_node        = &graph.nodes.back();
            new_node->incident_edge = quad_start;
            quad_start->from        = new_node;
            quad_start->twin->to    = new_node;
        }
    }
}

void SkeletalTrapezoidation::generateToolpaths(std::vector<VariableWidthLines> &generated_toolpaths,
                                               bool                             filter_outermost_central_edges)
{
    p_generated_toolpaths = &generated_toolpaths;

    if (graph.edges.empty())
        return;

    updateIsCentral();
    filterCentral(central_filter_dist);

    if (filter_outermost_central_edges)
        filterOuterCentral();

    updateBeadCount();
    filterNoncentralRegions();
    generateTransitioningRibs();
    generateExtraRibs();
    generateSegments();
}

void SkeletalTrapezoidation::updateIsCentral()
{
    const coord_t outer_edge_filter_length = beading_strategy.getTransitionThickness(0) / 2;
    const float   cap                      = std::sin(float(beading_strategy.getTransitioningAngle()) * 0.5f);

    for (edge_t &edge : graph.edges) {
        assert(edge.twin);
        if (!edge.twin) {
            SPDLOG_WARN("Encountered a Voronoi edge without twin!");
            continue;
        }
        if (edge.twin->data.centralIsSet()) {
            edge.data.setIsCentral(edge.twin->data.isCentral());
        } else if (edge.data.type == SkeletalTrapezoidationEdge::EdgeType::EXTRA_VD) {
            edge.data.setIsCentral(false);
        } else if (std::max(edge.from->data.distance_to_boundary, edge.to->data.distance_to_boundary) < outer_edge_filter_length) {
            edge.data.setIsCentral(false);
        } else {
            const Point   a  = edge.from->p;
            const Point   b  = edge.to->p;
            const Point   ab = b - a;
            const coord_t dR = std::abs(edge.to->data.distance_to_boundary - edge.from->data.distance_to_boundary);
            const coord_t dD = ab.cast<int64_t>().norm();
            edge.data.setIsCentral(dR < dD * cap);
        }
    }
}

void SkeletalTrapezoidation::filterCentral(coord_t max_length)
{
    for (edge_t &edge : graph.edges) {
        if (isEndOfCentral(edge) && edge.to->isLocalMaximum() && !edge.to->isLocalMaximum())
            filterCentral(edge.twin, 0, max_length);
    }
}

bool SkeletalTrapezoidation::filterCentral(edge_t *starting_edge, coord_t traveled_dist, coord_t max_length)
{
    const coord_t length = (starting_edge->from->p - starting_edge->to->p).cast<int64_t>().norm();
    if (traveled_dist + length > max_length)
        return false;

    bool should_dissolve = true;
    for (edge_t *next_edge = starting_edge->next; next_edge && next_edge != starting_edge->twin; next_edge = next_edge->twin->next) {
        if (next_edge->data.isCentral())
            should_dissolve &= filterCentral(next_edge, traveled_dist + length, max_length);
    }

    should_dissolve &= !starting_edge->to->isLocalMaximum();
    if (should_dissolve) {
        starting_edge->data.setIsCentral(false);
        starting_edge->twin->data.setIsCentral(false);
    }
    return should_dissolve;
}

void SkeletalTrapezoidation::filterOuterCentral()
{
    for (edge_t &edge : graph.edges) {
        if (!edge.prev) {
            edge.data.setIsCentral(false);
            edge.twin->data.setIsCentral(false);
        }
    }
}

void SkeletalTrapezoidation::updateBeadCount()
{
    for (edge_t &edge : graph.edges) {
        if (edge.data.isCentral())
            edge.to->data.bead_count = beading_strategy.getOptimalBeadCount(edge.to->data.distance_to_boundary * 2);
    }

    for (node_t &node : graph.nodes) {
        if (node.isLocalMaximum()) {
            if (node.data.distance_to_boundary < 0) {
                SPDLOG_WARN("Distance to boundary not yet computed for local maximum!");
                node.data.distance_to_boundary = std::numeric_limits<coord_t>::max();
                edge_t *edge                   = node.incident_edge;
                do {
                    node.data.distance_to_boundary = std::min(
                        node.data.distance_to_boundary,
                        edge->to->data.distance_to_boundary + coord_t((edge->from->p - edge->to->p).cast<int64_t>().norm()));
                } while (edge = edge->twin->next, edge != node.incident_edge);
            }
            node.data.bead_count = beading_strategy.getOptimalBeadCount(node.data.distance_to_boundary * 2);
        }
    }
}

void SkeletalTrapezoidation::filterNoncentralRegions()
{
    for (edge_t &edge : graph.edges) {
        if (!isEndOfCentral(edge))
            continue;
        if (edge.to->data.bead_count < 0 && edge.to->data.distance_to_boundary != 0)
            SPDLOG_WARN("Encountered an uninitialized bead at the boundary!");
        assert(edge.to->data.bead_count >= 0 || edge.to->data.distance_to_boundary == 0);
        constexpr coord_t max_dist = scaled<coord_t>(0.4);
        filterNoncentralRegions(&edge, edge.to->data.bead_count, 0, max_dist);
    }
}

bool SkeletalTrapezoidation::filterNoncentralRegions(edge_t *to_edge, coord_t bead_count, coord_t traveled_dist, coord_t max_dist)
{
    const coord_t r = to_edge->to->data.distance_to_boundary;

    edge_t *next_edge = to_edge->next;
    for (; next_edge && next_edge != to_edge->twin; next_edge = next_edge->twin->next) {
        if (next_edge->to->data.distance_to_boundary >= r || shorter_then(next_edge->to->p - next_edge->from->p, scaled<coord_t>(0.01)))
            break;
    }
    if (next_edge == to_edge->twin || !next_edge)
        return false;

    const coord_t length = (next_edge->to->p - next_edge->from->p).cast<int64_t>().norm();

    bool dissolve = false;
    if (next_edge->to->data.bead_count == bead_count)
        dissolve = true;
    else if (next_edge->to->data.bead_count < 0)
        dissolve = filterNoncentralRegions(next_edge, bead_count, traveled_dist + length, max_dist);
    else
        dissolve = (traveled_dist + length < max_dist) && std::abs(next_edge->to->data.bead_count - bead_count) == 1;

    if (dissolve) {
        next_edge->data.setIsCentral(true);
        next_edge->twin->data.setIsCentral(true);
        next_edge->to->data.bead_count       = beading_strategy.getOptimalBeadCount(next_edge->to->data.distance_to_boundary * 2);
        next_edge->to->data.transition_ratio = 0;
    }
    return dissolve;
}

void SkeletalTrapezoidation::generateTransitioningRibs()
{
    ptr_vector_t<std::list<TransitionMiddle>> edge_transitions;
    generateTransitionMids(edge_transitions);

    for (edge_t &edge : graph.edges) {
        if (edge.data.isCentral() && edge.from->data.bead_count != edge.to->data.bead_count)
            assert(edge.data.hasTransitions() || edge.twin->data.hasTransitions());
    }

    filterTransitionMids();

    ptr_vector_t<std::list<TransitionEnd>> edge_transition_ends;
    generateAllTransitionEnds(edge_transition_ends);

    applyTransitions(edge_transition_ends);
}

void SkeletalTrapezoidation::generateTransitionMids(ptr_vector_t<std::list<TransitionMiddle>> &edge_transitions)
{
    for (edge_t &edge : graph.edges) {
        assert(edge.data.centralIsSet());
        if (!edge.data.isCentral())
            continue;
        const coord_t start_R          = edge.from->data.distance_to_boundary;
        const coord_t end_R            = edge.to->data.distance_to_boundary;
        const int     start_bead_count = edge.from->data.bead_count;
        const int     end_bead_count   = edge.to->data.bead_count;

        if (start_R == end_R) {
            assert(edge.from->data.bead_count == edge.to->data.bead_count);
            if (edge.from->data.bead_count != edge.to->data.bead_count) {
                SPDLOG_WARN("Bead count {} is different from {} even though distance to boundary is the same.",
                            edge.from->data.bead_count, edge.to->data.bead_count);
            }
            continue;
        } else if (start_R > end_R) {
            continue;
        }

        if (edge.from->data.bead_count == edge.to->data.bead_count)
            continue;

        if (start_bead_count > beading_strategy.getOptimalBeadCount(start_R * 2) ||
            end_bead_count > beading_strategy.getOptimalBeadCount(end_R * 2)) {
            SPDLOG_ERROR("transitioning segment overlap! (?)");
        }
        assert(start_R < end_R);

        const coord_t edge_size = (edge.from->p - edge.to->p).cast<int64_t>().norm();
        for (int transition_lower_bead_count = start_bead_count; transition_lower_bead_count < end_bead_count; ++transition_lower_bead_count) {
            coord_t mid_R = beading_strategy.getTransitionThickness(transition_lower_bead_count) / 2;
            if (mid_R > end_R) {
                SPDLOG_ERROR("transition on segment lies outside of segment!");
                mid_R = end_R;
            }
            if (mid_R < start_R) {
                SPDLOG_ERROR("transition on segment lies outside of segment!");
                mid_R = start_R;
            }
            const coord_t mid_pos = int64_t(edge_size) * int64_t(mid_R - start_R) / int64_t(end_R - start_R);

            assert(mid_pos >= 0 && mid_pos <= edge_size);
            auto           transitions  = edge.data.getTransitions();
            constexpr bool ignore_empty = true;
            assert((!edge.data.hasTransitions(ignore_empty)) || mid_pos >= transitions->back().pos);
            if (!edge.data.hasTransitions(ignore_empty)) {
                edge_transitions.emplace_back(std::make_shared<std::list<TransitionMiddle>>());
                edge.data.setTransitions(edge_transitions.back());
                transitions = edge.data.getTransitions();
            }
            transitions->emplace_back(mid_pos, transition_lower_bead_count, mid_R);
        }
        assert((edge.from->data.bead_count == edge.to->data.bead_count) || edge.data.hasTransitions());
    }
}

void SkeletalTrapezoidation::filterTransitionMids()
{
    for (edge_t &edge : graph.edges) {
        if (!edge.data.hasTransitions())
            continue;
        auto &transitions = *edge.data.getTransitions();

        assert(transitions.front().lower_bead_count <= transitions.back().lower_bead_count);
        assert(edge.from->data.distance_to_boundary <= edge.to->data.distance_to_boundary);

        const Point   a       = edge.from->p;
        const Point   b       = edge.to->p;
        const Point   ab      = b - a;
        const coord_t ab_size = ab.cast<int64_t>().norm();

        bool                        going_up             = true;
        std::list<TransitionMidRef> to_be_dissolved_back = dissolveNearbyTransitions(&edge, transitions.back(), ab_size - transitions.back().pos, transition_filter_dist, going_up);
        bool                        should_dissolve_back = !to_be_dissolved_back.empty();
        for (TransitionMidRef &ref : to_be_dissolved_back) {
            dissolveBeadCountRegion(&edge, transitions.back().lower_bead_count + 1, transitions.back().lower_bead_count);
            ref.edge->data.getTransitions()->erase(ref.transition_it);
        }

        {
            const coord_t trans_bead_count             = transitions.back().lower_bead_count;
            const coord_t upper_transition_half_length = (1.0 - beading_strategy.getTransitionAnchorPos(trans_bead_count)) * beading_strategy.getTransitioningLength(trans_bead_count);
            should_dissolve_back |= filterEndOfCentralTransition(&edge, ab_size - transitions.back().pos, upper_transition_half_length, trans_bead_count);
        }

        if (should_dissolve_back)
            transitions.pop_back();
        if (transitions.empty())
            continue;

        going_up                                          = false;
        std::list<TransitionMidRef> to_be_dissolved_front = dissolveNearbyTransitions(edge.twin, transitions.front(), transitions.front().pos, transition_filter_dist, going_up);
        bool                        should_dissolve_front = !to_be_dissolved_front.empty();
        for (TransitionMidRef &ref : to_be_dissolved_front) {
            dissolveBeadCountRegion(edge.twin, transitions.front().lower_bead_count, transitions.front().lower_bead_count + 1);
            ref.edge->data.getTransitions()->erase(ref.transition_it);
        }

        {
            const coord_t trans_bead_count             = transitions.front().lower_bead_count;
            const coord_t lower_transition_half_length = beading_strategy.getTransitionAnchorPos(trans_bead_count) * beading_strategy.getTransitioningLength(trans_bead_count);
            should_dissolve_front |= filterEndOfCentralTransition(edge.twin, transitions.front().pos, lower_transition_half_length, trans_bead_count + 1);
        }

        if (should_dissolve_front)
            transitions.pop_front();
    }
}

std::list<SkeletalTrapezoidation::TransitionMidRef> SkeletalTrapezoidation::dissolveNearbyTransitions(
    edge_t *edge_to_start, TransitionMiddle &origin_transition, coord_t traveled_dist, coord_t max_dist, bool going_up)
{
    std::list<TransitionMidRef> to_be_dissolved;
    if (traveled_dist > max_dist)
        return to_be_dissolved;

    bool should_dissolve = true;
    for (edge_t *edge = edge_to_start->next; edge && edge != edge_to_start->twin; edge = edge->twin->next) {
        if (!edge->data.isCentral())
            continue;

        const Point   a                            = edge->from->p;
        const Point   b                            = edge->to->p;
        const Point   ab                           = b - a;
        const coord_t ab_size                      = ab.cast<int64_t>().norm();
        const bool    is_aligned                   = edge->isUpward();
        edge_t       *aligned_edge                 = is_aligned ? edge : edge->twin;
        bool          seen_transition_on_this_edge = false;

        const coord_t origin_radius          = origin_transition.feature_radius;
        const coord_t radius_here            = edge->from->data.distance_to_boundary;
        const bool    dissolve_result_is_odd = bool(origin_transition.lower_bead_count % 2) == going_up;
        const coord_t width_deviation        = std::abs(origin_radius - radius_here) * 2;
        const coord_t line_width_deviation   = dissolve_result_is_odd ? width_deviation : width_deviation / 2;
        if (line_width_deviation > allowed_filter_deviation)
            should_dissolve = false;

        if (should_dissolve && aligned_edge->data.hasTransitions()) {
            auto &transitions = *aligned_edge->data.getTransitions();
            for (auto transition_it = transitions.begin(); transition_it != transitions.end(); ++transition_it) {
                const coord_t pos = is_aligned ? transition_it->pos : ab_size - transition_it->pos;
                if (traveled_dist + pos < max_dist && transition_it->lower_bead_count == origin_transition.lower_bead_count) {
                    if (traveled_dist + pos < beading_strategy.getTransitioningLength(transition_it->lower_bead_count))
                        assert(going_up != is_aligned || transition_it->lower_bead_count == 0);
                    to_be_dissolved.emplace_back(aligned_edge, transition_it);
                    seen_transition_on_this_edge = true;
                }
            }
        }
        if (should_dissolve && !seen_transition_on_this_edge) {
            std::list<TransitionMidRef> to_be_dissolved_here =
                dissolveNearbyTransitions(edge, origin_transition, traveled_dist + ab_size, max_dist, going_up);
            if (to_be_dissolved_here.empty()) {
                to_be_dissolved.clear();
                return to_be_dissolved;
            }
            to_be_dissolved.splice(to_be_dissolved.end(), to_be_dissolved_here);
            should_dissolve = should_dissolve && !to_be_dissolved.empty();
        }
    }

    if (!should_dissolve)
        to_be_dissolved.clear();
    return to_be_dissolved;
}

void SkeletalTrapezoidation::dissolveBeadCountRegion(edge_t *edge_to_start, coord_t from_bead_count, coord_t to_bead_count)
{
    assert(from_bead_count != to_bead_count);
    if (edge_to_start->to->data.bead_count != from_bead_count)
        return;

    edge_to_start->to->data.bead_count = to_bead_count;
    for (edge_t *edge = edge_to_start->next; edge && edge != edge_to_start->twin; edge = edge->twin->next) {
        if (!edge->data.isCentral())
            continue;
        dissolveBeadCountRegion(edge, from_bead_count, to_bead_count);
    }
}

bool SkeletalTrapezoidation::filterEndOfCentralTransition(edge_t *edge_to_start, coord_t traveled_dist, coord_t max_dist, coord_t replacing_bead_count)
{
    if (traveled_dist > max_dist)
        return false;

    bool is_end_of_central = true;
    bool should_dissolve   = false;
    for (edge_t *next_edge = edge_to_start->next; next_edge && next_edge != edge_to_start->twin; next_edge = next_edge->twin->next) {
        if (next_edge->data.isCentral()) {
            const coord_t length = (next_edge->to->p - next_edge->from->p).cast<int64_t>().norm();
            should_dissolve |= filterEndOfCentralTransition(next_edge, traveled_dist + length, max_dist, replacing_bead_count);
            is_end_of_central = false;
        }
    }
    if (is_end_of_central && traveled_dist < max_dist)
        should_dissolve = true;

    if (should_dissolve)
        edge_to_start->to->data.bead_count = replacing_bead_count;
    return should_dissolve;
}

void SkeletalTrapezoidation::generateAllTransitionEnds(ptr_vector_t<std::list<TransitionEnd>> &edge_transition_ends)
{
    for (edge_t &edge : graph.edges) {
        if (!edge.data.hasTransitions())
            continue;
        auto &transition_positions = *edge.data.getTransitions();

        assert(edge.from->data.distance_to_boundary <= edge.to->data.distance_to_boundary);
        for (TransitionMiddle &transition_middle : transition_positions) {
            assert(transition_positions.front().pos <= transition_middle.pos);
            assert(transition_middle.pos <= transition_positions.back().pos);
            generateTransitionEnds(edge, transition_middle.pos, transition_middle.lower_bead_count, edge_transition_ends);
        }
    }
}

void SkeletalTrapezoidation::generateTransitionEnds(edge_t                                 &edge,
                                                    coord_t                                 mid_pos,
                                                    coord_t                                 lower_bead_count,
                                                    ptr_vector_t<std::list<TransitionEnd>> &edge_transition_ends)
{
    const Point   a       = edge.from->p;
    const Point   b       = edge.to->p;
    const Point   ab      = b - a;
    const coord_t ab_size = ab.cast<int64_t>().norm();

    const coord_t   transition_length                       = beading_strategy.getTransitioningLength(lower_bead_count);
    const float     transition_mid_position                 = beading_strategy.getTransitionAnchorPos(lower_bead_count);
    constexpr float inner_bead_width_ratio_after_transition = 1.0f;

    constexpr coord_t start_rest = 0;
    const float       mid_rest   = transition_mid_position * inner_bead_width_ratio_after_transition;
    constexpr float   end_rest   = inner_bead_width_ratio_after_transition;

    {
        const coord_t start_pos              = ab_size - mid_pos;
        const coord_t transition_half_length = transition_mid_position * int64_t(transition_length);
        const coord_t end_pos                = start_pos + transition_half_length;
        generateTransitionEnd(*edge.twin, start_pos, end_pos, transition_half_length, mid_rest, start_rest, lower_bead_count, edge_transition_ends);
    }

    {
        const coord_t start_pos              = mid_pos;
        const coord_t transition_half_length = (1.0f - transition_mid_position) * transition_length;
        const coord_t end_pos                = mid_pos + transition_half_length;
        generateTransitionEnd(edge, start_pos, end_pos, transition_half_length, mid_rest, end_rest, lower_bead_count, edge_transition_ends);
    }
}

bool SkeletalTrapezoidation::generateTransitionEnd(edge_t                                 &edge,
                                                   coord_t                                 start_pos,
                                                   coord_t                                 end_pos,
                                                   coord_t                                 transition_half_length,
                                                   double                                  start_rest,
                                                   double                                  end_rest,
                                                   coord_t                                 lower_bead_count,
                                                   ptr_vector_t<std::list<TransitionEnd>> &edge_transition_ends)
{
    const Point   a       = edge.from->p;
    const Point   b       = edge.to->p;
    const Point   ab      = b - a;
    const coord_t ab_size = ab.cast<int64_t>().norm();

    assert(start_pos <= ab_size);
    if (start_pos > ab_size)
        SPDLOG_WARN("Start position of edge is beyond edge range.");

    const bool going_up = end_rest > start_rest;

    assert(edge.data.isCentral());
    if (!edge.data.isCentral()) {
        SPDLOG_WARN("This function shouldn't generate ends in or beyond non-central regions.");
        return false;
    }

    if (end_pos > ab_size) {
        const float rest = float(end_rest - (start_rest - end_rest) * (end_pos - ab_size) / (start_pos - end_pos));
        assert(rest >= 0 && rest <= std::max(end_rest, start_rest) && rest >= std::min(end_rest, start_rest));

        coord_t central_edge_count = 0;
        for (edge_t *outgoing = edge.next; outgoing && outgoing != edge.twin; outgoing = outgoing->twin->next) {
            if (!outgoing->data.isCentral())
                continue;
            central_edge_count++;
        }

        bool is_only_going_down = true;
        bool has_recursed       = false;
        for (edge_t *outgoing = edge.next; outgoing && outgoing != edge.twin;) {
            edge_t *next = outgoing->twin->next;
            if (!outgoing->data.isCentral()) {
                outgoing = next;
                continue;
            }
            if (central_edge_count > 1 && going_up && isGoingDown(outgoing, 0, end_pos - ab_size + transition_half_length, lower_bead_count)) {
                outgoing = next;
                continue;
            }
            const bool is_going_down = generateTransitionEnd(*outgoing, 0, end_pos - ab_size, transition_half_length, rest, end_rest, lower_bead_count, edge_transition_ends);
            is_only_going_down &= is_going_down;
            outgoing     = next;
            has_recursed = true;
        }
        if (!going_up || (has_recursed && !is_only_going_down)) {
            edge.to->data.transition_ratio = rest;
            edge.to->data.bead_count       = lower_bead_count;
        }
        return is_only_going_down;
    } else {
        const bool is_lower_end = end_rest == 0;
        coord_t    pos          = -1;

        edge_t *upward_edge = nullptr;
        if (edge.isUpward()) {
            upward_edge = &edge;
            pos         = end_pos;
        } else {
            upward_edge = edge.twin;
            pos         = ab_size - end_pos;
        }

        if (!upward_edge->data.hasTransitionEnds()) {
            edge_transition_ends.emplace_back(std::make_shared<std::list<TransitionEnd>>());
            upward_edge->data.setTransitionEnds(edge_transition_ends.back());
        }
        auto transitions = upward_edge->data.getTransitionEnds();

        assert(ab_size == (edge.twin->from->p - edge.twin->to->p).cast<int64_t>().norm());
        assert(pos <= ab_size);
        if (transitions->empty() || pos < transitions->front().pos)
            transitions->emplace_front(pos, lower_bead_count, is_lower_end);
        else
            transitions->emplace_back(pos, lower_bead_count, is_lower_end);
        return false;
    }
}

bool SkeletalTrapezoidation::isGoingDown(edge_t *outgoing, coord_t traveled_dist, coord_t max_dist, coord_t lower_bead_count) const
{
    if (outgoing->to->data.distance_to_boundary == 0)
        return true;
    const bool is_upward   = outgoing->to->data.distance_to_boundary >= outgoing->from->data.distance_to_boundary;
    edge_t    *upward_edge = is_upward ? outgoing : outgoing->twin;
    if (outgoing->to->data.bead_count > lower_bead_count + 1) {
        assert(upward_edge->data.hasTransitions() && "If the bead count is going down there has to be a transition mid!");
        if (!upward_edge->data.hasTransitions())
            SPDLOG_WARN("If the bead count is going down there has to be a transition mid!");
        return false;
    }
    const coord_t length = (outgoing->to->p - outgoing->from->p).cast<int64_t>().norm();
    if (upward_edge->data.hasTransitions()) {
        auto             &transition_mids = *upward_edge->data.getTransitions();
        TransitionMiddle &mid             = is_upward ? transition_mids.front() : transition_mids.back();
        if (mid.lower_bead_count == lower_bead_count &&
            ((is_upward && mid.pos + traveled_dist < max_dist) || (!is_upward && length - mid.pos + traveled_dist < max_dist))) {
            return true;
        }
    }
    if (traveled_dist + length > max_dist)
        return false;
    if (outgoing->to->data.bead_count <= lower_bead_count &&
        !(outgoing->to->data.bead_count == lower_bead_count && outgoing->to->data.transition_ratio > 0.0)) {
        return true;
    }

    bool is_only_going_down = true;
    bool has_recursed       = false;
    for (edge_t *next = outgoing->next; next && next != outgoing->twin; next = next->twin->next) {
        if (!next->data.isCentral())
            continue;
        const bool is_going_down = isGoingDown(next, traveled_dist + length, max_dist, lower_bead_count);
        is_only_going_down &= is_going_down;
        has_recursed = true;
    }
    return has_recursed && is_only_going_down;
}

static inline Point normal(const Point &p0, coord_t len)
{
    const int64_t _len = p0.cast<int64_t>().norm();
    if (_len < 1)
        return Point(len, 0);
    return (p0.cast<int64_t>() * int64_t(len) / _len).cast<coord_t>();
}

void SkeletalTrapezoidation::applyTransitions(ptr_vector_t<std::list<TransitionEnd>> &edge_transition_ends)
{
    for (edge_t &edge : graph.edges) {
        if (edge.twin->data.hasTransitionEnds()) {
            const coord_t length               = (edge.from->p - edge.to->p).cast<int64_t>().norm();
            auto         &twin_transition_ends = *edge.twin->data.getTransitionEnds();
            if (!edge.data.hasTransitionEnds()) {
                edge_transition_ends.emplace_back(std::make_shared<std::list<TransitionEnd>>());
                edge.data.setTransitionEnds(edge_transition_ends.back());
            }
            auto &transition_ends = *edge.data.getTransitionEnds();
            for (TransitionEnd &end : twin_transition_ends)
                transition_ends.emplace_back(length - end.pos, end.lower_bead_count, end.is_lower_end);
            twin_transition_ends.clear();
        }
    }

    for (edge_t &edge : graph.edges) {
        if (!edge.data.hasTransitionEnds())
            continue;

        assert(edge.data.isCentral());

        auto &transitions = *edge.data.getTransitionEnds();
        transitions.sort([](const TransitionEnd &a, const TransitionEnd &b) { return a.pos < b.pos; });

        node_t       *from    = edge.from;
        node_t       *to      = edge.to;
        const Point   a       = from->p;
        const Point   b       = to->p;
        const Point   ab      = b - a;
        const coord_t ab_size = ab.cast<int64_t>().norm();

        edge_t *last_edge_replacing_input = &edge;
        for (TransitionEnd &transition_end : transitions) {
            const coord_t new_node_bead_count = transition_end.is_lower_end ? transition_end.lower_bead_count : transition_end.lower_bead_count + 1;
            const coord_t end_pos             = transition_end.pos;
            node_t       *close_node          = (end_pos < ab_size / 2) ? from : to;
            if ((end_pos < snap_dist || end_pos > ab_size - snap_dist) && close_node->data.bead_count == new_node_bead_count) {
                assert(end_pos <= ab_size);
                close_node->data.transition_ratio = 0;
                continue;
            }
            const Point mid = a + normal(ab, end_pos);

            assert(last_edge_replacing_input->data.isCentral());
            assert(last_edge_replacing_input->data.type != SkeletalTrapezoidationEdge::EdgeType::EXTRA_VD);
            last_edge_replacing_input = graph.insertNode(last_edge_replacing_input, mid, new_node_bead_count);
            assert(last_edge_replacing_input->data.type != SkeletalTrapezoidationEdge::EdgeType::EXTRA_VD);
            assert(last_edge_replacing_input->data.isCentral());
        }
    }
}

bool SkeletalTrapezoidation::isEndOfCentral(const edge_t &edge_to) const
{
    if (!edge_to.data.isCentral())
        return false;
    if (!edge_to.next)
        return true;
    for (const edge_t *edge = edge_to.next; edge && edge != edge_to.twin; edge = edge->twin->next) {
        if (edge->data.isCentral())
            return false;
        assert(edge->twin);
    }
    return true;
}

void SkeletalTrapezoidation::generateExtraRibs()
{
    for (auto edge_it = graph.edges.begin(); edge_it != graph.edges.end(); ++edge_it) {
        edge_t &edge = *edge_it;

        if (!edge.data.isCentral() ||
            shorter_then(edge.to->p - edge.from->p, discretization_step_size) ||
            edge.from->data.distance_to_boundary >= edge.to->data.distance_to_boundary) {
            continue;
        }

        std::vector<coord_t> rib_thicknesses = beading_strategy.getNonlinearThicknesses(edge.from->data.bead_count);
        if (rib_thicknesses.empty())
            continue;

        node_t       *from    = edge.from;
        node_t       *to      = edge.to;
        const Point   a       = from->p;
        const Point   b       = to->p;
        const Point   ab      = b - a;
        const coord_t ab_size = ab.cast<int64_t>().norm();
        const coord_t a_R     = edge.from->data.distance_to_boundary;
        const coord_t b_R     = edge.to->data.distance_to_boundary;

        edge_t *last_edge_replacing_input = &edge;
        for (coord_t rib_thickness : rib_thicknesses) {
            if (rib_thickness / 2 <= a_R)
                continue;
            if (rib_thickness / 2 >= b_R)
                break;

            const coord_t new_node_bead_count = std::min(edge.from->data.bead_count, edge.to->data.bead_count);
            const coord_t end_pos             = int64_t(ab_size) * int64_t(rib_thickness / 2 - a_R) / int64_t(b_R - a_R);
            assert(end_pos > 0 && end_pos < ab_size);
            node_t *close_node = (end_pos < ab_size / 2) ? from : to;
            if ((end_pos < snap_dist || end_pos > ab_size - snap_dist) && close_node->data.bead_count == new_node_bead_count) {
                close_node->data.transition_ratio = 0;
                continue;
            }
            const Point mid           = a + normal(ab, end_pos);
            last_edge_replacing_input = graph.insertNode(last_edge_replacing_input, mid, new_node_bead_count);
        }
    }
}

void SkeletalTrapezoidation::generateSegments()
{
    std::vector<edge_t *> upward_quad_mids;
    for (edge_t &edge : graph.edges) {
        if (edge.prev && edge.next && edge.isUpward())
            upward_quad_mids.emplace_back(&edge);
    }

    std::sort(upward_quad_mids.begin(), upward_quad_mids.end(), [](edge_t *a, edge_t *b) {
        if (a->to->data.distance_to_boundary == b->to->data.distance_to_boundary) {
            if (a->from->data.distance_to_boundary == a->to->data.distance_to_boundary &&
                b->from->data.distance_to_boundary == b->to->data.distance_to_boundary) {
                const coord_t max            = std::numeric_limits<coord_t>::max();
                const coord_t a_dist_from_up = std::min(a->distToGoUp().value_or(max), a->twin->distToGoUp().value_or(max)) - (a->to->p - a->from->p).cast<int64_t>().norm();
                const coord_t b_dist_from_up = std::min(b->distToGoUp().value_or(max), b->twin->distToGoUp().value_or(max)) - (b->to->p - b->from->p).cast<int64_t>().norm();
                return a_dist_from_up < b_dist_from_up;
            } else if (a->from->data.distance_to_boundary == a->to->data.distance_to_boundary) {
                return true;
            } else if (b->from->data.distance_to_boundary == b->to->data.distance_to_boundary) {
                return false;
            }
        }
        return a->to->data.distance_to_boundary > b->to->data.distance_to_boundary;
    });

    ptr_vector_t<BeadingPropagation> node_beadings;
    for (node_t &node : graph.nodes) {
        if (node.data.bead_count <= 0)
            continue;
        if (node.data.transition_ratio == 0) {
            node_beadings.emplace_back(new BeadingPropagation(beading_strategy.compute(node.data.distance_to_boundary * 2, node.data.bead_count)));
            node.data.setBeading(node_beadings.back());
            assert(node_beadings.back()->beading.total_thickness == node.data.distance_to_boundary * 2);
            if (node_beadings.back()->beading.total_thickness != node.data.distance_to_boundary * 2)
                SPDLOG_WARN("If transitioning to an endpoint (ratio 0), the node should be exactly in the middle.");
        } else {
            Beading low_count_beading  = beading_strategy.compute(node.data.distance_to_boundary * 2, node.data.bead_count);
            Beading high_count_beading = beading_strategy.compute(node.data.distance_to_boundary * 2, node.data.bead_count + 1);
            Beading merged             = interpolate(low_count_beading, 1.0 - node.data.transition_ratio, high_count_beading);
            node_beadings.emplace_back(new BeadingPropagation(merged));
            node.data.setBeading(node_beadings.back());
            assert(merged.total_thickness == node.data.distance_to_boundary * 2);
            if (merged.total_thickness != node.data.distance_to_boundary * 2)
                SPDLOG_WARN("If merging two beads, the new bead must be exactly in the middle.");
        }
    }

    propagateBeadingsUpward(upward_quad_mids, node_beadings);
    propagateBeadingsDownward(upward_quad_mids, node_beadings);

    // Enforce max bead width caps after propagation and interpolation.
    for (auto &node : graph.nodes) {
        if (!node.data.hasBeading())
            continue;
        Beading     &beading = node.data.getBeading()->beading;
        const size_t n       = beading.bead_widths.size();
        for (size_t i = 0; i < n; ++i) {
            if (n > 1 && beading.total_thickness > 0 && beading.bead_widths[i] > beading.total_thickness)
                beading.bead_widths[i] = beading.total_thickness;

            const bool    is_external = (i == 0 || i == n - 1);
            const coord_t cap         = is_external ? max_bead_width_external : max_bead_width_internal;
            if (cap > 0 && beading.bead_widths[i] > cap)
                beading.bead_widths[i] = cap;
        }
    }

    ptr_vector_t<LineJunctions> edge_junctions;
    generateJunctions(node_beadings, edge_junctions);
    connectJunctions(edge_junctions);
    generateLocalMaximaSingleBeads();
}

SkeletalTrapezoidation::edge_t *SkeletalTrapezoidation::getQuadMaxRedgeTo(edge_t *quad_start_edge)
{
    assert(quad_start_edge->prev == nullptr);
    assert(quad_start_edge->from->data.distance_to_boundary == 0);
    coord_t max_R = -1;
    edge_t *ret   = nullptr;
    for (edge_t *edge = quad_start_edge; edge; edge = edge->next) {
        const coord_t r = edge->to->data.distance_to_boundary;
        if (r > max_R) {
            max_R = r;
            ret   = edge;
        }
    }

    if (!ret->next && ret->to->data.distance_to_boundary - scaled<coord_t>(0.005) < ret->from->data.distance_to_boundary)
        ret = ret->prev;
    assert(ret && ret->next);
    return ret;
}

void SkeletalTrapezoidation::propagateBeadingsUpward(std::vector<edge_t *>            &upward_quad_mids,
                                                     ptr_vector_t<BeadingPropagation> &node_beadings)
{
    for (auto upward_quad_mids_it = upward_quad_mids.rbegin(); upward_quad_mids_it != upward_quad_mids.rend(); ++upward_quad_mids_it) {
        edge_t *upward_edge = *upward_quad_mids_it;
        if (upward_edge->to->data.bead_count >= 0)
            continue;
        if (!upward_edge->from->data.hasBeading())
            continue;
        BeadingPropagation &lower_beading = *upward_edge->from->data.getBeading();
        if (upward_edge->to->data.hasBeading())
            continue;
        const coord_t      length        = (upward_edge->to->p - upward_edge->from->p).cast<int64_t>().norm();
        BeadingPropagation upper_beading = lower_beading;
        upper_beading.dist_to_bottom_source += length;
        upper_beading.is_upward_propagated_only = true;
        node_beadings.emplace_back(new BeadingPropagation(upper_beading));
        upward_edge->to->data.setBeading(node_beadings.back());
    }
}

void SkeletalTrapezoidation::propagateBeadingsDownward(std::vector<edge_t *>            &upward_quad_mids,
                                                       ptr_vector_t<BeadingPropagation> &node_beadings)
{
    for (edge_t *upward_quad_mid : upward_quad_mids) {
        if (!upward_quad_mid->data.isCentral()) {
            if (upward_quad_mid->from->data.distance_to_boundary == upward_quad_mid->to->data.distance_to_boundary &&
                upward_quad_mid->from->data.hasBeading() && !upward_quad_mid->to->data.hasBeading()) {
                propagateBeadingsDownward(upward_quad_mid->twin, node_beadings);
            } else {
                propagateBeadingsDownward(upward_quad_mid, node_beadings);
            }
        }
    }
}

void SkeletalTrapezoidation::propagateBeadingsDownward(edge_t *edge_to_peak, ptr_vector_t<BeadingPropagation> &node_beadings)
{
    const coord_t       length      = (edge_to_peak->to->p - edge_to_peak->from->p).cast<int64_t>().norm();
    BeadingPropagation &top_beading = *getOrCreateBeading(edge_to_peak->to, node_beadings);
    if (top_beading.beading.total_thickness < edge_to_peak->to->data.distance_to_boundary * 2)
        SPDLOG_WARN("Top bead is beyond the center of the total width.");
    assert(!top_beading.is_upward_propagated_only);

    if (!edge_to_peak->from->data.hasBeading()) {
        BeadingPropagation propagated_beading = top_beading;
        propagated_beading.dist_from_top_source += length;
        node_beadings.emplace_back(new BeadingPropagation(propagated_beading));
        edge_to_peak->from->data.setBeading(node_beadings.back());
        if (propagated_beading.beading.total_thickness < edge_to_peak->from->data.distance_to_boundary * 2)
            SPDLOG_WARN("Propagated bead is beyond the center of the total width.");
    } else {
        BeadingPropagation &bottom_beading = *edge_to_peak->from->data.getBeading();
        const coord_t       total_dist     = top_beading.dist_from_top_source + length + bottom_beading.dist_to_bottom_source;
        double              ratio_of_top   = static_cast<float>(bottom_beading.dist_to_bottom_source) / std::min(total_dist, beading_propagation_transition_dist);
        ratio_of_top                       = std::max(0.0, ratio_of_top);
        if (ratio_of_top >= 1.0) {
            bottom_beading = top_beading;
            bottom_beading.dist_from_top_source += length;
        } else {
            Beading merged_beading                   = interpolate(top_beading.beading, ratio_of_top, bottom_beading.beading, edge_to_peak->from->data.distance_to_boundary);
            bottom_beading                           = BeadingPropagation(merged_beading);
            bottom_beading.is_upward_propagated_only = false;
            if (merged_beading.total_thickness < edge_to_peak->from->data.distance_to_boundary * 2)
                SPDLOG_WARN("Merged bead is beyond the center of the total width.");
        }
    }
}

SkeletalTrapezoidation::Beading SkeletalTrapezoidation::interpolate(
    const Beading &left, double ratio_left_to_whole, const Beading &right, coord_t switching_radius) const
{
    assert(ratio_left_to_whole >= 0.0 && ratio_left_to_whole <= 1.0);
    Beading ret = interpolate(left, ratio_left_to_whole, right);

    coord_t next_inset_idx;
    for (next_inset_idx = static_cast<coord_t>(left.toolpath_locations.size()) - 1; next_inset_idx >= 0; --next_inset_idx) {
        if (switching_radius > left.toolpath_locations[next_inset_idx])
            break;
    }
    if (next_inset_idx < 0)
        return ret;
    if (next_inset_idx + 1 == coord_t(left.toolpath_locations.size()))
        return ret;

    if (size_t(next_inset_idx) >= ret.toolpath_locations.size() ||
        size_t(next_inset_idx) >= right.toolpath_locations.size()) {
        return ret;
    }

    if (ret.toolpath_locations[next_inset_idx] > switching_radius &&
        left.toolpath_locations[next_inset_idx] != right.toolpath_locations[next_inset_idx]) {
        float new_ratio = static_cast<float>(switching_radius - right.toolpath_locations[next_inset_idx]) /
                          static_cast<float>(left.toolpath_locations[next_inset_idx] - right.toolpath_locations[next_inset_idx]);
        new_ratio = std::clamp(new_ratio + 0.1f, 0.0f, 1.0f);
        return interpolate(left, new_ratio, right);
    }
    return ret;
}

SkeletalTrapezoidation::Beading SkeletalTrapezoidation::interpolate(
    const Beading &left, double ratio_left_to_whole, const Beading &right) const
{
    assert(ratio_left_to_whole >= 0.0 && ratio_left_to_whole <= 1.0);
    const float  ratio_right_to_whole = 1.0f - float(ratio_left_to_whole);
    const size_t n                    = std::min(left.bead_widths.size(), right.bead_widths.size());

    Beading ret = (left.total_thickness > right.total_thickness) ? left : right;
    for (size_t inset_idx = 0; inset_idx < n; ++inset_idx) {
        if (left.bead_widths[inset_idx] == 0 || right.bead_widths[inset_idx] == 0) {
            ret.bead_widths[inset_idx] = 0;
        } else {
            ret.bead_widths[inset_idx] = coord_t(ratio_left_to_whole * left.bead_widths[inset_idx] +
                                                 ratio_right_to_whole * right.bead_widths[inset_idx]);
            const bool is_external = (inset_idx == 0 || inset_idx == n - 1);
            if (!is_external && n > 2) {
                const coord_t min_w = std::min(beading_strategy.getBeadSpacing(), beading_strategy.getExtrusionWidth());
                if (ret.bead_widths[inset_idx] < min_w)
                    ret.bead_widths[inset_idx] = min_w;
            }
        }
        ret.toolpath_locations[inset_idx] = coord_t(ratio_left_to_whole * left.toolpath_locations[inset_idx] +
                                                    ratio_right_to_whole * right.toolpath_locations[inset_idx]);
    }
    return ret;
}

void SkeletalTrapezoidation::generateJunctions(ptr_vector_t<BeadingPropagation> &node_beadings,
                                               ptr_vector_t<LineJunctions>      &edge_junctions)
{
    for (edge_t &edge_ : graph.edges) {
        edge_t *edge = &edge_;
        if (edge->from->data.distance_to_boundary > edge->to->data.distance_to_boundary)
            continue;

        const coord_t start_R = edge->to->data.distance_to_boundary;
        const coord_t end_R   = edge->from->data.distance_to_boundary;

        if ((edge->from->data.bead_count == edge->to->data.bead_count && edge->from->data.bead_count >= 0) || end_R >= start_R)
            continue;

        Beading *beading = &getOrCreateBeading(edge->to, node_beadings)->beading;
        edge_junctions.emplace_back(std::make_shared<LineJunctions>());
        edge_.data.setExtrusionJunctions(edge_junctions.back());
        LineJunctions &ret = *edge_junctions.back();

        if (beading->total_thickness < edge->to->data.distance_to_boundary * 2)
            SPDLOG_WARN("Generated junction is beyond the center of total width.");

        const Point a  = edge->to->p;
        const Point b  = edge->from->p;
        const Point ab = b - a;

        const size_t num_junctions = beading->toolpath_locations.size();
        ret.reserve(num_junctions);
        size_t junction_idx;
        for (junction_idx = (std::max(size_t(1), num_junctions) - 1) / 2; junction_idx < num_junctions; --junction_idx) {
            const coord_t bead_R = beading->toolpath_locations[junction_idx];
            if (bead_R <= start_R + 1)
                break;
        }

        if (junction_idx + 1 < num_junctions &&
            beading->toolpath_locations[junction_idx + 1] <= start_R + scaled<coord_t>(0.005) &&
            beading->total_thickness < start_R + scaled<coord_t>(0.005)) {
            junction_idx++;
        }

        for (; junction_idx < num_junctions; --junction_idx) {
            const coord_t bead_R = beading->toolpath_locations[junction_idx];
            assert(bead_R >= 0);
            if (bead_R < end_R)
                break;

            Point junction(a + (ab.cast<int64_t>() * int64_t(bead_R - start_R) / int64_t(end_R - start_R)).cast<coord_t>());
            if (bead_R > start_R - scaled<coord_t>(0.005))
                junction = a;

            coord_t w = beading->bead_widths[junction_idx];
            if (w > 0 && num_junctions > 2) {
                const bool is_external = (junction_idx == 0 || junction_idx == num_junctions - 1);
                if (!is_external) {
                    const coord_t min_w = std::min(beading_strategy.getBeadSpacing(), beading_strategy.getExtrusionWidth());
                    if (w < min_w)
                        w = min_w;
                }
            }
            ret.emplace_back(junction, w, junction_idx);
        }
    }
}

std::shared_ptr<SkeletalTrapezoidationJoint::BeadingPropagation> SkeletalTrapezoidation::getOrCreateBeading(
    node_t *node, ptr_vector_t<BeadingPropagation> &node_beadings)
{
    if (!node->data.hasBeading()) {
        if (node->data.bead_count == -1) {
            constexpr coord_t nearby_dist     = scaled<coord_t>(0.1);
            auto              nearest_beading = getNearestBeading(node, nearby_dist);
            if (nearest_beading)
                return nearest_beading;

            bool    has_central_edge = false;
            bool    first            = true;
            coord_t dist             = std::numeric_limits<coord_t>::max();
            for (edge_t *edge = node->incident_edge; edge && (first || edge != node->incident_edge); edge = edge->twin->next) {
                if (edge->data.isCentral())
                    has_central_edge = true;
                assert(edge->to->data.distance_to_boundary >= 0);
                dist  = std::min(dist, edge->to->data.distance_to_boundary + coord_t((edge->to->p - edge->from->p).cast<int64_t>().norm()));
                first = false;
            }
            if (!has_central_edge)
                SPDLOG_ERROR("Unknown beading for non-central node!");
            assert(dist != std::numeric_limits<coord_t>::max());
            node->data.bead_count = beading_strategy.getOptimalBeadCount(dist * 2);
        }
        assert(node->data.bead_count != -1);
        node_beadings.emplace_back(new BeadingPropagation(beading_strategy.compute(node->data.distance_to_boundary * 2, node->data.bead_count)));
        node->data.setBeading(node_beadings.back());
    }
    assert(node->data.hasBeading());
    return node->data.getBeading();
}

std::shared_ptr<SkeletalTrapezoidationJoint::BeadingPropagation> SkeletalTrapezoidation::getNearestBeading(
    node_t *node, coord_t max_dist)
{
    struct DistEdge
    {
        edge_t *edge_to;
        coord_t dist;
        DistEdge(edge_t *edge_to, coord_t dist) : edge_to(edge_to), dist(dist) {}
    };

    auto compare = [](const DistEdge &l, const DistEdge &r) -> bool { return l.dist > r.dist; };
    std::priority_queue<DistEdge, std::vector<DistEdge>, decltype(compare)> further_edges(compare);
    bool first = true;
    for (edge_t *outgoing = node->incident_edge; outgoing && (first || outgoing != node->incident_edge); outgoing = outgoing->twin->next) {
        further_edges.emplace(outgoing, (outgoing->to->p - outgoing->from->p).cast<int64_t>().norm());
        first = false;
    }

    for (coord_t counter = 0; counter < SKELETAL_TRAPEZOIDATION_BEAD_SEARCH_MAX; ++counter) {
        if (further_edges.empty())
            return nullptr;
        DistEdge here = further_edges.top();
        further_edges.pop();
        if (here.dist > max_dist)
            return nullptr;
        if (here.edge_to->to->data.hasBeading())
            return here.edge_to->to->data.getBeading();
        for (edge_t *further_edge = here.edge_to->next; further_edge && further_edge != here.edge_to->twin; further_edge = further_edge->twin->next)
            further_edges.emplace(further_edge, here.dist + (further_edge->to->p - further_edge->from->p).cast<int64_t>().norm());
    }
    return nullptr;
}

void SkeletalTrapezoidation::addToolpathSegment(const ExtrusionJunction &from,
                                                const ExtrusionJunction &to,
                                                bool                     is_odd,
                                                bool                     force_new_path,
                                                bool                     from_is_3way,
                                                bool                     to_is_3way,
                                                int                      source_poly_id)
{
    if (from == to)
        return;

    std::vector<VariableWidthLines> &generated_toolpaths = *p_generated_toolpaths;

    const size_t inset_idx = from.perimeter_index;
    if (inset_idx >= generated_toolpaths.size())
        generated_toolpaths.resize(inset_idx + 1);

    assert((generated_toolpaths[inset_idx].empty() || !generated_toolpaths[inset_idx].back().junctions.empty()) &&
           "empty extrusion lines should never have been generated");
    if (generated_toolpaths[inset_idx].empty() ||
        generated_toolpaths[inset_idx].back().is_odd != is_odd ||
        generated_toolpaths[inset_idx].back().junctions.back().perimeter_index != inset_idx) {
        force_new_path = true;
    }
    if (!force_new_path &&
        shorter_then(generated_toolpaths[inset_idx].back().junctions.back().p - from.p, scaled<coord_t>(0.010)) &&
        std::abs(generated_toolpaths[inset_idx].back().junctions.back().w - from.w) < scaled<coord_t>(0.010) &&
        !from_is_3way) {
        generated_toolpaths[inset_idx].back().junctions.push_back(to);
    } else if (!force_new_path &&
               shorter_then(generated_toolpaths[inset_idx].back().junctions.back().p - to.p, scaled<coord_t>(0.010)) &&
               std::abs(generated_toolpaths[inset_idx].back().junctions.back().w - to.w) < scaled<coord_t>(0.010) &&
               !to_is_3way) {
        if (!is_odd)
            SPDLOG_ERROR("Reversing even wall line causes it to be printed CCW instead of CW!");
        generated_toolpaths[inset_idx].back().junctions.push_back(from);
    } else {
        generated_toolpaths[inset_idx].emplace_back(inset_idx, is_odd);
        generated_toolpaths[inset_idx].back().source_poly_id = source_poly_id;
        generated_toolpaths[inset_idx].back().junctions.push_back(from);
        generated_toolpaths[inset_idx].back().junctions.push_back(to);
    }
}

void SkeletalTrapezoidation::connectJunctions(ptr_vector_t<LineJunctions> &edge_junctions)
{
    using EdgeSet = ankerl::unordered_dense::set<edge_t *>;

    EdgeSet unprocessed_quad_starts(graph.edges.size() * 5 / 2);
    for (edge_t &edge : graph.edges) {
        if (!edge.prev)
            unprocessed_quad_starts.emplace(&edge);
    }

    EdgeSet passed_odd_edges;

    while (!unprocessed_quad_starts.empty()) {
        edge_t *poly_domain_start = *unprocessed_quad_starts.begin();
        edge_t *quad_start        = poly_domain_start;
        bool    new_domain_start  = true;
        do {
            edge_t *quad_end = quad_start;
            while (quad_end->next)
                quad_end = quad_end->next;

            edge_t *edge_to_peak   = getQuadMaxRedgeTo(quad_start);
            edge_t *edge_from_peak = edge_to_peak->next;
            assert(edge_from_peak);

            unprocessed_quad_starts.erase(quad_start);

            if (!edge_to_peak->data.hasExtrusionJunctions()) {
                edge_junctions.emplace_back(std::make_shared<LineJunctions>());
                edge_to_peak->data.setExtrusionJunctions(edge_junctions.back());
            }
            LineJunctions from_junctions = *edge_to_peak->data.getExtrusionJunctions();
            if (!edge_from_peak->twin->data.hasExtrusionJunctions()) {
                edge_junctions.emplace_back(std::make_shared<LineJunctions>());
                edge_from_peak->twin->data.setExtrusionJunctions(edge_junctions.back());
            }
            LineJunctions to_junctions = *edge_from_peak->twin->data.getExtrusionJunctions();
            if (edge_to_peak->prev) {
                LineJunctions from_prev_junctions = *edge_to_peak->prev->data.getExtrusionJunctions();
                while (!from_junctions.empty() && !from_prev_junctions.empty() &&
                       from_junctions.back().perimeter_index <= from_prev_junctions.front().perimeter_index) {
                    from_junctions.pop_back();
                }
                from_junctions.reserve(from_junctions.size() + from_prev_junctions.size());
                from_junctions.insert(from_junctions.end(), from_prev_junctions.begin(), from_prev_junctions.end());
                if (edge_to_peak->prev->prev)
                    SPDLOG_WARN("The edge we're about to connect is already connected.");
            }
            if (edge_from_peak->next) {
                LineJunctions to_next_junctions = *edge_from_peak->next->twin->data.getExtrusionJunctions();
                while (!to_junctions.empty() && !to_next_junctions.empty() &&
                       to_junctions.back().perimeter_index <= to_next_junctions.front().perimeter_index) {
                    to_junctions.pop_back();
                }
                to_junctions.reserve(to_junctions.size() + to_next_junctions.size());
                to_junctions.insert(to_junctions.end(), to_next_junctions.begin(), to_next_junctions.end());
                if (edge_from_peak->next->next)
                    SPDLOG_WARN("The edge we're about to connect is already connected!");
            }
            if (std::abs(int(from_junctions.size()) - int(to_junctions.size())) > 1) {
                SPDLOG_WARN("Can't create a transition when connecting two perimeters where the number of beads differs too much! {} vs. {}",
                            from_junctions.size(), to_junctions.size());
            }

            const size_t segment_count    = std::min(from_junctions.size(), to_junctions.size());
            const int    quad_source_poly = std::max(quad_start->from->data.source_poly_id, quad_end->to->data.source_poly_id);

            for (size_t junction_rev_idx = 0; junction_rev_idx < segment_count; ++junction_rev_idx) {
                ExtrusionJunction &from = from_junctions[from_junctions.size() - 1 - junction_rev_idx];
                ExtrusionJunction &to   = to_junctions[to_junctions.size() - 1 - junction_rev_idx];
                if (from.perimeter_index != to.perimeter_index) {
                    SPDLOG_WARN("Connecting two perimeters with different indices! Perimeter {} and {}",
                                from.perimeter_index, to.perimeter_index);
                }
                const bool from_is_odd = quad_start->to->data.bead_count > 0 &&
                                         quad_start->to->data.bead_count % 2 == 1 &&
                                         quad_start->to->data.transition_ratio == 0 &&
                                         junction_rev_idx == segment_count - 1 &&
                                         shorter_then(from.p - quad_start->to->p, scaled<coord_t>(0.005));
                const bool to_is_odd = quad_end->from->data.bead_count > 0 &&
                                       quad_end->from->data.bead_count % 2 == 1 &&
                                       quad_end->from->data.transition_ratio == 0 &&
                                       junction_rev_idx == segment_count - 1 &&
                                       shorter_then(to.p - quad_end->from->p, scaled<coord_t>(0.005));
                const bool is_odd_segment = from_is_odd && to_is_odd;
                if (is_odd_segment && passed_odd_edges.count(quad_start->next->twin) > 0)
                    continue;
                const bool from_is_3way = from_is_odd && quad_start->to->isMultiIntersection();
                const bool to_is_3way   = to_is_odd && quad_end->from->isMultiIntersection();
                passed_odd_edges.emplace(quad_start->next);

                addToolpathSegment(from, to, is_odd_segment, new_domain_start, from_is_3way, to_is_3way, quad_source_poly);
            }
            new_domain_start = false;
        } while (quad_start = quad_start->getNextUnconnected(), quad_start != nullptr && quad_start != poly_domain_start);
    }
}

using Slic3r::Biz::Algorithms::Point::round;

void SkeletalTrapezoidation::generateLocalMaximaSingleBeads()
{
    std::vector<VariableWidthLines> &generated_toolpaths = *p_generated_toolpaths;

    for (auto &node : graph.nodes) {
        if (!node.data.hasBeading())
            continue;
        Beading &beading = node.data.getBeading()->beading;
        if (beading.bead_widths.size() % 2 == 1 && node.isLocalMaximum(true) && !node.isCentral()) {
            const size_t   inset_index = beading.bead_widths.size() / 2;
            constexpr bool is_odd      = true;
            if (inset_index >= generated_toolpaths.size())
                generated_toolpaths.resize(inset_index + 1);
            generated_toolpaths[inset_index].emplace_back(inset_index, is_odd);
            ExtrusionLine    &line       = generated_toolpaths[inset_index].back();
            const coord_t     width      = beading.bead_widths[inset_index];
            const coord_t     r          = width / 8;
            constexpr coord_t n_segments = 6;
            for (coord_t segment = 0; segment < n_segments; ++segment) {
                const float a = float(2.0 * M_PI) / float(n_segments) * float(segment);
                line.junctions.emplace_back(
                    node.p + Point(round(Vec2d{r * std::cos(a), r * std::sin(a)}).cast<coord_t>()),
                    width, inset_index);
            }
        }
    }
}

} // namespace Slic3r::Athena
