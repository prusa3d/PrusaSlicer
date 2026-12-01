///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#include "VaseWall.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace Slic3r::Athena::VaseWall {
namespace {

using Athena::ExtrusionJunction;
using Athena::ExtrusionLine;
using Junctions = std::vector<ExtrusionJunction>;

Vec2d to_vec(const Point &p)
{
    return Vec2d(double(p.x()), double(p.y()));
}

Vec2d unit(const Vec2d &v)
{
    const double n = v.norm();
    return n > 0. ? Vec2d(v.x() / n, v.y() / n) : Vec2d(0., 0.);
}

double cross(const Vec2d &a, const Vec2d &b)
{
    return a.x() * b.y() - a.y() * b.x();
}

Vec2d left_normal(const Vec2d &d)
{
    return Vec2d(-d.y(), d.x());
}

coord_t round_coord(double v)
{
    return coord_t(std::llround(v));
}

coord_t half_width(coord_t w)
{
    return round_coord(0.5 * double(w));
}

double polyline_length(const Junctions &pts)
{
    double length = 0.;
    for (size_t i = 0; i + 1 < pts.size(); ++i)
        length += (to_vec(pts[i + 1].p) - to_vec(pts[i].p)).norm();
    return length;
}

struct LoopPoint
{
    size_t segment  = 0;
    double t        = 0.;
    double distance = 0.;
    Vec2d  point    = Vec2d(0., 0.);
};

LoopPoint nearest_on_loop(const Junctions &loop, const Point &p)
{
    const Vec2d q = to_vec(p);
    LoopPoint   best;
    bool        found = false;
    for (size_t s = 0; s + 1 < loop.size(); ++s) {
        const Vec2d  a  = to_vec(loop[s].p);
        const Vec2d  ab = to_vec(loop[s + 1].p) - a;
        const double l2 = ab.squaredNorm();
        const double t  = l2 == 0. ? 0. : std::clamp((q - a).dot(ab) / l2, 0., 1.);
        const Vec2d  on = a + ab * t;
        const double d  = (on - q).norm();
        if (!found || d < best.distance) {
            best  = LoopPoint{s, t, d, on};
            found = true;
        }
    }
    return best;
}

std::vector<Vec2d> junction_normals(const Junctions &pts)
{
    const size_t       n = pts.size();
    std::vector<Vec2d> seg;
    seg.reserve(n - 1);
    for (size_t i = 0; i + 1 < n; ++i)
        seg.emplace_back(unit(to_vec(pts[i + 1].p) - to_vec(pts[i].p)));
    std::vector<Vec2d> normals;
    normals.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        Vec2d d;
        if (i == 0)
            d = seg.front();
        else if (i == n - 1)
            d = seg.back();
        else {
            d = unit(seg[i - 1] + seg[i]);
            if (d.norm() == 0.)
                d = seg[i - 1];
        }
        normals.emplace_back(left_normal(d));
    }
    return normals;
}

Junctions offset_pass(const Junctions          &fin,
                      const std::vector<Vec2d> &normals,
                      double                    sign,
                      size_t                    perimeter_index,
                      coord_t                   min_pass_width)
{
    Junctions pass;
    pass.reserve(fin.size());
    for (size_t i = 0; i < fin.size(); ++i) {
        const Vec2d q = to_vec(fin[i].p) + normals[i] * (sign * double(fin[i].w) / 4.);
        pass.emplace_back(Point(round_coord(q.x()), round_coord(q.y())),
                          std::max(half_width(fin[i].w), min_pass_width),
                          perimeter_index);
    }
    return pass;
}

