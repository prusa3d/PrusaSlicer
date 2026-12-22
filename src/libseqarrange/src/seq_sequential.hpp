/*================================================================*/
/*
 * Author:  Pavel Surynek, 2023 - 2025
 * Company: Prusa Research
 *
 * File:    seq_sequential.hpp
 *
 * Scheduling algorithms for sequential printing
 * (via SMT model solving).
 */
/*================================================================*/

#ifndef __SEQ_SEQUENTIAL_HPP__
#define __SEQ_SEQUENTIAL_HPP__


/*----------------------------------------------------------------*/

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <vector>

#include <unordered_map>

#include "libslic3r/Geometry.hpp"
#include "libslic3r/ExPolygon.hpp"
#include "libslic3r/Geometry/ConvexHull.hpp"

#include <z3++.h>

#include "seq_defs.hpp"
#include "seq_model.hpp"

#include "libseqarrange/seq_interface.hpp"


/*----------------------------------------------------------------*/

using namespace Slic3r;


/*----------------------------------------------------------------*/

namespace Sequential
{


    
/*----------------------------------------------------------------*/
   
#define SEQ_Z3_SOLVER_TIMEOUT             "8000"

const coord_t SEQ_SVG_SCALE_FACTOR       = 50000;  
const int SEQ_PROGRESS_RANGE             = 100;
const int SEQ_PROGRESS_PHASES_PER_OBJECT = 4;
const int SEQ_PROGRESS_EXTRA_PHASES      = 4 * SEQ_PROGRESS_PHASES_PER_OBJECT;
const double SEQ_PROGRESS_EXTRA_FACTOR   = 1.15;
    
#define SEQ_MAKE_EXTRA_PROGRESS(x)        (((int)((x) * SEQ_PROGRESS_EXTRA_FACTOR / SEQ_PROGRESS_PHASES_PER_OBJECT)) * SEQ_PROGRESS_PHASES_PER_OBJECT)
    
const double SEQ_DECIMATION_TOLERANCE = 400000.0;

const double SEQ_DECIMATION_TOLERANCE_VALUE_UNDEFINED = 0.0;    
const double SEQ_DECIMATION_TOLERANCE_VALUE_LOW       = 150000.0;
const double SEQ_DECIMATION_TOLERANCE_VALUE_HIGH      = 650000.0;        

    
/*----------------------------------------------------------------*/

struct SolvableObject
{
    int id = 0;
    
    Slic3r::Polygon polygon;
    std::vector<Slic3r::Polygon> unreachable_polygons;
    bool lepox_to_next;    
};

    
/*----------------------------------------------------------------*/
    
struct ProgressRange
{
    ProgressRange(int min, int max)
	: progress_min(min)
	, progress_max(max)
    { /* nothing */ }
    
