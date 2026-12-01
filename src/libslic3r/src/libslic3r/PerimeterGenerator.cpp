#include "PerimeterGenerator.hpp"

#include <ankerl/unordered_dense.h>
#include <algorithm>
#include <cmath>
#include <cassert>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <tuple>

#include "Slic3r/Biz/Algorithms/Line.hpp"
#include "Slic3r/Biz/Algorithms/Polyline.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/AABBTreeLines.hpp"
#include "libslic3r/BridgeDetector.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/ExPolygon.hpp"
#include "libslic3r/ExtrusionEntity.hpp"
#include "libslic3r/ExtrusionEntityCollection.hpp"
#include "libslic3r/Feature/FuzzySkin/FuzzySkin.hpp"
#include "libslic3r/Point.hpp"
#include "libslic3r/Polygon.hpp"
#include "libslic3r/Polyline.hpp"
#include "libslic3r/ShortestPath.hpp"
#include "libslic3r/Surface.hpp"
#include "libslic3r/Geometry/ConvexHull.hpp"
#include "clipper/clipper_z.hpp"
#include "libslic3r/Arachne/PerimeterOrder.hpp"
#include "libslic3r/Arachne/WallToolPaths.hpp"
#include "libslic3r/Arachne/utils/ExtrusionLine.hpp"
#include "libslic3r/Arachne/utils/ExtrusionJunction.hpp"
#include "libslic3r/Athena/MinWallLength.hpp"
#include "libslic3r/Athena/PerimeterOrder.hpp"
#include "libslic3r/Athena/PreciseWalls.hpp"
#include "libslic3r/Athena/VaseWall.hpp"
#include "libslic3r/Athena/WallToolPaths.hpp"
#include "libslic3r/Athena/utils/ExtrusionJunction.hpp"
#include "libslic3r/Athena/utils/ExtrusionLine.hpp"
#include "libslic3r/libslic3r.h"
#include "libslic3r/Flow.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/LayerRegion.hpp"
#include "libslic3r/Line.hpp"
#include "libslic3r/Print.hpp"
#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "libslic3r/HwConfigUtils.hpp"

//#define ARACHNE_DEBUG

#ifdef ARACHNE_DEBUG
#include "Slic3r/Biz/Algorithms/SVG.hpp"
#include "libslic3r/Utils.hpp"
#endif

using namespace Slic3r::Biz;

namespace Slic3r {

namespace BB = Biz::Algorithms::BoundingBox;
namespace AABBTreeLines = Biz::Algorithms::AABBTreeLines;

ExtrusionMultiPath PerimeterGenerator::thick_polyline_to_multi_path(const ThickPolyline &thick_polyline, ExtrusionRole role, const Flow &flow, const float tolerance, const float merge_tolerance, const std::optional<uint32_t> &perimeter_index, const bool width_is_spacing)
{
    ExtrusionMultiPath multi_path;
    ExtrusionPath      path(role);
    ThickLines         lines = thick_polyline.thicklines();

    for (int i = 0; i < (int)lines.size(); ++i) {
        const ThickLine& line = lines[i];
        assert((!width_is_spacing && line.a_width > 0 && line.b_width > 0) || (line.a_width >= SCALED_EPSILON && line.b_width >= SCALED_EPSILON));

        const double line_len = line.length();
        if (line_len < SCALED_EPSILON) {
            // The line is so tiny that we don't care about its width when we connect it to another line.
            if (!path.empty())
                path.polyline.points.back() = line.b; // If the variable path is non-empty, connect this tiny line to it.
            else if (i + 1 < (int)lines.size()) // If there is at least one following line, connect this tiny line to it.
                lines[i + 1].a = line.a;
            else if (!multi_path.paths.empty())
                multi_path.paths.back().polyline.points.back() = line.b; // Connect this tiny line to the last finished path.

            // If any of the above isn't satisfied, then remove this tiny line.
            continue;
        }

        double thickness_delta = fabs(line.a_width - line.b_width);
        if (thickness_delta > tolerance) {
            const auto segments = (unsigned int)ceil(thickness_delta / tolerance);
            const double seg_len = line_len / segments;
            Points pp;
            std::vector<double> width;
            {
                pp.push_back(line.a);
                width.push_back(line.a_width);
                for (size_t j = 1; j < segments; ++j) {
                    pp.push_back((line.a.cast<double>() + (line.b - line.a).cast<double>().normalized() * (j * seg_len)).cast<coord_t>());

                    double w = line.a_width + (j*seg_len) * (line.b_width-line.a_width) / line_len;
                    width.push_back(w);
                    width.push_back(w);
                }
                pp.push_back(line.b);
                width.push_back(line.b_width);

                assert(pp.size() == segments + 1u);
                assert(width.size() == segments*2);
            }

            // Build new vector in O(n) rather than repeated O(n) erase/insert.
            {
                ThickLines new_lines;
                new_lines.reserve(lines.size() - 1 + segments);
                new_lines.insert(new_lines.end(), lines.begin(), lines.begin() + i);
                for (size_t j = 0; j < segments; ++j) {
                    ThickLine new_line(pp[j], pp[j+1]);
                    new_line.a_width = width[2*j];
                    new_line.b_width = width[2*j+1];
                    new_lines.push_back(new_line);
                }
                new_lines.insert(new_lines.end(), lines.begin() + i + 1, lines.end());
                lines.swap(new_lines);
            }

            -- i;
            continue;
        }

        const double w = fmax(line.a_width, line.b_width);
        if (!width_is_spacing) {
            const float min_safe_width = std::max(flow.height() * 0.2146f, flow.nozzle_diameter() / 3.0f);
            if (w <= 0 || unscale<float>(w) < min_safe_width)
                continue;
        }

        const Flow new_flow = (role.is_bridge() && flow.bridge())
            ? flow
            : (width_is_spacing
                ? flow.with_width(unscale<float>(w) + flow.height() * float(1. - 0.25 * PI))
                : flow.with_width(unscale<float>(w)));
        if (path.empty()) {
            // Convert from spacing to extrusion width based on the extrusion model
            // of a square extrusion ended with semi circles.
            path = { perimeter_index.has_value() ? ExtrusionAttributes{ path.role(), new_flow, static_cast<uint16_t>(*perimeter_index) }
                                                 : ExtrusionAttributes{ path.role(), new_flow} };
            path.polyline.append(line.a);
            path.polyline.append(line.b);
            #ifdef SLIC3R_DEBUG
            printf("  filling %f gap\n", flow.width);
            #endif
        } else {
            assert(path.width() >= EPSILON);
            thickness_delta = scaled<double>(fabs(path.width() - new_flow.width()));
            if (thickness_delta <= merge_tolerance) {
                // the width difference between this line and the current flow
                // (of the previous line) width is within the accepted tolerance
                path.polyline.append(line.b);
            } else {
                // we need to initialize a new line
                multi_path.paths.emplace_back(std::move(path));
                path = ExtrusionPath(role);
                -- i;
            }
        }
    }
    if (path.polyline.is_valid())
        multi_path.paths.emplace_back(std::move(path));
    return multi_path;
}

static void variable_width_classic(const ThickPolylines &polylines, ExtrusionRole role, const Flow &flow, const std::optional<uint32_t> &perimeter_index, std::vector<ExtrusionEntity *> &out)
{
    // This value determines granularity of adaptive width, as G-code does not allow
    // variable extrusion within a single move; this value shall only affect the amount
    // of segments, and any pruning shall be performed before we apply this tolerance.
    const auto tolerance = float(scale_(0.05));
    for (const ThickPolyline &p : polylines) {
        ExtrusionMultiPath multi_path = PerimeterGenerator::thick_polyline_to_multi_path(p, role, flow, tolerance, tolerance, perimeter_index);
        // Append paths to collection.
        if (!multi_path.paths.empty()) {
            for (auto it = std::next(multi_path.paths.begin()); it != multi_path.paths.end(); ++it) {
                assert(it->polyline.points.size() >= 2);
                assert(std::prev(it)->polyline.last_point() == it->polyline.first_point());
            }

            if (multi_path.paths.front().first_point() == multi_path.paths.back().last_point())
                out.emplace_back(new ExtrusionLoop(std::move(multi_path.paths)));
            else
                out.emplace_back(new ExtrusionMultiPath(std::move(multi_path)));
        }
    }
}

// Hierarchy of perimeters.
class PerimeterGeneratorLoop {
public:
    // Polygon of this contour.
    Polygon                             polygon;
    // Is it a contour or a hole?
    // Contours are CCW oriented, holes are CW oriented.
    bool                                is_contour;
    // Depth in the hierarchy. External perimeter has depth = 0. An external perimeter could be both a contour and a hole.
    unsigned short                      depth;
    // Children contour, may be both CCW and CW oriented (outer contours or holes).
    std::vector<PerimeterGeneratorLoop> children;

