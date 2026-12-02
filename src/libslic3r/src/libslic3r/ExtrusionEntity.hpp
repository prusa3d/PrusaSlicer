#ifndef slic3r_ExtrusionEntity_hpp_
#define slic3r_ExtrusionEntity_hpp_

#include <optional>
#include <string_view>
#include <numeric>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>
#include <cassert>
#include <cstddef>

#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Algorithms/Scaling.hpp"

#include "Slic3r/Domain/Point.hpp"
#include "Slic3r/Domain/Polygon.hpp"
#include "Slic3r/Domain/Polyline.hpp"

#include "Slic3r/Utils.hpp"

#include "libslic3r/ExtrusionRole.hpp"
#include "libslic3r/Flow.hpp"

namespace Slic3r::Internal {

constexpr double scaled(const double& val)
{
    return val / Domain::SCALING_FACTOR;
}

constexpr double unscaled(const double& val)
{
    return val * Domain::SCALING_FACTOR;
}

} // namespace Slic3r::Internal

namespace Slic3r {

class ExtrusionEntityCollection;
class Extruder;

class ExtrusionEntity
{
public:
    virtual ExtrusionRole role() const = 0;
    virtual bool is_collection() const { return false; }
    virtual bool is_loop() const { return false; }
    virtual bool can_reverse() const { return true; }
    virtual ExtrusionEntity* clone() const = 0;
    // Create a new object, initialize it with this object using the move semantics.
    virtual ExtrusionEntity* clone_move() = 0;
    virtual ~ExtrusionEntity() = default;
    virtual void reverse() = 0;
    virtual const Domain::Point& first_point() const = 0;
    virtual const Domain::Point& last_point() const = 0;
    // Returns an approximately middle point of a path, loop or an extrusion collection.
    // Used to get a sample point of an extrusion or extrusion collection, which is possibly deep inside its island.
    virtual const Domain::Point& middle_point() const = 0;
    // Produce a list of 2D polygons covered by the extruded paths, offsetted by the extrusion width.
    // Increase the offset by scaled_epsilon to achieve an overlap, so a union will produce no gaps.
    virtual void polygons_covered_by_width(Domain::Polygons &out, const float scaled_epsilon) const = 0;
    // Produce a list of 2D polygons covered by the extruded paths, offsetted by the extrusion spacing.
    // Increase the offset by scaled_epsilon to achieve an overlap, so a union will produce no gaps.
    // Useful to calculate area of an infill, which has been really filled in by a 100% rectilinear infill.
    virtual void polygons_covered_by_spacing(Domain::Polygons &out, const float scaled_epsilon) const = 0;
    Domain::Polygons polygons_covered_by_width(const float scaled_epsilon = 0.f) const
        { Domain::Polygons out; this->polygons_covered_by_width(out, scaled_epsilon); return out; }
        Domain::Polygons polygons_covered_by_spacing(const float scaled_epsilon = 0.f) const
        { Domain::Polygons out; this->polygons_covered_by_spacing(out, scaled_epsilon); return out; }
    // Minimum volumetric velocity of this extrusion entity. Used by the constant nozzle pressure algorithm.
    virtual double min_mm3_per_mm() const = 0;
    virtual Domain::Polyline as_polyline() const = 0;
    virtual void   collect_polylines(Domain::Polylines &dst) const = 0;
    virtual void   collect_points(Domain::Points &dst) const = 0;
    virtual Domain::Polylines as_polylines() const { Domain::Polylines dst; this->collect_polylines(dst); return dst; }
    virtual double length() const = 0;
    virtual double total_volume() const = 0;
};

using ExtrusionEntitiesPtr = std::vector<ExtrusionEntity*>;

// Const reference for ordering extrusion entities without having to modify them.
class ExtrusionEntityReference final
{
public:
    ExtrusionEntityReference() = delete;
    ExtrusionEntityReference(const ExtrusionEntity &extrusion_entity, bool flipped) :
        m_extrusion_entity(&extrusion_entity), m_flipped(flipped) {}
    ExtrusionEntityReference(const ExtrusionEntityReference&) = default;
    ExtrusionEntityReference operator=(const ExtrusionEntityReference &rhs)
        { m_extrusion_entity = rhs.m_extrusion_entity; m_flipped = rhs.m_flipped; return *this; }

