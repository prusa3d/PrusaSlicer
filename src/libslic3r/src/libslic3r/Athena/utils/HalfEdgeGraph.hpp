///|/ Copyright (c) preFlight 2025+ oozeBot, LLC
///|/ Copyright (c) 2020 Ultimaker B.V. - CuraEngine
///|/
///|/ PrusaSlicer is released under the terms of the AGPLv3 or higher
///|/

#ifndef SLIC3R_ATHENA_UTILS_HALF_EDGE_GRAPH_HPP
#define SLIC3R_ATHENA_UTILS_HALF_EDGE_GRAPH_HPP

#include <cassert>
#include <list>

#include "HalfEdge.hpp"
#include "HalfEdgeNode.hpp"

namespace Slic3r::Athena {

template<class node_data_t, class edge_data_t, class derived_node_t, class derived_edge_t>
class HalfEdgeGraph
{
public:
    using edge_t = derived_edge_t;
    using node_t = derived_node_t;
    using Edges  = std::list<edge_t>;
    using Nodes  = std::list<node_t>;

    Edges edges;
    Nodes nodes;
};

} // namespace Slic3r::Athena

#endif // SLIC3R_ATHENA_UTILS_HALF_EDGE_GRAPH_HPP