    PerimeterGeneratorLoop(const Polygon &polygon, unsigned short depth, bool is_contour) :
        polygon(polygon), is_contour(is_contour), depth(depth) {}
    // External perimeter. It may be CCW or CW oriented (outer contour or hole contour).
    bool is_external() const { return this->depth == 0; }
    // An island, which may have holes, but it does not have another internal island.
    bool is_internal_contour() const {
        // An internal contour is a contour containing no other contours
        if (! this->is_contour)
            return false;
        for (const PerimeterGeneratorLoop &loop : this->children)
            if (loop.is_contour)
                return false;
        return true;
    }
};

using PerimeterGeneratorLoops = std::vector<PerimeterGeneratorLoop>;

static ExtrusionEntityCollection traverse_loops_classic(const PerimeterGenerator::Parameters &params, const Polygons &lower_slices_polygons_cache, const PerimeterGeneratorLoops &loops, ThickPolylines &thin_walls)
{
    using namespace Slic3r::Feature::FuzzySkin;

    const int extruder_id{params.config.get<int>("perimeter_extruder")-1};

    // loops is an arrayref of ::Loop objects
    // turn each one into an ExtrusionLoop object
    ExtrusionEntityCollection coll;
    for (const PerimeterGeneratorLoop &loop : loops) {
        bool is_external = loop.is_external();
        
        ExtrusionLoopRole   loop_role;
        const ExtrusionRole role_normal     = is_external ? ExtrusionRole::ExternalPerimeter : ExtrusionRole::Perimeter;
        const ExtrusionRole role_overhang   = role_normal | ExtrusionRoleModifier::Bridge;
        const uint16_t      perimeter_index = static_cast<uint16_t>(loop.depth);
        if (loop.is_internal_contour()) {
            // Note that we set loop role to ContourInternalPerimeter
            // also when loop is both internal and external (i.e.
            // there's only one contour loop).
            loop_role = elrContourInternalPerimeter;
        } else {
            loop_role = elrDefault;
        }

        // Apply fuzzy skin if it is enabled for at least some part of the polygon.
        const Polygon polygon = apply_fuzzy_skin(loop.polygon, params.config, params.perimeter_regions, params.layer_id, loop.depth, loop.is_contour);

        ExtrusionPaths paths;
        if (params.config.get<std::vector<bool>>("overhangs").at(extruder_id) && params.layer_id > params.config.get<int>("raft_layers") &&
            !((params.config.get<Domain::SupportMode>("support_material") != Domain::SupportMode::None || params.config.get<int>("support_material_enforce_layers") > 0) &&
              params.config.get<double>("support_material_contact_distance") == 0)) {
            // Detect overhanging/bridging perimeters.
            BoundingBox bbox(BB::construct(polygon.points));
            bbox = BB::inflated(bbox, SCALED_EPSILON);
            Polygons lower_slices_polygons_clipped = ClipperUtils::clip_clipper_polygons_with_subject_bbox(lower_slices_polygons_cache, bbox);
            // get non-overhang paths by intersecting this loop with the grown lower slices
            extrusion_paths_append(
                paths,
                intersection_pl({ polygon }, lower_slices_polygons_clipped),
                ExtrusionAttributes{
                    role_normal,
                    ExtrusionFlow{ is_external ? params.ext_mm3_per_mm : params.mm3_per_mm,
                                   is_external ? params.ext_perimeter_flow.width() : params.perimeter_flow.width(),
                                   float(params.layer_height) },
                    perimeter_index
                });

            // get overhang paths by checking what parts of this loop fall 
            // outside the grown lower slices (thus where the distance between
            // the loop centerline and original lower slices is >= half nozzle diameter
            extrusion_paths_append(
                paths,
                diff_pl({ polygon }, lower_slices_polygons_clipped),
                ExtrusionAttributes{
                    role_overhang,
                    ExtrusionFlow{ params.mm3_per_mm_overhang, params.overhang_flow.width(), params.overhang_flow.height() },
                    perimeter_index
                });

            if (paths.empty()) {
                continue;
            }

            // Reapply the nearest point search for starting point.
            // We allow polyline reversal because Clipper may have randomly reversed polylines during clipping.
            chain_and_reorder_extrusion_paths(paths, &paths.front().first_point());
        } else {
            paths.emplace_back(Algorithms::Polygon::split_at_first_point(polygon),
                ExtrusionAttributes{
                    role_normal,
                    ExtrusionFlow{
                        is_external ? params.ext_mm3_per_mm : params.mm3_per_mm,
                        is_external ? params.ext_perimeter_flow.width() : params.perimeter_flow.width(),
                        float(params.layer_height)
                    },
                    perimeter_index
                });
        }
       
        coll.append(ExtrusionLoop(std::move(paths), loop_role));
    }
    
    // Append thin walls to the nearest-neighbor search (only for first iteration)
    if (! thin_walls.empty()) {
        variable_width_classic(thin_walls, ExtrusionRole::ExternalPerimeter, params.ext_perimeter_flow, 0, coll.entities);
        thin_walls.clear();
    }
    
    // Traverse children and build the final collection.
	Point zero_point(0, 0);
	std::vector<std::pair<size_t, bool>> chain = chain_extrusion_entities(coll.entities, &zero_point);
    ExtrusionEntityCollection out;
    for (const std::pair<size_t, bool> &idx : chain) {
		assert(coll.entities[idx.first] != nullptr);
        if (idx.first >= loops.size()) {
            // This is a thin wall.
			out.entities.reserve(out.entities.size() + 1);
            out.entities.emplace_back(coll.entities[idx.first]);
			coll.entities[idx.first] = nullptr;
            if (idx.second)
				out.entities.back()->reverse();
        } else {
            const PerimeterGeneratorLoop &loop = loops[idx.first];
            assert(thin_walls.empty());
            ExtrusionEntityCollection children = traverse_loops_classic(params, lower_slices_polygons_cache, loop.children, thin_walls);
            out.entities.reserve(out.entities.size() + children.entities.size() + 1);
            ExtrusionLoop *eloop = static_cast<ExtrusionLoop*>(coll.entities[idx.first]);
            coll.entities[idx.first] = nullptr;
            if (loop.is_contour) {
                if (eloop->is_clockwise())
                    eloop->reverse_loop();
                out.append(std::move(children.entities));
                out.entities.emplace_back(eloop);
            } else {
                if (eloop->is_counter_clockwise())
                    eloop->reverse_loop();
                out.entities.emplace_back(eloop);
                out.append(std::move(children.entities));
            }
        }
    }
    return out;
}

static ClipperLib_Z::Paths clip_extrusion(const ClipperLib_Z::Path &subject, const ClipperLib_Z::Paths &clip, ClipperLib_Z::ClipType clipType)
{
    ClipperLib_Z::Clipper clipper;
    clipper.ZFillFunction([](const ClipperLib_Z::IntPoint &e1bot, const ClipperLib_Z::IntPoint &e1top, const ClipperLib_Z::IntPoint &e2bot,
                             const ClipperLib_Z::IntPoint &e2top, ClipperLib_Z::IntPoint &pt) {
        // The clipping contour may be simplified by clipping it with a bounding box of "subject" path.
        // The clipping function used may produce self intersections outside of the "subject" bounding box. Such self intersections are 
        // harmless to the result of the clipping operation,
        // Both ends of each edge belong to the same source: Either they are from subject or from clipping path.
        assert(e1bot.z() >= 0 && e1top.z() >= 0);
        assert(e2bot.z() >= 0 && e2top.z() >= 0);
        assert((e1bot.z() == 0) == (e1top.z() == 0));
        assert((e2bot.z() == 0) == (e2top.z() == 0));

        // Start & end points of the clipped polyline (extrusion path with a non-zero width).
        ClipperLib_Z::IntPoint start = e1bot;
        ClipperLib_Z::IntPoint end   = e1top;
        if (start.z() <= 0 && end.z() <= 0) {
            start = e2bot;
            end   = e2top;
        }

        if (start.z() <= 0 && end.z() <= 0) {
            // Self intersection on the source contour.
            assert(start.z() == 0 && end.z() == 0);
            pt.z() = 0;
        } else {
            // Interpolate extrusion line width.
            assert(start.z() > 0 && end.z() > 0);

            double length_sqr = (end - start).cast<double>().squaredNorm();
            double dist_sqr   = (pt - start).cast<double>().squaredNorm();
            double t          = std::sqrt(dist_sqr / length_sqr);

            pt.z() = start.z() + coord_t((end.z() - start.z()) * t);
        }
    });

    clipper.AddPath(subject, ClipperLib_Z::ptSubject, false);
    clipper.AddPaths(clip, ClipperLib_Z::ptClip, true);

    ClipperLib_Z::Paths    clipped_paths;
    {
        ClipperLib_Z::PolyTree clipped_polytree;
        clipper.Execute(clipType, clipped_polytree, ClipperLib_Z::pftNonZero, ClipperLib_Z::pftNonZero);
        ClipperLib_Z::PolyTreeToPaths(std::move(clipped_polytree), clipped_paths);
    }

    // Clipped path could contain vertices from the clip with a Z coordinate equal to zero.
    // For those vertices, we must assign value based on the subject.
    // This happens only in sporadic cases.
    for (ClipperLib_Z::Path &path : clipped_paths)
        for (ClipperLib_Z::IntPoint &c_pt : path)
            if (c_pt.z() == 0) {
                // Now we must find the corresponding line on with this point is located and compute line width (Z coordinate).
                if (subject.size() <= 2)
                    continue;

                const Point pt(c_pt.x(), c_pt.y());
                Point       projected_pt_min;
                auto        it_min       = subject.begin();
                auto        dist_sqr_min = std::numeric_limits<double>::max();
                Point       prev(subject.front().x(), subject.front().y());
                for (auto it = std::next(subject.begin()); it != subject.end(); ++it) {
                    Point curr(it->x(), it->y());
                    Point projected_pt;
                    if (double dist_sqr = Algorithms::Line::distance_to_squared(Line(prev, curr), pt, projected_pt); dist_sqr < dist_sqr_min) {
                        dist_sqr_min     = dist_sqr;
                        projected_pt_min = projected_pt;
                        it_min           = std::prev(it);
                    }
                    prev = curr;
                }

                assert(dist_sqr_min <= SCALED_EPSILON);
                assert(std::next(it_min) != subject.end());

                const Point  pt_a(it_min->x(), it_min->y());
                const Point  pt_b(std::next(it_min)->x(), std::next(it_min)->y());
                const double line_len = (pt_b - pt_a).cast<double>().norm();
                const double dist     = (projected_pt_min - pt_a).cast<double>().norm();
                c_pt.z()              = coord_t(double(it_min->z()) + (dist / line_len) * double(std::next(it_min)->z() - it_min->z()));
            }

    assert([&clipped_paths = std::as_const(clipped_paths)]() -> bool {
        for (const ClipperLib_Z::Path &path : clipped_paths)
            for (const ClipperLib_Z::IntPoint &pt : path)
                if (pt.z() <= 0)
                    return false;
        return true;
    }());

    return clipped_paths;
}

static ExtrusionEntityCollection traverse_extrusions(const PerimeterGenerator::Parameters &params, const Polygons &lower_slices_polygons_cache, Arachne::PerimeterOrder::PerimeterExtrusions &pg_extrusions)
{
    using namespace Slic3r::Feature::FuzzySkin;

    const int extruder_id{params.config.get<int>("perimeter_extruder")-1};

    ExtrusionEntityCollection extrusion_coll;
    for (Arachne::PerimeterOrder::PerimeterExtrusion &pg_extrusion : pg_extrusions) {
        Arachne::ExtrusionLine extrusion = pg_extrusion.extrusion;
        if (extrusion.empty())
            continue;

        const bool    is_external   = extrusion.inset_idx == 0;
        ExtrusionRole role_normal   = is_external ? ExtrusionRole::ExternalPerimeter : ExtrusionRole::Perimeter;
        ExtrusionRole role_overhang = role_normal | ExtrusionRoleModifier::Bridge;

        // Apply fuzzy skin if it is enabled for at least some part of the ExtrusionLine.
        extrusion = apply_fuzzy_skin(extrusion, params.config, params.perimeter_regions, params.layer_id, pg_extrusion.extrusion.inset_idx, !pg_extrusion.extrusion.is_closed || pg_extrusion.is_contour());

        ExtrusionPaths paths;
        // detect overhanging/bridging perimeters
        if (params.config.get<std::vector<bool>>("overhangs").at(extruder_id) && params.layer_id > params.config.get<int>("raft_layers")
            && ! ((params.config.get<Domain::SupportMode>("support_material") != Domain::SupportMode::None || params.config.get<int>("support_material_enforce_layers") > 0) &&
                 params.config.get<double>("support_material_contact_distance") == 0)) {

            ClipperLib_Z::Path extrusion_path;
            extrusion_path.reserve(extrusion.size());
            BoundingBox extrusion_path_bbox;
            for (const Arachne::ExtrusionJunction &ej : extrusion.junctions) {
                extrusion_path.emplace_back(ej.p.x(), ej.p.y(), ej.w);
                extrusion_path_bbox = BB::merge(extrusion_path_bbox, Point{ej.p.x(), ej.p.y()});
            }

            ClipperLib_Z::Paths lower_slices_paths;
            lower_slices_paths.reserve(lower_slices_polygons_cache.size());
            {
                Points clipped;
                extrusion_path_bbox = BB::inflated(extrusion_path_bbox, SCALED_EPSILON);
                for (const Polygon &poly : lower_slices_polygons_cache) {
                    clipped.clear();
                    ClipperUtils::clip_clipper_polygon_with_subject_bbox(poly.points, extrusion_path_bbox, clipped);
                    if (! clipped.empty()) {
                        lower_slices_paths.emplace_back();
                        ClipperLib_Z::Path &out = lower_slices_paths.back();
                        out.reserve(clipped.size());
                        for (const Point &pt : clipped)
                            out.emplace_back(pt.x(), pt.y(), 0);
                    }
                }
            }

            // get non-overhang paths by intersecting this loop with the grown lower slices
            extrusion_paths_append(paths, clip_extrusion(extrusion_path, lower_slices_paths, ClipperLib_Z::ctIntersection), role_normal,
                                   is_external ? params.ext_perimeter_flow : params.perimeter_flow, extrusion.inset_idx);

            // get overhang paths by checking what parts of this loop fall
            // outside the grown lower slices (thus where the distance between
            // the loop centerline and original lower slices is >= half nozzle diameter
            extrusion_paths_append(paths, clip_extrusion(extrusion_path, lower_slices_paths, ClipperLib_Z::ctDifference), role_overhang,
                                   params.overhang_flow, extrusion.inset_idx);

            // Reapply the nearest point search for starting point.
            // We allow polyline reversal because Clipper may have randomly reversed polylines during clipping.
            // Arachne sometimes creates extrusion with zero-length (just two same endpoints);
            if (!paths.empty()) {
                Point start_point = paths.front().first_point();
                if (!extrusion.is_closed) {
                    // Especially for open extrusion, we need to select a starting point that is at the start
                    // or the end of the extrusions to make one continuous line. Also, we prefer a non-overhang
                    // starting point.
                    struct PointInfo
                    {
                        size_t occurrence  = 0;
                        bool   is_overhang = false;
                    };
                    ankerl::unordered_dense::map<Point, PointInfo, Domain::PointHash> point_occurrence;
                    for (const ExtrusionPath &path : paths) {
                        ++point_occurrence[path.polyline.first_point()].occurrence;
                        ++point_occurrence[path.polyline.last_point()].occurrence;
                        if (path.role().is_bridge()) {
                            point_occurrence[path.polyline.first_point()].is_overhang = true;
                            point_occurrence[path.polyline.last_point()].is_overhang  = true;
                        }
                    }

                    // Prefer non-overhang point as a starting point.
                    for (const std::pair<Point, PointInfo> &pt : point_occurrence)
                        if (pt.second.occurrence == 1) {
                            start_point = pt.first;
                            if (!pt.second.is_overhang) {
                                start_point = pt.first;
                                break;
                            }
                        }
                }

                chain_and_reorder_extrusion_paths(paths, &start_point);
            }
        } else {
            extrusion_paths_append(paths, extrusion, role_normal, is_external ? params.ext_perimeter_flow : params.perimeter_flow, extrusion.inset_idx);
        }

        // Append paths to collection.
        if (!paths.empty()) {
            if (extrusion.is_closed) {
                ExtrusionLoop extrusion_loop(std::move(paths));
                // Restore the orientation of the extrusion loop.
                if (pg_extrusion.is_contour() == extrusion_loop.is_clockwise())
                    extrusion_loop.reverse_loop();

                for (auto it = std::next(extrusion_loop.paths.begin()); it != extrusion_loop.paths.end(); ++it) {
                    assert(it->polyline.points.size() >= 2);
                    assert(std::prev(it)->polyline.last_point() == it->polyline.first_point());
                }
                assert(extrusion_loop.paths.front().first_point() == extrusion_loop.paths.back().last_point());

                extrusion_coll.append(std::move(extrusion_loop));
            } else {
                // Because we are processing one ExtrusionLine all ExtrusionPaths should form one connected path.
                // But there is possibility that due to numerical issue there is poss
                assert([&paths = std::as_const(paths)]() -> bool {
                    for (auto it = std::next(paths.begin()); it != paths.end(); ++it)
                        if (std::prev(it)->polyline.last_point() != it->polyline.first_point())
                            return false;
                    return true;
                }());
                ExtrusionMultiPath multi_path;
                multi_path.paths.emplace_back(std::move(paths.front()));

                for (auto it_path = std::next(paths.begin()); it_path != paths.end(); ++it_path) {
                    if (multi_path.paths.back().last_point() != it_path->first_point()) {
                        extrusion_coll.append(ExtrusionMultiPath(std::move(multi_path)));
                        multi_path = ExtrusionMultiPath();
                    }
                    multi_path.paths.emplace_back(std::move(*it_path));
                }

                extrusion_coll.append(ExtrusionMultiPath(std::move(multi_path)));
            }
        }
    }

    return extrusion_coll;
}

static void order_paths_along_source(ExtrusionPaths &paths, const ClipperLib_Z::Path &source)
{
    if (paths.size() < 2 || source.size() < 2)
        return;

    std::vector<double> cumulative(source.size(), 0.);
    for (size_t i = 1; i < source.size(); ++i)
        cumulative[i] = cumulative[i - 1] +
                        std::hypot(double(source[i].x() - source[i - 1].x()), double(source[i].y() - source[i - 1].y()));

    struct Placed
    {
        double        at;
        ExtrusionPath path;
    };
    std::vector<Placed> placed;
    placed.reserve(paths.size());

    for (ExtrusionPath &path : paths) {
        const Points &pts = path.polyline.points;
        if (pts.size() < 2)
            continue;

        const Vec2d mid = (pts[0].cast<double>() + pts[1].cast<double>()) * 0.5;
        const Vec2d dir = (pts[1] - pts[0]).cast<double>();
        double      best_d2 = std::numeric_limits<double>::max();
        double      at      = 0.;
        bool        against = false;
        for (size_t i = 1; i < source.size(); ++i) {
            const Vec2d  a(double(source[i - 1].x()), double(source[i - 1].y()));
            const Vec2d  ab(double(source[i].x() - source[i - 1].x()), double(source[i].y() - source[i - 1].y()));
            const double l2 = ab.squaredNorm();
            const double t  = l2 > 0. ? std::clamp((mid - a).dot(ab) / l2, 0., 1.) : 0.;
            const double d2 = (mid - (a + ab * t)).squaredNorm();
            if (d2 < best_d2) {
                best_d2 = d2;
                at      = cumulative[i - 1] + t * std::sqrt(l2);
                against = dir.dot(ab) < 0.;
            }
        }
        if (against)
            path.reverse();
        placed.push_back({at, std::move(path)});
    }

    std::stable_sort(placed.begin(), placed.end(), [](const Placed &l, const Placed &r) { return l.at < r.at; });
    paths.clear();
    for (Placed &p : placed)
        paths.emplace_back(std::move(p.path));
}

static ExtrusionEntityCollection traverse_extrusions_athena(const PerimeterGenerator::Parameters &params, const Polygons &lower_slices_polygons_cache, Athena::PerimeterOrder::PerimeterExtrusions &pg_extrusions)
{
    using namespace Slic3r::Feature::FuzzySkin;

    const int extruder_id{params.config.get<int>("perimeter_extruder") - 1};

    ExtrusionEntityCollection extrusion_coll;
    for (Athena::PerimeterOrder::PerimeterExtrusion &pg_extrusion : pg_extrusions) {
        Athena::ExtrusionLine extrusion = pg_extrusion.extrusion;
        if (extrusion.empty())
            continue;

        const bool    is_external   = extrusion.inset_idx == 0;
        ExtrusionRole role_normal   = is_external ? ExtrusionRole::ExternalPerimeter : ExtrusionRole::Perimeter;
        ExtrusionRole role_overhang = role_normal | ExtrusionRoleModifier::Bridge;

        // Apply fuzzy skin if it is enabled for at least some part of the ExtrusionLine.
        extrusion = apply_fuzzy_skin(extrusion, params.config, params.perimeter_regions, params.layer_id, pg_extrusion.extrusion.inset_idx, !pg_extrusion.extrusion.is_closed || pg_extrusion.is_contour());

        // Rotate closed loops so the starting junction sits at minimum Y (rear of object)
        // rather than at an arbitrary skeleton stitch point.
        if (extrusion.is_closed && extrusion.junctions.size() > 2) {
            auto min_y_it = std::min_element(extrusion.junctions.begin(), extrusion.junctions.end() - 1,
                                             [](const Athena::ExtrusionJunction &a, const Athena::ExtrusionJunction &b) {
                                                 return a.p.y() < b.p.y();
                                             });
            if (min_y_it != extrusion.junctions.begin() && min_y_it != extrusion.junctions.end() - 1) {
                std::rotate(extrusion.junctions.begin(), min_y_it, extrusion.junctions.end() - 1);
                extrusion.junctions.back() = extrusion.junctions.front();
            }
        }

        ExtrusionPaths paths;
        // detect overhanging/bridging perimeters
        if (params.config.get<std::vector<bool>>("overhangs").at(extruder_id) && params.layer_id > params.config.get<int>("raft_layers")
            && ! ((params.config.get<Domain::SupportMode>("support_material") != Domain::SupportMode::None || params.config.get<int>("support_material_enforce_layers") > 0) &&
                  params.config.get<double>("support_material_contact_distance") == 0)) {

            ClipperLib_Z::Path extrusion_path;
            extrusion_path.reserve(extrusion.size());
            BoundingBox extrusion_path_bbox;
            for (const Athena::ExtrusionJunction &ej : extrusion.junctions) {
                extrusion_path.emplace_back(ej.p.x(), ej.p.y(), ej.w);
                extrusion_path_bbox = BB::merge(extrusion_path_bbox, Point{ej.p.x(), ej.p.y()});
            }

            ClipperLib_Z::Paths lower_slices_paths;
            lower_slices_paths.reserve(lower_slices_polygons_cache.size());
            {
                Points clipped;
                extrusion_path_bbox = BB::inflated(extrusion_path_bbox, SCALED_EPSILON);
                for (const Polygon &poly : lower_slices_polygons_cache) {
                    clipped.clear();
                    ClipperUtils::clip_clipper_polygon_with_subject_bbox(poly.points, extrusion_path_bbox, clipped);
                    if (! clipped.empty()) {
                        lower_slices_paths.emplace_back();
                        ClipperLib_Z::Path &out = lower_slices_paths.back();
                        out.reserve(clipped.size());
                        for (const Point &pt : clipped)
                            out.emplace_back(pt.x(), pt.y(), 0);
                    }
                }
            }

            Athena::extrusion_paths_append(paths, clip_extrusion(extrusion_path, lower_slices_paths, ClipperLib_Z::ctIntersection), role_normal,
                                           is_external ? params.ext_perimeter_flow : params.perimeter_flow, extrusion.inset_idx);

            Athena::extrusion_paths_append(paths, clip_extrusion(extrusion_path, lower_slices_paths, ClipperLib_Z::ctDifference), role_overhang,
                                           params.overhang_flow, extrusion.inset_idx);

            if (!paths.empty() && params.spiral_vase && extrusion.is_closed) {
                order_paths_along_source(paths, extrusion_path);
            } else if (!paths.empty()) {
                Point start_point = paths.front().first_point();
                if (!extrusion.is_closed) {
                    struct PointInfo
                    {
                        size_t occurrence  = 0;
                        bool   is_overhang = false;
                    };
                    ankerl::unordered_dense::map<Point, PointInfo, Domain::PointHash> point_occurrence;
                    for (const ExtrusionPath &path : paths) {
                        ++point_occurrence[path.polyline.first_point()].occurrence;
                        ++point_occurrence[path.polyline.last_point()].occurrence;
                        if (path.role().is_bridge()) {
                            point_occurrence[path.polyline.first_point()].is_overhang = true;
                            point_occurrence[path.polyline.last_point()].is_overhang  = true;
                        }
                    }

                    for (const std::pair<Point, PointInfo> &pt : point_occurrence)
                        if (pt.second.occurrence == 1) {
                            start_point = pt.first;
                            if (!pt.second.is_overhang) {
                                start_point = pt.first;
                                break;
                            }
                        }
                }

                chain_and_reorder_extrusion_paths(paths, &start_point);
            }
        } else {
            Athena::extrusion_paths_append(paths, extrusion, role_normal, is_external ? params.ext_perimeter_flow : params.perimeter_flow, extrusion.inset_idx);
        }

        if (!paths.empty()) {
            if (pg_extrusion.group_id > 0) {
                for (ExtrusionPath &p : paths)
                    p.set_feature_id(pg_extrusion.group_id);
            }
            if (extrusion.is_closed) {
                ExtrusionLoop extrusion_loop(std::move(paths));
                if (pg_extrusion.is_contour() == extrusion_loop.is_clockwise())
                    extrusion_loop.reverse_loop();

                for (auto it = std::next(extrusion_loop.paths.begin()); it != extrusion_loop.paths.end(); ++it) {
                    assert(it->polyline.points.size() >= 2);
                    assert(std::prev(it)->polyline.last_point() == it->polyline.first_point());
                }
                assert(extrusion_loop.paths.front().first_point() == extrusion_loop.paths.back().last_point());

                extrusion_coll.append(std::move(extrusion_loop));
            } else {
                ExtrusionMultiPath multi_path;
                multi_path.paths.emplace_back(std::move(paths.front()));

                for (auto it_path = std::next(paths.begin()); it_path != paths.end(); ++it_path) {
                    if (multi_path.paths.back().last_point() != it_path->first_point()) {
                        extrusion_coll.append(ExtrusionMultiPath(std::move(multi_path)));
                        multi_path = ExtrusionMultiPath();
                    }
                    multi_path.paths.emplace_back(std::move(*it_path));
                }

                extrusion_coll.append(ExtrusionMultiPath(std::move(multi_path)));
            }
        }
    }

    return extrusion_coll;
}

#ifdef ARACHNE_DEBUG
static void export_perimeters_to_svg(const std::string &path, const Polygons &contours, const Arachne::Perimeters &perimeters, const ExPolygons &infill_area)
{
    double    stroke_width = scale_(0.03);
    BoundingBox bbox         = get_extents(contours);
    bbox.offset(scale_(1.));
    ::Slic3r::Biz::Algorithms::SVG::SVG svg(path.c_str(), bbox);

    svg.draw(infill_area, "cyan");

    for (const Arachne::Perimeter &perimeter : perimeters)
        for (const Arachne::ExtrusionLine &extrusion_line : perimeter) {
            ThickPolyline thick_polyline = to_thick_polyline(extrusion_line);
            svg.draw({thick_polyline}, "green", "blue", stroke_width);
        }

    for (const Line &line : to_lines(contours))
        svg.draw(line, "red", stroke_width);
}
#endif

// find out if paths touch - at least one point of one path is within limit distance of second path
bool paths_touch(const ExtrusionPath &path_one, const ExtrusionPath &path_two, double limit_distance)
{
    AABBTreeLines::LinesDistancer<Line> lines_two{Algorithms::Polyline::to_lines(path_two.as_polyline())};
    for (size_t pt_idx = 0; pt_idx < path_one.polyline.size(); pt_idx++) {
        if (lines_two.distance_from_lines<false>(path_one.polyline.points[pt_idx]) < limit_distance) { return true; }
    }
    AABBTreeLines::LinesDistancer<Line> lines_one{Algorithms::Polyline::to_lines(path_one.as_polyline())};
    for (size_t pt_idx = 0; pt_idx < path_two.polyline.size(); pt_idx++) {
        if (lines_one.distance_from_lines<false>(path_two.polyline.points[pt_idx]) < limit_distance) { return true; }
    }
    return false;
}

Polylines reconnect_polylines(const Polylines &polylines, double limit_distance)
{
    if (polylines.empty())
        return polylines;

    std::unordered_map<size_t, Polyline> connected;
    connected.reserve(polylines.size());
    for (size_t i = 0; i < polylines.size(); i++) {
        if (!polylines[i].empty()) {
            connected.emplace(i, polylines[i]);
        }
    }

    for (size_t a = 0; a < polylines.size(); a++) {
        if (connected.find(a) == connected.end()) {
            continue;
        }
        Polyline &base = connected.at(a);
        for (size_t b = a + 1; b < polylines.size(); b++) {
            if (connected.find(b) == connected.end()) {
                continue;
            }
            Polyline &next = connected.at(b);
            if ((base.last_point() - next.first_point()).cast<double>().squaredNorm() < limit_distance * limit_distance) {
                base.append(std::move(next));
                connected.erase(b);
            } else if ((base.last_point() - next.last_point()).cast<double>().squaredNorm() < limit_distance * limit_distance) {
                base.points.insert(base.points.end(), next.points.rbegin(), next.points.rend());
                connected.erase(b);
            } else if ((base.first_point() - next.last_point()).cast<double>().squaredNorm() < limit_distance * limit_distance) {
                next.append(std::move(base));
                base = std::move(next);
                base.reverse();
                connected.erase(b);
            } else if ((base.first_point() - next.first_point()).cast<double>().squaredNorm() < limit_distance * limit_distance) {
                base.reverse();
                base.append(std::move(next));
                base.reverse();
                connected.erase(b);
            }
        }
    }

    Polylines result;
    for (auto &ext : connected) {
        result.push_back(std::move(ext.second));
    }

    return result;
}

ExtrusionPaths sort_extra_perimeters(const ExtrusionPaths& extra_perims, int index_of_first_unanchored, double extrusion_spacing)
{
    if (extra_perims.empty()) return {};

    std::vector<std::unordered_set<size_t>> dependencies(extra_perims.size());
    for (size_t path_idx = 0; path_idx < extra_perims.size(); path_idx++) {
        for (size_t prev_path_idx = 0; prev_path_idx < path_idx; prev_path_idx++) {
            if (paths_touch(extra_perims[path_idx], extra_perims[prev_path_idx], extrusion_spacing * 1.5f)) {
                       dependencies[path_idx].insert(prev_path_idx);        
            }
        }
    }

    std::vector<bool> processed(extra_perims.size(), false);
    for (int path_idx = 0; path_idx < index_of_first_unanchored; path_idx++) {
        processed[path_idx] = true;
    }

    for (size_t i = index_of_first_unanchored; i < extra_perims.size(); i++) {
        bool change = false;
        for (size_t path_idx = index_of_first_unanchored; path_idx < extra_perims.size(); path_idx++) {
            if (processed[path_idx])
                       continue;
            auto processed_dep = std::find_if(dependencies[path_idx].begin(), dependencies[path_idx].end(),
                                              [&](size_t dep) { return processed[dep]; });
            if (processed_dep != dependencies[path_idx].end()) {
                for (auto it = dependencies[path_idx].begin(); it != dependencies[path_idx].end();) {
                    if (!processed[*it]) {
                        dependencies[*it].insert(path_idx);
                        dependencies[path_idx].erase(it++);
                    } else {
                        ++it;
                    }
                }
                processed[path_idx] = true;
                change              = true;
            }
        }
        if (!change) {
            break;
        }
    }

    Point current_point = extra_perims.begin()->first_point();

    ExtrusionPaths sorted_paths{};
    size_t         null_idx = size_t(-1);
    size_t         next_idx = null_idx;
    bool           reverse  = false;
    while (true) {
        if (next_idx == null_idx) { // find next pidx to print
            double dist = std::numeric_limits<double>::max();
            for (size_t path_idx = 0; path_idx < extra_perims.size(); path_idx++) {
                if (!dependencies[path_idx].empty())
                    continue;
                const auto &path   = extra_perims[path_idx];
                double      dist_a = (path.first_point() - current_point).cast<double>().squaredNorm();
                if (dist_a < dist) {
                    dist     = dist_a;
                    next_idx = path_idx;
                    reverse  = false;
                }
                double dist_b = (path.last_point() - current_point).cast<double>().squaredNorm();
                if (dist_b < dist) {
                    dist     = dist_b;
                    next_idx = path_idx;
                    reverse  = true;
                }
            }
            if (next_idx == null_idx) {
                       break;
            }
        } else {
            // we have valid next_idx, add it to the sorted paths, update dependencies, update current point and potentialy set new next_idx
            ExtrusionPath path = extra_perims[next_idx];
            if (reverse) {
                path.reverse();
            }
            sorted_paths.push_back(path);
            assert(dependencies[next_idx].empty());
            dependencies[next_idx].insert(null_idx);
            current_point = sorted_paths.back().last_point();
            for (size_t path_idx = 0; path_idx < extra_perims.size(); path_idx++) {
                dependencies[path_idx].erase(next_idx);
            }
            double dist = std::numeric_limits<double>::max();
            next_idx    = null_idx;

            for (size_t path_idx = next_idx + 1; path_idx < extra_perims.size(); path_idx++) {
                if (!dependencies[path_idx].empty()) {
                    continue;
                }
                const ExtrusionPath &next_path = extra_perims[path_idx];
                double               dist_a    = (next_path.first_point() - current_point).cast<double>().squaredNorm();
                if (dist_a < dist) {
                    dist     = dist_a;
                    next_idx = path_idx;
                    reverse  = false;
                }
                double dist_b = (next_path.last_point() - current_point).cast<double>().squaredNorm();
                if (dist_b < dist) {
                    dist     = dist_b;
                    next_idx = path_idx;
                    reverse  = true;
                }
            }
            if (dist > scaled(5.0)) {
                next_idx = null_idx;
            }
        }
    }

    ExtrusionPaths reconnected;
    reconnected.reserve(sorted_paths.size());
    for (const ExtrusionPath &path : sorted_paths) {
        if (!reconnected.empty() && (reconnected.back().last_point() - path.first_point()).cast<double>().squaredNorm() <
                                        extrusion_spacing * extrusion_spacing * 4.0) {
            reconnected.back().polyline.points.insert(reconnected.back().polyline.points.end(), path.polyline.points.begin(),
                                                      path.polyline.points.end());
        } else {
            reconnected.push_back(path);
        }
    }

    ExtrusionPaths filtered;
    filtered.reserve(reconnected.size());
    for (ExtrusionPath &p : reconnected) {
        if (p.length() > 3 * extrusion_spacing) {
            filtered.push_back(p);
        }
    }

    return filtered;
}

#define EXTRA_PERIMETER_OFFSET_PARAMETERS ClipperLib::jtSquare, 0.
// #define EXTRA_PERIM_DEBUG_FILES
// Function will generate extra perimeters clipped over nonbridgeable areas of the provided surface and returns both the new perimeters and
// Polygons filled by those clipped perimeters
std::tuple<std::vector<ExtrusionPaths>, Polygons> generate_extra_perimeters_over_overhangs(
    ExPolygons infill_area,
    const Polygons& lower_slices_polygons,
    int perimeter_count,
    const Flow& overhang_flow,
    double scaled_resolution,
    const PrintRegionConfigView& config
)
{
    coord_t anchors_size = std::min(coord_t(scale_(EXTERNAL_INFILL_MARGIN)), overhang_flow.scaled_spacing() * (perimeter_count + 1));

    BoundingBox infill_area_bb = BB::inflated(get_extents(infill_area), SCALED_EPSILON);
    Polygons optimized_lower_slices = ClipperUtils::clip_clipper_polygons_with_subject_bbox(lower_slices_polygons, infill_area_bb);
    Polygons overhangs  = diff(infill_area, optimized_lower_slices);

    if (overhangs.empty()) { return {}; }

    AABBTreeLines::LinesDistancer<Line> lower_layer_aabb_tree{Algorithms::Polygon::to_lines(optimized_lower_slices)};
    Polygons                            anchors             = intersection(infill_area, optimized_lower_slices);
    Polygons                            inset_anchors       = diff(anchors,
                                                                   expand(overhangs, anchors_size + 0.1 * overhang_flow.scaled_width(), EXTRA_PERIMETER_OFFSET_PARAMETERS));
    Polygons                            inset_overhang_area = diff(infill_area, inset_anchors);

#ifdef EXTRA_PERIM_DEBUG_FILES
    {
        BoundingBox bbox = get_extents(inset_overhang_area);
        bbox.offset(scale_(1.));
        ::Slic3r::Biz::Algorithms::SVG::SVG svg(debug_out_path("inset_overhang_area").c_str(), bbox);
        for (const Line &line : Algorithms::Polyline::to_lines(inset_anchors)) svg.draw(line, "purple", scale_(0.25));
        for (const Line &line : Algorithms::Polyline::to_lines(inset_overhang_area)) svg.draw(line, "red", scale_(0.15));
        svg.Close();
    }
#endif

    Polygons inset_overhang_area_left_unfilled;

    std::vector<ExtrusionPaths> extra_perims; // overhang region -> extrusion paths
    for (const ExPolygon &overhang : union_ex(Algorithms::Polygon::to_expolygons(inset_overhang_area))) {
        Polygons overhang_to_cover = Algorithms::ExPolygon::to_polygons(overhang);
        Polygons expanded_overhang_to_cover = expand(overhang_to_cover, 1.1 * overhang_flow.scaled_spacing());
        Polygons shrinked_overhang_to_cover = shrink(overhang_to_cover, 0.1 * overhang_flow.scaled_spacing());

        Polygons real_overhang = intersection(overhang_to_cover, overhangs);
        if (real_overhang.empty()) {
            inset_overhang_area_left_unfilled.insert(inset_overhang_area_left_unfilled.end(), overhang_to_cover.begin(),
                                                     overhang_to_cover.end());
            continue;
        }
        ExtrusionPaths &overhang_region = extra_perims.emplace_back();

        Polygons anchoring         = intersection(expanded_overhang_to_cover, inset_anchors);
        Polygons perimeter_polygon = offset(union_(expand(overhang_to_cover, 0.1 * overhang_flow.scaled_spacing()), anchoring),
                                            -overhang_flow.scaled_spacing() * 0.6);

        Polygon anchoring_convex_hull = Geometry::convex_hull(anchoring);
        double  unbridgeable_area     = Algorithms::Polygon::area(diff(real_overhang, {anchoring_convex_hull}));

        auto [dir, unsupp_dist] = detect_bridging_direction(real_overhang, anchors);

#ifdef EXTRA_PERIM_DEBUG_FILES
        {
            BoundingBox bbox = get_extents(anchoring_convex_hull);
            bbox.offset(scale_(1.));
            ::Slic3r::Biz::Algorithms::SVG::SVG svg(debug_out_path("bridge_check").c_str(), bbox);
            for (const Line &line : to_lines(perimeter_polygon)) svg.draw(line, "purple", scale_(0.25));
            for (const Line &line : to_lines(real_overhang)) svg.draw(line, "red", scale_(0.20));
            for (const Line &line : to_lines(anchoring_convex_hull)) svg.draw(line, "green", scale_(0.15));
            for (const Line &line : to_lines(anchoring)) svg.draw(line, "yellow", scale_(0.10));
            for (const Line &line : to_lines(diff_ex(perimeter_polygon, {anchoring_convex_hull}))) svg.draw(line, "black", scale_(0.10));
            for (const Line &line : to_lines(diff_pl(to_polylines(diff(real_overhang, anchors)), expand(anchors, float(SCALED_EPSILON)))))
                svg.draw(line, "blue", scale_(0.30));
            svg.Close();
        }
#endif

        if (unbridgeable_area < 0.2 * Algorithms::Polygon::area(real_overhang) && unsupp_dist < Algorithms::Polygon::total_length(real_overhang) * 0.2) {
            inset_overhang_area_left_unfilled.insert(inset_overhang_area_left_unfilled.end(),overhang_to_cover.begin(),overhang_to_cover.end());
            perimeter_polygon.clear();
        } else {
            //  fill the overhang with perimeters
            int continuation_loops = 2;
            while (continuation_loops >= 0) {
                auto prev = perimeter_polygon;
                // prepare next perimeter lines
                Polylines perimeter = intersection_pl(Algorithms::Polygon::to_polylines(perimeter_polygon), shrinked_overhang_to_cover);

                // do not add the perimeter to result yet, first check if perimeter_polygon is not empty after shrinking - this would mean
                //  that the polygon was possibly too small for full perimeter loop and in that case try gap fill first
                perimeter_polygon = union_(perimeter_polygon, anchoring);
                perimeter_polygon = intersection(offset(perimeter_polygon, -overhang_flow.scaled_spacing()), expanded_overhang_to_cover);

                if (perimeter_polygon.empty()) { // fill possible gaps of single extrusion width
                    Polygons shrinked = intersection(offset(prev, -0.3 * overhang_flow.scaled_spacing()), expanded_overhang_to_cover);
                    if (!shrinked.empty())
                        extrusion_paths_append(overhang_region, reconnect_polylines(perimeter, overhang_flow.scaled_spacing()),
                                               ExtrusionAttributes{ ExtrusionRole::OverhangPerimeter, overhang_flow });

                    Polylines  fills;
                    ExPolygons gap = shrinked.empty() ? offset_ex(prev, overhang_flow.scaled_spacing() * 0.5) : Algorithms::Polygon::to_expolygons(shrinked);

                    for (const ExPolygon &ep : gap) {
                        Slic3r::medial_axis(ep, 0.75 * overhang_flow.scaled_width(), 3.0 * overhang_flow.scaled_spacing(), &fills);
                    }
                    if (!fills.empty()) {
                        fills = intersection_pl(fills, shrinked_overhang_to_cover);
                        extrusion_paths_append(overhang_region, reconnect_polylines(fills, overhang_flow.scaled_spacing()),
                                               ExtrusionAttributes{ ExtrusionRole::OverhangPerimeter, overhang_flow });
                    }
                    break;
                } else {
                    extrusion_paths_append(overhang_region, reconnect_polylines(perimeter, overhang_flow.scaled_spacing()),
                                           ExtrusionAttributes{ExtrusionRole::OverhangPerimeter, overhang_flow });
                }

                if (intersection(perimeter_polygon, real_overhang).empty()) { continuation_loops--; }

                if (prev == perimeter_polygon) {
#ifdef EXTRA_PERIM_DEBUG_FILES
                    BoundingBox bbox = get_extents(perimeter_polygon);
                    bbox.offset(scale_(5.));
                    ::Slic3r::Biz::Algorithms::SVG::SVG svg(debug_out_path("perimeter_polygon").c_str(), bbox);
                    for (const Line &line : to_lines(perimeter_polygon)) svg.draw(line, "blue", scale_(0.25));
                    for (const Line &line : to_lines(overhang_to_cover)) svg.draw(line, "red", scale_(0.20));
                    for (const Line &line : to_lines(real_overhang)) svg.draw(line, "green", scale_(0.15));
                    for (const Line &line : to_lines(anchoring)) svg.draw(line, "yellow", scale_(0.10));
                    svg.Close();
#endif
                    break;
                }
            }

            perimeter_polygon = expand(perimeter_polygon, 0.5 * overhang_flow.scaled_spacing());
            perimeter_polygon = union_(perimeter_polygon, anchoring);
            inset_overhang_area_left_unfilled.insert(inset_overhang_area_left_unfilled.end(), perimeter_polygon.begin(),perimeter_polygon.end());

#ifdef EXTRA_PERIM_DEBUG_FILES
            BoundingBox bbox = get_extents(inset_overhang_area);
            bbox.offset(scale_(2.));
            ::Slic3r::Biz::Algorithms::SVG::SVG svg(debug_out_path("pre_final").c_str(), bbox);
            for (const Line &line : to_lines(perimeter_polygon)) svg.draw(line, "blue", scale_(0.05));
            for (const Line &line : to_lines(anchoring)) svg.draw(line, "green", scale_(0.05));
            for (const Line &line : to_lines(overhang_to_cover)) svg.draw(line, "yellow", scale_(0.05));
            for (const Line &line : to_lines(inset_overhang_area_left_unfilled)) svg.draw(line, "red", scale_(0.05));
            svg.Close();
#endif
            overhang_region.erase(std::remove_if(overhang_region.begin(), overhang_region.end(),
                                                 [](const ExtrusionPath &p) { return p.empty(); }),
                                  overhang_region.end());

            if (!overhang_region.empty()) {
                // there is a special case, where the first (or last) generated overhang perimeter eats all anchor space.
                // When this happens, the first overhang perimeter is also a closed loop, and needs special check
                // instead of the following simple is_anchored lambda, which checks only the first and last point (not very useful on closed
                // polyline)
                bool first_overhang_is_closed_and_anchored =
                    (overhang_region.front().first_point() == overhang_region.front().last_point() &&
                     !intersection_pl(overhang_region.front().polyline, optimized_lower_slices).empty());
                     
                auto is_anchored = [&lower_layer_aabb_tree](const ExtrusionPath &path) {
                    return lower_layer_aabb_tree.distance_from_lines<true>(path.first_point()) <= 0 ||
                           lower_layer_aabb_tree.distance_from_lines<true>(path.last_point()) <= 0;
                };
                if (!first_overhang_is_closed_and_anchored) {
                    std::reverse(overhang_region.begin(), overhang_region.end());
                } else {
                    size_t min_dist_idx = 0;
                    double min_dist = std::numeric_limits<double>::max();
                    for (size_t i = 0; i < overhang_region.front().polyline.size(); i++) {
                        Point p = overhang_region.front().polyline[i];
                        if (double d = lower_layer_aabb_tree.distance_from_lines<true>(p) < min_dist) {
                            min_dist = d;
                            min_dist_idx = i;
                        }
                    }
                    std::rotate(overhang_region.front().polyline.begin(), overhang_region.front().polyline.begin() + min_dist_idx,
                                overhang_region.front().polyline.end());
                }
                auto first_unanchored          = std::stable_partition(overhang_region.begin(), overhang_region.end(), is_anchored);
                int  index_of_first_unanchored = first_unanchored - overhang_region.begin();
                overhang_region = sort_extra_perimeters(overhang_region, index_of_first_unanchored, overhang_flow.scaled_spacing());
            }
        }
    }

#ifdef EXTRA_PERIM_DEBUG_FILES
    BoundingBox bbox = get_extents(inset_overhang_area);
    bbox.offset(scale_(2.));
    ::Slic3r::Biz::Algorithms::SVG::SVG svg(debug_out_path(("final" + std::to_string(rand())).c_str()).c_str(), bbox);
    for (const Line &line : to_lines(inset_overhang_area_left_unfilled)) svg.draw(line, "blue", scale_(0.05));
    for (const Line &line : to_lines(inset_overhang_area)) svg.draw(line, "green", scale_(0.05));
    for (const Line &line : to_lines(diff(inset_overhang_area, inset_overhang_area_left_unfilled))) svg.draw(line, "yellow", scale_(0.05));
    svg.Close();
#endif

    inset_overhang_area_left_unfilled = union_(inset_overhang_area_left_unfilled);

    return {extra_perims, diff(inset_overhang_area, inset_overhang_area_left_unfilled)};
}

// Thanks, Cura developers, for implementing an algorithm for generating perimeters with variable width (Arachne) that is based on the paper
// "A framework for adaptive width control of dense contour-parallel toolpaths in fused deposition modeling"
void PerimeterGenerator::process_arachne(
    // Inputs:
    const Parameters           &params,
    const Surface              &surface,
    const ExPolygons           *lower_slices,
    const ExPolygons           *upper_slices,
    // Cache:
    Polygons                   &lower_slices_polygons_cache,
    // Output:
    // Loops with the external thin walls
    ExtrusionEntityCollection  &out_loops,
    // Gaps without the thin walls
    ExtrusionEntityCollection  & /* out_gap_fill */,
    // Infills without the gap fills
    ExPolygons                 &out_fill_expolygons)
{
    // other perimeters
    coord_t perimeter_width        = params.perimeter_flow.scaled_width();
    coord_t perimeter_spacing      = params.perimeter_flow.scaled_spacing();
    // external perimeters
    coord_t ext_perimeter_width    = params.ext_perimeter_flow.scaled_width();
    coord_t ext_perimeter_spacing  = params.ext_perimeter_flow.scaled_spacing();
    coord_t ext_perimeter_spacing2 = scaled<coord_t>(0.5f * (params.ext_perimeter_flow.spacing() + params.perimeter_flow.spacing()));
    // solid infill
    coord_t solid_infill_spacing  = params.solid_infill_flow.scaled_spacing();

    const int extruder_id{params.config.get<int>("perimeter_extruder")-1};
    ASSERT(extruder_id >= 0);

    // prepare grown lower layer slices for overhang detection
    if (params.config.get<std::vector<bool>>("overhangs").at(extruder_id) && lower_slices != nullptr && lower_slices_polygons_cache.empty()) {
        // We consider overhang any part where the entire nozzle diameter is not supported by the
        // lower layer, so we take lower slices and offset them by half the nozzle diameter used
        // in the current layer
        double nozzle_diameter = Biz::Slicing::get_nozzle_diameter(params.config.hw_config(), extruder_id);
        lower_slices_polygons_cache = offset(*lower_slices, float(scale_(+nozzle_diameter/2)));
    }

    // we need to process each island separately because we might have different
    // extra perimeters for each one
    // detect how many perimeters must be generated for this island
    int loop_number = params.config.get<std::vector<int>>("perimeters").at(extruder_id) + surface.extra_perimeters - 1; // 0-indexed loops
    if (loop_number > 0 && ((params.config.get<std::vector<Domain::TopOnePerimeterType>>("top_one_perimeter_type").at(extruder_id) == Domain::TopOnePerimeterType::TopmostOnly && upper_slices == nullptr) || (params.config.get<std::vector<bool>>("only_one_perimeter_first_layer").at(extruder_id) && params.layer_id == 0)))
        loop_number = 0;

    // Calculate how many inner loops remain when TopSurfaces is selected.
    const int inner_loop_number = (params.config.get<std::vector<Domain::TopOnePerimeterType>>("top_one_perimeter_type").at(extruder_id) == Domain::TopOnePerimeterType::TopSurfaces && upper_slices != nullptr) ? loop_number - 1 : -1;

    // Set one perimeter when TopSurfaces is selected.
    if (params.config.get<std::vector<Domain::TopOnePerimeterType>>("top_one_perimeter_type").at(extruder_id) == Domain::TopOnePerimeterType::TopSurfaces)
        loop_number = 0;

    ExPolygons last   = offset_ex(Algorithms::ExPolygon::simplify_to_polygons(surface.expolygon, params.scaled_resolution), - float(ext_perimeter_width / 2. - ext_perimeter_spacing / 2.));
    Polygons   last_p = Algorithms::ExPolygon::to_polygons(last);
    Arachne::WallToolPaths wall_tool_paths(last_p, ext_perimeter_spacing, perimeter_spacing, coord_t(loop_number + 1), 0, params.layer_height, params.config, extruder_id);
    Arachne::Perimeters    perimeters     = wall_tool_paths.getToolPaths();
    ExPolygons             infill_contour = union_ex(wall_tool_paths.getInnerContour());

    // Check if there are some remaining perimeters to generate (the number of perimeters
    // is greater than one together with enabled the single perimeter on top surface feature).
    if (inner_loop_number >= 0) {
        assert(upper_slices != nullptr);

        // Infill contour bounding box.
        BoundingBox infill_contour_bbox = get_extents(infill_contour);
        infill_contour_bbox = BB::inflated(infill_contour_bbox, SCALED_EPSILON);

        // Get top ExPolygons from current infill contour.
        const Polygons upper_slices_clipped = ClipperUtils::clip_clipper_polygons_with_subject_bbox(*upper_slices, infill_contour_bbox);
        ExPolygons     top_expolygons       = diff_ex(infill_contour, upper_slices_clipped);

        if (!top_expolygons.empty()) {
            if (lower_slices != nullptr) {
                const float      bridge_offset          = float(std::max<coord_t>(ext_perimeter_spacing, perimeter_width));
                const Polygons   lower_slices_clipped   = ClipperUtils::clip_clipper_polygons_with_subject_bbox(*lower_slices, infill_contour_bbox);
                const ExPolygons current_slices_bridges = offset_ex(diff_ex(top_expolygons, lower_slices_clipped), bridge_offset);

                // Remove bridges from top surface polygons.
                top_expolygons = diff_ex(top_expolygons, current_slices_bridges);
            }

            // Filter out areas that are too thin and expand top surface polygons a bit to hide the wall line.
            const float top_surface_min_width = std::max<float>(float(ext_perimeter_spacing) / 4.f + scaled<float>(0.00001), float(perimeter_width) / 4.f);
            top_expolygons = offset2_ex(top_expolygons, -top_surface_min_width, top_surface_min_width + float(perimeter_width));

            // Filter out thin gaps between top expolygons.
            // Such thin gaps between infills are filtered out during surface merging, which could lead to overlapping extrusions.
            const float top_surface_min_gap = static_cast<float>(ext_perimeter_width) / 4.f;
            top_expolygons = closing_ex(top_expolygons, top_surface_min_gap);

            // Get the not-top ExPolygons (including bridges) from current slices and expanded real top ExPolygons (without bridges).
            const ExPolygons not_top_expolygons = diff_ex(infill_contour, top_expolygons);

            // Get final top ExPolygons.
            top_expolygons = intersection_ex(top_expolygons, infill_contour);

            const Polygons not_top_polygons = Algorithms::ExPolygon::to_polygons(not_top_expolygons);
            Arachne::WallToolPaths inner_wall_tool_paths(not_top_polygons, perimeter_spacing, perimeter_spacing, coord_t(inner_loop_number + 1), 0, params.layer_height, params.config, extruder_id);
            Arachne::Perimeters inner_perimeters = inner_wall_tool_paths.getToolPaths();

            // Recalculate indexes of inner perimeters before merging them.
            if (!perimeters.empty()) {
                for (Arachne::VariableWidthLines &inner_perimeter : inner_perimeters) {
                    if (inner_perimeter.empty())
                        continue;

                    for (Arachne::ExtrusionLine &el : inner_perimeter)
                        ++el.inset_idx;
                }
            }

            perimeters.insert(perimeters.end(), inner_perimeters.begin(), inner_perimeters.end());
            infill_contour = union_ex(top_expolygons, inner_wall_tool_paths.getInnerContour());
        } else {
            // There is no top surface ExPolygon, so we call Arachne again with parameters
            // like when the single perimeter feature is disabled.
            Arachne::WallToolPaths no_single_perimeter_tool_paths(last_p, ext_perimeter_spacing, perimeter_spacing, coord_t(inner_loop_number + 2), 0, params.layer_height, params.config, extruder_id);
            perimeters     = no_single_perimeter_tool_paths.getToolPaths();
            infill_contour = union_ex(no_single_perimeter_tool_paths.getInnerContour());
        }
    }

    loop_number = int(perimeters.size()) - 1;

#ifdef ARACHNE_DEBUG
    {
        static int iRun = 0;
        export_perimeters_to_svg(debug_out_path("arachne-perimeters-%d-%d.svg", params.layer_id, iRun++), to_polygons(last), perimeters, union_ex(wallToolPaths.getInnerContour()));
    }
#endif

    // All closed ExtrusionLine should have the same the first and the last point.
    // But in rare cases, Arachne produce ExtrusionLine marked as closed but without
    // equal the first and the last point.
    assert([&perimeters = std::as_const(perimeters)]() -> bool {
        for (const Arachne::Perimeter &perimeter : perimeters)
            for (const Arachne::ExtrusionLine &el : perimeter)
                if (el.is_closed && el.junctions.front().p != el.junctions.back().p)
                    return false;
        return true;
    }());

    Arachne::PerimeterOrder::PerimeterExtrusions ordered_extrusions =
        Arachne::PerimeterOrder::ordered_perimeter_extrusions(
            perimeters,
            params.config.get<std::vector<bool>>("external_perimeters_first").at(extruder_id)
        );

    if (ExtrusionEntityCollection extrusion_coll = traverse_extrusions(params, lower_slices_polygons_cache, ordered_extrusions); !extrusion_coll.empty())
        out_loops.append(extrusion_coll);

    const coord_t spacing = (perimeters.size() == 1) ? ext_perimeter_spacing2 : perimeter_spacing;
    if (offset_ex(infill_contour, -float(spacing / 2.)).empty())
        infill_contour.clear(); // Infill region is too small, so let's filter it out.

    // create one more offset to be used as boundary for fill
    // we offset by half the perimeter spacing (to get to the actual infill boundary)
    // and then we offset back and forth by half the infill spacing to only consider the
    // non-collapsing regions
    coord_t inset =
        (loop_number < 0) ? 0 :
        (loop_number == 0) ?
                            // one loop
            ext_perimeter_spacing:
            // two or more loops?
            perimeter_spacing;

    inset = coord_t(scale_(params.config.get<std::vector<Domain::FloatOrPercentage>>("infill_overlap").at(extruder_id).get_abs_value(unscale<double>(inset))));
    Polygons pp;
    for (ExPolygon &ex : infill_contour) {
        Slic3r::append(pp, Algorithms::ExPolygon::simplify_to_polygons(ex, params.scaled_resolution));
    }
    // collapse too narrow infill areas
    const auto    min_perimeter_infill_spacing = coord_t(solid_infill_spacing * (1. - INSET_OVERLAP_TOLERANCE));
    // append infill areas to fill_surfaces
    ExPolygons infill_areas =
        offset2_ex(
            union_ex(pp),
            float(- min_perimeter_infill_spacing / 2.),
            float(inset + min_perimeter_infill_spacing / 2.));

    if (lower_slices != nullptr
        && params.config.get<std::vector<bool>>("overhangs").at(extruder_id)
        && params.config.get<std::vector<bool>>("extra_perimeters_on_overhangs").at(extruder_id)
        && params.config.get<std::vector<int>>("perimeters").at(extruder_id) > 0
        && params.layer_id > params.config.get<int>("raft_layers"))
    {
        // Generate extra perimeters on overhang areas, and cut them to these parts only, to save print time and material
        auto [extra_perimeters, filled_area] = generate_extra_perimeters_over_overhangs(
            infill_areas,
            lower_slices_polygons_cache,
            loop_number + 1,
            params.overhang_flow,
            params.scaled_resolution,
            params.config
        );
        if (!extra_perimeters.empty()) {
            ExtrusionEntityCollection &this_islands_perimeters = static_cast<ExtrusionEntityCollection&>(*out_loops.entities.back());
            ExtrusionEntitiesPtr       old_entities;
            old_entities.swap(this_islands_perimeters.entities);
            for (ExtrusionPaths &paths : extra_perimeters) 
                this_islands_perimeters.append(std::move(paths));
            append(this_islands_perimeters.entities, old_entities);
            infill_areas = diff_ex(infill_areas, filled_area);
        }
    }

    append(out_fill_expolygons, std::move(infill_areas));
}

// Portions of `probe` that lose coverage within m_top layers above or m_bot layers below
// (i.e. are visible from outside the solid range).
// Ported from preFlight (Copyright (c) preFlight 2025+ oozeBot, LLC, AGPL-3.0-or-later).
static ExPolygons visible_within_solid_range(const Layer *layer, const ExPolygons &probe, int m_top, int m_bot,
                                             float min_exposure = 0.f)
{
    if (layer == nullptr || layer->object() == nullptr)
        return {};
    const auto &all_layers = layer->object()->layers();
    if (all_layers.empty())
        return {};

    auto significant = [min_exposure](ExPolygons &&exposed) -> ExPolygons {
        return min_exposure > 0.f ? opening_ex(exposed, min_exposure) : std::move(exposed);
    };

    ExPolygons   vis;
    const size_t raft    = all_layers.front()->id();
    const size_t cur_idx = layer->id() >= raft ? layer->id() - raft : 0;
    if (m_top > 0) {
        ExPolygons covered = probe;
        for (int k = 1; k <= m_top && !covered.empty() && (cur_idx + k) < all_layers.size(); ++k) {
            append(vis, significant(diff_ex(covered, all_layers[cur_idx + k]->lslices)));
            covered = intersection_ex(covered, all_layers[cur_idx + k]->lslices);
        }
        if (!covered.empty() && (cur_idx + m_top) >= all_layers.size())
            append(vis, significant(std::move(covered)));
    }
    if (m_bot > 0) {
        ExPolygons covered = probe;
        for (int k = 1; k <= m_bot && !covered.empty() && cur_idx >= static_cast<size_t>(k); ++k) {
            append(vis, significant(diff_ex(covered, all_layers[cur_idx - k]->lslices)));
            covered = intersection_ex(covered, all_layers[cur_idx - k]->lslices);
        }
        if (!covered.empty() && cur_idx < static_cast<size_t>(m_bot))
            append(vis, significant(std::move(covered)));
    }
    return vis;
}

void PerimeterGenerator::process_athena(
    // Inputs:
    const Parameters           &params,
    const Surface              &surface,
    const ExPolygons           *lower_slices,
    const ExPolygons           *upper_slices,
    // Cache:
    Polygons                   &lower_slices_polygons_cache,
    // Output:
    // Loops with the external thin walls
    ExtrusionEntityCollection  &out_loops,
    // Gaps without the thin walls
    ExtrusionEntityCollection  & /* out_gap_fill */,
    // Infills without the gap fills
    ExPolygons                 &out_fill_expolygons)
{
    const coord_t perimeter_width      = params.perimeter_flow.scaled_width();
    const coord_t ext_perimeter_width  = params.ext_perimeter_flow.scaled_width();
    const coord_t solid_infill_spacing = params.solid_infill_flow.scaled_spacing();

    const int extruder_id{params.config.get<int>("perimeter_extruder") - 1};
    ASSERT(extruder_id >= 0);

    const int  configured_perims = params.config.get<std::vector<int>>("perimeters").at(extruder_id);
    const bool il_enabled        = params.config.get<std::vector<bool>>("interlock_perimeters_enabled").at(extruder_id);
    const int  il_count          = params.config.get<std::vector<int>>("interlock_perimeter_count").at(extruder_id);
    const int  il_regular_override = params.config.get<std::vector<int>>("interlock_regular_perimeters").at(extruder_id);
    const int  il_solid_top      = params.config.get<std::vector<int>>("interlock_solid_layers_top").at(extruder_id);
    const int  il_solid_bottom   = params.config.get<std::vector<int>>("interlock_solid_layers_bottom").at(extruder_id);
    const auto il_overlap_opt    = params.config.get<std::vector<Domain::FloatOrPercentage>>("interlock_perimeter_overlap").at(extruder_id);

    // "Perimeters while Interlocking" (per-region, additive): generate the reduced wall count
    // up front on buried islands so spacing/overlap match plain perimeters=<reduced>, then add
    // back the extra (full - reduced) walls only in suppressed sub-regions.
    const bool il_feature_active = il_regular_override > 0 && il_regular_override < configured_perims &&
                                   il_enabled && !params.spiral_vase && params.layer != nullptr;
    bool il_reduce_walls = false;
    if (il_feature_active) {
        const ExPolygons probe{surface.expolygon};
        const ExPolygons vis = visible_within_solid_range(params.layer, probe, il_solid_top, il_solid_bottom);
        bool has_il = vis.empty();
        if (!has_il) {
            double remaining = 0.0;
            for (const ExPolygon &ep : diff_ex(probe, union_ex(vis)))
                remaining += std::abs(Algorithms::ExPolygon::area(ep));
            has_il = remaining > double(perimeter_width) * double(perimeter_width);
        }
        il_reduce_walls = has_il;
    }

    const int effective_perims = params.spiral_vase ? 1 : (il_reduce_walls ? il_regular_override : configured_perims);

    const auto perim_overlap_opt = params.config.get<std::vector<Domain::FloatOrPercentage>>("perimeter_perimeter_overlap").at(extruder_id);
    const auto ext_overlap_opt   = params.config.get<std::vector<Domain::FloatOrPercentage>>("external_perimeter_overlap").at(extruder_id);

    const coord_t perimeter_spacing = Athena::PreciseWalls::calculate_perimeter_spacing(
        params.perimeter_flow,
        Athena::PreciseWalls::get_effective_perimeter_overlap(perim_overlap_opt, effective_perims));
    const coord_t ext_perimeter_spacing = Athena::PreciseWalls::calculate_perimeter_spacing(
        params.ext_perimeter_flow,
        Athena::PreciseWalls::get_effective_perimeter_overlap(perim_overlap_opt, effective_perims));
    const coord_t ext_perimeter_spacing2 = Athena::PreciseWalls::calculate_external_spacing(
        params.ext_perimeter_flow,
        params.perimeter_flow,
        Athena::PreciseWalls::get_effective_external_overlap(ext_overlap_opt, effective_perims));

    const double nozzle_diameter = Biz::Slicing::get_nozzle_diameter(params.config.hw_config(), extruder_id);

    // Prepare grown lower layer slices for overhang detection.
    if (params.config.get<std::vector<bool>>("overhangs").at(extruder_id) && lower_slices != nullptr && lower_slices_polygons_cache.empty()) {
        lower_slices_polygons_cache = offset(*lower_slices, float(scale_(+nozzle_diameter / 2)));
    }

    int loop_number = (il_reduce_walls ? il_regular_override : configured_perims) + (il_reduce_walls ? 0 : surface.extra_perimeters) - 1; // 0-indexed loops
    if (params.spiral_vase) {
        loop_number = 0;
    } else if (loop_number > 0 && ((params.config.get<std::vector<Domain::TopOnePerimeterType>>("top_one_perimeter_type").at(extruder_id) == Domain::TopOnePerimeterType::TopmostOnly && upper_slices == nullptr)
        || (params.config.get<std::vector<bool>>("only_one_perimeter_first_layer").at(extruder_id) && params.layer_id == 0))) {
        loop_number = 0;
    }

    const int inner_loop_number = (!params.spiral_vase
        && params.config.get<std::vector<Domain::TopOnePerimeterType>>("top_one_perimeter_type").at(extruder_id) == Domain::TopOnePerimeterType::TopSurfaces
        && upper_slices != nullptr) ? loop_number - 1 : -1;

    if (!params.spiral_vase && params.config.get<std::vector<Domain::TopOnePerimeterType>>("top_one_perimeter_type").at(extruder_id) == Domain::TopOnePerimeterType::TopSurfaces)
        loop_number = 0;

    ExPolygons last = offset_ex(Algorithms::ExPolygon::simplify_to_polygons(surface.expolygon, params.scaled_resolution), -float(ext_perimeter_width / 2. - ext_perimeter_spacing / 2.));
    if (params.spiral_vase && last.size() > 1)
        keep_largest_contour_only(last);
    Polygons last_p = Algorithms::ExPolygon::to_polygons(last);

    double min_bead_width_factor = 0.25;
    switch (params.config.get<std::vector<Domain::PerimeterCompression>>("perimeter_compression").at(extruder_id)) {
    case Domain::PerimeterCompression::Minimal:
        min_bead_width_factor = 0.75;
        break;
    case Domain::PerimeterCompression::Moderate:
        min_bead_width_factor = 0.50;
        break;
    case Domain::PerimeterCompression::Aggressive:
    default:
        min_bead_width_factor = 0.25;
        break;
    }

    coord_t max_perimeter_width = 0;
    {
        const double mpw_pct = params.config.get<std::vector<Domain::Percentage>>("max_perimeter_width").at(extruder_id).value;
        if (mpw_pct > 0.)
            max_perimeter_width = scaled<coord_t>(nozzle_diameter * mpw_pct * 0.01);
    }

    coord_t tw_snap = 10000; // default 0.01 mm
    switch (params.config.get<std::vector<Domain::ThinWallPrecision>>("thin_wall_precision").at(extruder_id)) {
    case Domain::ThinWallPrecision::Twp0001:
        tw_snap = 1000;
        break;
    case Domain::ThinWallPrecision::Twp0005:
        tw_snap = 5000;
        break;
    case Domain::ThinWallPrecision::Twp001:
        tw_snap = 10000;
        break;
    case Domain::ThinWallPrecision::Twp005:
        tw_snap = 50000;
        break;
    case Domain::ThinWallPrecision::Twp01:
        tw_snap = 100000;
        break;
    }

    Athena::MinWallLength min_wall_length;
    {
        const auto mwl_opt            = params.config.get<std::vector<Domain::FloatOrPercentage>>("min_wall_length").at(extruder_id);
        min_wall_length.percent       = mwl_opt.is_percentage();
        min_wall_length.value         = mwl_opt.is_percentage() ? mwl_opt.percentage().value : scaled<double>(mwl_opt.float_value());
        min_wall_length.surface_layer = !params.spiral_vase && (params.layer_id == 0 || upper_slices == nullptr);
    }

    Athena::Perimeters perimeters;
    ExPolygons         infill_contour;
    if (loop_number >= 0) {
        Athena::WallToolPaths wall_tool_paths(
            last_p,
            ext_perimeter_spacing,
            perimeter_spacing,
            size_t(loop_number + 1),
            0,
            params.layer_height,
            params.config,
            unsigned(extruder_id),
            ext_perimeter_width,
            perimeter_width,
            ext_perimeter_spacing2,
            perimeter_spacing,
            0,
            params.layer_id,
            min_bead_width_factor,
            tw_snap,
            max_perimeter_width);
        wall_tool_paths.set_min_wall_length(min_wall_length);
        if (params.spiral_vase)
            wall_tool_paths.skip_thin_contour_regeneration();
        perimeters = wall_tool_paths.getToolPaths();
        Athena::PreciseWalls::enforce_exact_widths(perimeters, ext_perimeter_width, perimeter_width, tw_snap);
        infill_contour = union_ex(wall_tool_paths.getInnerContour());
        infill_contour = Algorithms::ExPolygon::simplify(infill_contour, params.scaled_resolution);
    } else {
        infill_contour = last;
    }

    if (inner_loop_number >= 0) {
        assert(upper_slices != nullptr);

        BoundingBox infill_contour_bbox = get_extents(infill_contour);
        infill_contour_bbox             = BB::inflated(infill_contour_bbox, SCALED_EPSILON);

        const Polygons upper_slices_clipped = ClipperUtils::clip_clipper_polygons_with_subject_bbox(*upper_slices, infill_contour_bbox);
        ExPolygons     top_expolygons       = diff_ex(infill_contour, upper_slices_clipped);

        if (!top_expolygons.empty()) {
            if (lower_slices != nullptr) {
                const float      bridge_offset          = float(std::max<coord_t>(ext_perimeter_spacing, perimeter_width));
                const Polygons   lower_slices_clipped   = ClipperUtils::clip_clipper_polygons_with_subject_bbox(*lower_slices, infill_contour_bbox);
                const ExPolygons current_slices_bridges = offset_ex(diff_ex(top_expolygons, lower_slices_clipped), bridge_offset);
                top_expolygons                          = diff_ex(top_expolygons, current_slices_bridges);
            }

            const float top_surface_min_width = std::max<float>(float(ext_perimeter_spacing) / 4.f + scaled<float>(0.00001), float(perimeter_width) / 4.f);
            top_expolygons = offset2_ex(top_expolygons, -top_surface_min_width, top_surface_min_width + float(perimeter_width));

            const float top_surface_min_gap = static_cast<float>(ext_perimeter_width) / 4.f;
            top_expolygons = closing_ex(top_expolygons, top_surface_min_gap);

            const ExPolygons not_top_expolygons = diff_ex(infill_contour, top_expolygons);
            top_expolygons                      = intersection_ex(top_expolygons, infill_contour);

            const Polygons        not_top_polygons = Algorithms::ExPolygon::to_polygons(not_top_expolygons);
            Athena::WallToolPaths inner_wall_tool_paths(
                not_top_polygons,
                perimeter_spacing,
                perimeter_spacing,
                size_t(inner_loop_number + 1),
                0,
                params.layer_height,
                params.config,
                unsigned(extruder_id),
                perimeter_width,
                perimeter_width,
                0,
                perimeter_spacing,
                0,
                params.layer_id,
                min_bead_width_factor,
                tw_snap,
                max_perimeter_width);
            inner_wall_tool_paths.set_min_wall_length(min_wall_length);
            Athena::Perimeters inner_perimeters = inner_wall_tool_paths.getToolPaths();
            Athena::PreciseWalls::enforce_exact_widths(inner_perimeters, ext_perimeter_width, perimeter_width, tw_snap);

            if (!perimeters.empty()) {
                for (Athena::VariableWidthLines &inner_perimeter : inner_perimeters) {
                    if (inner_perimeter.empty())
                        continue;
                    for (Athena::ExtrusionLine &el : inner_perimeter)
                        ++el.inset_idx;
                }
            }

            perimeters.insert(perimeters.end(), inner_perimeters.begin(), inner_perimeters.end());
            infill_contour = union_ex(top_expolygons, inner_wall_tool_paths.getInnerContour());
            infill_contour = Algorithms::ExPolygon::simplify(infill_contour, params.scaled_resolution);
        } else {
            Athena::WallToolPaths no_single_perimeter_tool_paths(
                last_p,
                ext_perimeter_spacing,
                perimeter_spacing,
                size_t(inner_loop_number + 2),
                0,
                params.layer_height,
                params.config,
                unsigned(extruder_id),
                ext_perimeter_width,
                perimeter_width,
                ext_perimeter_spacing2,
                perimeter_spacing,
                0,
                params.layer_id,
                min_bead_width_factor,
                tw_snap,
                max_perimeter_width);
            no_single_perimeter_tool_paths.set_min_wall_length(min_wall_length);
            perimeters = no_single_perimeter_tool_paths.getToolPaths();
            Athena::PreciseWalls::enforce_exact_widths(perimeters, ext_perimeter_width, perimeter_width, tw_snap);
            infill_contour = union_ex(no_single_perimeter_tool_paths.getInnerContour());
            infill_contour = Algorithms::ExPolygon::simplify(infill_contour, params.scaled_resolution);
        }
    }

    loop_number = int(perimeters.size()) - 1;

    assert([&perimeters = std::as_const(perimeters)]() -> bool {
        for (const Athena::Perimeter &perimeter : perimeters)
            for (const Athena::ExtrusionLine &el : perimeter)
                if (el.is_closed && el.junctions.front().p != el.junctions.back().p)
                    return false;
        return true;
    }());

    // ===== Per-region "Perimeters while Interlocking": footprint + additive suppressed-region walls =====
    // Ported from preFlight (Copyright (c) preFlight 2025+ oozeBot, LLC, AGPL-3.0-or-later).
    ExPolygons il_regions, non_il_regions, bridge_anchor_zone, il_suppressed_core, il_wall_footprint;
    ExPolygons il_suppressed_nowall, il_flow_through;
    ExPolygons il_reduced_inner;
    bool       il_have_region = false;

    auto il_compute_footprint = [&](const ExPolygons &contour, bool pwi_active) {
        il_regions.clear();
        non_il_regions.clear();
        bridge_anchor_zone.clear();
        il_suppressed_nowall.clear();
        il_flow_through.clear();

        ExPolygons visibility_zone = visible_within_solid_range(
            params.layer, contour, il_solid_top, il_solid_bottom, float(perimeter_width) / 4.f);
        if (!visibility_zone.empty()) {
            visibility_zone = union_ex(visibility_zone);
            il_regions      = diff_ex(contour, visibility_zone);
            non_il_regions  = intersection_ex(contour, visibility_zone);
        } else {
            il_regions = contour;
        }

        if (lower_slices != nullptr && !il_regions.empty()) {
            ExPolygons overhang = diff_ex(contour, *lower_slices);
            if (!overhang.empty()) {
                const coord_t anchor_depth =
                    (il_regular_override > 0 ? coord_t(il_regular_override) * perimeter_width
                                             : coord_t(loop_number + 1) * perimeter_width) +
                    ext_perimeter_width / 2;
                ExPolygons overhang_grown  = offset_ex(overhang, float(anchor_depth));
                ExPolygons lower_in_infill = intersection_ex(contour, *lower_slices);
                bridge_anchor_zone         = intersection_ex(overhang_grown, lower_in_infill);
                if (!bridge_anchor_zone.empty()) {
                    il_regions = diff_ex(il_regions, bridge_anchor_zone);
                    if (pwi_active) {
                        append(non_il_regions, bridge_anchor_zone);
                        non_il_regions = union_ex(non_il_regions);
                    }
                }
            }
        }

        ExPolygons    opening_removed;
        const coord_t opening_radius = coord_t(perimeter_width * 4.47) / 2;
        if (opening_radius > 0 && !il_regions.empty()) {
            const ExPolygons before_open = il_regions;
            il_regions      = offset_ex(offset_ex(il_regions, -float(opening_radius)), float(opening_radius));
            opening_removed = diff_ex(before_open, il_regions);
        }

        if (pwi_active && !opening_removed.empty()) {
            ExPolygons fold = opening_removed;
            ExPolygons flow;
            if (!il_regions.empty()) {
                if (!non_il_regions.empty()) {
                    const float clip_shadow = 3.f * float(perimeter_width);
                    fold = intersection_ex(opening_removed, offset_ex(non_il_regions, clip_shadow));
                } else {
                    fold.clear();
                }
                flow = fold.empty() ? opening_removed : diff_ex(opening_removed, fold);
            }
            append(il_flow_through, std::move(flow));
            if (!fold.empty()) {
                append(non_il_regions, fold);
                non_il_regions = union_ex(non_il_regions);
            }
        }

        if (pwi_active && !non_il_regions.empty()) {
            const double tiny_area = double(perimeter_width) * double(perimeter_width);
            const float  half_bead = float(perimeter_width) / 2.f;
            auto loop_capable_subregion = [&](const ExPolygons &region) -> ExPolygons {
                ExPolygons core = offset_ex(region, -half_bead);
                ExPolygons real_cores;
                for (ExPolygon &c : core) {
                    if (std::abs(Algorithms::ExPolygon::area(c)) >= tiny_area)
                        real_cores.push_back(std::move(c));
                }
                if (real_cores.empty())
                    return {};
                return intersection_ex(offset_ex(real_cores, half_bead), region);
            };

            ExPolygons kept_faces;
            for (ExPolygon &face : non_il_regions) {
                if (std::abs(Algorithms::ExPolygon::area(face)) >= tiny_area)
                    kept_faces.push_back(std::move(face));
            }
            ExPolygons walls, nowall;
            for (const ExPolygon &face : kept_faces) {
                ExPolygons wall_part = loop_capable_subregion(ExPolygons{face});
                ExPolygons fill_part = wall_part.empty() ? ExPolygons{face} : diff_ex(ExPolygons{face}, wall_part);
                append(walls, std::move(wall_part));
                append(nowall, std::move(fill_part));
            }
            non_il_regions       = union_ex(walls);
            il_suppressed_nowall = union_ex(nowall);

            if (!il_suppressed_nowall.empty() && !il_regions.empty()) {
                ExPolygons nowall_fill = loop_capable_subregion(il_suppressed_nowall);
                ExPolygons nowall_flow = nowall_fill.empty() ? std::move(il_suppressed_nowall)
                                                             : diff_ex(il_suppressed_nowall, nowall_fill);
                il_suppressed_nowall = std::move(nowall_fill);
                append(il_flow_through, std::move(nowall_flow));
                il_flow_through = union_ex(il_flow_through);
            }
        }
    };

    if (il_reduce_walls && !perimeters.empty() && !infill_contour.empty()) {
        const size_t reduced_count = size_t(il_regular_override);
        const size_t full_count    = size_t(configured_perims);
        il_reduced_inner           = infill_contour;

        il_compute_footprint(il_reduced_inner, /*pwi_active=*/true);
        if (full_count > reduced_count) {
            if (!non_il_regions.empty() || !il_suppressed_nowall.empty()) {
                ExPolygons wall_outline = intersection_ex(il_reduced_inner, non_il_regions);
                ExPolygons wall_unsupported;
                if (lower_slices != nullptr) {
                    const ExPolygons over_void = diff_ex(wall_outline, *lower_slices);
                    if (!over_void.empty()) {
                        wall_unsupported = intersection_ex(offset_ex(over_void, 4.f * float(perimeter_width)), wall_outline);
                        wall_outline     = diff_ex(wall_outline, wall_unsupported);

                        const double min_wall_frag = 4.0 * double(perimeter_width) * double(perimeter_width);
                        ExPolygons   walls;
                        bool         moved_speck = false;
                        for (ExPolygon &comp : wall_outline) {
                            if (std::abs(Algorithms::ExPolygon::area(comp)) < min_wall_frag) {
                                wall_unsupported.push_back(std::move(comp));
                                moved_speck = true;
                            } else {
                                walls.push_back(std::move(comp));
                            }
                        }
                        wall_outline = std::move(walls);
                        if (moved_speck)
                            wall_unsupported = union_ex(wall_unsupported);
                    }
                }
                const ExPolygons extra_outline_ex = wall_outline;
                int              extra_dropped    = 0;
                ExPolygons       extra_inner, kept_footprint;
                if (!extra_outline_ex.empty()) {
                    const Polygons        extra_outline = Algorithms::ExPolygon::to_polygons(extra_outline_ex);
                    Athena::WallToolPaths extra_wall_tool_paths(
                        extra_outline, perimeter_spacing, perimeter_spacing, size_t(full_count - reduced_count), 0,
                        params.layer_height, params.config, unsigned(extruder_id), perimeter_width, perimeter_width,
                        0, perimeter_spacing, 0, params.layer_id, min_bead_width_factor, tw_snap, max_perimeter_width);
                    extra_wall_tool_paths.set_min_wall_length(min_wall_length);
                    Athena::Perimeters extra_perimeters = extra_wall_tool_paths.getToolPaths();
                    Athena::PreciseWalls::enforce_exact_widths(extra_perimeters, ext_perimeter_width, perimeter_width, tw_snap);
                    extra_inner = union_ex(extra_wall_tool_paths.getInnerContour());

                    const float merge_r = float(perimeter_spacing) * 0.75f;
                    auto centerline = [](const Athena::ExtrusionLine &ln) {
                        Polyline pl;
                        pl.points.reserve(ln.junctions.size());
                        for (const Athena::ExtrusionJunction &j : ln.junctions)
                            pl.points.push_back(j.p);
                        return pl;
                    };
                    Polylines base_cl;
                    for (const Athena::VariableWidthLines &lvl : perimeters)
                        for (const Athena::ExtrusionLine &ln : lvl)
                            if (ln.junctions.size() >= 2)
                                base_cl.push_back(centerline(ln));
                    Polylines all_cl = base_cl;
                    for (Athena::VariableWidthLines &lvl : extra_perimeters)
                        for (Athena::ExtrusionLine &ln : lvl) {
                            ln.inset_idx += reduced_count;
                            if (ln.junctions.size() >= 2)
                                all_cl.push_back(centerline(ln));
                        }
                    const ExPolygons full_band = base_cl.empty() ? ExPolygons{} : union_ex(offset(all_cl, merge_r));
                    const ExPolygons base_fp   = base_cl.empty() ? ExPolygons{} : union_ex(offset(base_cl, merge_r));
                    ExPolygons       anchored_band;
                    for (const ExPolygon &comp : full_band)
                        if (!intersection_ex(ExPolygons{comp}, base_fp).empty())
                            anchored_band.push_back(comp);
                    auto pt_anchored = [&anchored_band](const Point &p) {
                        for (const ExPolygon &ep : anchored_band)
                            if (Algorithms::ExPolygon::contains(ep, p))
                                return true;
                        return false;
                    };
                    for (Athena::VariableWidthLines &level : extra_perimeters) {
                        Athena::VariableWidthLines kept;
                        for (Athena::ExtrusionLine &line : level) {
                            if (line.junctions.empty())
                                continue;
                            size_t n_in = 0;
                            for (const Athena::ExtrusionJunction &j : line.junctions)
                                if (pt_anchored(j.p))
                                    ++n_in;
                            const bool anchored = n_in * 2 >= line.junctions.size();
                            if (!anchored) {
                                ++extra_dropped;
                                continue;
                            }
                            kept.push_back(std::move(line));
                        }
                        level = std::move(kept);
                    }
                    Athena::WallToolPaths::removeEmptyToolPaths(extra_perimeters);

                    Polylines kept_centerlines;
                    for (const Athena::VariableWidthLines &level : extra_perimeters)
                        for (const Athena::ExtrusionLine &line : level) {
                            if (line.junctions.size() < 2)
                                continue;
                            kept_centerlines.push_back(centerline(line));
                        }
                    if (!kept_centerlines.empty())
                        kept_footprint = union_ex(offset(kept_centerlines, float(perimeter_width) / 2.f));

                    perimeters.insert(perimeters.end(), extra_perimeters.begin(), extra_perimeters.end());
                    loop_number = int(perimeters.size()) - 1;
                }

                {
                    ExPolygons supp_src = non_il_regions;
                    append(supp_src, il_suppressed_nowall);
                    const ExPolygons supp = intersection_ex(il_reduced_inner, union_ex(supp_src));
                    if (extra_outline_ex.empty()) {
                        il_suppressed_core = supp;
                    } else if (extra_dropped > 0) {
                        il_suppressed_core = kept_footprint.empty() ? supp : diff_ex(supp, kept_footprint);
                        il_wall_footprint  = kept_footprint;
                    } else {
                        il_suppressed_core = intersection_ex(extra_inner, non_il_regions);
                        append(il_suppressed_core, wall_unsupported);
                        append(il_suppressed_core, intersection_ex(il_suppressed_nowall, il_reduced_inner));
                        il_suppressed_core = union_ex(il_suppressed_core);
                        il_wall_footprint  = diff_ex(supp, il_suppressed_core);
                    }
                }
            }
            il_have_region = true;
        }
    }

    if (params.spiral_vase) {
        const Flow   &vase_flow      = params.ext_perimeter_flow;
        const coord_t min_pass_width = scaled<coord_t>(std::max(vase_flow.height() * 0.2146f, vase_flow.nozzle_diameter() / 3.0f)) + scaled<coord_t>(0.001);
        Athena::VaseWall::make_single_loop(
            perimeters,
            coord_t(Athena::VaseWall::fin_attach_tolerance_widths * double(ext_perimeter_width)),
            min_pass_width);
    }

    Athena::PerimeterOrder::PerimeterExtrusions ordered_extrusions =
        Athena::PerimeterOrder::ordered_perimeter_extrusions(
            perimeters,
            params.config.get<std::vector<bool>>("external_perimeters_first").at(extruder_id)
        );

    if (ExtrusionEntityCollection extrusion_coll = traverse_extrusions_athena(params, lower_slices_polygons_cache, ordered_extrusions); !extrusion_coll.empty())
        out_loops.append(extrusion_coll);

    if (params.spiral_vase)
        return;

    const coord_t spacing = (perimeters.size() == 1) ? ext_perimeter_spacing2 : perimeter_spacing;
    if (offset_ex(infill_contour, -float(spacing / 2.)).empty())
        infill_contour.clear();

    // ===================== INTERLOCKING PERIMETERS =====================
    // Ported from preFlight (Copyright (c) preFlight 2025+ oozeBot, LLC, AGPL-3.0-or-later).
    if (il_enabled && !infill_contour.empty() && params.layer != nullptr) {
        const int num_interlocking_shells = il_count;
        if (num_interlocking_shells > 0) {
            if (!il_have_region)
                il_compute_footprint(infill_contour, /*pwi_active=*/false);

            if (il_regions.empty()) {
                if (il_have_region)
                    infill_contour = il_suppressed_core;
                goto skip_interlocking;
            }

            {
                const bool is_odd_layer = (params.layer_id % 2 == 1);

                // Flow-scaled bead widths for interlocking pattern
                const coord_t    base_w         = perimeter_width;
                const coord_t    main_w         = coord_t(perimeter_width * std::sqrt(2.0));
                constexpr double BOUNDARY_FLOW  = (3.0 + 2.0 * 1.41421356) / 4.0;
                const coord_t    boundary_w     = coord_t(perimeter_width * std::sqrt(BOUNDARY_FLOW));
                const coord_t    boundary_shift = (boundary_w - base_w) / 2;

                // Interlocking overlap
                const coord_t overlap_reduction =
                    Athena::PreciseWalls::calculate_perimeter_spacing(params.perimeter_flow, il_overlap_opt);
                const coord_t overlap_amount = perimeter_width - overlap_reduction;

                // Shell spacings
                const coord_t il_adjacent  = (base_w + main_w) / 2 - overlap_amount;
                const coord_t il_gapped    = 2 * il_adjacent;
                const coord_t il_external  = is_odd_layer ? il_adjacent : (il_gapped - boundary_shift);
                const coord_t il_internal  = il_gapped;
                const coord_t il_innermost = is_odd_layer ? (il_gapped - boundary_shift) : il_adjacent;

                // Reduce shell count if space is too narrow
                const BoundingBox zone_bbox = Algorithms::ExPolygon::get_extents(infill_contour);
                const auto        zone_size = BB::sizes(zone_bbox);
                const coord_t     min_dim   = std::min(zone_size.x(), zone_size.y());
                int               actual_shells = num_interlocking_shells;
                if (min_dim < num_interlocking_shells * perimeter_width * 2) {
                    actual_shells = int(min_dim / (perimeter_width * 2));
                    if (actual_shells <= 0) {
                        if (il_have_region)
                            infill_contour = il_suppressed_core;
                        goto skip_interlocking;
                    }
                }

                const size_t  current_coll_idx   = out_loops.entities.empty() ? 0 : out_loops.entities.size() - 1;
                const coord_t il_bead_width_0    = is_odd_layer ? base_w : boundary_w;
                const coord_t perim_to_il_overlap = perimeter_width - perimeter_spacing;
                const bool    prefer_cw          =
                    (params.layer->object() != nullptr && params.layer->object()->print() != nullptr)
                        ? params.layer->object()->print()->config().get<bool>("prefer_clockwise_movements")
                        : false;

                ExPolygons non_il_opened;
                if (il_have_region) {
                    non_il_opened = non_il_regions;
                    append(non_il_opened, il_suppressed_nowall);
                    non_il_opened = union_ex(non_il_opened);
                } else {
                    for (const ExPolygon &face : non_il_regions) {
                        const double blen = Algorithms::Polygon::total_length(Algorithms::ExPolygon::to_polygons(face));
                        if (blen > 0.0 && 2.0 * std::abs(Algorithms::ExPolygon::area(face)) / blen >= double(perimeter_width))
                            non_il_opened.push_back(face);
                    }
                    if (!bridge_anchor_zone.empty()) {
                        append(non_il_opened, bridge_anchor_zone);
                        non_il_opened = union_ex(non_il_opened);
                    }
                }
                const bool need_visibility_clip = !non_il_opened.empty();

                Polylines  il_emitted_cl;
                const bool track_emitted = il_have_region;

                auto make_il_loop = [&](ExtrusionEntityCollection &coll, const Polygon &poly, size_t shell_idx) {
                    if (track_emitted) {
                        Polyline cl;
                        cl.points = poly.points;
                        cl.points.push_back(poly.points.front());
                        il_emitted_cl.push_back(std::move(cl));
                    }
                    ExtrusionFlow       sf(params.perimeter_flow.mm3_per_mm(), params.perimeter_flow.width(), params.perimeter_flow.height());
                    ExtrusionAttributes attribs(ExtrusionRole::InterlockingPerimeter, sf, static_cast<uint16_t>(shell_idx));
                    ExtrusionPath       p(attribs);
                    p.polyline.points = poly.points;
                    if (p.polyline.points.front() != p.polyline.points.back())
                        p.polyline.points.push_back(p.polyline.points.front());
                    ExtrusionPaths paths;
                    paths.push_back(std::move(p));
                    ExtrusionLoop loop(std::move(paths));
                    if (prefer_cw ? !loop.is_clockwise() : loop.is_clockwise())
                        loop.reverse_loop();
                    coll.append(std::move(loop));
                };

                auto collect_shells = [&](ExtrusionEntityCollection &coll,
                                          const std::vector<Athena::VariableWidthLines> &il_paths, int shells) {
                    for (size_t inset_idx = 0; inset_idx < il_paths.size() && inset_idx < size_t(shells); ++inset_idx) {
                        for (const Athena::ExtrusionLine &line : il_paths[inset_idx]) {
                            if (line.empty() || line.size() < 2 || line.is_odd || !line.is_closed)
                                continue;
                            Polygon poly;
                            poly.points.reserve(line.junctions.size());
                            for (const Athena::ExtrusionJunction &j : line.junctions)
                                poly.points.push_back(j.p);
                            if (poly.points.size() < 3)
                                continue;

                            if (need_visibility_clip) {
                                Polyline shell_pl;
                                shell_pl.points = poly.points;
                                shell_pl.points.push_back(poly.points.front());

                                Polylines clipped = diff_pl(shell_pl, non_il_opened);
                                if (clipped.empty())
                                    continue;

                                if (clipped.size() >= 2) {
                                    const Point &seam   = poly.points.front();
                                    const double eps_sq = double(SCALED_EPSILON) * double(SCALED_EPSILON);
                                    bool         did_join;
                                    do {
                                        did_join = false;
                                        for (size_t a = 0; a < clipped.size() && !did_join; ++a)
                                            for (size_t b = a + 1; b < clipped.size() && !did_join; ++b) {
                                                const bool a_end   = (clipped[a].points.back() - seam).cast<double>().squaredNorm() < eps_sq;
                                                const bool b_start = (clipped[b].points.front() - seam).cast<double>().squaredNorm() < eps_sq;
                                                if (a_end && b_start) {
                                                    for (size_t pi = 1; pi < clipped[b].points.size(); ++pi)
                                                        clipped[a].points.push_back(clipped[b].points[pi]);
                                                    clipped.erase(clipped.begin() + b);
                                                    did_join = true;
                                                    break;
                                                }
                                                const bool b_end   = (clipped[b].points.back() - seam).cast<double>().squaredNorm() < eps_sq;
                                                const bool a_start = (clipped[a].points.front() - seam).cast<double>().squaredNorm() < eps_sq;
                                                if (b_end && a_start) {
                                                    for (size_t pi = 1; pi < clipped[a].points.size(); ++pi)
                                                        clipped[b].points.push_back(clipped[a].points[pi]);
                                                    clipped.erase(clipped.begin() + a);
                                                    did_join = true;
                                                    break;
                                                }
                                            }
                                    } while (did_join && clipped.size() >= 2);
                                }

                                if (clipped.size() == 1 && clipped.front().points.size() >= 4 &&
                                    clipped.front().points.front() == clipped.front().points.back()) {
                                    Polygon     clipped_poly;
                                    const auto &pts = clipped.front().points;
                                    clipped_poly.points.assign(pts.begin(), pts.end() - 1);
                                    make_il_loop(coll, clipped_poly, inset_idx);
                                } else {
                                    const double min_segment_len = perimeter_width * 3.0;
                                    for (const Polyline &seg : clipped) {
                                        if (seg.points.size() < 2 || Algorithms::Polyline::length(seg.points) < min_segment_len)
                                            continue;
                                        if (track_emitted)
                                            il_emitted_cl.push_back(seg);
                                        ExtrusionFlow       sf(params.perimeter_flow.mm3_per_mm(), params.perimeter_flow.width(), params.perimeter_flow.height());
                                        ExtrusionAttributes attribs(ExtrusionRole::InterlockingPerimeter, sf, static_cast<uint16_t>(inset_idx));
                                        ExtrusionPath       ep(attribs);
                                        ep.polyline = seg;
                                        coll.append(std::move(ep));
                                    }
                                }
                            } else {
                                make_il_loop(coll, poly, inset_idx);
                            }
                        }
                    }
                };

                bool any_il_generated = false;
                struct ExPolyIL
                {
                    ExPolygon                 expoly;
                    ExtrusionEntityCollection entities;
                };
                std::vector<ExPolyIL> per_expoly_il;

                // Phase 1: unified Athena for inner contour (odd-layer parameters for stationary contour).
                const coord_t ic_bead_width_0 = base_w;
                const coord_t ic_external     = il_adjacent;
                const coord_t ic_innermost    = il_gapped - boundary_shift;

                Polygons il_outline = Algorithms::ExPolygon::to_polygons(infill_contour);
                if (perim_to_il_overlap > 0)
                    il_outline = offset(il_outline, float(perim_to_il_overlap));

                Athena::WallToolPaths il_walls(
                    il_outline, ic_bead_width_0, il_internal, size_t(actual_shells), 0,
                    params.layer_height, params.config, unsigned(extruder_id),
                    ic_bead_width_0, perimeter_width, ic_external, il_internal, ic_innermost,
                    params.layer_id, 1.0, 10000);
                il_walls.generate();

                // Phase 2: alternating odd/even shell entities.
                const bool phase2_is_phase1 =
                    il_bead_width_0 == ic_bead_width_0 && il_external == ic_external && il_innermost == ic_innermost;
                if (infill_contour.size() <= 1) {
                    std::unique_ptr<Athena::WallToolPaths>          il_entity_walls;
                    const std::vector<Athena::VariableWidthLines>  *il_paths_ptr = nullptr;
                    if (phase2_is_phase1) {
                        il_paths_ptr = &il_walls.getToolPaths();
                    } else {
                        il_entity_walls = std::make_unique<Athena::WallToolPaths>(
                            il_outline, il_bead_width_0, il_internal, size_t(actual_shells), 0,
                            params.layer_height, params.config, unsigned(extruder_id),
                            il_bead_width_0, perimeter_width, il_external, il_internal, il_innermost,
                            params.layer_id, 1.0, 10000);
                        il_paths_ptr = &il_entity_walls->generate();
                    }
                    ExPolyIL ep_il;
                    collect_shells(ep_il.entities, *il_paths_ptr, actual_shells);
                    if (!ep_il.entities.empty())
                        any_il_generated = true;
                    per_expoly_il.push_back(std::move(ep_il));
                } else {
                    for (const ExPolygon &expoly : infill_contour) {
                        Polygons ep_outline = Algorithms::ExPolygon::to_polygons(expoly);
                        if (ep_outline.empty())
                            continue;
                        if (perim_to_il_overlap > 0)
                            ep_outline = offset(ep_outline, float(perim_to_il_overlap));

                        Athena::WallToolPaths ep_walls(
                            ep_outline, il_bead_width_0, il_internal, size_t(actual_shells), 0,
                            params.layer_height, params.config, unsigned(extruder_id),
                            il_bead_width_0, perimeter_width, il_external, il_internal, il_innermost,
                            params.layer_id, 1.0, 10000);
                        const auto &ep_paths = ep_walls.generate();
                        ExPolyIL    ep_il;
                        ep_il.expoly = expoly;
                        collect_shells(ep_il.entities, ep_paths, actual_shells);
                        if (!ep_il.entities.empty())
                            any_il_generated = true;
                        per_expoly_il.push_back(std::move(ep_il));
                    }
                }

                ExPolygons il_pattern_cover;
                ExPolygons il_wall_lanes;
                if (!il_emitted_cl.empty())
                    il_pattern_cover = offset_ex(
                        union_ex(offset(il_emitted_cl, float(il_internal), ClipperLib::jtSquare, 0., ClipperLib::etOpenRound)),
                        -float(il_internal) / 2.f);

                if (!il_flow_through.empty()) {
                    ExPolygons flow_uncovered =
                        il_pattern_cover.empty() ? il_flow_through : diff_ex(il_flow_through, il_pattern_cover);
                    if (!flow_uncovered.empty()) {
                        const double dust_area = double(perimeter_width) * double(perimeter_width);
                        const float  touch_eps = float(SCALED_EPSILON) * 10.f;
                        ExPolygons   folded;
                        for (ExPolygon &e : flow_uncovered) {
                            if (std::abs(Algorithms::ExPolygon::area(e)) < dust_area)
                                continue;
                            const ExPolygons grown = offset_ex(ExPolygons{e}, touch_eps);
                            const bool fill_adjacent =
                                !il_suppressed_core.empty() && !intersection_ex(grown, il_suppressed_core).empty();
                            const bool pattern_adjacent =
                                !il_pattern_cover.empty() && !intersection_ex(grown, il_pattern_cover).empty();
                            const bool wall_lane =
                                !diff_ex(grown, il_reduced_inner).empty() &&
                                !offset_ex(ExPolygons{e}, -float(perimeter_width) / 2.f).empty();
                            if (wall_lane) {
                                il_wall_lanes.push_back(std::move(e));
                                continue;
                            }
                            if (!fill_adjacent && pattern_adjacent)
                                continue;
                            folded.push_back(std::move(e));
                        }
                        if (!folded.empty()) {
                            append(il_suppressed_core, std::move(folded));
                            il_suppressed_core = union_ex(il_suppressed_core);
                        }
                    }
                }

                if (!il_wall_lanes.empty()) {
                    il_wall_lanes = union_ex(il_wall_lanes);
                    Athena::WallToolPaths lane_walls(
                        Algorithms::ExPolygon::to_polygons(il_wall_lanes), perimeter_spacing, perimeter_spacing,
                        size_t(5), 0, params.layer_height, params.config, unsigned(extruder_id),
                        perimeter_width, perimeter_width, 0, perimeter_spacing, 0,
                        params.layer_id, min_bead_width_factor, tw_snap, max_perimeter_width);
                    Athena::Perimeters lane_paths = lane_walls.getToolPaths();
                    ExPolyIL           lane_il;
                    for (Athena::VariableWidthLines &lvl : lane_paths)
                        for (Athena::ExtrusionLine &ln : lvl) {
                            if (ln.junctions.size() < 2)
                                continue;
                            ThickPolyline      tp = Athena::to_thick_polyline(ln);
                            ExtrusionMultiPath mp = thick_polyline_to_multi_path(
                                tp, ExtrusionRole::InterlockingPerimeter, params.perimeter_flow,
                                scaled<float>(0.05), float(SCALED_EPSILON));
                            if (mp.empty())
                                continue;
                            if (track_emitted) {
                                Polyline cl;
                                cl.points.reserve(ln.junctions.size());
                                for (const Athena::ExtrusionJunction &j : ln.junctions)
                                    cl.points.push_back(j.p);
                                il_emitted_cl.push_back(std::move(cl));
                            }
                            lane_il.entities.append(mp);
                        }
                    if (!lane_il.entities.empty()) {
                        any_il_generated = true;
                        per_expoly_il.push_back(std::move(lane_il));
                    }
                }

                // Interleave interlocking shells per feature group right after each feature's perimeters.
                if (any_il_generated && !out_loops.entities.empty()) {
                    auto get_fid = [](const ExtrusionEntity *ee) -> uint16_t {
                        if (auto *loop = dynamic_cast<const ExtrusionLoop *>(ee))
                            if (!loop->paths.empty() && loop->paths.front().attributes().feature_id)
                                return *loop->paths.front().attributes().feature_id;
                        if (auto *path = dynamic_cast<const ExtrusionPath *>(ee))
                            if (path->attributes().feature_id)
                                return *path->attributes().feature_id;
                        if (auto *mp = dynamic_cast<const ExtrusionMultiPath *>(ee))
                            if (!mp->paths.empty() && mp->paths.front().attributes().feature_id)
                                return *mp->paths.front().attributes().feature_id;
                        return uint16_t(0);
                    };

                    auto get_inset = [](const ExtrusionEntity *ent) -> uint16_t {
                        if (auto *lp = dynamic_cast<const ExtrusionLoop *>(ent))
                            return lp->paths.empty() ? uint16_t(0)
                                                     : lp->paths.front().attributes().perimeter_index.value_or(0);
                        if (auto *pp = dynamic_cast<const ExtrusionPath *>(ent))
                            return pp->attributes().perimeter_index.value_or(0);
                        return uint16_t(0);
                    };

                    if (auto *cur_coll = dynamic_cast<ExtrusionEntityCollection *>(out_loops.entities[current_coll_idx])) {
                        std::vector<ExtrusionEntity *> keep;
                        for (ExtrusionEntity *e : cur_coll->entities) {
                            if (e->role() == ExtrusionRole::InterlockingPerimeter) {
                                ExPolyIL ep_il;
                                ep_il.entities.append(*e);
                                per_expoly_il.push_back(std::move(ep_il));
                                delete e;
                            } else {
                                keep.push_back(e);
                            }
                        }
                        cur_coll->entities = std::move(keep);
                    }

                    struct PerimRef
                    {
                        Points   sample_pts;
                        uint16_t fid;
                    };
                    std::vector<PerimRef> all_perim_refs;
                    if (auto *cur_coll = dynamic_cast<ExtrusionEntityCollection *>(out_loops.entities[current_coll_idx])) {
                        for (ExtrusionEntity *e : cur_coll->entities) {
                            Points pts;
                            e->collect_points(pts);
                            all_perim_refs.push_back({std::move(pts), get_fid(e)});
                        }
                    }

                    if (all_perim_refs.empty()) {
                        if (auto *cur_coll = dynamic_cast<ExtrusionEntityCollection *>(out_loops.entities[current_coll_idx])) {
                            for (auto &ep_il : per_expoly_il)
                                for (ExtrusionEntity *ent : ep_il.entities.entities)
                                    cur_coll->append(*ent);
                        }
                    } else {
                        struct ILAssignment
                        {
                            ExtrusionEntity *entity;
                            uint16_t         fid;
                            uint16_t         inset;
                        };
                        std::vector<ILAssignment> il_assignments;
                        for (auto &ep_il : per_expoly_il) {
                            for (ExtrusionEntity *ent : ep_il.entities.entities) {
                                Points il_pts;
                                ent->collect_points(il_pts);
                                double   best_dist = std::numeric_limits<double>::max();
                                uint16_t best_fid  = 0;
                                for (const auto &pr : all_perim_refs) {
                                    for (const Point &ip : il_pts)
                                        for (const Point &pp : pr.sample_pts) {
                                            const double d = (ip - pp).cast<double>().squaredNorm();
                                            if (d < best_dist) {
                                                best_dist = d;
                                                best_fid  = pr.fid;
                                            }
                                        }
                                }
                                il_assignments.push_back({ent, best_fid, get_inset(ent)});
                            }
                        }

                        if (auto *coll = dynamic_cast<ExtrusionEntityCollection *>(out_loops.entities[current_coll_idx]);
                            coll && !coll->entities.empty()) {
                            std::vector<ExtrusionEntity *> real_perims;
                            std::vector<uint16_t>          perim_fids;
                            for (ExtrusionEntity *e : coll->entities) {
                                if (e->role() != ExtrusionRole::InterlockingPerimeter) {
                                    real_perims.push_back(e);
                                    perim_fids.push_back(get_fid(e));
                                }
                            }

                            std::vector<uint16_t> feature_order;
                            for (uint16_t fid : perim_fids) {
                                if (std::find(feature_order.begin(), feature_order.end(), fid) == feature_order.end())
                                    feature_order.push_back(fid);
                            }

                            std::vector<ExtrusionEntity *> ordered;
                            for (uint16_t fid : feature_order) {
                                for (size_t i = 0; i < real_perims.size(); ++i)
                                    if (perim_fids[i] == fid)
                                        ordered.push_back(real_perims[i]->clone());

                                std::map<uint16_t, std::vector<ExtrusionEntity *>> il_by_inset;
                                for (const auto &asgn : il_assignments)
                                    if (asgn.fid == fid)
                                        il_by_inset[asgn.inset].push_back(asgn.entity->clone());

                                Point start = ordered.empty() ? Point::Zero() : ordered.back()->last_point();
                                for (auto &[inset, il_ptrs] : il_by_inset) {
                                    chain_and_reorder_extrusion_entities(il_ptrs, &start);
                                    for (auto *e : il_ptrs) {
                                        ordered.push_back(e);
                                        start = e->last_point();
                                    }
                                }
                            }

                            coll->clear();
                            coll->entities = std::move(ordered);
                        }
                    }
                }

                // Update infill_contour from unified Athena inner contour + geometric corner fallback.
                const Polygons &il_inner = il_walls.getInnerContour();
                {
                    coord_t total_depth = ic_bead_width_0 / 2;
                    if (actual_shells >= 2)
                        total_depth += ic_external;
                    if (actual_shells >= 3)
                        total_depth += il_internal * (actual_shells - 3) + ic_innermost;
                    total_depth += perimeter_width / 2;

                    Polygons     geometric_inner = offset(Algorithms::ExPolygon::to_polygons(infill_contour), -float(total_depth));
                    const double min_area        = double(perimeter_width) * double(perimeter_width) * 4.0;
                    geometric_inner.erase(
                        std::remove_if(geometric_inner.begin(), geometric_inner.end(),
                                       [min_area](const Polygon &p) { return std::abs(Algorithms::Polygon::area(p)) < min_area; }),
                        geometric_inner.end());

                    if (!geometric_inner.empty()) {
                        const ExPolygons expanded_inner =
                            il_inner.empty() ? ExPolygons() : offset_ex(union_ex(il_inner), float(perimeter_width * 2));
                        const ExPolygons geo_all = union_ex(geometric_inner);
                        ExPolygons       geo_kept;
                        for (const ExPolygon &piece : geo_all) {
                            const double piece_area = std::abs(Algorithms::ExPolygon::area(piece));
                            ExPolygons   covered =
                                expanded_inner.empty() ? ExPolygons() : intersection_ex(ExPolygons{piece}, expanded_inner);
                            double covered_area = 0.0;
                            for (const ExPolygon &c : covered)
                                covered_area += std::abs(Algorithms::ExPolygon::area(c));
                            append(geo_kept, std::move(covered));
                            if (covered_area >= 0.5 * piece_area)
                                continue;
                            if (offset_ex(ExPolygons{piece}, -float(perimeter_width) / 2.f).empty())
                                continue;
                            geo_kept.push_back(piece);
                        }
                        geometric_inner = Algorithms::ExPolygon::to_polygons(geo_kept);
                    }

                    Polygons combined_inner;
                    append(combined_inner, il_inner);
                    append(combined_inner, geometric_inner);

                    ExPolygons new_inner = intersection_ex(union_ex(combined_inner), il_regions);
                    if (il_have_region)
                        append(new_inner, il_suppressed_core);
                    else
                        append(new_inner, non_il_opened);
                    infill_contour = union_ex(new_inner);

                    if (il_have_region) {
                        infill_contour = offset_ex(offset_ex(infill_contour, float(perimeter_width)), -float(perimeter_width));
                        if (!il_reduced_inner.empty())
                            infill_contour = intersection_ex(infill_contour, union_ex(il_reduced_inner));
                        if (!il_wall_footprint.empty())
                            infill_contour = diff_ex(infill_contour, il_wall_footprint);
                        if (!il_emitted_cl.empty())
                            infill_contour = diff_ex(
                                infill_contour,
                                union_ex(offset(il_emitted_cl, float(perimeter_width) / 2.f,
                                                ClipperLib::jtSquare, 0., ClipperLib::etOpenRound)));
                        if (!il_regions.empty()) {
                            ExPolygons il_covered = infill_contour;
                            append(il_covered, il_pattern_cover);
                            ExPolygons il_uncovered = diff_ex(il_regions, union_ex(il_covered));
                            if (!il_uncovered.empty()) {
                                const double il_dust   = double(perimeter_width) * double(perimeter_width);
                                const float  touch_eps = float(SCALED_EPSILON) * 10.f;
                                ExPolygons   il_fold;
                                for (ExPolygon &e : il_uncovered) {
                                    if (std::abs(Algorithms::ExPolygon::area(e)) < il_dust)
                                        continue;
                                    const ExPolygons grown = offset_ex(ExPolygons{e}, touch_eps);
                                    const bool fill_adjacent =
                                        !infill_contour.empty() && !intersection_ex(grown, infill_contour).empty();
                                    const bool pattern_adjacent =
                                        !il_pattern_cover.empty() && !intersection_ex(grown, il_pattern_cover).empty();
                                    const bool wall_pocket =
                                        !diff_ex(grown, il_reduced_inner).empty() &&
                                        !offset_ex(ExPolygons{e}, -float(perimeter_width) / 2.f).empty();
                                    if (!fill_adjacent && pattern_adjacent && !wall_pocket)
                                        continue;
                                    il_fold.push_back(std::move(e));
                                }
                                if (!il_fold.empty()) {
                                    append(infill_contour, std::move(il_fold));
                                    infill_contour = union_ex(infill_contour);
                                }
                            }
                        }
                    }
                    infill_contour = Algorithms::ExPolygon::simplify(infill_contour, params.scaled_resolution);
                }
            }
        }
    }
skip_interlocking:
    // ===================== END INTERLOCKING =====================

    coord_t inset =
        (loop_number < 0) ? 0 :
        (loop_number == 0) ? ext_perimeter_spacing : perimeter_spacing;

    inset = coord_t(scale_(params.config.get<std::vector<Domain::FloatOrPercentage>>("infill_overlap").at(extruder_id).get_abs_value(unscale<double>(inset))));
    Polygons pp;
    for (ExPolygon &ex : infill_contour) {
        Slic3r::append(pp, Algorithms::ExPolygon::simplify_to_polygons(ex, params.scaled_resolution));
    }
    pp = intersection(pp, Algorithms::ExPolygon::to_polygons(infill_contour));

    const auto min_perimeter_infill_spacing = coord_t(solid_infill_spacing * (1. - INSET_OVERLAP_TOLERANCE));
    ExPolygons infill_areas =
        offset2_ex(
            union_ex(pp),
            float(-min_perimeter_infill_spacing / 2.),
            float(inset + min_perimeter_infill_spacing / 2.));

    if (lower_slices != nullptr
        && params.config.get<std::vector<bool>>("overhangs").at(extruder_id)
        && params.config.get<std::vector<bool>>("extra_perimeters_on_overhangs").at(extruder_id)
        && configured_perims > 0
        && params.layer_id > params.config.get<int>("raft_layers"))
    {
        auto [extra_perimeters, filled_area] = generate_extra_perimeters_over_overhangs(
            infill_areas,
            lower_slices_polygons_cache,
            loop_number + 1,
            params.overhang_flow,
            params.scaled_resolution,
            params.config
        );
        if (!extra_perimeters.empty()) {
            ExtrusionEntityCollection &this_islands_perimeters = static_cast<ExtrusionEntityCollection&>(*out_loops.entities.back());
            ExtrusionEntitiesPtr       old_entities;
            old_entities.swap(this_islands_perimeters.entities);
            for (ExtrusionPaths &paths : extra_perimeters)
                this_islands_perimeters.append(std::move(paths));
            append(this_islands_perimeters.entities, old_entities);
            infill_areas = diff_ex(infill_areas, filled_area);
        }
    }

    append(out_fill_expolygons, std::move(infill_areas));
}

void PerimeterGenerator::process_classic(
    // Inputs:
    const Parameters           &params,
    const Surface              &surface,
    const ExPolygons           *lower_slices,
    const ExPolygons           *upper_slices,
    // Cache:
    Polygons                   &lower_slices_polygons_cache,
    // Output:
    // Loops with the external thin walls
    ExtrusionEntityCollection  &out_loops,
    // Gaps without the thin walls
    ExtrusionEntityCollection  &out_gap_fill,
    // Infills without the gap fills
    ExPolygons                 &out_fill_expolygons)
{
    // other perimeters
    coord_t perimeter_width         = params.perimeter_flow.scaled_width();
    coord_t perimeter_spacing       = params.perimeter_flow.scaled_spacing();
    // external perimeters
    coord_t ext_perimeter_width     = params.ext_perimeter_flow.scaled_width();
    coord_t ext_perimeter_spacing   = params.ext_perimeter_flow.scaled_spacing();
    coord_t ext_perimeter_spacing2  = scaled<coord_t>(0.5f * (params.ext_perimeter_flow.spacing() + params.perimeter_flow.spacing()));
    // solid infill
    coord_t solid_infill_spacing    = params.solid_infill_flow.scaled_spacing();
    
    // Calculate the minimum required spacing between two adjacent traces.
    // This should be equal to the nominal flow spacing but we experiment
    // with some tolerance in order to avoid triggering medial axis when
    // some squishing might work. Loops are still spaced by the entire
    // flow spacing; this only applies to collapsing parts.
    // For ext_min_spacing we use the ext_perimeter_spacing calculated for two adjacent
    // external loops (which is the correct way) instead of using ext_perimeter_spacing2
    // which is the spacing between external and internal, which is not correct
    // and would make the collapsing (thus the details resolution) dependent on 
    // internal flow which is unrelated.
    coord_t min_spacing         = coord_t(perimeter_spacing      * (1 - INSET_OVERLAP_TOLERANCE));
    coord_t ext_min_spacing     = coord_t(ext_perimeter_spacing  * (1 - INSET_OVERLAP_TOLERANCE));

    const int extruder_id{params.config.get<int>("perimeter_extruder")-1};
    ASSERT(extruder_id >= 0);

    bool has_gap_fill = params.config.get<std::vector<bool>>("gap_fill_enabled").at(extruder_id)
        && params.config.get<std::vector<double>>("gap_fill_speed").at(extruder_id) > 0;

    // prepare grown lower layer slices for overhang detection
    if (params.config.get<std::vector<bool>>("overhangs").at(extruder_id) && lower_slices != nullptr && lower_slices_polygons_cache.empty()) {
        // We consider overhang any part where the entire nozzle diameter is not supported by the
        // lower layer, so we take lower slices and offset them by half the nozzle diameter used 
        // in the current layer
        double nozzle_diameter = Biz::Slicing::get_nozzle_diameter(params.config.hw_config(), extruder_id);
        lower_slices_polygons_cache = offset(*lower_slices, float(scale_(+nozzle_diameter/2)));
    }

    // we need to process each island separately because we might have different
    // extra perimeters for each one
    // detect how many perimeters must be generated for this island
    int        loop_number = params.config.get<std::vector<int>>("perimeters").at(extruder_id) + surface.extra_perimeters - 1;  // 0-indexed loops

    // Set the topmost layer to be one perimeter.
    if (loop_number > 0 && ((params.config.get<std::vector<Domain::TopOnePerimeterType>>("top_one_perimeter_type").at(extruder_id) != Domain::TopOnePerimeterType::None && upper_slices == nullptr) || (params.config.get<std::vector<bool>>("only_one_perimeter_first_layer").at(extruder_id) && params.layer_id == 0)))
        loop_number = 0;

    ExPolygons last = union_ex(Algorithms::ExPolygon::simplify_to_polygons(surface.expolygon, params.scaled_resolution));
    ExPolygons gaps;
    ExPolygons top_fills;
    ExPolygons fill_clip;
    if (loop_number >= 0) {
        // In case no perimeters are to be generated, loop_number will equal to -1.
        std::vector<PerimeterGeneratorLoops> contours(loop_number+1);    // depth => loops
        std::vector<PerimeterGeneratorLoops> holes(loop_number+1);       // depth => loops
        ThickPolylines thin_walls;
        // we loop one time more than needed in order to find gaps after the last perimeter was applied
        for (int i = 0;; ++ i) {  // outer loop is 0
            // Calculate next onion shell of perimeters.
            ExPolygons offsets;
            if (i == 0) {
                // the minimum thickness of a single loop is:
                // ext_width/2 + ext_spacing/2 + spacing/2 + width/2
                offsets = params.config.get<bool>("thin_walls") ?
                    offset2_ex(
                        last,
                        - float(ext_perimeter_width / 2. + ext_min_spacing / 2. - 1),
                        + float(ext_min_spacing / 2. - 1)) :
                    offset_ex(last, - float(ext_perimeter_width / 2.));
                // look for thin walls
                if (params.config.get<bool>("thin_walls")) {
                    // the following offset2 ensures almost nothing in @thin_walls is narrower than $min_width
                    // (actually, something larger than that still may exist due to mitering or other causes)
                    coord_t min_width = coord_t(scale_(params.ext_perimeter_flow.nozzle_diameter() / 3));
                    ExPolygons expp = opening_ex(
                        // medial axis requires non-overlapping geometry
                        diff_ex(last, offset(offsets, float(ext_perimeter_width / 2.) + ClipperSafetyOffset)),
                        float(min_width / 2.));
                    // the maximum thickness of our thin wall area is equal to the minimum thickness of a single loop
                    for (ExPolygon &ex : expp)
                        Slic3r::medial_axis(ex, min_width, ext_perimeter_width + ext_perimeter_spacing2, &thin_walls);
                }
                if (params.spiral_vase && offsets.size() > 1) {
                	// Remove all but the largest area polygon.
                	keep_largest_contour_only(offsets);
                }
            } else {
                //FIXME Is this offset correct if the line width of the inner perimeters differs
                // from the line width of the infill?
                coord_t distance = (i == 1) ? ext_perimeter_spacing2 : perimeter_spacing;
                offsets = params.config.get<bool>("thin_walls") ?
                    // This path will ensure, that the perimeters do not overfill, as in 
                    // prusa3d/Slic3r GH #32, but with the cost of rounding the perimeters
                    // excessively, creating gaps, which then need to be filled in by the not very 
                    // reliable gap fill algorithm.
                    // Also the offset2(perimeter, -x, x) may sometimes lead to a perimeter, which is larger than
                    // the original.
                    offset2_ex(last,
                            - float(distance + min_spacing / 2. - 1.),
                            float(min_spacing / 2. - 1.)) :
                    // If "detect thin walls" is not enabled, this paths will be entered, which 
                    // leads to overflows, as in prusa3d/Slic3r GH #32
                    offset_ex(last, - float(distance));
                // look for gaps
                if (has_gap_fill)
                    // not using safety offset here would "detect" very narrow gaps
                    // (but still long enough to escape the area threshold) that gap fill
                    // won't be able to fill but we'd still remove from infill area
                    append(gaps, diff_ex(
                        offset(last,    - float(0.5 * distance)),
                        offset(offsets,   float(0.5 * distance + 10))));  // safety offset
            }
            if (offsets.empty()) {
                // Store the number of loops actually generated.
                loop_number = i - 1;
                // No region left to be filled in.
                last.clear();
                break;
            } else if (i > loop_number) {
                // If i > loop_number, we were looking just for gaps.
                break;
            }
            {
                for (const ExPolygon &expolygon : offsets) {
	                // Outer contour may overlap with an inner contour,
	                // inner contour may overlap with another inner contour,
	                // outer contour may overlap with itself.
	                //FIXME evaluate the overlaps, annotate each point with an overlap depth,
                    // compensate for the depth of intersection.
                    contours[i].emplace_back(expolygon.contour, i, true);

                    if (! expolygon.holes.empty()) {
                        holes[i].reserve(holes[i].size() + expolygon.holes.size());
                        for (const Polygon &hole : expolygon.holes)
                            holes[i].emplace_back(hole, i, false);
                    }
                }
            }
            last = std::move(offsets);

            // Store surface for top infill if top_one_perimeter_type is set to TopSurfaces.
            if (i == 0 && i != loop_number && params.config.get<std::vector<Domain::TopOnePerimeterType>>("top_one_perimeter_type").at(extruder_id) == Domain::TopOnePerimeterType::TopSurfaces && upper_slices != nullptr) {
                // Split the polygons with top/not_top.

                // Get the offset from solid surface anchor.
                const double total_perimeter_spacing      = double(perimeter_spacing * (params.config.get<std::vector<int>>("perimeters").at(extruder_id) - 1));
                const double top_surface_offset_threshold = params.config.get<std::vector<int>>("perimeters").at(extruder_id) <= 1 ? 0. : 0.9 * total_perimeter_spacing;
                double       top_surface_offset           = params.config.get<std::vector<int>>("perimeters").at(extruder_id) == 0 ? 0. : 1.5 * double(ext_perimeter_width + total_perimeter_spacing);

                // If possible, try to not push the extra perimeters inside the sparse infill.
                if (top_surface_offset > top_surface_offset_threshold) {
                    top_surface_offset -= top_surface_offset_threshold;
                } else
                    top_surface_offset = 0.;

                // Don't take into account too thin areas.
                const float top_surface_min_width = std::max<float>(float(ext_perimeter_spacing) / 2.f + scaled<float>(0.00001), float(perimeter_width));

                // Current slices bounding box.
                BoundingBox current_perimeters_bbox = get_extents(last);
                current_perimeters_bbox = BB::inflated(current_perimeters_bbox, SCALED_EPSILON);

                ExPolygons current_slices_without_bridges;
                if (lower_slices != nullptr) {
                    const float      bridge_offset          = 1.5f * float(std::max<coord_t>(ext_perimeter_spacing, perimeter_width));
                    const Polygons   lower_slices_clipped   = ClipperUtils::clip_clipper_polygons_with_subject_bbox(*lower_slices, current_perimeters_bbox);
                    const ExPolygons current_slices_bridges = offset_ex(diff_ex(last, lower_slices_clipped, ApplySafetyOffset::Yes), bridge_offset);
                    current_slices_without_bridges = diff_ex(last, current_slices_bridges, ApplySafetyOffset::Yes);
                } else {
                    current_slices_without_bridges = last;
                }

                // Get top ExPolygons (including external perimeters) from current slices without bridges.
                const Polygons   upper_slices_clipped = expand(ClipperUtils::clip_clipper_polygons_with_subject_bbox(*upper_slices, current_perimeters_bbox), top_surface_min_width);
                const ExPolygons top_polygons         = diff_ex(current_slices_without_bridges, upper_slices_clipped, ApplySafetyOffset::Yes);

                if (!top_polygons.empty()) {
                    // Set the clip to a virtual second perimeter.
                    fill_clip = offset_ex(last, -float(ext_perimeter_spacing));

                    // Get the not-top ExPolygons (including bridges) from current slices and expanded real top ExPolygons (without bridges).
                    const ExPolygons not_top_polygons = diff_ex(last, offset_ex(top_polygons, float(top_surface_offset) + top_surface_min_width - (float(ext_perimeter_spacing) / 2.f)), ApplySafetyOffset::Yes);

                    // Get difference between top ExPolygons without bridges and the area defined by the virtual second perimeter.
                    const ExPolygons top_gap          = diff_ex(top_polygons, fill_clip);

                    // Get top infill surface ExPolygons (without bridges) using the difference between the area defined by the virtual second perimeter and non-top ExPolygons.
                    top_fills = diff_ex(fill_clip, not_top_polygons, ApplySafetyOffset::Yes);


                    // Set the clip to the external perimeter but go back inside by infill_extrusion_width/2 to ensure the extrusion won't go outside even with a 100% overlap.
                    fill_clip = offset_ex(
                        last,
                        float(
                            (double(ext_perimeter_spacing) / 2.)
                            - params.solid_infill_flow.width() / 2.
                        )
                    );
                    last      = intersection_ex(not_top_polygons, last);

                    if (has_gap_fill)
                        last = union_ex(last, top_gap);
                }
            }

            bool all_regions_no_fill{true};
            for (const PerimeterRegion& region : params.perimeter_regions) {
                const auto density{region.region->extruder_config_value<Domain::Percentage>(
                    "fill_density",
                    FlowRole::frInfill
                )};
                if (density != Domain::Percentage{0}) {
                    all_regions_no_fill = false;
                    break;
                }
            }

            if (i == loop_number && (! has_gap_fill || all_regions_no_fill)) {
            	// The last run of this loop is executed to collect gaps for gap fill.
            	// As the gap fill is either disabled or not 
            	break;
            }
        }

        // nest loops: holes first
        for (int d = 0; d <= loop_number; ++ d) {
            PerimeterGeneratorLoops &holes_d = holes[d];
            // loop through all holes having depth == d
            for (int i = 0; i < (int)holes_d.size(); ++ i) {
                const PerimeterGeneratorLoop &loop = holes_d[i];
                // find the hole loop that contains this one, if any
                for (int t = d + 1; t <= loop_number; ++ t) {
                    for (int j = 0; j < (int)holes[t].size(); ++ j) {
                        PerimeterGeneratorLoop &candidate_parent = holes[t][j];
                        if (Algorithms::Polygon::contains(candidate_parent.polygon, loop.polygon.first_point())) {
                            candidate_parent.children.push_back(loop);
                            holes_d.erase(holes_d.begin() + i);
                            -- i;
                            goto NEXT_LOOP;
                        }
                    }
                }
                // if no hole contains this hole, find the contour loop that contains it
                for (int t = loop_number; t >= 0; -- t) {
                    for (int j = 0; j < (int)contours[t].size(); ++ j) {
                        PerimeterGeneratorLoop &candidate_parent = contours[t][j];
                        if (Algorithms::Polygon::contains(candidate_parent.polygon, loop.polygon.first_point())) {
                            candidate_parent.children.push_back(loop);
                            holes_d.erase(holes_d.begin() + i);
                            -- i;
                            goto NEXT_LOOP;
                        }
                    }
                }
                NEXT_LOOP: ;
            }
        }
        // nest contour loops
        for (int d = loop_number; d >= 1; -- d) {
            PerimeterGeneratorLoops &contours_d = contours[d];
            // loop through all contours having depth == d
            for (int i = 0; i < (int)contours_d.size(); ++ i) {
                const PerimeterGeneratorLoop &loop = contours_d[i];
                // find the contour loop that contains it
                for (int t = d - 1; t >= 0; -- t) {
                    for (size_t j = 0; j < contours[t].size(); ++ j) {
                        PerimeterGeneratorLoop &candidate_parent = contours[t][j];
                        if (Algorithms::Polygon::contains(candidate_parent.polygon, loop.polygon.first_point())) {
                            candidate_parent.children.push_back(loop);
                            contours_d.erase(contours_d.begin() + i);
                            -- i;
                            goto NEXT_CONTOUR;
                        }
                    }
                }
                NEXT_CONTOUR: ;
            }
        }
        // at this point, all loops should be in contours[0]
        ExtrusionEntityCollection entities = traverse_loops_classic(params, lower_slices_polygons_cache, contours.front(), thin_walls);
        // if brim will be printed, reverse the order of perimeters so that
        // we continue inwards after having finished the brim
        // TODO: add test for perimeter order
        if (params.config.get<std::vector<bool>>("external_perimeters_first").at(extruder_id) ||
            (params.layer_id == 0 && params.config.get<double>("brim_width") > 0))
            entities.reverse();
        // append perimeters for this slice as a collection
        if (! entities.empty())
            out_loops.append(entities);
    } // for each loop of an island

    // fill gaps
    if (! gaps.empty()) {
        // collapse 
        double min = 0.2 * perimeter_width * (1 - INSET_OVERLAP_TOLERANCE);
        double max = 2. * perimeter_spacing;
        ExPolygons gaps_ex = diff_ex(
            //FIXME offset2 would be enough and cheaper.
            opening_ex(gaps, float(min / 2.)),
            offset2_ex(gaps, - float(max / 2.), float(max / 2. + ClipperSafetyOffset)));
        ThickPolylines polylines;
        for (const ExPolygon &ex : gaps_ex)
            Slic3r::medial_axis(ex, min, max, &polylines);
        if (! polylines.empty()) {
			ExtrusionEntityCollection gap_fill;
			variable_width_classic(polylines, ExtrusionRole::GapFill, params.solid_infill_flow, std::nullopt, gap_fill.entities);
            /*  Make sure we don't infill narrow parts that are already gap-filled
                (we only consider this surface's gaps to reduce the diff() complexity).
                Growing actual extrusions ensures that gaps not filled by medial axis
                are not subtracted from fill surfaces (they might be too short gaps
                that medial axis skips but infill might join with other infill regions
                and use zigzag).  */
            //FIXME Vojtech: This grows by a rounded extrusion width, not by line spacing,
            // therefore it may cover the area, but no the volume.
            last = diff_ex(last, gap_fill.polygons_covered_by_width(10.f));
			out_gap_fill.append(std::move(gap_fill.entities));
		}
    }

    // create one more offset to be used as boundary for fill
    // we offset by half the perimeter spacing (to get to the actual infill boundary)
    // and then we offset back and forth by half the infill spacing to only consider the
    // non-collapsing regions
    coord_t inset = 
        (loop_number < 0) ? 0 :
        (loop_number == 0) ?
            // one loop
            ext_perimeter_spacing / 2 :
            // two or more loops?
            perimeter_spacing / 2;

    // Only apply infill overlap if we actually have one perimeter.
    const coord_t infill_perimeter_overlap = (inset > 0) ?
        coord_t(params.config.get<std::vector<Domain::FloatOrPercentage>>("infill_overlap")
                    .at(extruder_id)
                    .get_abs_value(double(inset + solid_infill_spacing / 2.))) :
        0;
    inset -= infill_perimeter_overlap;

    // simplify infill contours according to resolution
    Polygons pp;
    for (ExPolygon &ex : last) {
        Slic3r::append(pp, Algorithms::ExPolygon::simplify_to_polygons(ex, params.scaled_resolution));
    }
    // collapse too narrow infill areas
    coord_t min_perimeter_infill_spacing = coord_t(solid_infill_spacing * (1. - INSET_OVERLAP_TOLERANCE));
    // append infill areas to fill_surfaces
    ExPolygons infill_areas =
        offset2_ex(
            union_ex(pp),
            float(- inset - min_perimeter_infill_spacing / 2.),
            float(min_perimeter_infill_spacing / 2.));

    // Apply single perimeter feature.
    if (!top_fills.empty()) {
        const ExPolygons top_infill_areas = intersection_ex(fill_clip, offset_ex(top_fills, float(ext_perimeter_spacing) / 2.f));
        infill_areas = union_ex(infill_areas, offset_ex(top_infill_areas, float(infill_perimeter_overlap)));
    }

    if (lower_slices != nullptr
        && params.config.get<std::vector<bool>>("overhangs").at(extruder_id)
        && params.config.get<std::vector<bool>>("extra_perimeters_on_overhangs").at(extruder_id)
        && params.config.get<std::vector<int>>("perimeters").at(extruder_id) > 0
        && params.layer_id > params.config.get<int>("raft_layers"))
    {
        // Generate extra perimeters on overhang areas, and cut them to these parts only, to save print time and material
        auto [extra_perimeters, filled_area] = generate_extra_perimeters_over_overhangs(infill_areas,
                                                                                        lower_slices_polygons_cache,
                                                                                        loop_number + 1,
                                                                                        params.overhang_flow, params.scaled_resolution,
                                                                                        params.config);
        if (!extra_perimeters.empty()) {
            ExtrusionEntityCollection &this_islands_perimeters = static_cast<ExtrusionEntityCollection&>(*out_loops.entities.back());
            ExtrusionEntitiesPtr       old_entities;
            old_entities.swap(this_islands_perimeters.entities);
            for (ExtrusionPaths &paths : extra_perimeters) 
                this_islands_perimeters.append(std::move(paths));
            append(this_islands_perimeters.entities, old_entities);
            infill_areas = diff_ex(infill_areas, filled_area);
        }
    }

    append(out_fill_expolygons, std::move(infill_areas));
}

PerimeterRegion::PerimeterRegion(const LayerRegion &layer_region) : region(&layer_region.region())
{
    this->expolygons = to_expolygons(layer_region.slices().surfaces);
    this->bbox       = get_extents(this->expolygons);
}

bool PerimeterRegion::has_compatible_perimeter_regions(const PrintRegionConfigView &config, const PrintRegionConfigView &other_config)
{
    return config.get<Domain::FuzzySkinType>("fuzzy_skin") == other_config.get<Domain::FuzzySkinType>("fuzzy_skin") &&
           config.get<double>("fuzzy_skin_thickness")  == other_config.get<double>("fuzzy_skin_thickness") &&
           config.get<double>("fuzzy_skin_point_dist") == other_config.get<double>("fuzzy_skin_point_dist");
}

void PerimeterRegion::merge_compatible_perimeter_regions(PerimeterRegions &perimeter_regions)
{
    if (perimeter_regions.size() <= 1) {
        return;
    }

    PerimeterRegions perimeter_regions_merged;
    for (auto it_curr_region = perimeter_regions.begin(); it_curr_region != perimeter_regions.end();) {
        PerimeterRegion current_merge  = *it_curr_region;
        auto            it_next_region = std::next(it_curr_region);
        for (; it_next_region != perimeter_regions.end() && has_compatible_perimeter_regions(it_next_region->region->config(), it_curr_region->region->config()); ++it_next_region) {
            Slic3r::append(current_merge.expolygons, std::move(it_next_region->expolygons));
            current_merge.bbox = BB::merge(current_merge.bbox, it_next_region->bbox);
        }

        if (std::distance(it_curr_region, it_next_region) > 1) {
            current_merge.expolygons = union_ex(current_merge.expolygons);
        }

        perimeter_regions_merged.emplace_back(std::move(current_merge));
        it_curr_region = it_next_region;
    }

    perimeter_regions = perimeter_regions_merged;
}

}