Junctions excursion_for(const ExtrusionJunction &a,
                        const ExtrusionJunction &b,
                        const LoopPoint         &at,
                        const Junctions         &fin,
                        coord_t                  min_pass_width)
{
    const Vec2d              d_in          = unit(to_vec(b.p) - to_vec(a.p));
    const Vec2d              d_fin         = unit(to_vec(fin[1].p) - to_vec(fin[0].p));
    const Vec2d              d_in_reversed = -d_in;
    const double             side          = cross(d_fin, d_in_reversed) >= 0. ? 1. : -1.;
    const coord_t            w_loop        = round_coord(double(a.w) + double(b.w - a.w) * at.t);
    const std::vector<Vec2d> normals       = junction_normals(fin);
    const Junctions          out           = offset_pass(fin, normals, side, a.perimeter_index, min_pass_width);
    const Junctions          back          = offset_pass(fin, normals, -side, a.perimeter_index, min_pass_width);
    const Point              p(round_coord(at.point.x()), round_coord(at.point.y()));

    Junctions excursion;
    excursion.reserve(2 * fin.size() + 2);
    excursion.emplace_back(p, w_loop, a.perimeter_index);
    excursion.insert(excursion.end(), out.begin(), out.end());
    excursion.insert(excursion.end(), back.rbegin(), back.rend());
    excursion.emplace_back(p, w_loop, a.perimeter_index);
    return excursion;
}

int64_t twice_signed_area(const Point &o, const Point &a, const Point &b)
{
    const int64_t ax = int64_t(a.x()) - int64_t(o.x());
    const int64_t ay = int64_t(a.y()) - int64_t(o.y());
    const int64_t bx = int64_t(b.x()) - int64_t(o.x());
    const int64_t by = int64_t(b.y()) - int64_t(o.y());
    return ax * by - ay * bx;
}

bool proper_cross(const Point &p1, const Point &p2, const Point &p3, const Point &p4)
{
    const int64_t d1 = twice_signed_area(p3, p4, p1);
    const int64_t d2 = twice_signed_area(p3, p4, p2);
    const int64_t d3 = twice_signed_area(p1, p2, p3);
    const int64_t d4 = twice_signed_area(p1, p2, p4);
    return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0)) && d1 != 0 && d2 != 0 && d3 != 0 && d4 != 0;
}

bool excursion_crosses(const Junctions &excursion, const Junctions &loop, size_t s)
{
    for (size_t i = 0; i + 1 < excursion.size(); ++i) {
        const Point &e0 = excursion[i].p;
        const Point &e1 = excursion[i + 1].p;
        for (size_t j = 0; j + 1 < loop.size(); ++j)
            if (j != s && proper_cross(e0, e1, loop[j].p, loop[j + 1].p))
                return true;
        for (size_t j = i + 2; j + 1 < excursion.size(); ++j)
            if (proper_cross(e0, e1, excursion[j].p, excursion[j + 1].p))
                return true;
    }
    return false;
}

Junctions slot_loop(const Junctions &fin, coord_t min_pass_width)
{
    const std::vector<Vec2d> normals         = junction_normals(fin);
    const size_t             perimeter_index = fin.front().perimeter_index;
    Junctions                loop            = offset_pass(fin, normals, 1., perimeter_index, min_pass_width);
    const Junctions          back            = offset_pass(fin, normals, -1., perimeter_index, min_pass_width);
    loop.insert(loop.end(), back.rbegin(), back.rend());
    const ExtrusionJunction first = loop.front();
    loop.push_back(first);
    return loop;
}

FinReport fin_report(FinReport::Outcome outcome, const ExtrusionLine &fin, double gap)
{
    FinReport report;
    report.outcome   = outcome;
    report.length    = round_coord(polyline_length(fin.junctions));
    report.min_width = fin.junctions.front().w;
    report.max_width = fin.junctions.front().w;
    for (const ExtrusionJunction &j : fin.junctions) {
        report.min_width = std::min(report.min_width, j.w);
        report.max_width = std::max(report.max_width, j.w);
    }
    report.gap = round_coord(gap);
    report.odd = fin.is_odd;
    return report;
}

struct LineRef
{
    size_t inset;
    size_t line;
};

struct Attachment
{
    LoopPoint            at;
    ExtrusionJunction    a;
    ExtrusionJunction    b;
    Junctions            fin;
    const ExtrusionLine *line;
};

} // namespace

