///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2020 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_UTILS_EXTRUSION_LINE_HPP
#define SLIC3R_ATHENA_UTILS_EXTRUSION_LINE_HPP

#include <clipper/clipper_z.hpp>
#include <algorithm>
#include <cassert>
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "libslic3r/Athena/utils/ExtrusionJunction.hpp"
#include "libslic3r/ExtrusionEntity.hpp"
#include "libslic3r/ExtrusionRole.hpp"
#include "libslic3r/Flow.hpp"
#include "libslic3r/Point.hpp"
#include "libslic3r/Polygon.hpp"
#include "libslic3r/Polyline.hpp"

namespace Slic3r {
struct ThickPolyline;
class Flow;
} // namespace Slic3r

namespace Slic3r::Athena {

struct ExtrusionLine
{
    size_t inset_idx;
    bool   is_odd;
    bool   is_closed;
    int    source_poly_id;

    size_t size() const { return junctions.size(); }
    bool   empty() const { return junctions.empty(); }

    std::vector<ExtrusionJunction> junctions;

    ExtrusionLine(size_t inset_idx, bool is_odd);
    ExtrusionLine(size_t inset_idx, bool is_odd, bool is_closed);
    ExtrusionLine() : inset_idx(size_t(-1)), is_odd(true), is_closed(false), source_poly_id(-1) {}
    ExtrusionLine(const ExtrusionLine &) = default;
    ExtrusionLine(ExtrusionLine &&)      = default;
    ExtrusionLine &operator=(ExtrusionLine &&)      = default;
    ExtrusionLine &operator=(const ExtrusionLine &) = default;

    std::vector<ExtrusionJunction>::const_iterator         begin() const { return junctions.begin(); }
    std::vector<ExtrusionJunction>::const_iterator         end() const { return junctions.end(); }
    std::vector<ExtrusionJunction>::const_reverse_iterator rbegin() const { return junctions.rbegin(); }
    std::vector<ExtrusionJunction>::const_reverse_iterator rend() const { return junctions.rend(); }
    std::vector<ExtrusionJunction>::const_reference        front() const { return junctions.front(); }
    std::vector<ExtrusionJunction>::const_reference        back() const { return junctions.back(); }
    const ExtrusionJunction &operator[](unsigned int index) const { return junctions[index]; }
    ExtrusionJunction       &operator[](unsigned int index) { return junctions[index]; }
    std::vector<ExtrusionJunction>::iterator  begin() { return junctions.begin(); }
    std::vector<ExtrusionJunction>::iterator  end() { return junctions.end(); }
    std::vector<ExtrusionJunction>::reference front() { return junctions.front(); }
    std::vector<ExtrusionJunction>::reference back() { return junctions.back(); }

    template<typename... Args>
    void emplace_back(Args &&...args)
    {
        junctions.emplace_back(std::forward<Args>(args)...);
    }
    void remove(unsigned int index) { junctions.erase(junctions.begin() + index); }
    void insert(size_t index, const ExtrusionJunction &p) { junctions.insert(junctions.begin() + index, p); }

    template<class iterator>
    std::vector<ExtrusionJunction>::iterator insert(std::vector<ExtrusionJunction>::const_iterator pos, iterator first, iterator last)
    {
        return junctions.insert(pos, first, last);
    }

    void clear() { junctions.clear(); }
    void reverse() { std::reverse(junctions.begin(), junctions.end()); }

    int64_t getLength() const;
    int64_t polylineLength() const { return getLength(); }

    Polygon toPolygon() const
    {
        Polygon ret;
        for (const ExtrusionJunction &j : junctions)
            ret.points.emplace_back(j.p);
        return ret;
    }

    void simplify(int64_t smallest_line_segment_squared,
                  int64_t allowed_error_distance_squared,
                  int64_t maximum_extrusion_area_deviation);

    static int64_t calculateExtrusionAreaDeviationError(ExtrusionJunction A, ExtrusionJunction B, ExtrusionJunction C);

    bool   is_contour() const;
    double area() const;
    bool   is_external_perimeter() const { return this->inset_idx == 0; }
};

static inline Slic3r::ThickPolyline to_thick_polyline(const Athena::ExtrusionLine &line_junctions)
{
    assert(line_junctions.size() >= 2);
    Slic3r::ThickPolyline out;
    out.points.emplace_back(line_junctions.front().p);
    out.width.emplace_back(line_junctions.front().w);
    out.points.emplace_back(line_junctions[1].p);
    out.width.emplace_back(line_junctions[1].w);

    auto it_prev = line_junctions.begin() + 1;
    for (auto it = line_junctions.begin() + 2; it != line_junctions.end(); ++it) {
        out.points.emplace_back(it->p);
        out.width.emplace_back(it_prev->w);
        out.width.emplace_back(it->w);
        it_prev = it;
    }
    return out;
}

static inline Slic3r::ThickPolyline to_thick_polyline(const ClipperLib_Z::Path &path)
{
    assert(path.size() >= 2);
    Slic3r::ThickPolyline out;
    out.points.emplace_back(path.front().x(), path.front().y());
    out.width.emplace_back(path.front().z());
    out.points.emplace_back(path[1].x(), path[1].y());
    out.width.emplace_back(path[1].z());

    auto it_prev = path.begin() + 1;
    for (auto it = path.begin() + 2; it != path.end(); ++it) {
        out.points.emplace_back(it->x(), it->y());
        out.width.emplace_back(it_prev->z());
        out.width.emplace_back(it->z());
        it_prev = it;
    }
    return out;
}

static inline Polygon to_polygon(const ExtrusionLine &line)
{
    Polygon out;
    assert(line.is_closed);
    assert(line.junctions.size() >= 3);
    assert(line.junctions.front().p == line.junctions.back().p);
    out.points.reserve(line.junctions.size() - 1);
    for (auto it = line.junctions.begin(); it != line.junctions.end() - 1; ++it)
        out.points.emplace_back(it->p);
    return out;
}

Points      to_points(const ExtrusionLine &extrusion_line);
BoundingBox get_extents(const ExtrusionLine &extrusion_line);

using VariableWidthLines = std::vector<ExtrusionLine>;
using Perimeter          = VariableWidthLines;
using Perimeters         = std::vector<Perimeter>;

void extrusion_paths_append(ExtrusionPaths           &dst,
                            const ClipperLib_Z::Paths &extrusion_paths,
                            ExtrusionRole             role,
                            const Flow               &flow,
                            uint32_t                  perimeter_index);

void extrusion_paths_append(ExtrusionPaths      &dst,
                            const ExtrusionLine &extrusion,
                            ExtrusionRole        role,
                            const Flow          &flow,
                            uint32_t             perimeter_index);

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_UTILS_EXTRUSION_LINE_HPP