    const ExtrusionEntity& extrusion_entity() const { return *m_extrusion_entity; }
    template<typename Type>
    const Type*            cast()             const { return dynamic_cast<const Type*>(m_extrusion_entity); }
    bool                   flipped()          const { return m_flipped; }

private:
    const ExtrusionEntity *m_extrusion_entity;
    bool                   m_flipped;
};

using ExtrusionEntityReferences = std::vector<ExtrusionEntityReference>;

struct ExtrusionFlow
{
    ExtrusionFlow() = default;
    ExtrusionFlow(double mm3_per_mm, float width, float height) : 
        mm3_per_mm{ mm3_per_mm }, width{ width }, height{ height } {}
    ExtrusionFlow(const Flow &flow) :
        mm3_per_mm(flow.mm3_per_mm()), width(flow.width()), height(flow.height()) {}

    // Volumetric velocity. mm^3 of plastic per mm of linear head motion. Used by the G-code generator.
    double          mm3_per_mm{ -1. };
    // Width of the extrusion, used for visualization purposes.
    float           width{ -1.f };
    // Height of the extrusion, used for visualization purposes.
    float           height{ -1.f };
    // Ratio of this bead's volumetric flow to the nominal pattern flow (> 1.f on widened Serpentine flanks).
    // Used by GCode export to hold constant volumetric flow when no volumetric cap is active.
    float           flow_ratio{ 1.f };
};

inline bool operator==(const ExtrusionFlow &lhs, const ExtrusionFlow &rhs)
{
    return lhs.mm3_per_mm == rhs.mm3_per_mm && lhs.width == rhs.width && lhs.height == rhs.height && lhs.flow_ratio == rhs.flow_ratio;
}

struct OverhangAttributes {
    float start_distance_from_prev_layer;
    float end_distance_from_prev_layer;
    float proximity_to_curled_lines; //value between 0 and 1
};

inline bool operator==(const OverhangAttributes &lhs, const OverhangAttributes &rhs) {
    if (std::abs(lhs.start_distance_from_prev_layer - rhs.start_distance_from_prev_layer) > std::numeric_limits<float>::epsilon()) {
        return false;
    }
    if (std::abs(lhs.end_distance_from_prev_layer - rhs.end_distance_from_prev_layer) > std::numeric_limits<float>::epsilon()) {
        return false;
    }
    if (std::abs(lhs.proximity_to_curled_lines - rhs.proximity_to_curled_lines) > std::numeric_limits<float>::epsilon()) {
        return false;
    }
    return true;
}

/**
 * @brief Reasons for limiting the print speed of an extrusion, the limits are resolved during G-code export.
 */
enum class ExtrusionSpeedLimit : uint8_t
{
    OverSupportInterface,
    OverBridge,
};

using ExtrusionSpeedLimits = Domain::enum_bitmask<ExtrusionSpeedLimit>;

template <>
struct Domain::is_enum_bitmask_type<ExtrusionSpeedLimit>
{
    static constexpr const bool enable = true;
};

struct ExtrusionAttributes : ExtrusionFlow
{
    ExtrusionAttributes() = default;
    ExtrusionAttributes(ExtrusionRole role) : role{ role } {}
    ExtrusionAttributes(ExtrusionRole role, const Flow &flow) : ExtrusionFlow{ flow }, role{ role } {}
    ExtrusionAttributes(ExtrusionRole role, const ExtrusionFlow &flow) : ExtrusionFlow{ flow }, role{ role } {}
    ExtrusionAttributes(ExtrusionRole role, const ExtrusionFlow &flow, const uint16_t perimeter_index) : ExtrusionFlow{ flow }, role{ role }, perimeter_index{ perimeter_index } {}
    ExtrusionAttributes(ExtrusionRole role, const ExtrusionFlow &flow, const bool maybe_self_crossing)
        : ExtrusionFlow{flow}, role{role}, maybe_self_crossing(maybe_self_crossing) {}

