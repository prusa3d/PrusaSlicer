///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2020 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_SKELETAL_TRAPEZOIDATION_JOINT_HPP
#define SLIC3R_ATHENA_SKELETAL_TRAPEZOIDATION_JOINT_HPP

#include <memory>

#include "libslic3r/Athena/BeadingStrategy/BeadingStrategy.hpp"

namespace Slic3r::Athena {

class SkeletalTrapezoidationJoint
{
    using Beading = BeadingStrategy::Beading;

public:
    struct BeadingPropagation
    {
        Beading beading;
        coord_t dist_to_bottom_source;
        coord_t dist_from_top_source;
        bool    is_upward_propagated_only;

        BeadingPropagation(const Beading &beading)
            : beading(beading)
            , dist_to_bottom_source(0)
            , dist_from_top_source(0)
            , is_upward_propagated_only(false)
        {
        }
    };

    coord_t distance_to_boundary;
    coord_t bead_count;
    float   transition_ratio;
    int     source_poly_id;

    SkeletalTrapezoidationJoint()
        : distance_to_boundary(-1)
        , bead_count(-1)
        , transition_ratio(0)
        , source_poly_id(-1)
    {
    }

    bool                                hasBeading() const { return beading.use_count() > 0; }
    void                                setBeading(std::shared_ptr<BeadingPropagation> storage) { beading = storage; }
    std::shared_ptr<BeadingPropagation> getBeading() { return beading.lock(); }

private:
    std::weak_ptr<BeadingPropagation> beading;
};

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_SKELETAL_TRAPEZOIDATION_JOINT_HPP