    int progress_min;
    int progress_max;
};

    

/*----------------------------------------------------------------*/

std::optional<std::pair<int, int> > check_SequentialPointsOutsidePolygons(const std::vector<Rational>                      &dec_values_X,
									  const std::vector<Rational>                      &dec_values_Y,	
									  const std::vector<Rational>                      &dec_values_T,
									  const std::vector<Slic3r::Polygon>               &polygons,
									  const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons);

std::optional<std::pair<int, int> > check_SemisequentialPointsOutsidePolygons(const std::vector<Rational>                      &dec_values_X,
									      const std::vector<Rational>                      &dec_values_Y,	
									      const std::vector<Rational>                      &dec_values_T,
									      const std::vector<Slic3r::Polygon>               &polygons,
									      const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons);    
    
std::optional<std::pair<int, int> > check_SequentialPolygonLineIntersections(const std::vector<Rational>                      &dec_values_X,
									     const std::vector<Rational>                      &dec_values_Y,	
									     const std::vector<Rational>                      &dec_values_T,
									     const std::vector<Slic3r::Polygon>               &polygons,
									     const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons);

std::optional<std::pair<int, int> > check_SemisequentialPolygonLineIntersections(const std::vector<Rational>                      &dec_values_X,
										 const std::vector<Rational>                      &dec_values_Y,	
										 const std::vector<Rational>                      &dec_values_T,
										 const std::vector<Slic3r::Polygon>               &polygons,
										 const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons);    


/*----------------------------------------------------------------*/    

    
bool optimize_WeakPolygonNonoverlapping(z3::solver                         &Solver,
					z3::context                        &Context,
					const SolverConfiguration          &solver_configuration,
					const z3::expr_vector              &dec_vars_X,
					const z3::expr_vector              &dec_vars_Y,
					std::vector<double>                &dec_values_X,
					std::vector<double>                &dec_values_Y,
					const string_map                   &dec_var_names_map,
					const std::vector<Slic3r::Polygon> &polygons);

bool optimize_WeakPolygonNonoverlapping(z3::solver                         &Solver,
					z3::context                        &Context,
					const SolverConfiguration          &solver_configuration,
					const z3::expr_vector              &dec_vars_X,
					const z3::expr_vector              &dec_vars_Y,
					z3::expr_vector                    &dec_values_X,
					z3::expr_vector                    &dec_values_Y,
					const string_map                   &dec_var_names_map,
					const std::vector<Slic3r::Polygon> &polygons);

bool optimize_WeakPolygonNonoverlapping(z3::solver                         &Solver,
					z3::context                        &Context,
					const SolverConfiguration          &solver_configuration,
					const z3::expr_vector              &dec_vars_X,
					const z3::expr_vector              &dec_vars_Y,
					std::vector<Rational>              &dec_values_X,
					std::vector<Rational>              &dec_values_Y,
					const string_map                   &dec_var_names_map,
					const std::vector<Slic3r::Polygon> &polygons);

bool optimize_WeakPolygonNonoverlapping(z3::solver                         &Solver,
					z3::context                        &Context,
					const SolverConfiguration          &solver_configuration,
					const z3::expr_vector              &dec_vars_X,
					const z3::expr_vector              &dec_vars_Y,
					z3::expr_vector                    &dec_values_X,
					z3::expr_vector                    &dec_values_Y,
					const std::vector<int>             &fixed,
					const std::vector<int>             &undecided,
					const string_map                   &dec_var_names_map,
					const std::vector<Slic3r::Polygon> &polygons);

bool optimize_WeakPolygonNonoverlapping(z3::solver                         &Solver,
					z3::context                        &Context,
					const SolverConfiguration          &solver_configuration,
					const z3::expr_vector              &dec_vars_X,
					const z3::expr_vector              &dec_vars_Y,
					std::vector<Rational>              &dec_values_X,
					std::vector<Rational>              &dec_values_Y,
					const std::vector<int>             &fixed,
					const std::vector<int>             &undecided,
					const string_map                   &dec_var_names_map,
					const std::vector<Slic3r::Polygon> &polygons);

bool optimize_SequentialWeakPolygonNonoverlapping(z3::solver                         &Solver,
						  z3::context                        &Context,
						  const SolverConfiguration          &solver_configuration,
						  const z3::expr_vector              &dec_vars_X,
						  const z3::expr_vector              &dec_vars_Y,
						  const z3::expr_vector              &dec_vars_T,
						  std::vector<Rational>              &dec_values_X,
						  std::vector<Rational>              &dec_values_Y,
						  std::vector<Rational>              &dec_values_T,
						  const std::vector<int>             &fixed,
						  const std::vector<int>             &undecided,
						  const string_map                   &dec_var_names_map,
						  const std::vector<Slic3r::Polygon> &polygons,
						  const std::vector<Slic3r::Polygon> &unreachable_polygons);

bool optimize_SequentialWeakPolygonNonoverlapping(z3::solver                                       &Solver,
						  z3::context                                      &Context,
						  const SolverConfiguration                        &solver_configuration,
						  const z3::expr_vector                            &dec_vars_X,
						  const z3::expr_vector                            &dec_vars_Y,
						  const z3::expr_vector                            &dec_vars_T,
						  std::vector<Rational>                            &dec_values_X,
						  std::vector<Rational>                            &dec_values_Y,
						  std::vector<Rational>                            &dec_values_T,
						  const std::vector<int>                           &fixed,
						  const std::vector<int>                           &undecided,
						  const string_map                                 &dec_var_names_map,
						  const std::vector<Slic3r::Polygon>               &polygons,
						  const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons);

bool optimize_SequentialWeakPolygonNonoverlappingCentered(z3::solver                                       &Solver,
							  z3::context                                      &Context,
							  const SolverConfiguration                        &solver_configuration,
							  const z3::expr_vector                            &dec_vars_X,
							  const z3::expr_vector                            &dec_vars_Y,
							  const z3::expr_vector                            &dec_vars_T,
							  std::vector<Rational>                            &dec_values_X,
							  std::vector<Rational>                            &dec_values_Y,
							  std::vector<Rational>                            &dec_values_T,
							  const std::vector<int>                           &fixed,
							  const std::vector<int>                           &undecided,
							  const string_map                                 &dec_var_names_map,
							  const std::vector<Slic3r::Polygon>               &polygons,
							  const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons);

bool checkArea_SequentialWeakPolygonNonoverlapping(coord_t                                           box_min_x,
						   coord_t                                           box_min_y,
						   coord_t                                           box_max_x,
						   coord_t                                           box_max_y,
						   const std::vector<int>                           &fixed,
						   const std::vector<int>                           &undecided,
						   const std::vector<Slic3r::Polygon>               &polygons,
						   const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons);

bool checkArea_SequentialWeakPolygonNonoverlapping(const Slic3r::Polygon                            &bounding_polygon,
						   const std::vector<int>                           &fixed,
						   const std::vector<int>                           &undecided,
						   const std::vector<Slic3r::Polygon>               &polygons,
						   const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons);

bool checkExtens_SequentialWeakPolygonNonoverlapping(coord_t                                           box_min_x,
						     coord_t                                           box_min_y,
						     coord_t                                           box_max_x,
						     coord_t                                           box_max_y,
						     std::vector<Rational>                            &dec_values_X,
						     std::vector<Rational>                            &dec_values_Y,
						     const std::vector<int>                           &fixed,
						     const std::vector<int>                           &undecided,
						     const std::vector<Slic3r::Polygon>               &polygons,
						     const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons);

bool optimize_SequentialWeakPolygonNonoverlappingBinaryCentered(z3::solver                                       &Solver,
								z3::context                                      &Context,
								const SolverConfiguration                        &solver_configuration,
								coord_t                                          &box_half_x_min,
							        coord_t                                          &box_half_y_min,
							        coord_t                                          &box_half_x_max,
								coord_t                                          &box_half_y_max,
								const z3::expr_vector                            &dec_vars_X,
								const z3::expr_vector                            &dec_vars_Y,
								const z3::expr_vector                            &dec_vars_T,
								std::vector<Rational>                            &dec_values_X,
								std::vector<Rational>                            &dec_values_Y,
								std::vector<Rational>                            &dec_values_T,
								const std::vector<int>                           &fixed,
								const std::vector<int>                           &undecided,
								const string_map                                 &dec_var_names_map,
								const std::vector<Slic3r::Polygon>               &polygons,
								const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons);


/*----------------------------------------------------------------*/

typedef std::function<bool(z3::solver&,
			   z3::context&,
			   const SolverConfiguration&,
			   BoundingBox&,
			   const z3::expr_vector&,
			   const z3::expr_vector&,
			   const z3::expr_vector&,
			   std::vector<Rational>&,
			   std::vector<Rational>&,
			   std::vector<Rational>&,
			   const std::vector<int>&,
			   const std::vector<int>&,
			   const string_map&,
			   const std::vector<Slic3r::Polygon>&,
			   const std::vector<std::vector<Slic3r::Polygon> >&,
			   const z3::expr_vector&,
			   const ProgressRange &,
			   std::function<void(int)>) >  BoxOptimizationTactic;
    

bool optimize_ConsequentialWeakPolygonNonoverlappingBinaryCentered(z3::solver                                       &Solver,
								   z3::context                                      &Context,
								   const SolverConfiguration                        &solver_configuration,
								   coord_t                                          &box_half_x_min,
								   coord_t                                          &box_half_y_min,
								   coord_t                                          &box_half_x_max,
								   coord_t                                          &box_half_y_max,
								   const z3::expr_vector                            &dec_vars_X,
								   const z3::expr_vector                            &dec_vars_Y,
								   const z3::expr_vector                            &dec_vars_T,
								   std::vector<Rational>                            &dec_values_X,
								   std::vector<Rational>                            &dec_values_Y,
								   std::vector<Rational>                            &dec_values_T,
								   const std::vector<int>                           &fixed,
								   const std::vector<int>                           &undecided,
								   const string_map                                 &dec_var_names_map,
								   const std::vector<Slic3r::Polygon>               &polygons,
								   const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
								   const ProgressRange                              &progress_range,
								   std::function<void(int)>                          progress_callback);

bool optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered(z3::solver                                       &Solver,
								    z3::context                                      &Context,
								    const SolverConfiguration                        &solver_configuration,
								    BoundingBox                                      &inner_half_box,
								    const z3::expr_vector                            &dec_vars_X,
								    const z3::expr_vector                            &dec_vars_Y,
								    const z3::expr_vector                            &dec_vars_T,
								    std::vector<Rational>                            &dec_values_X,
								    std::vector<Rational>                            &dec_values_Y,
								    std::vector<Rational>                            &dec_values_T,
								    const std::vector<int>                           &fixed,
								    const std::vector<int>                           &undecided,
								    const string_map                                 &dec_var_names_map,
								    const std::vector<Slic3r::Polygon>               &polygons,
								    const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
								    const z3::expr_vector                            &presence_constraints,
								    const ProgressRange                              &progress_range,
								    std::function<void(int)>                          progress_callback);

bool optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepYX(z3::solver                                       &Solver,
								      z3::context                                      &Context,
								      const SolverConfiguration                        &solver_configuration,
								      BoundingBox                                      &inner_half_box,
								      const z3::expr_vector                            &dec_vars_X,
								      const z3::expr_vector                            &dec_vars_Y,
								      const z3::expr_vector                            &dec_vars_T,
								      std::vector<Rational>                            &dec_values_X,
								      std::vector<Rational>                            &dec_values_Y,
								      std::vector<Rational>                            &dec_values_T,
								      const std::vector<int>                           &fixed,
								      const std::vector<int>                           &undecided,
								      const string_map                                 &dec_var_names_map,
								      const std::vector<Slic3r::Polygon>               &polygons,
								      const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
								      const z3::expr_vector                            &presence_constraints,
								      const ProgressRange                              &progress_range,
								      std::function<void(int)>                          progress_callback);

bool optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMaxX(z3::solver                                       &Solver,
									    z3::context                                      &Context,
									    const SolverConfiguration                        &solver_configuration,
									    BoundingBox                                      &inner_half_box,
									    const z3::expr_vector                            &dec_vars_X,
									    const z3::expr_vector                            &dec_vars_Y,
									    const z3::expr_vector                            &dec_vars_T,
									    std::vector<Rational>                            &dec_values_X,
									    std::vector<Rational>                            &dec_values_Y,
									    std::vector<Rational>                            &dec_values_T,
									    const std::vector<int>                           &fixed,
									    const std::vector<int>                           &undecided,
									    const string_map                                 &dec_var_names_map,
									    const std::vector<Slic3r::Polygon>               &polygons,
									    const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
									    const z3::expr_vector                            &presence_constraints,
									    const ProgressRange                              &progress_range,
									    std::function<void(int)>                          progress_callback);

bool optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMaxX(z3::solver                                       &Solver,
									    z3::context                                      &Context,
									    const SolverConfiguration                        &solver_configuration,
									    BoundingBox                                      &inner_half_box,
									    const z3::expr_vector                            &dec_vars_X,
									    const z3::expr_vector                            &dec_vars_Y,
									    const z3::expr_vector                            &dec_vars_T,
									    std::vector<Rational>                            &dec_values_X,
									    std::vector<Rational>                            &dec_values_Y,
									    std::vector<Rational>                            &dec_values_T,
									    const std::vector<int>                           &fixed,
									    const std::vector<int>                           &undecided,
									    const string_map                                 &dec_var_names_map,
									    const std::vector<Slic3r::Polygon>               &polygons,
									    const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
									    const z3::expr_vector                            &presence_constraints,
									    const ProgressRange                              &progress_range,
									    std::function<void(int)>                          progress_callback);

bool optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMinX(z3::solver                                       &Solver,
									    z3::context                                      &Context,
									    const SolverConfiguration                        &solver_configuration,
									    BoundingBox                                      &inner_half_box,
									    const z3::expr_vector                            &dec_vars_X,
									    const z3::expr_vector                            &dec_vars_Y,
									    const z3::expr_vector                            &dec_vars_T,
									    std::vector<Rational>                            &dec_values_X,
									    std::vector<Rational>                            &dec_values_Y,
									    std::vector<Rational>                            &dec_values_T,
									    const std::vector<int>                           &fixed,
									    const std::vector<int>                           &undecided,
									    const string_map                                 &dec_var_names_map,
									    const std::vector<Slic3r::Polygon>               &polygons,
									    const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
									    const z3::expr_vector                            &presence_constraints,
									    const ProgressRange                              &progress_range,
									    std::function<void(int)>                          progress_callback);

bool optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMinX(z3::solver                                       &Solver,
									    z3::context                                      &Context,
									    const SolverConfiguration                        &solver_configuration,
									    BoundingBox                                      &inner_half_box,
									    const z3::expr_vector                            &dec_vars_X,
									    const z3::expr_vector                            &dec_vars_Y,
									    const z3::expr_vector                            &dec_vars_T,
									    std::vector<Rational>                            &dec_values_X,
									    std::vector<Rational>                            &dec_values_Y,
									    std::vector<Rational>                            &dec_values_T,
									    const std::vector<int>                           &fixed,
									    const std::vector<int>                           &undecided,
									    const string_map                                 &dec_var_names_map,
									    const std::vector<Slic3r::Polygon>               &polygons,
									    const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
									    const z3::expr_vector                            &presence_constraints,
									    const ProgressRange                              &progress_range,
									    std::function<void(int)>                          progress_callback);

bool optimize_ConsequentialWeakPolygonNonoverlappingBinaryCentered(z3::solver                                       &Solver,
								   z3::context                                      &Context,
								   const SolverConfiguration                        &solver_configuration,
								   BoundingBox                                      &inner_half_box,
								   const z3::expr_vector                            &dec_vars_X,
								   const z3::expr_vector                            &dec_vars_Y,
								   const z3::expr_vector                            &dec_vars_T,
								   std::vector<Rational>                            &dec_values_X,
								   std::vector<Rational>                            &dec_values_Y,
								   std::vector<Rational>                            &dec_values_T,
								   const std::vector<int>                           &fixed,
								   const std::vector<int>                           &undecided,
								   const string_map                                 &dec_var_names_map,
								   const std::vector<Slic3r::Polygon>               &polygons,
								   const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
								   const z3::expr_vector                            &presence_constraints,
								   const ProgressRange                              &progress_range,
								   std::function<void(int)>                          progress_callback);

    
/*----------------------------------------------------------------*/

typedef std::function<bool(z3::solver&,
			   z3::context&,
			   const SolverConfiguration&,
			   BoundingBox&,			   
			   Polygon&,
			   const z3::expr_vector&,
			   const z3::expr_vector&,
			   const z3::expr_vector&,
			   std::vector<Rational>&,
			   std::vector<Rational>&,
			   std::vector<Rational>&,
			   const std::vector<int>&,
			   const std::vector<int>&,
			   const string_map&,
			   const std::vector<Slic3r::Polygon>&,
			   const std::vector<std::vector<Slic3r::Polygon> >&,
			   const z3::expr_vector&,
			   const ProgressRange &,
			   std::function<void(int)>) > PolygonOptimizationTactic;    
    
bool optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered(z3::solver                                       &Solver,
									   z3::context                                      &Context,
									   const SolverConfiguration                        &solver_configuration,
									   BoundingBox                                      &inner_half_box,
									   Polygon                                          &inner_half_polygon,
									   const z3::expr_vector                            &dec_vars_X,
									   const z3::expr_vector                            &dec_vars_Y,
									   const z3::expr_vector                            &dec_vars_T,
									   std::vector<Rational>                            &dec_values_X,
									   std::vector<Rational>                            &dec_values_Y,
									   std::vector<Rational>                            &dec_values_T,
									   const std::vector<int>                           &fixed,
									   const std::vector<int>                           &undecided,
									   const string_map                                 &dec_var_names_map,
									   const std::vector<Slic3r::Polygon>               &polygons,
									   const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
									   const z3::expr_vector                            &presence_constraints,
									   const ProgressRange                              &progress_range,
									   std::function<void(int)>                          progress_callback);    
   
bool optimize_ConsequentialWeakPolygonNonoverlappingBinaryCentered(z3::solver                                       &Solver,
								   z3::context                                      &Context,
								   const SolverConfiguration                        &solver_configuration,
								   BoundingBox                                      &inner_half_box,
								   Polygon                                          &inner_half_polygon,
								   const z3::expr_vector                            &dec_vars_X,
								   const z3::expr_vector                            &dec_vars_Y,
								   const z3::expr_vector                            &dec_vars_T,
								   std::vector<Rational>                            &dec_values_X,
								   std::vector<Rational>                            &dec_values_Y,
								   std::vector<Rational>                            &dec_values_T,
								   const std::vector<int>                           &fixed,
								   const std::vector<int>                           &undecided,
								   const string_map                                 &dec_var_names_map,
								   const std::vector<Slic3r::Polygon>               &polygons,
								   const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
								   const z3::expr_vector                            &presence_constraints,
								   const ProgressRange                              &progress_range,
								   std::function<void(int)>                          progress_callback);

bool optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMinX(z3::solver                                       &Solver,
										z3::context                                      &Context,
										const SolverConfiguration                        &solver_configuration,
										BoundingBox                                      &inner_half_box,
										Polygon                                          &inner_half_polygon,
										const z3::expr_vector                            &dec_vars_X,
										const z3::expr_vector                            &dec_vars_Y,
										const z3::expr_vector                            &dec_vars_T,
										std::vector<Rational>                            &dec_values_X,
										std::vector<Rational>                            &dec_values_Y,
										std::vector<Rational>                            &dec_values_T,
										const std::vector<int>                           &fixed,
										const std::vector<int>                           &undecided,
										const string_map                                 &dec_var_names_map,
										const std::vector<Slic3r::Polygon>               &polygons,
										const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
										const z3::expr_vector                            &presence_constraints,
										const ProgressRange                              &progress_range,
										std::function<void(int)>                          progress_callback);

bool optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMinX(z3::solver                                       &Solver,
										z3::context                                      &Context,
										const SolverConfiguration                        &solver_configuration,
										BoundingBox                                      &inner_half_box,
										Polygon                                          &inner_half_polygon,
										const z3::expr_vector                            &dec_vars_X,
										const z3::expr_vector                            &dec_vars_Y,
										const z3::expr_vector                            &dec_vars_T,
										std::vector<Rational>                            &dec_values_X,
										std::vector<Rational>                            &dec_values_Y,
										std::vector<Rational>                            &dec_values_T,
										const std::vector<int>                           &fixed,
										const std::vector<int>                           &undecided,
										const string_map                                 &dec_var_names_map,
										const std::vector<Slic3r::Polygon>               &polygons,
										const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
										const z3::expr_vector                            &presence_constraints,
										const ProgressRange                              &progress_range,
										std::function<void(int)>                          progress_callback);

bool optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMaxX(z3::solver                                       &Solver,
										z3::context                                      &Context,
										const SolverConfiguration                        &solver_configuration,
										BoundingBox                                      &inner_half_box,
										Polygon                                          &inner_half_polygon,
										const z3::expr_vector                            &dec_vars_X,
										const z3::expr_vector                            &dec_vars_Y,
										const z3::expr_vector                            &dec_vars_T,
										std::vector<Rational>                            &dec_values_X,
										std::vector<Rational>                            &dec_values_Y,
										std::vector<Rational>                            &dec_values_T,
										const std::vector<int>                           &fixed,
										const std::vector<int>                           &undecided,
										const string_map                                 &dec_var_names_map,
										const std::vector<Slic3r::Polygon>               &polygons,
										const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
										const z3::expr_vector                            &presence_constraints,
										const ProgressRange                              &progress_range,
										std::function<void(int)>                          progress_callback);

bool optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMaxX(z3::solver                                       &Solver,
										z3::context                                      &Context,
										const SolverConfiguration                        &solver_configuration,
										BoundingBox                                      &inner_half_box,
										Polygon                                          &inner_half_polygon,
										const z3::expr_vector                            &dec_vars_X,
										const z3::expr_vector                            &dec_vars_Y,
										const z3::expr_vector                            &dec_vars_T,
										std::vector<Rational>                            &dec_values_X,
										std::vector<Rational>                            &dec_values_Y,
										std::vector<Rational>                            &dec_values_T,
										const std::vector<int>                           &fixed,
										const std::vector<int>                           &undecided,
										const string_map                                 &dec_var_names_map,
										const std::vector<Slic3r::Polygon>               &polygons,
										const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
										const z3::expr_vector                            &presence_constraints,
										const ProgressRange                              &progress_range,
										std::function<void(int)>                          progress_callback);
    
bool optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepYX(z3::solver                                       &Solver,
									  z3::context                                      &Context,
									  const SolverConfiguration                        &solver_configuration,
									  BoundingBox                                      &inner_half_box,
									  Polygon                                          &inner_half_polygon,
									  const z3::expr_vector                            &dec_vars_X,
									  const z3::expr_vector                            &dec_vars_Y,
									  const z3::expr_vector                            &dec_vars_T,
									  std::vector<Rational>                            &dec_values_X,
									  std::vector<Rational>                            &dec_values_Y,
									  std::vector<Rational>                            &dec_values_T,
									  const std::vector<int>                           &fixed,
									  const std::vector<int>                           &undecided,
									  const string_map                                 &dec_var_names_map,
									  const std::vector<Slic3r::Polygon>               &polygons,
									  const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
									  const z3::expr_vector                            &presence_constraints,
									  const ProgressRange                              &progress_range,
									  std::function<void(int)>                          progress_callback);
    

/*----------------------------------------------------------------*/

void augment_TemporalSpread(const SolverConfiguration &solver_configuration,
			    std::vector<Rational>     &dec_values_T,
			    const std::vector<int>    &decided_polygons);


bool optimize_SubglobalPolygonNonoverlapping(const SolverConfiguration          &solver_configuration,
					     std::vector<Rational>              &dec_values_X,
					     std::vector<Rational>              &dec_values_Y,
					     const std::vector<Slic3r::Polygon> &polygons,
					     const std::vector<int>             &undecided_polygons,
					     std::vector<int>                   &decided_polygons,
					     std::vector<int>                   &remaining_polygons);

bool optimize_SubglobalSequentialPolygonNonoverlapping(const SolverConfiguration          &solver_configuration,
						       std::vector<Rational>              &dec_values_X,
						       std::vector<Rational>              &dec_values_Y,
						       std::vector<Rational>              &dec_values_T,
						       const std::vector<Slic3r::Polygon> &polygons,
						       const std::vector<Slic3r::Polygon> &unreachable_polygons,
						       const std::vector<int>             &undecided_polygons,
						       std::vector<int>                   &decided_polygons,
						       std::vector<int>                   &remaining_polygons);

bool optimize_SubglobalSequentialPolygonNonoverlapping(const SolverConfiguration                        &solver_configuration,
						       std::vector<Rational>                            &dec_values_X,
						       std::vector<Rational>                            &dec_values_Y,
						       std::vector<Rational>                            &dec_values_T,
						       const std::vector<Slic3r::Polygon>               &polygons,
						       const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
						       const std::vector<int>                           &undecided_polygons,
						       std::vector<int>                                 &decided_polygons,
						       std::vector<int>                                 &remaining_polygons);

bool optimize_SubglobalSequentialPolygonNonoverlappingCentered(const SolverConfiguration          &solver_configuration,
							       std::vector<Rational>              &dec_values_X,
							       std::vector<Rational>              &dec_values_Y,
							       std::vector<Rational>              &dec_values_T,
							       const std::vector<Slic3r::Polygon> &polygons,
							       const std::vector<Slic3r::Polygon> &unreachable_polygons,
							       const std::vector<int>             &undecided_polygons,
							       std::vector<int>                   &decided_polygons,
							       std::vector<int>                   &remaining_polygons);

bool optimize_SubglobalSequentialPolygonNonoverlappingCentered(const SolverConfiguration                        &solver_configuration,
							       std::vector<Rational>                            &dec_values_X,
							       std::vector<Rational>                            &dec_values_Y,
							       std::vector<Rational>                            &dec_values_T,
							       const std::vector<Slic3r::Polygon>               &polygons,
							       const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
							       const std::vector<int>                           &undecided_polygons,
							       std::vector<int>                                 &decided_polygons,
							       std::vector<int>                                 &remaining_polygons);

bool optimize_SubglobalSequentialPolygonNonoverlappingBinaryCentered(const SolverConfiguration          &solver_configuration,
								     std::vector<Rational>              &dec_values_X,
								     std::vector<Rational>              &dec_values_Y,
								     std::vector<Rational>              &dec_values_T,
								     const std::vector<Slic3r::Polygon> &polygons,
								     const std::vector<Slic3r::Polygon> &unreachable_polygons,
								     const std::vector<int>             &undecided_polygons,
								     std::vector<int>                   &decided_polygons,
								     std::vector<int>                   &remaining_polygons);

bool optimize_SubglobalSequentialPolygonNonoverlappingBinaryCentered(const SolverConfiguration                        &solver_configuration,
								     std::vector<Rational>                            &dec_values_X,
								     std::vector<Rational>                            &dec_values_Y,
								     std::vector<Rational>                            &dec_values_T,
								     const std::vector<Slic3r::Polygon>               &polygons,
								     const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
								     const std::vector<int>                           &undecided_polygons,
								     std::vector<int>                                 &decided_polygons,
								     std::vector<int>                                 &remaining_polygons);

bool optimize_SubglobalConsequentialPolygonNonoverlappingBinaryCentered(const SolverConfiguration          &solver_configuration,
									std::vector<Rational>              &dec_values_X,
									std::vector<Rational>              &dec_values_Y,
									std::vector<Rational>              &dec_values_T,
									const std::vector<Slic3r::Polygon> &polygons,
									const std::vector<Slic3r::Polygon> &unreachable_polygons,
									const std::vector<bool>            &lepox_to_next,
									bool                                trans_bed_lepox,
									const std::vector<int>             &undecided_polygons,
									std::vector<int>                   &decided_polygons,
									std::vector<int>                   &remaining_polygons,
									int                                 objects_done,
									int                                 total_objects,
									std::function<void(int)>            progress_callback = [](int progress){});

bool optimize_SubglobalConsequentialPolygonNonoverlappingBinaryCentered(const SolverConfiguration                        &solver_configuration,
									std::vector<Rational>                            &dec_values_X,
									std::vector<Rational>                            &dec_values_Y,
									std::vector<Rational>                            &dec_values_T,
									const std::vector<Slic3r::Polygon>               &polygons,
									const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
									const std::vector<bool>                          &lepox_to_next,
									bool                                              trans_bed_lepox,									
									const std::vector<int>                           &undecided_polygons,
									std::vector<int>                                 &decided_polygons,
									std::vector<int>                                 &remaining_polygons,
									int                                              &progress_object_phases_done,
									int                                               progress_total_object_phases,
									std::function<void(int)>                          progress_callback = [](int progress){});

bool optimize_SubglobalConsequentialPolygonNonoverlappingBinaryCentered(const SolverConfiguration                        &solver_configuration,
									std::vector<Rational>                            &dec_values_X,
									std::vector<Rational>                            &dec_values_Y,
									std::vector<Rational>                            &dec_values_T,
									const std::vector<SolvableObject>                &solvable_objects,
									bool                                              trans_bed_lepox,
									std::vector<int>                                 &decided_polygons,
									std::vector<int>                                 &remaining_polygons,
									int                                              &progress_object_phases_done,
									int                                               progress_total_object_phases,
									std::function<void(int)>                          progress_callback = [](int progress){});

bool optimize_SubglobalConsequentialPolygonNonoverlappingViaTactic(const SolverConfiguration         &solver_configuration,
								   std::vector<Rational>             &dec_values_X,
								   std::vector<Rational>             &dec_values_Y,
								   std::vector<Rational>             &dec_values_T,
								   const std::vector<SolvableObject> &solvable_objects,
								   bool                               trans_bed_lepox,
								   std::vector<int>                  &decided_polygons,
								   std::vector<int>                  &remaining_polygons,
								   int                               &progress_object_phases_done,
								   int                                progress_total_object_phases,
								   BoxOptimizationTactic              box_optimization_Tactic,
								   PolygonOptimizationTactic          polygon_optimization_Tactic,
								   std::function<void(int)>           progress_callback);

bool optimize_SubglobalConsequentialPolygonWithoutWipeTowerNonoverlappingBinaryCentered(const SolverConfiguration         &solver_configuration,
											std::vector<Rational>             &dec_values_X,
											std::vector<Rational>             &dec_values_Y,
											std::vector<Rational>             &dec_values_T,
											const std::vector<SolvableObject> &solvable_objects,
											bool                               trans_bed_lepox,
											std::vector<int>                  &decided_polygons,
											std::vector<int>                  &remaining_polygons,
											int                               &progress_object_phases_done,
											int                                progress_total_object_phases,
											std::function<void(int)>           progress_callback = [](int progress){});

bool optimize_SubglobalConsequentialPolygonWithoutWipeTowerNonoverlappingViaTactic(const SolverConfiguration         &solver_configuration,
										   std::vector<Rational>             &dec_values_X,
										   std::vector<Rational>             &dec_values_Y,
										   std::vector<Rational>             &dec_values_T,
										   const std::vector<SolvableObject> &solvable_objects,
										   bool                               trans_bed_lepox,
										   std::vector<int>                  &decided_polygons,
										   std::vector<int>                  &remaining_polygons,
										   int                               &progress_object_phases_done,
										   int                                progress_total_object_phases,
										   BoxOptimizationTactic              box_optimization_Tactic,
										   PolygonOptimizationTactic          polygon_optimization_Tactic,
										   std::function<void(int)>           progress_callback = [](int progress){});
   											 
bool optimize_SubglobalConsequentialPolygonWithWipeTowerNonoverlappingBinaryCentered(const SolverConfiguration         &solver_configuration,
										     std::vector<Rational>             &dec_values_X,
										     std::vector<Rational>             &dec_values_Y,
										     std::vector<Rational>             &dec_values_T,
										     const std::vector<SolvableObject> &solvable_objects,
										     bool                               trans_bed_lepox,
										     std::vector<int>                  &decided_polygons,
										     std::vector<int>                  &remaining_polygons,
										     int                               &progress_object_phases_done,
										     int                                progress_total_object_phases,
										     std::function<void(int)>           progress_callback = [](int progress){});

bool optimize_SubglobalConsequentialPolygonWithWipeTowerNonoverlappingViaTactic(const SolverConfiguration         &solver_configuration,
										std::vector<Rational>             &dec_values_X,
										std::vector<Rational>             &dec_values_Y,
										std::vector<Rational>             &dec_values_T,
										const std::vector<SolvableObject> &solvable_objects,
										bool                               trans_bed_lepox,
										std::vector<int>                  &decided_polygons,
										std::vector<int>                  &remaining_polygons,
										int                               &progress_object_phases_done,
										int                                progress_total_object_phases,
										BoxOptimizationTactic              box_optimization_Tactic,
										PolygonOptimizationTactic          polygon_optimization_Tactic,
										std::function<void(int)>           progress_callback = [](int progress){});
    

/*----------------------------------------------------------------*/

} // namespace Sequential


/*----------------------------------------------------------------*/

#endif /* __SEQ_SEQUENTIAL_HPP__ */