    // What is the role / purpose of this extrusion?
    ExtrusionRole   role{ ExtrusionRole::None };
    bool maybe_self_crossing{false};
    // OVerhangAttributes are currently computed for perimeters if dynamic overhangs are enabled. 
    // They are used to control fan and print speed in export.
    std::optional<OverhangAttributes> overhang_attributes;
    // Set only for external and internal perimeters. The external perimeter has value 0, the first internal perimeter has 1, and so on.
    std::optional<uint16_t> perimeter_index;
    // Set for parts of extrusions printed over specific areas, see split_extrusions_by_speed_limit_region().
    ExtrusionSpeedLimits speed_limits;
};

inline bool operator==(const ExtrusionAttributes& lhs, const ExtrusionAttributes& rhs)
{
    return static_cast<const ExtrusionFlow&>(lhs) == static_cast<const ExtrusionFlow&>(rhs)
        && lhs.role == rhs.role
        && lhs.overhang_attributes == rhs.overhang_attributes
        && lhs.speed_limits == rhs.speed_limits;
}

class ExtrusionPath : public ExtrusionEntity
{
public:
    Domain::Polyline polyline;

    ExtrusionPath(ExtrusionRole role) : m_attributes{ role } {}
    ExtrusionPath(const ExtrusionAttributes &attributes) : m_attributes(attributes) {}
    ExtrusionPath(const ExtrusionPath &rhs) : polyline(rhs.polyline), m_attributes(rhs.m_attributes) {}
    ExtrusionPath(ExtrusionPath &&rhs) noexcept : polyline(std::move(rhs.polyline)), m_attributes(rhs.m_attributes) {}
    ExtrusionPath(const Domain::Polyline &polyline, const ExtrusionAttributes &attribs) : polyline(polyline), m_attributes(attribs) {}
    ExtrusionPath(Domain::Polyline &&polyline, const ExtrusionAttributes &attribs) noexcept : polyline(std::move(polyline)), m_attributes(attribs) {}

    ExtrusionPath& operator=(const ExtrusionPath &rhs) { this->polyline = rhs.polyline; m_attributes = rhs.m_attributes; return *this; }
    ExtrusionPath& operator=(ExtrusionPath &&rhs) noexcept { this->polyline = std::move(rhs.polyline); m_attributes = rhs.m_attributes; return *this; }

	ExtrusionEntity* clone() const override { return new ExtrusionPath(*this); }
    // Create a new object, initialize it with this object using the move semantics.
	ExtrusionEntity* clone_move() override { return new ExtrusionPath(std::move(*this)); }
    void reverse() override { this->polyline.reverse(); }
    const Domain::Point& first_point() const override { return this->polyline.points.front(); }
    const Domain::Point& last_point() const override { return this->polyline.points.back(); }
    const Domain::Point& middle_point() const override { return this->polyline.points[this->polyline.size() / 2]; }
    size_t size() const { return this->polyline.size(); }
    bool empty() const { return this->polyline.empty(); }
    bool is_closed() const { return ! this->empty() && this->polyline.points.front() == this->polyline.points.back(); }
    void clip_end(double distance);
    void simplify(double tolerance);
    double length() const override;
   