Report make_single_loop(Athena::Perimeters &perimeters, coord_t attach_tolerance, coord_t min_pass_width)
{
    Report report;

    std::vector<LineRef> loops;
    std::vector<LineRef> fins;
    for (size_t i = 0; i < perimeters.size(); ++i) {
        for (size_t j = 0; j < perimeters[i].size(); ++j) {
            const ExtrusionLine &el = perimeters[i][j];
            if (el.is_closed) {
                if (!el.junctions.empty())
                    loops.push_back({i, j});
            } else if (el.junctions.size() >= 2) {
                fins.push_back({i, j});
            }
        }
    }
    report.loops = loops.size();
    if (loops.size() >= 2 || fins.empty())
        return report;

    auto line_at = [&perimeters](const LineRef &ref) -> ExtrusionLine & {
        return perimeters[ref.inset][ref.line];
    };

    Junctions loop;
    LineRef   target{};
    if (loops.empty()) {
        size_t longest        = 0;
        double longest_length = -1.;
        for (size_t k = 0; k < fins.size(); ++k) {
            const double length = polyline_length(line_at(fins[k]).junctions);
            if (length > longest_length) {
                longest        = k;
                longest_length = length;
            }
        }
        target                   = fins[longest];
        const ExtrusionLine &fin = line_at(target);
        loop                     = slot_loop(fin.junctions, min_pass_width);
        report.fins.push_back(fin_report(FinReport::Outcome::Slot, fin, 0.));
        fins.erase(fins.begin() + std::ptrdiff_t(longest));
    } else {
        target = loops.front();
        loop   = line_at(target).junctions;
        if (loop.size() < 3) {
            report.degenerate_loop = true;
            return report;
        }
        if (loop.front().p != loop.back().p) {
            const ExtrusionJunction first = loop.front();
            loop.push_back(first);
        }
    }

    std::vector<Attachment> attachments;
    for (const LineRef &ref : fins) {
        const ExtrusionLine &fin       = line_at(ref);
        Junctions            junctions = fin.junctions;
        const LoopPoint      at_front  = nearest_on_loop(loop, junctions.front().p);
        const LoopPoint      at_back   = nearest_on_loop(loop, junctions.back().p);
        LoopPoint            at        = at_front;
        if (at_back.distance < at_front.distance) {
            std::reverse(junctions.begin(), junctions.end());
            at = at_back;
        }
        if (at.distance > double(attach_tolerance)) {
            report.fins.push_back(fin_report(FinReport::Outcome::DroppedFar, fin, at.distance));
            continue;
        }
        attachments.push_back(Attachment{at, loop[at.segment], loop[at.segment + 1], std::move(junctions), &fin});
    }

    std::stable_sort(attachments.begin(), attachments.end(), [](const Attachment &l, const Attachment &r) {
        return l.at.segment != r.at.segment ? l.at.segment > r.at.segment : l.at.t > r.at.t;
    });
    for (const Attachment &att : attachments) {
        const Junctions excursion = excursion_for(att.a, att.b, att.at, att.fin, min_pass_width);
        if (excursion_crosses(excursion, loop, att.at.segment)) {
            report.fins.push_back(fin_report(FinReport::Outcome::DroppedCrossing, *att.line, att.at.distance));
            continue;
        }
        loop.insert(loop.begin() + std::ptrdiff_t(att.at.segment + 1), excursion.begin(), excursion.end());
        report.fins.push_back(fin_report(FinReport::Outcome::Spliced, *att.line, att.at.distance));
    }

    ExtrusionLine &out = line_at(target);
    out.junctions      = std::move(loop);
    out.is_closed      = true;
    out.is_odd         = false;
    for (Athena::Perimeter &inset : perimeters) {
        inset.erase(std::remove_if(inset.begin(), inset.end(), [](const ExtrusionLine &el) { return !el.is_closed; }),
                    inset.end());
    }
    perimeters.erase(std::remove_if(perimeters.begin(), perimeters.end(),
                                    [](const Athena::Perimeter &inset) { return inset.empty(); }),
                     perimeters.end());
    report.changed = true;
    return report;
}

} // namespace Slic3r::Athena::VaseWall