    const ExtrusionAttributes&  attributes() const { return m_attributes; }
    ExtrusionRole               role() const override { return m_attributes.role; }
    float                       width() const { return m_attributes.width; }
    float                       height() const { return m_attributes.height; }
    double                      mm3_per_mm() const { return m_attributes.mm3_per_mm; }
    // Minimum volumetric velocity of this extrusion entity. Used by the constant nozzle pressure algorithm.
    double                      min_mm3_per_mm() const override { return m_attributes.mm3_per_mm; }
    std::optional<OverhangAttributes>& overhang_attributes_mutable() { return m_attributes.overhang_attributes; }

    // Produce a list of 2D polygons covered by the extruded paths, offsetted by the extrusion width.
    // Increase the offset by scaled_epsilon to achieve an overlap, so a union will produce no gaps.
    void        polygons_covered_by_width(Domain::Polygons &out, const float scaled_epsilon) const override;
    // Produce a list of 2D polygons covered by the extruded paths, offsetted by the extrusion spacing.
    // Increase the offset by scaled_epsilon to achieve an overlap, so a union will produce no gaps.
    // Useful to calculate area of an infill, which has been really filled in by a 100% rectilinear infill.
    void        polygons_covered_by_spacing(Domain::Polygons &out, const float scaled_epsilon) const override;
    Domain::Polygons polygons_covered_by_width(const float scaled_epsilon = 0.f) const
        { Domain::Polygons out; this->polygons_covered_by_width(out, scaled_epsilon); return out; }
    Domain::Polygons polygons_covered_by_spacing(const float scaled_epsilon = 0.f) const
        { Domain::Polygons out; this->polygons_covered_by_spacing(out, scaled_epsilon); return out; }

    Domain::Polyline as_polyline() const override { return this->polyline; }
    void        collect_polylines(Domain::Polylines &dst) const override { if (! this->polyline.empty()) dst.emplace_back(this->polyline); }
    void        collect_points(Domain::Points &dst) const override { append(dst, this->polyline.points); }
    double      total_volume() const override { return m_attributes.mm3_per_mm * Internal::unscaled(length()); }

private:
    ExtrusionAttributes     m_attributes;
};

class ExtrusionPathOriented : public ExtrusionPath
{
public:
    ExtrusionPathOriented(const ExtrusionAttributes &attribs) : ExtrusionPath(attribs) {}
    ExtrusionPathOriented(const Domain::Polyline &polyline, const ExtrusionAttributes &attribs) : ExtrusionPath(polyline, attribs) {}
    ExtrusionPathOriented(Domain::Polyline &&polyline, const ExtrusionAttributes &attribs) : ExtrusionPath(std::move(polyline), attribs) {}

    ExtrusionEntity* clone() const override { return new ExtrusionPathOriented(*this); }
    // Create a new object, initialize it with this object using the move semantics.
    ExtrusionEntity* clone_move() override { return new ExtrusionPathOriented(std::move(*this)); }
    virtual bool can_reverse() const override { return false; }
};

typedef std::vector<ExtrusionPath> ExtrusionPaths;

// Single continuous extrusion path, possibly with varying extrusion thickness, extrusion height or bridging / non bridging.
class ExtrusionMultiPath : public ExtrusionEntity
{
public:
    ExtrusionPaths paths;
    
    ExtrusionMultiPath() {}
    ExtrusionMultiPath(const ExtrusionMultiPath &rhs) : paths(rhs.paths) {}
    ExtrusionMultiPath(ExtrusionMultiPath &&rhs) noexcept : paths(std::move(rhs.paths)) {}
    ExtrusionMultiPath(const ExtrusionPaths &paths) : paths(paths) {}
    ExtrusionMultiPath(const ExtrusionPath &path) { this->paths.push_back(path); }

    ExtrusionMultiPath& operator=(const ExtrusionMultiPath &rhs) { this->paths = rhs.paths; return *this; }
    ExtrusionMultiPath& operator=(ExtrusionMultiPath &&rhs) noexcept { this->paths = std::move(rhs.paths); return *this; }

    bool is_loop() const override { return false; }
    bool can_reverse() const override { return true; }
	ExtrusionEntity* clone() const override { return new ExtrusionMultiPath(*this); }
    // Create a new object, initialize it with this object using the move semantics.
	ExtrusionEntity* clone_move() override { return new ExtrusionMultiPath(std::move(*this)); }
    void reverse() override;
    const Domain::Point& first_point() const override { return this->paths.front().polyline.points.front(); }
    const Domain::Point& last_point() const override { return this->paths.back().polyline.points.back(); }
    const Domain::Point& middle_point() const override { auto &path = this->paths[this->paths.size() / 2]; return path.polyline.points[path.polyline.size() / 2]; }
    size_t size() const { return this->paths.size(); }
    bool empty() const { return this->paths.empty(); }
    double length() const override;
    ExtrusionRole role() const override { return this->paths.empty() ? ExtrusionRole::None : this->paths.front().role(); }
    // Produce a list of 2D polygons covered by the extruded paths, offsetted by the extrusion width.
    // Increase the offset by scaled_epsilon to achieve an overlap, so a union will produce no gaps.
    void polygons_covered_by_width(Domain::Polygons &out, const float scaled_epsilon) const override;
    // Produce a list of 2D polygons covered by the extruded paths, offsetted by the extrusion spacing.
    // Increase the offset by scaled_epsilon to achieve an overlap, so a union will produce no gaps.
    // Useful to calculate area of an infill, which has been really filled in by a 100% rectilinear infill.
    void polygons_covered_by_spacing(Domain::Polygons &out, const float scaled_epsilon) const override;
    Domain::Polygons polygons_covered_by_width(const float scaled_epsilon = 0.f) const
        { Domain::Polygons out; this->polygons_covered_by_width(out, scaled_epsilon); return out; }
    Domain::Polygons polygons_covered_by_spacing(const float scaled_epsilon = 0.f) const
        { Domain::Polygons out; this->polygons_covered_by_spacing(out, scaled_epsilon); return out; }
    // Minimum volumetric velocity of this extrusion entity. Used by the constant nozzle pressure algorithm.
    double min_mm3_per_mm() const override;
    Domain::Polyline as_polyline() const override;
    void   collect_polylines(Domain::Polylines &dst) const override { Domain::Polyline pl = this->as_polyline(); if (! pl.empty()) dst.emplace_back(std::move(pl)); }
    void   collect_points(Domain::Points &dst) const override {
        size_t n = std::accumulate(paths.begin(), paths.end(), 0, [](const size_t n, const ExtrusionPath &p){ return n + p.polyline.size(); });
        dst.reserve(dst.size() + n);
        for (const ExtrusionPath &p : this->paths)
            append(dst, p.polyline.points);
    }
    double total_volume() const override { double volume =0.; for (const auto& path : paths) volume += path.total_volume(); return volume; }
};

/**
 * @brief ExtrusionMultiPath, which must not be reversed during path planning.
 */
class ExtrusionMultiPathOriented : public ExtrusionMultiPath
{
public:
    explicit ExtrusionMultiPathOriented(ExtrusionPaths&& paths);

    ExtrusionEntity* clone() const override;
    ExtrusionEntity* clone_move() override;
    bool can_reverse() const override;
};

// Single continuous extrusion loop, possibly with varying extrusion thickness, extrusion height or bridging / non bridging.
class ExtrusionLoop : public ExtrusionEntity
{
public:
    ExtrusionPaths paths;

    ExtrusionLoop() = default;
    ExtrusionLoop(ExtrusionLoopRole role) : m_loop_role(role) {}
    ExtrusionLoop(const ExtrusionPaths &paths, ExtrusionLoopRole role = elrDefault) : paths(paths), m_loop_role(role) {}
    ExtrusionLoop(ExtrusionPaths &&paths, ExtrusionLoopRole role = elrDefault) : paths(std::move(paths)), m_loop_role(role) {}
    ExtrusionLoop(const ExtrusionPath &path, ExtrusionLoopRole role = elrDefault) : m_loop_role(role) 
        { this->paths.push_back(path); }
    ExtrusionLoop(ExtrusionPath &&path, ExtrusionLoopRole role = elrDefault) : m_loop_role(role)
        { this->paths.emplace_back(std::move(path)); }
    bool is_loop() const override{ return true; }
    bool can_reverse() const override { return false; }
	ExtrusionEntity* clone() const override{ return new ExtrusionLoop (*this); }
    // Create a new object, initialize it with this object using the move semantics.
	ExtrusionEntity* clone_move() override { return new ExtrusionLoop(std::move(*this)); }
    double          area() const;
    bool            is_counter_clockwise() const { return this->area() > 0; }
    bool            is_clockwise() const { return this->area() < 0; }
    // Reverse shall never be called on ExtrusionLoop using a virtual function call, it is most likely never what one wants,
    // as this->can_reverse() returns false for an ExtrusionLoop.
    void            reverse() override;
    // Used by PerimeterGenerator to reorient extrusion loops.
    void            reverse_loop();
    const Domain::Point& first_point() const override { return this->paths.front().polyline.points.front(); }
    const Domain::Point& last_point() const override { assert(this->first_point() == this->paths.back().polyline.points.back()); return this->first_point(); }
    const Domain::Point& middle_point() const override { auto& path = this->paths[this->paths.size() / 2]; return path.polyline.points[path.polyline.size() / 2]; }
    Domain::Polygon polygon() const;
    double          length() const override;
    bool            split_at_vertex(const Domain::Point &point, const double scaled_epsilon = Internal::scaled(0.001));
    void            split_at(const Domain::Point &point, bool prefer_non_overhang, const double scaled_epsilon = Internal::scaled(0.001));
    struct ClosestPathPoint {
        size_t path_idx;
        size_t segment_idx;
        Domain::Point foot_pt;
    };
    ClosestPathPoint get_closest_path_and_point(const Domain::Point& point, bool prefer_non_overhang) const;
    void clip_end(double distance, ExtrusionPaths* paths) const;
    ExtrusionRole role() const override { return this->paths.empty() ? ExtrusionRole::None : this->paths.front().role(); }
    ExtrusionLoopRole loop_role() const { return m_loop_role; }
    // Produce a list of 2D polygons covered by the extruded paths, offsetted by the extrusion width.
    // Increase the offset by scaled_epsilon to achieve an overlap, so a union will produce no gaps.
    void polygons_covered_by_width(Domain::Polygons &out, const float scaled_epsilon) const override;
    // Produce a list of 2D polygons covered by the extruded paths, offsetted by the extrusion spacing.
    // Increase the offset by scaled_epsilon to achieve an overlap, so a union will produce no gaps.
    // Useful to calculate area of an infill, which has been really filled in by a 100% rectilinear infill.
    void polygons_covered_by_spacing(Domain::Polygons &out, const float scaled_epsilon) const  override;
    Domain::Polygons polygons_covered_by_width(const float scaled_epsilon = 0.f) const
        { Domain::Polygons out; this->polygons_covered_by_width(out, scaled_epsilon); return out; }
    Domain::Polygons polygons_covered_by_spacing(const float scaled_epsilon = 0.f) const
        { Domain::Polygons out; this->polygons_covered_by_spacing(out, scaled_epsilon); return out; }
    // Minimum volumetric velocity of this extrusion entity. Used by the constant nozzle pressure algorithm.
    double min_mm3_per_mm() const override;
    Domain::Polyline as_polyline() const override { return Slic3r::Biz::Algorithms::Polygon::split_at_first_point(this->polygon()); }
    void   collect_polylines(Domain::Polylines &dst) const override { Domain::Polyline pl = this->as_polyline(); if (! pl.empty()) dst.emplace_back(std::move(pl)); }
    void   collect_points(Domain::Points &dst) const override {
        size_t n = std::accumulate(paths.begin(), paths.end(), 0, [](const size_t n, const ExtrusionPath &p){ return n + p.polyline.size(); });
        dst.reserve(dst.size() + n);
        for (const ExtrusionPath &p : this->paths)
            append(dst, p.polyline.points);
    }
    double total_volume() const override { double volume =0.; for (const auto& path : paths) volume += path.total_volume(); return volume; }

#ifndef NDEBUG
	bool validate() const {
		assert(this->first_point() == this->paths.back().polyline.points.back());
		for (size_t i = 1; i < paths.size(); ++ i)
			assert(this->paths[i - 1].polyline.points.back() == this->paths[i].polyline.points.front());
		return true;
	}
#endif /* NDEBUG */

private:
    ExtrusionLoopRole m_loop_role{ elrDefault };
};

inline void extrusion_paths_append(ExtrusionPaths &dst, Domain::Polylines &polylines, const ExtrusionAttributes &attributes)
{
    dst.reserve(dst.size() + polylines.size());
    for (Domain::Polyline &polyline : polylines)
        if (polyline.is_valid())
            dst.emplace_back(polyline, attributes);
}

inline void extrusion_paths_append(ExtrusionPaths &dst, Domain::Polylines &&polylines, const ExtrusionAttributes &attributes)
{
    dst.reserve(dst.size() + polylines.size());
    for (Domain::Polyline &polyline : polylines)
        if (polyline.is_valid())
            dst.emplace_back(std::move(polyline), attributes);
    polylines.clear();
}

inline void extrusion_entities_append_paths(ExtrusionEntitiesPtr &dst, const Domain::Polylines &polylines, const ExtrusionAttributes &attributes, bool can_reverse = true)
{
    dst.reserve(dst.size() + polylines.size());
    for (const Domain::Polyline &polyline : polylines)
        if (polyline.is_valid())
            dst.emplace_back(can_reverse ? new ExtrusionPath(polyline, attributes) : new ExtrusionPathOriented(polyline, attributes));
}

inline void extrusion_entities_append_paths(ExtrusionEntitiesPtr &dst, Domain::Polylines &&polylines, const ExtrusionAttributes &attributes, bool can_reverse = true)
{
    dst.reserve(dst.size() + polylines.size());
    for (Domain::Polyline &polyline : polylines)
        if (polyline.is_valid())
            dst.emplace_back(can_reverse ?
                new ExtrusionPath(std::move(polyline), attributes) :
                new ExtrusionPathOriented(std::move(polyline), attributes));
    polylines.clear();
}

inline void extrusion_entities_append_loops(ExtrusionEntitiesPtr &dst, Domain::Polygons &&loops, const ExtrusionAttributes &attributes)
{
    dst.reserve(dst.size() + loops.size());
    for (Domain::Polygon &poly : loops) {
        if (poly.is_valid()) {
            ExtrusionPath path(attributes);
            path.polyline.points = std::move(poly.points);
            path.polyline.points.push_back(path.polyline.points.front());
            dst.emplace_back(new ExtrusionLoop(std::move(path)));
        }
    }
    loops.clear();
}

inline void extrusion_entities_append_loops_and_paths(ExtrusionEntitiesPtr &dst, Domain::Polylines &&polylines, const ExtrusionAttributes &attributes)
{
    dst.reserve(dst.size() + polylines.size());
    for (Domain::Polyline &polyline : polylines)
        if (polyline.is_valid())
            dst.emplace_back(polyline.is_closed() ?
                static_cast<ExtrusionEntity*>(new ExtrusionLoop(ExtrusionPath{ std::move(polyline), attributes })) :
                static_cast<ExtrusionEntity*>(new ExtrusionPath(std::move(polyline), attributes)));
    polylines.clear();
}

}

#endif
