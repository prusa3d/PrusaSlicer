/*================================================================*/
/*
 * Author:  Pavel Surynek, 2023 - 2025
 * Company: Prusa Research
 *
 * File:    seq_interface.cpp
 *
 * Interface of the sequential printing SMT model for Prusa Slic3r
 */
/*================================================================*/

#include <future>

#include "libslic3r/Print.hpp"

#include "seq_defs.hpp"

#include "seq_sequential.hpp"
#include "seq_preprocess.hpp"
#include "libseqarrange/seq_interface.hpp"


/*----------------------------------------------------------------*/

namespace Sequential
{


    

/*----------------------------------------------------------------*/

const int SEQ_OBJECT_GROUP_SIZE                   =  4;
const int SEQ_FIXED_OBJECT_GROUPING_LIMIT         = 64;
const int SEQ_SCHEDULING_TEMPORAL_SPREAD          = 16;

const int SEQ_BOUNDING_BOX_SIZE_OPTIMIZATION_STEP =  4;
const int SEQ_MINIMUM_BOUNDING_BOX_SIZE           = 16;

const int SEQ_MAX_REFINES                         =  2;
    
//const int SEQ_DEFAULT_NUMBER_OF_THREADS           =  1;
const int SEQ_DEFAULT_NUMBER_OF_THREADS           = 20;


/*----------------------------------------------------------------*/
    
enum PrinterType
{
    SEQ_PRINTER_TYPE_UNDEFINED,
    SEQ_PRINTER_TYPE_PRUSA_MINI,    
    SEQ_PRINTER_TYPE_PRUSA_MK3S,
    SEQ_PRINTER_TYPE_PRUSA_MK4,
    SEQ_PRINTER_TYPE_PRUSA_XL
};
    
    
const int SEQ_PRUSA_MK3S_X_SIZE = 2500;
const int SEQ_PRUSA_MK3S_Y_SIZE = 2100;    
    
const coord_t SEQ_PRUSA_MK3S_NOZZLE_LEVEL   = 0;
const coord_t SEQ_PRUSA_MK3S_EXTRUDER_LEVEL = 2000000;
const coord_t SEQ_PRUSA_MK3S_HOSE_LEVEL     = 18000000;
const coord_t SEQ_PRUSA_MK3S_GANTRY_LEVEL   = 26000000;
  
const int SEQ_PRUSA_MK4_X_SIZE = 2500;
const int SEQ_PRUSA_MK4_Y_SIZE = 2100;    

const coord_t SEQ_PRUSA_MK4_NOZZLE_LEVEL   = 0;
const coord_t SEQ_PRUSA_MK4_EXTRUDER_LEVEL = 2000000;
const coord_t SEQ_PRUSA_MK4_HOSE_LEVEL     = 18000000;
const coord_t SEQ_PRUSA_MK4_GANTRY_LEVEL   = 26000000;

const int SEQ_PRUSA_XL_X_SIZE = 3600;
const int SEQ_PRUSA_XL_Y_SIZE = 3600;    
    
const coord_t SEQ_PRUSA_XL_NOZZLE_LEVEL   = 0;
const coord_t SEQ_PRUSA_XL_EXTRUDER_LEVEL = 2000000;
const coord_t SEQ_PRUSA_XL_HOSE_LEVEL     = 18000000;
const coord_t SEQ_PRUSA_XL_GANTRY_LEVEL   = 26000000;        


/*----------------------------------------------------------------*/
    
bool PrinterGeometry::convert_Geometry2PlateBounds(Slic3r::BoundingBox &plate_bounding_box, Slic3r::Polygon &plate_bounding_polygon) const
{
    BoundingBox plate_box = get_extents(plate);
    
    if (fabs(plate.area() - plate_box.polygon().area()) > EPSILON)
    {
	for (unsigned int i = 0; i < plate.points.size(); ++i)
	{
	    plate_bounding_polygon.points.insert(plate_bounding_polygon.points.begin() + i, Point(plate.points[i].x() / SEQ_SLICER_SCALE_FACTOR,
												  plate.points[i].y() / SEQ_SLICER_SCALE_FACTOR));
	}
	plate_bounding_polygon.make_counter_clockwise();    	
	return false;
    }
    else
    {	
	plate_bounding_box = BoundingBox({ plate_box.min.x() / SEQ_SLICER_SCALE_FACTOR, plate_box.min.y() / SEQ_SLICER_SCALE_FACTOR },
					 { plate_box.max.x() / SEQ_SLICER_SCALE_FACTOR, plate_box.max.y() / SEQ_SLICER_SCALE_FACTOR });

	return true;	
    }
}
    
    
/*----------------------------------------------------------------*/
    
SolverConfiguration::SolverConfiguration()
    : bounding_box_size_optimization_step(SEQ_BOUNDING_BOX_SIZE_OPTIMIZATION_STEP)
    , minimum_bounding_box_size(SEQ_MINIMUM_BOUNDING_BOX_SIZE)
    , max_refines(SEQ_MAX_REFINES)
    , object_group_size(SEQ_OBJECT_GROUP_SIZE)
    , fixed_object_grouping_limit(SEQ_FIXED_OBJECT_GROUPING_LIMIT)
    , temporal_spread(SEQ_SCHEDULING_TEMPORAL_SPREAD)
    , decimation_precision(SEQ_DECIMATION_PRECISION_LOW)
    , optimization_timeout(SEQ_Z3_SOLVER_TIMEOUT)
    , semi_sequential_wipe_tower(false)
    , allow_object_rotations(false)      
    , number_of_threads(SEQ_DEFAULT_NUMBER_OF_THREADS)
{
	/* nothing */
}


SolverConfiguration::SolverConfiguration(const PrinterGeometry &printer_geometry)
    : bounding_box_size_optimization_step(SEQ_BOUNDING_BOX_SIZE_OPTIMIZATION_STEP)
    , minimum_bounding_box_size(SEQ_MINIMUM_BOUNDING_BOX_SIZE)
    , max_refines(SEQ_MAX_REFINES)      
    , object_group_size(SEQ_OBJECT_GROUP_SIZE)
    , fixed_object_grouping_limit(SEQ_FIXED_OBJECT_GROUPING_LIMIT)
    , temporal_spread(SEQ_SCHEDULING_TEMPORAL_SPREAD)
    , decimation_precision(SEQ_DECIMATION_PRECISION_LOW)
    , optimization_timeout(SEQ_Z3_SOLVER_TIMEOUT)
    , semi_sequential_wipe_tower(false)
    , allow_object_rotations(false)
    , number_of_threads(SEQ_DEFAULT_NUMBER_OF_THREADS)      
{
    setup(printer_geometry);
}

    
double SolverConfiguration::convert_DecimationPrecision2Tolerance(DecimationPrecision decimation_precision)
{
    switch (decimation_precision)
    {
    case SEQ_DECIMATION_PRECISION_UNDEFINED:
    {
	return SEQ_DECIMATION_TOLERANCE_VALUE_UNDEFINED;	    
	break;
    }
    case SEQ_DECIMATION_PRECISION_LOW:
    {
	return SEQ_DECIMATION_TOLERANCE_VALUE_HIGH;
	break;
    }	
    case SEQ_DECIMATION_PRECISION_HIGH:
    {
	return SEQ_DECIMATION_TOLERANCE_VALUE_LOW;
	break;
    }
    default:
    {
	break;
    }
    }
    return SEQ_DECIMATION_TOLERANCE_VALUE_UNDEFINED;	
}

       
void SolverConfiguration::setup(const PrinterGeometry &printer_geometry)
{
    printer_geometry.convert_Geometry2PlateBounds(plate_bounding_box, plate_bounding_polygon);
}

    
void SolverConfiguration::set_DecimationPrecision(DecimationPrecision _decimation_precision)
{
    decimation_precision = _decimation_precision;
}

    
void SolverConfiguration::set_ObjectGroupSize(int _object_group_size)
{
    object_group_size = _object_group_size;
}
    
    
/*----------------------------------------------------------------*/


bool check_ScheduledObjectsForSequentialPrintability(const SolverConfiguration         &solver_configuration,
						     const PrinterGeometry             &printer_geometry,
						     const std::vector<ObjectToPrint>  &objects_to_print,
						     const std::vector<ScheduledPlate> &scheduled_plates)
{
    if (check_ScheduledObjectsForSequentialConflict(solver_configuration,
						    printer_geometry,
						    objects_to_print,
						    scheduled_plates))
    {
	return false;
    }
    return true;
}
    

std::optional<std::pair<int, int> > check_ScheduledObjectsForSequentialConflict(const SolverConfiguration         &solver_configuration,
										const PrinterGeometry             &printer_geometry,
										const std::vector<ObjectToPrint>  &objects_to_print,
										const std::vector<ScheduledPlate> &scheduled_plates)
{
    std::vector<Slic3r::Polygon> polygons;
    std::vector<std::vector<Slic3r::Polygon> > unreachable_polygons;

    int wipe_tower_index = -1;
    std::map<int, int> flat_index_map;
    std::map<int, double> yaw_angles;

    for (const auto& scheduled_plate: scheduled_plates)
    {
	for (const auto& scheduled_object: scheduled_plate.scheduled_objects)
	{
	    yaw_angles[scheduled_object.id] = scheduled_object.yaw;
	}
    }
    for (unsigned int i = 0; i < objects_to_print.size(); ++i)
    {
	std::vector<Slic3r::Polygon> convex_level_polygons;	    
	std::vector<Slic3r::Polygon> box_level_polygons;

	std::vector<std::vector<Slic3r::Polygon> > extruder_convex_level_polygons;	    
	std::vector<std::vector<Slic3r::Polygon> > extruder_box_level_polygons;	
	
	std::vector<Slic3r::Polygon> scale_down_unreachable_polygons;
	Polygon scale_down_object_polygon;

	if (objects_to_print[i].id < 0)
	{
	    wipe_tower_index = i;
	}
	flat_index_map[objects_to_print[i].id] = i;	
	    
	prepare_ExtruderPolygons(solver_configuration,
				 printer_geometry,
				 objects_to_print[i],
				 convex_level_polygons,
				 box_level_polygons,
				 extruder_convex_level_polygons,
				 extruder_box_level_polygons,
				 false);

	if (solver_configuration.allow_object_rotations && objects_to_print[i].id >= 0)
	{
	    double yaw;
	    if ((yaw = yaw_angles[objects_to_print[i].id]) > 0.0)
	    {
		prepare_ObjectPolygonsWithSpecificRotation(solver_configuration,
							   convex_level_polygons,
							   box_level_polygons,
							   extruder_convex_level_polygons,
							   extruder_box_level_polygons,
							   scale_down_object_polygon,
							   scale_down_unreachable_polygons,
							   yaw);
	    }
	    else
	    {
		prepare_ObjectPolygons(solver_configuration,
				       convex_level_polygons,
				       box_level_polygons,
				       extruder_convex_level_polygons,
				       extruder_box_level_polygons,
				       scale_down_object_polygon,
				       scale_down_unreachable_polygons);		
	    }
	}
	else
	{
	    prepare_ObjectPolygons(solver_configuration,
				   convex_level_polygons,
				   box_level_polygons,
				   extruder_convex_level_polygons,
				   extruder_box_level_polygons,
				   scale_down_object_polygon,
				   scale_down_unreachable_polygons);
	}
	
	unreachable_polygons.push_back(scale_down_unreachable_polygons);
	polygons.push_back(scale_down_object_polygon);       
    }
    
    for (const auto& scheduled_plate: scheduled_plates)
    {
	int time = SEQ_GROUND_PRESENCE_TIME;
	    
	std::vector<Slic3r::Polygon> plate_polygons;
	std::vector<std::vector<Slic3r::Polygon> > plate_unreachable_polygons;

	std::vector<Rational> dec_values_X;
	std::vector<Rational> dec_values_Y;
	std::vector<Rational> dec_values_T;
	
	for (const auto& scheduled_object: scheduled_plate.scheduled_objects)
	{   
	    const auto& flat_index = flat_index_map.find(scheduled_object.id)->second;
	    assert(!objects_to_print[flat_index].pgns_at_height.empty());

	    /*
	    if (!check_PolygonPositionWithinPlate(solver_configuration,
						  SEQ_SLICER_SCALE_FACTOR,
						  scheduled_object.x,
						  scheduled_object.y,
						  objects_to_print[flat_index].pgns_at_height[0].second))
	    {
                #ifdef DEBUG
		{
		    printf("Object placed outside plate.\n");
		}
	        #endif
		return false;
	    }
	    */

	    if (scheduled_object.id < 0)
	    {
		plate_polygons.push_back(polygons[wipe_tower_index]);
		plate_unreachable_polygons.push_back(unreachable_polygons[wipe_tower_index]);		
	    }
	    else
	    {
		plate_polygons.push_back(polygons[flat_index]);
		plate_unreachable_polygons.push_back(unreachable_polygons[flat_index]);
	    }
	    dec_values_X.push_back(scaleDown_CoordinateForSequentialSolver(scheduled_object.x));
	    dec_values_Y.push_back(scaleDown_CoordinateForSequentialSolver(scheduled_object.y));

	    time += 2 * solver_configuration.temporal_spread * solver_configuration.object_group_size;	    
	    dec_values_T.push_back(Rational(time));
	}

	#ifdef DEBUG
	{
	    printf("Point check ...\n");
	}
	#endif       

	if (solver_configuration.semi_sequential_wipe_tower)
	{
	    if (auto conflict = check_SemisequentialPointsOutsidePolygons(dec_values_X,
									  dec_values_Y,
									  dec_values_T,
									  plate_polygons,
									  plate_unreachable_polygons))
	    {
		return std::pair<int, int>(scheduled_plate.scheduled_objects[conflict.value().first].id, scheduled_plate.scheduled_objects[conflict.value().second].id);
	    }		    
	}
	else
	{
	    if (auto conflict = check_SequentialPointsOutsidePolygons(dec_values_X,
								      dec_values_Y,
								      dec_values_T,
								      plate_polygons,
								      plate_unreachable_polygons))
	    {
		return std::pair<int, int>(scheduled_plate.scheduled_objects[conflict.value().first].id, scheduled_plate.scheduled_objects[conflict.value().second].id);
	    }
	}

	#ifdef DEBUG
	{
	    printf("Point check ... finished\n");
	}
	#endif 

	#ifdef DEBUG
	{
	    printf("Line check ...\n");
	}
	#endif

	if (solver_configuration.semi_sequential_wipe_tower)
	{
	    if (auto conflict = check_SemisequentialPolygonLineIntersections(dec_values_X,
									     dec_values_Y,
									     dec_values_T,
									     plate_polygons,
									     plate_unreachable_polygons))
	    {
		return std::pair<int, int>(scheduled_plate.scheduled_objects[conflict.value().first].id, scheduled_plate.scheduled_objects[conflict.value().second].id);
	    }
	}
	else
	{
	    if (auto conflict = check_SequentialPolygonLineIntersections(dec_values_X,
									 dec_values_Y,
									 dec_values_T,
									 plate_polygons,
									 plate_unreachable_polygons))
	    {
		return std::pair<int, int>(scheduled_plate.scheduled_objects[conflict.value().first].id, scheduled_plate.scheduled_objects[conflict.value().second].id);
	    }	    
	}
	#ifdef DEBUG
	{
	    printf("Line check ... finished\n");
	}
	#endif
    }
    #ifdef DEBUG
    {
	printf("Seems to be printable (you can try physically).\n");
    }
    #endif
    
    return {};    
}


/*----------------------------------------------------------------*/


std::vector<ScheduledPlate> schedule_ObjectsForSequentialPrint(const SolverConfiguration        &solver_configuration,
							       const PrinterGeometry            &printer_geometry,
							       const std::vector<ObjectToPrint> &objects_to_print,
							       std::function<void(int)>          progress_callback)
{
    std::vector<ScheduledPlate> scheduled_plates;

    schedule_ObjectsForSequentialPrint(solver_configuration,
				       printer_geometry,
				       objects_to_print,
				       scheduled_plates,
				       progress_callback);
    return scheduled_plates;
}


bool is_scheduled(int i, const std::vector<int> &decided_polygons)
{
    for (unsigned int j = 0; j < decided_polygons.size(); ++j)
    {
	if (decided_polygons[j] == i)
	{
	    return true;
	}
    }
    return false;
}


Slic3r::Polygon make_PolygonFromWipeTower(const WipeTowerData &wipe_tower_data)
{
    coord_t width = scaled(wipe_tower_data.width);
    coord_t depth = scaled(wipe_tower_data.depth);

    coord_t max_depth = 0;
    
    for (const auto& z_and_depth_pair: wipe_tower_data.z_and_depth_pairs)
    {
	coord_t d = scaled(z_and_depth_pair.second);
	
        #ifdef DEBUG
	{
	    printf("Wipe tower depth: %d\n", d);
	}	
	#endif
	
	if (max_depth < d)
	{
	    max_depth = d;
	}
    }
    if (depth > max_depth)
    {
	max_depth = depth;
    }

    Polygon wipe_tower_polygon = { { 0, 0 },
				   { width + SEQ_WIPE_TOWER_PROTECTION_ZONE, 0 },
				   { width + SEQ_WIPE_TOWER_PROTECTION_ZONE, max_depth + SEQ_WIPE_TOWER_PROTECTION_ZONE },
				   { 0, max_depth + SEQ_WIPE_TOWER_PROTECTION_ZONE } };

    return wipe_tower_polygon;
}


ObjectToPrint convert_WipeTower2ObjectToPrint(const WipeTowerData &wipe_tower_data)
{
    ObjectToPrint wipe_tower_object;

    wipe_tower_object.id = -1;
    wipe_tower_object.total_height = scaled(wipe_tower_data.height);

    Slic3r::Polygon wipe_tower_polygon = make_PolygonFromWipeTower(wipe_tower_data);
    wipe_tower_object.pgns_at_height.push_back({0, wipe_tower_polygon});

    return wipe_tower_object;
}


std::vector<ScheduledPlate> schedule_ObjectsForSequentialPrint_viaTactic(const SolverConfiguration        &solver_configuration,
									 const PrinterGeometry            &printer_geometry,
									 const std::vector<ObjectToPrint> &objects_to_print,
									 BoxOptimizationTactic             box_optimization_Tactic,
									 PolygonOptimizationTactic         polygon_optimization_Tactic,
									 std::function<void(int)>          progress_callback)
{
    #ifdef PROFILE
    clock_t start, finish;
    start = clock();	
    #endif

    #ifdef DEBUG
    {
	printf("Sequential scheduling/arranging ...\n");
    }
    #endif

    std::vector<ScheduledPlate> scheduled_plates;    

    std::map<int, int> original_id_map;
    std::map<int, double> yaw_angles;
    std::vector<SolvableObject> solvable_objects;

    #ifdef DEBUG
    {
	printf("  Preparing objects ...\n");
    }
    #endif

    int wipe_tower_index = -1;
    
    for (unsigned int i = 0; i < objects_to_print.size(); ++i)
    {
	if (objects_to_print[i].id < 0)
	{
	    wipe_tower_index = i;
	}
	std::vector<Slic3r::Polygon> convex_level_polygons;	    
	std::vector<Slic3r::Polygon> box_level_polygons;

	std::vector<std::vector<Slic3r::Polygon> > extruder_convex_level_polygons;	    
	std::vector<std::vector<Slic3r::Polygon> > extruder_box_level_polygons;	

	SolvableObject solvable_object;
	original_id_map[i] = objects_to_print[i].id;

	prepare_ExtruderPolygons(solver_configuration,
				 printer_geometry,
				 objects_to_print[i],
				 convex_level_polygons,
				 box_level_polygons,
				 extruder_convex_level_polygons,
				 extruder_box_level_polygons,
				 true);

	if (solver_configuration.allow_object_rotations && objects_to_print[i].id >= 0)
	{
	    double yaw = prepare_ObjectPolygonsWithOptimalRotation(solver_configuration,
								   convex_level_polygons,
								   box_level_polygons,
								   extruder_convex_level_polygons,
								   extruder_box_level_polygons,
								   solvable_object.polygon,
								   solvable_object.unreachable_polygons);
	    if (yaw > 0.0)
	    {
		yaw_angles[objects_to_print[i].id] = yaw;
	    }
	    else
	    {
		prepare_ObjectPolygons(solver_configuration,
				       convex_level_polygons,
				       box_level_polygons,
				       extruder_convex_level_polygons,
				       extruder_box_level_polygons,
				       solvable_object.polygon,
				       solvable_object.unreachable_polygons);		
		yaw_angles[objects_to_print[i].id] = 0.0;		
	    }
	}
	else
	{
	    prepare_ObjectPolygons(solver_configuration,
				   convex_level_polygons,
				   box_level_polygons,
				   extruder_convex_level_polygons,
				   extruder_box_level_polygons,
				   solvable_object.polygon,
				   solvable_object.unreachable_polygons);
	    yaw_angles[objects_to_print[i].id] = 0.0;
	}

	solvable_object.id = objects_to_print[i].id;
	solvable_object.lepox_to_next = objects_to_print[i].glued_to_next;

    	solvable_objects.push_back(solvable_object);
    }
    
    /* only for testing, making fake wipe tower, first object declared to be a wipe tower */
    /*
    if (solver_configuration.semi_sequential_wipe_tower)
    {
	solvable_objects[0].id = -1;
	solvable_objects[0].lepox_to_next = false;	
	original_id_map[0] = -1;
	wipe_tower_index = 0;
    }
    */

    std::vector<int> remaining_polygons;
    std::vector<int> decided_polygons;

    std::vector<Rational> poly_positions_X;
    std::vector<Rational> poly_positions_Y;
    std::vector<Rational> times_T;

    #ifdef DEBUG
    {
	printf("  Preparing objects ... finished\n");
    }
    #endif

    int progress_object_phases_done = 0;
    int progress_object_phases_total = SEQ_MAKE_EXTRA_PROGRESS((objects_to_print.size() * SEQ_PROGRESS_PHASES_PER_OBJECT));

    bool trans_bed_lepox = false;
    
    do
    {
	ScheduledPlate scheduled_plate;
		
	decided_polygons.clear();
	remaining_polygons.clear();

	#ifdef DEBUG
	{
	    printf("  Object scheduling/arranging ...\n");
	}
	#endif
	
	bool optimized;

	optimized = optimize_SubglobalConsequentialPolygonNonoverlappingViaTactic(solver_configuration,
										  poly_positions_X,
										  poly_positions_Y,
										  times_T,
										  solvable_objects,
										  trans_bed_lepox,
										  decided_polygons,
										  remaining_polygons,
										  progress_object_phases_done,
										  progress_object_phases_total,
										  box_optimization_Tactic,
										  polygon_optimization_Tactic,
										  progress_callback);
	
	#ifdef DEBUG
	{
	    printf("  Object scheduling/arranging ... finished\n");
	}
	#endif
	
	if (optimized)
	{
	    if (wipe_tower_index >= 0 && decided_polygons.size() <= 1)
	    {
		throw std::runtime_error("COMPLETE SCHEDULING FAILURE (WIPE TOWER SCHEDULED ONLY)");		
	    }
	    
	    #ifdef DEBUG
	    {	    
		printf("Polygon positions:\n");
		for (unsigned int i = 0; i < decided_polygons.size(); ++i)
		{
		    printf("  [ID:%d,RID:%d] x:%.3f, y:%.3f (t:%.3f)\n",
			   original_id_map[decided_polygons[i]],
			   decided_polygons[i],
			   poly_positions_X[decided_polygons[i]].as_double(),
			   poly_positions_Y[decided_polygons[i]].as_double(),
			   times_T[decided_polygons[i]].as_double());
		}
		printf("Remaining polygons: %ld\n", remaining_polygons.size());
		for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
		{
		    printf("  ID:%d\n", original_id_map[remaining_polygons[i]]);
		}
	    }
	    #endif

	    bool split = false;
	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		if (solvable_objects[i].lepox_to_next && !is_scheduled(i + 1, decided_polygons))
		{
		    split = true;
		    break;
		}
	    }
	    if (split)
	    {
		trans_bed_lepox = true;
		#ifdef DEBUG
		{
		    printf("Lopoxed group split, implies trans-bed lepox\n");
		}
		#endif
	    }
	    else
	    {
		trans_bed_lepox = false;
	    }
	    std::map<double, int> scheduled_polygons;
	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {		
		scheduled_polygons.insert(std::pair<double, int>(times_T[decided_polygons[i]].as_double(), decided_polygons[i]));
	    }
	    for (const auto& scheduled_polygon: scheduled_polygons)
	    {
		coord_t X, Y;
		
		scaleUp_PositionForSlicer(poly_positions_X[scheduled_polygon.second],
					  poly_positions_Y[scheduled_polygon.second],
					  X,
					  Y);
		
		const auto& original_index = original_id_map.find(scheduled_polygon.second);
		scheduled_plate.scheduled_objects.push_back(ScheduledObject(original_index->second, X, Y, yaw_angles[original_index->second]));
		/* workaround concerning fake wipe tower, only for testing */
		/*
		if (original_index->second >= 0)
		{
		    scheduled_plate.scheduled_objects.push_back(ScheduledObject(original_index->second, X, Y));
		}
		else
		{
		    if (remaining_polygons.empty())
		    {
			scheduled_plate.scheduled_objects.push_back(ScheduledObject(objects_to_print[0].id, X, Y));
		    }
		}
		*/
	    }
	}
	else
	{
	    #ifdef DEBUG
	    {	    	    
		printf("Polygon sequential schedule optimization FAILED.\n");
	    }
	    #endif

	    throw std::runtime_error("COMPLETE SCHEDULING FAILURE (UNABLE TO SCHEDULE EVEN SINGLE OBJECT)");
	}
	#ifdef PROFILE
	{
	    finish = clock();
	}
	#endif
	
        #ifdef PROFILE
	{	    
	    printf("Intermediate CPU time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
	}
	#endif

	std::vector<SolvableObject> next_solvable_objects;
	std::map<int, int> next_original_id_map;

	if (!remaining_polygons.empty())
	{
	    for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
	    {
		next_solvable_objects.push_back(solvable_objects[remaining_polygons[i]]);
		next_original_id_map[i] = original_id_map[remaining_polygons[i]];	    
	    }
	    if (wipe_tower_index >= 0)
	    {
		next_solvable_objects.push_back(solvable_objects[wipe_tower_index]); /* wipe tower goes to next plate again */
		wipe_tower_index = next_solvable_objects.size() - 1;		
		next_original_id_map[wipe_tower_index] = -1; /* id of wipe tower */
	    }
	    solvable_objects = next_solvable_objects;
	    original_id_map = next_original_id_map;
	}
	scheduled_plates.push_back(scheduled_plate);
    }
    while (!remaining_polygons.empty());

    progress_callback(SEQ_PROGRESS_RANGE);

    #ifdef PROFILE
    {
	finish = clock();
    }
    #endif

    #ifdef DEBUG
    {	    
	printf("Sequential scheduling/arranging ... finished\n");
    }
    #endif
    
    #ifdef PROFILE
    {
	printf("Total CPU time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif

    return scheduled_plates;
}


void schedule_ObjectsForSequentialPrint(const SolverConfiguration        &solver_configuration,
					const PrinterGeometry            &printer_geometry,
					const std::vector<ObjectToPrint> &objects_to_print,
					std::vector<ScheduledPlate>      &scheduled_plates,
					std::function<void(int)>          progress_callback)
{
    scheduled_plates = schedule_ObjectsForSequentialPrint_viaTactic(solver_configuration,
								    printer_geometry,
								    objects_to_print,
								    optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
								    optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered,
								    progress_callback);
}


int find_BestSequentialSchedule(const std::vector<std::vector<ScheduledPlate> > &portfolio_of_scheduled_plates)
{
    int best_schedule = 0;
    
    for (unsigned int i = 1; i < portfolio_of_scheduled_plates.size(); ++i)
    {
	if (portfolio_of_scheduled_plates[best_schedule].size() > portfolio_of_scheduled_plates[i].size())
	{
	    best_schedule = i;
	}
	else
	{
	    if (portfolio_of_scheduled_plates[best_schedule].size() == portfolio_of_scheduled_plates[i].size())
	    {
		if (portfolio_of_scheduled_plates[best_schedule].back().scheduled_objects.size() > portfolio_of_scheduled_plates[i].back().scheduled_objects.size())
		{
		    best_schedule = i;		
		}
	    }
	    
	}
    }
    return best_schedule;
}


std::vector<ScheduledPlate> schedule_ObjectsForSequentialPrint_viaOrderingPortfolio_(const SolverConfiguration        &solver_configuration,
										     const PrinterGeometry            &printer_geometry,
										     const std::vector<ObjectToPrint> &objects_to_print,
										     std::function<void(int)>          progress_callback)
{
    const int PORTFOLIO_SIZE = 4;
    
    std::vector<std::vector<ScheduledPlate> > portfolio_of_scheduled_plates;
    std::vector<std::future<std::vector<ScheduledPlate> > > portfolio_of_futures;

    portfolio_of_futures.resize(PORTFOLIO_SIZE);    
    portfolio_of_scheduled_plates.resize(PORTFOLIO_SIZE);

    std::vector<std::vector<ObjectToPrint> > portfolio_objects_to_print;
    portfolio_objects_to_print.resize(PORTFOLIO_SIZE);

    portfolio_objects_to_print[0] = objects_to_print;
    
    portfolio_objects_to_print[1] = objects_to_print;
    std::sort(portfolio_objects_to_print[1].begin(), portfolio_objects_to_print[1].end(),
	      [](const ObjectToPrint &object_A, const ObjectToPrint &object_B) { return object_A.total_height < object_B.total_height; } );
    
    portfolio_objects_to_print[2] = objects_to_print;
    std::sort(portfolio_objects_to_print[2].begin(), portfolio_objects_to_print[2].end(),
	      [](const ObjectToPrint &object_A, const ObjectToPrint &object_B) { return object_A.total_height > object_B.total_height; } );
    
    portfolio_objects_to_print[3] = objects_to_print;
    std::random_shuffle(portfolio_objects_to_print[3].begin(), portfolio_objects_to_print[3].end());

    auto portfolio_progress_callback = [&](int progress)
    {
	static int best_progress = -1;
    
	std::mutex progress_mutex;
	std::lock_guard<std::mutex> progress_guard(progress_mutex);
	
	if (progress < 0)
	{
	    best_progress = 0;
	}
	else
	{
	    if (progress > best_progress && progress < SEQ_PROGRESS_RANGE)
	    {
		best_progress = progress;
	    }
	}
	progress_callback(best_progress);		
    };
    portfolio_progress_callback(-1);

    for (unsigned int i = 0 ; i < PORTFOLIO_SIZE; ++i)
    {
	portfolio_of_futures[i] = std::async(schedule_ObjectsForSequentialPrint_viaTactic,
					     solver_configuration,
					     printer_geometry,
					     portfolio_objects_to_print[i],
					     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered,
					     portfolio_progress_callback);
    }

    for (int i = 0; i < PORTFOLIO_SIZE; ++i)
    {
	portfolio_of_scheduled_plates[i] = portfolio_of_futures[i].get();
    }
    progress_callback(SEQ_PROGRESS_RANGE);

    return portfolio_of_scheduled_plates[find_BestSequentialSchedule(portfolio_of_scheduled_plates)];    
}


std::vector<ScheduledPlate> schedule_ObjectsForSequentialPrint_viaOrderingPortfolio(const SolverConfiguration        &solver_configuration,
										    const PrinterGeometry            &printer_geometry,
										    const std::vector<ObjectToPrint> &objects_to_print,
										    std::function<void(int)>          progress_callback)
{
    struct OptimizationInputParameters {
	std::vector<ObjectToPrint> objects_to_print;
	BoxOptimizationTactic box_optimization_tactic;
	PolygonOptimizationTactic polygon_optimization_tactic;
    };
    
    std::vector<OptimizationInputParameters> optimization_input_parameters;

    const int ORDERING_PORTFOLIO_SIZE = 4;
    
    std::vector<std::vector<ScheduledPlate> > portfolio_of_scheduled_plates;
    std::vector<std::future<std::vector<ScheduledPlate> > > portfolio_of_futures;

    std::vector<ObjectToPrint> ascending_objects_to_print = objects_to_print;    
    std::sort(ascending_objects_to_print.begin(), ascending_objects_to_print.end(),
	      [](const ObjectToPrint &object_A, const ObjectToPrint &object_B) { return object_A.total_height < object_B.total_height; } );

    std::vector<ObjectToPrint> descending_objects_to_print = objects_to_print;        
    std::sort(descending_objects_to_print.begin(), descending_objects_to_print.end(),
	      [](const ObjectToPrint &object_A, const ObjectToPrint &object_B) { return object_A.total_height > object_B.total_height; } );

    std::vector<ObjectToPrint> shuffled_objects_to_print = objects_to_print;            
    std::random_shuffle(shuffled_objects_to_print.begin(), shuffled_objects_to_print.end());

    auto portfolio_progress_callback = [&](int progress)
    {
	static int best_progress = -1;
    
	std::mutex progress_mutex;
	std::lock_guard<std::mutex> progress_guard(progress_mutex);
	
	if (progress < 0)
	{
	    best_progress = 0;
	}
	else
	{
	    if (progress > best_progress && progress < SEQ_PROGRESS_RANGE)
	    {
		best_progress = progress;
	    }
	}
	progress_callback(best_progress);		
    };
    portfolio_progress_callback(-1);    

    /* Objects ordering and optimization tactics ordered from the most promissing to the least promising */
    optimization_input_parameters.push_back({objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered});
    optimization_input_parameters.push_back({ascending_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered});
    optimization_input_parameters.push_back({descending_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered});
    optimization_input_parameters.push_back({shuffled_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered});    

    for (int i = 0; i < MIN(solver_configuration.number_of_threads, ORDERING_PORTFOLIO_SIZE); ++i)
    {
	portfolio_of_futures.push_back(std::async(schedule_ObjectsForSequentialPrint_viaTactic,
						  solver_configuration,
						  printer_geometry,
						  optimization_input_parameters[i].objects_to_print,
						  optimization_input_parameters[i].box_optimization_tactic,
						  optimization_input_parameters[i].polygon_optimization_tactic,						  
						  portfolio_progress_callback));
    }
    
    for (unsigned int i = 0; i < portfolio_of_futures.size(); ++i)
    {
	portfolio_of_scheduled_plates.push_back(portfolio_of_futures[i].get());
    }
    progress_callback(SEQ_PROGRESS_RANGE);    
       
    return portfolio_of_scheduled_plates[find_BestSequentialSchedule(portfolio_of_scheduled_plates)];    
}


std::vector<ScheduledPlate> schedule_ObjectsForSequentialPrint_viaTacticPortfolio_(const SolverConfiguration        &solver_configuration,
										   const PrinterGeometry            &printer_geometry,
										   const std::vector<ObjectToPrint> &objects_to_print,
										   std::function<void(int)>          progress_callback)
{
    const int PORTFOLIO_SIZE = 5;
    
    std::vector<std::vector<ScheduledPlate> > portfolio_of_scheduled_plates;
    std::vector<std::future<std::vector<ScheduledPlate> > > portfolio_of_futures;

    portfolio_of_futures.resize(PORTFOLIO_SIZE);    
    portfolio_of_scheduled_plates.resize(PORTFOLIO_SIZE);

    auto portfolio_progress_callback = [&](int progress)
    {
	static int best_progress = -1;
    
	std::mutex progress_mutex;
	std::lock_guard<std::mutex> progress_guard(progress_mutex);
	
	if (progress < 0)
	{
	    best_progress = 0;
	}
	else
	{
	    if (progress > best_progress && progress < SEQ_PROGRESS_RANGE)
	    {
		best_progress = progress;
	    }
	}
	progress_callback(best_progress);		
    };
    portfolio_progress_callback(-1);
    
    int future_index = 0;

    portfolio_of_futures[future_index++] = std::async(schedule_ObjectsForSequentialPrint_viaTactic,
						      solver_configuration,
						      printer_geometry,
						      objects_to_print,
						      optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
						      optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered,
						      portfolio_progress_callback);            

    portfolio_of_futures[future_index++] = std::async(schedule_ObjectsForSequentialPrint_viaTactic,
						      solver_configuration,
						      printer_geometry,
						      objects_to_print,
						      optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMaxX,
						      optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMaxX,
						      portfolio_progress_callback);

    portfolio_of_futures[future_index++] = std::async(schedule_ObjectsForSequentialPrint_viaTactic,
						      solver_configuration,
						      printer_geometry,
						      objects_to_print,
						      optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMaxX,
						      optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMaxX,
						      portfolio_progress_callback);

    portfolio_of_futures[future_index++] = std::async(schedule_ObjectsForSequentialPrint_viaTactic,
						      solver_configuration,
						      printer_geometry,
						      objects_to_print,
						      optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMinX,
						      optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMinX,
						      portfolio_progress_callback);

    portfolio_of_futures[future_index++] = std::async(schedule_ObjectsForSequentialPrint_viaTactic,
						      solver_configuration,
						      printer_geometry,
						      objects_to_print,
						      optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMinX,
						      optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMinX,
						      portfolio_progress_callback);            

    for (int i = 0; i < future_index; ++i)
    {
	portfolio_of_scheduled_plates[i] = portfolio_of_futures[i].get();
    }
    progress_callback(SEQ_PROGRESS_RANGE);

    return portfolio_of_scheduled_plates[find_BestSequentialSchedule(portfolio_of_scheduled_plates)];
}


std::vector<ScheduledPlate> schedule_ObjectsForSequentialPrint_viaTacticPortfolio(const SolverConfiguration        &solver_configuration,
										  const PrinterGeometry            &printer_geometry,
										  const std::vector<ObjectToPrint> &objects_to_print,
										  std::function<void(int)>          progress_callback)
{
    struct OptimizationInputParameters {
	std::vector<ObjectToPrint> objects_to_print;
	BoxOptimizationTactic box_optimization_tactic;
	PolygonOptimizationTactic polygon_optimization_tactic;
    };
    
    std::vector<OptimizationInputParameters> optimization_input_parameters;

    const int TACTIC_PORTFOLIO_SIZE = 5;
    
    std::vector<std::vector<ScheduledPlate> > portfolio_of_scheduled_plates;
    std::vector<std::future<std::vector<ScheduledPlate> > > portfolio_of_futures;

    auto portfolio_progress_callback = [&](int progress)
    {
	static int best_progress = -1;
    
	std::mutex progress_mutex;
	std::lock_guard<std::mutex> progress_guard(progress_mutex);
	
	if (progress < 0)
	{
	    best_progress = 0;
	}
	else
	{
	    if (progress > best_progress && progress < SEQ_PROGRESS_RANGE)
	    {
		best_progress = progress;
	    }
	}
	progress_callback(best_progress);		
    };
    portfolio_progress_callback(-1);    

    /* Objects ordering and optimization tactics ordered from the most promissing to the least promising */
    
    optimization_input_parameters.push_back({objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered});
    optimization_input_parameters.push_back({objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMaxX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMaxX});
    optimization_input_parameters.push_back({objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMinX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMinX});
    optimization_input_parameters.push_back({objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMaxX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMaxX});    
    optimization_input_parameters.push_back({objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMinX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMinX});    

    for (int i = 0; i < MIN(solver_configuration.number_of_threads, TACTIC_PORTFOLIO_SIZE); ++i)
    {
	portfolio_of_futures.push_back(std::async(schedule_ObjectsForSequentialPrint_viaTactic,
						  solver_configuration,
						  printer_geometry,
						  optimization_input_parameters[i].objects_to_print,
						  optimization_input_parameters[i].box_optimization_tactic,
						  optimization_input_parameters[i].polygon_optimization_tactic,
						  portfolio_progress_callback));
    }
    
    for (unsigned int i = 0; i < portfolio_of_futures.size(); ++i)
    {
	portfolio_of_scheduled_plates.push_back(portfolio_of_futures[i].get());
    }
    progress_callback(SEQ_PROGRESS_RANGE);    
       
    return portfolio_of_scheduled_plates[find_BestSequentialSchedule(portfolio_of_scheduled_plates)];
}


std::vector<ScheduledPlate> schedule_ObjectsForSequentialPrint_viaFullPortfolio_(const SolverConfiguration        &solver_configuration,
										 const PrinterGeometry            &printer_geometry,
										 const std::vector<ObjectToPrint> &objects_to_print,
										 std::function<void(int)>          progress_callback)
{    
    const int ORDERING_PORTFOLIO_SIZE = 4;
    const int TACTIC_PORTFOLIO_SIZE = 5;    
    
    std::vector<std::vector<ScheduledPlate> > portfolio_of_scheduled_plates;
    std::vector<std::future<std::vector<ScheduledPlate> > > portfolio_of_futures;

    portfolio_of_futures.resize(ORDERING_PORTFOLIO_SIZE * TACTIC_PORTFOLIO_SIZE);    
    portfolio_of_scheduled_plates.resize(ORDERING_PORTFOLIO_SIZE * TACTIC_PORTFOLIO_SIZE);

    std::vector<std::vector<ObjectToPrint> > portfolio_objects_to_print;
    portfolio_objects_to_print.resize(ORDERING_PORTFOLIO_SIZE);

    portfolio_objects_to_print[0] = objects_to_print;
    
    portfolio_objects_to_print[1] = objects_to_print;
    std::sort(portfolio_objects_to_print[1].begin(), portfolio_objects_to_print[1].end(),
	      [](const ObjectToPrint &object_A, const ObjectToPrint &object_B) { return object_A.total_height < object_B.total_height; } );
    
    portfolio_objects_to_print[2] = objects_to_print;
    std::sort(portfolio_objects_to_print[2].begin(), portfolio_objects_to_print[2].end(),
	      [](const ObjectToPrint &object_A, const ObjectToPrint &object_B) { return object_A.total_height > object_B.total_height; } );
    
    portfolio_objects_to_print[3] = objects_to_print;
    std::random_shuffle(portfolio_objects_to_print[3].begin(), portfolio_objects_to_print[3].end());

    auto portfolio_progress_callback = [&](int progress)
    {
	static int best_progress = -1;
    
	std::mutex progress_mutex;
	std::lock_guard<std::mutex> progress_guard(progress_mutex);
	
	if (progress < 0)
	{
	    best_progress = 0;
	}
	else
	{
	    if (progress > best_progress && progress < SEQ_PROGRESS_RANGE)
	    {
		best_progress = progress;
	    }
	}
	progress_callback(best_progress);		
    };    
    portfolio_progress_callback(-1);
    
    int future_index = 0;
    
    for (unsigned int i = 0; i < ORDERING_PORTFOLIO_SIZE; ++i)
    {
	portfolio_of_futures[future_index++] = std::async(schedule_ObjectsForSequentialPrint_viaTactic,
							  solver_configuration,
							  printer_geometry,
							  portfolio_objects_to_print[i],
							  optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
							  optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered,
							  portfolio_progress_callback);
    }
    for (unsigned int i = 0; i < ORDERING_PORTFOLIO_SIZE; ++i)
    {
	portfolio_of_futures[future_index++] = std::async(schedule_ObjectsForSequentialPrint_viaTactic,
							  solver_configuration,
							  printer_geometry,
							  portfolio_objects_to_print[i],
							  optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMaxX,
							  optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMaxX,
							  portfolio_progress_callback);
    }
    for (unsigned int i = 0; i < ORDERING_PORTFOLIO_SIZE; ++i)
    {
	portfolio_of_futures[future_index++] = std::async(schedule_ObjectsForSequentialPrint_viaTactic,
							  solver_configuration,
							  printer_geometry,
							  portfolio_objects_to_print[i],
							  optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMaxX,
							  optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMaxX,
							  portfolio_progress_callback);
    }
    for (unsigned int i = 0; i < ORDERING_PORTFOLIO_SIZE; ++i)
    {
	portfolio_of_futures[future_index++] = std::async(schedule_ObjectsForSequentialPrint_viaTactic,
							  solver_configuration,
							  printer_geometry,
							  portfolio_objects_to_print[i],
							  optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMinX,
							  optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMinX,
							  portfolio_progress_callback);
    }
    for (unsigned int i = 0; i < ORDERING_PORTFOLIO_SIZE; ++i)
    {
	portfolio_of_futures[future_index++] = std::async(schedule_ObjectsForSequentialPrint_viaTactic,
							  solver_configuration,
							  printer_geometry,
							  portfolio_objects_to_print[i],
							  optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMinX,
							  optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMinX,
							  portfolio_progress_callback);
    }
    
    for (int i = 0; i < future_index; ++i)
    {
	portfolio_of_scheduled_plates[i] = portfolio_of_futures[i].get();
    }
    progress_callback(SEQ_PROGRESS_RANGE);    

    return portfolio_of_scheduled_plates[find_BestSequentialSchedule(portfolio_of_scheduled_plates)];        
}

    
std::vector<ScheduledPlate> schedule_ObjectsForSequentialPrint_viaFullPortfolio(const SolverConfiguration        &solver_configuration,
										const PrinterGeometry            &printer_geometry,
										const std::vector<ObjectToPrint> &objects_to_print,
										std::function<void(int)>          progress_callback)
{
    struct OptimizationInputParameters {
	std::vector<ObjectToPrint> objects_to_print;
	BoxOptimizationTactic box_optimization_tactic;
	PolygonOptimizationTactic polygon_optimization_tactic;
    };
    
    std::vector<OptimizationInputParameters> optimization_input_parameters;

    const int ORDERING_PORTFOLIO_SIZE = 4;
    const int TACTIC_PORTFOLIO_SIZE = 5;    
    
    std::vector<std::vector<ScheduledPlate> > portfolio_of_scheduled_plates;
    std::vector<std::future<std::vector<ScheduledPlate> > > portfolio_of_futures;

    std::vector<ObjectToPrint> ascending_objects_to_print = objects_to_print;    
    std::sort(ascending_objects_to_print.begin(), ascending_objects_to_print.end(),
	      [](const ObjectToPrint &object_A, const ObjectToPrint &object_B) { return object_A.total_height < object_B.total_height; } );

    std::vector<ObjectToPrint> descending_objects_to_print = objects_to_print;        
    std::sort(descending_objects_to_print.begin(), descending_objects_to_print.end(),
	      [](const ObjectToPrint &object_A, const ObjectToPrint &object_B) { return object_A.total_height > object_B.total_height; } );

    std::vector<ObjectToPrint> shuffled_objects_to_print = objects_to_print;            
    std::random_shuffle(shuffled_objects_to_print.begin(), shuffled_objects_to_print.end());

    auto portfolio_progress_callback = [&](int progress)
    {
	static int best_progress = -1;
    
	std::mutex progress_mutex;
	std::lock_guard<std::mutex> progress_guard(progress_mutex);
	
	if (progress < 0)
	{
	    best_progress = 0;
	}
	else
	{
	    if (progress > best_progress && progress < SEQ_PROGRESS_RANGE)
	    {
		best_progress = progress;
	    }
	}
	progress_callback(best_progress);		
    };
    portfolio_progress_callback(-1);    

    /* Objects ordering and optimization tactics ordered from the most promissing to the least promising */
    optimization_input_parameters.push_back({objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered});
    optimization_input_parameters.push_back({objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMaxX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMaxX});
    optimization_input_parameters.push_back({objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMinX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMinX});
    optimization_input_parameters.push_back({objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMaxX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMaxX});    
    optimization_input_parameters.push_back({objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMinX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMinX});

    optimization_input_parameters.push_back({ascending_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered});    
    optimization_input_parameters.push_back({ascending_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMaxX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMaxX});
    optimization_input_parameters.push_back({ascending_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMinX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMinX});
    optimization_input_parameters.push_back({ascending_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMaxX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMaxX});    
    optimization_input_parameters.push_back({ascending_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMinX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMinX});

    optimization_input_parameters.push_back({descending_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered});
    optimization_input_parameters.push_back({descending_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMaxX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMaxX});
    optimization_input_parameters.push_back({descending_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMinX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMinX});
    optimization_input_parameters.push_back({descending_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMaxX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMaxX});    
    optimization_input_parameters.push_back({descending_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMinX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMinX});

    optimization_input_parameters.push_back({shuffled_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered});
    optimization_input_parameters.push_back({shuffled_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMaxX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMaxX});
    optimization_input_parameters.push_back({shuffled_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMaxYMinX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMaxYMinX});
    optimization_input_parameters.push_back({shuffled_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMaxX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMaxX});    
    optimization_input_parameters.push_back({shuffled_objects_to_print,
	                                     optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepMinYMinX,
					     optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepMinYMinX});
    

    for (int i = 0; i < MIN(solver_configuration.number_of_threads, TACTIC_PORTFOLIO_SIZE * ORDERING_PORTFOLIO_SIZE); ++i)
    {
	portfolio_of_futures.push_back(std::async(schedule_ObjectsForSequentialPrint_viaTactic,
						  solver_configuration,
						  printer_geometry,
						  optimization_input_parameters[i].objects_to_print,
						  optimization_input_parameters[i].box_optimization_tactic,
						  optimization_input_parameters[i].polygon_optimization_tactic,						  
						  portfolio_progress_callback));
    }
    
    for (unsigned int i = 0; i < portfolio_of_futures.size(); ++i)
    {
	portfolio_of_scheduled_plates.push_back(portfolio_of_futures[i].get());
    }
    progress_callback(SEQ_PROGRESS_RANGE);    
       
    return portfolio_of_scheduled_plates[find_BestSequentialSchedule(portfolio_of_scheduled_plates)];
}


std::vector<ScheduledPlate> schedule_ObjectsForSequentialPrint_viaCombinedPortfolio(const SolverConfiguration        &solver_configuration,
										    const PrinterGeometry            &printer_geometry,
										    const std::vector<ObjectToPrint> &objects_to_print,
										    std::function<void(int)>          progress_callback)
{
    bool lepox = false;
    
    for (unsigned int i = 0; i < objects_to_print.size(); ++i)
    {
	if (objects_to_print[i].glued_to_next)
	{
	    lepox = true;
	    break;
	}
    }

    if (lepox)
    {
	return schedule_ObjectsForSequentialPrint_viaTacticPortfolio(solver_configuration,
								     printer_geometry,
								     objects_to_print,
								     progress_callback);	
    }
    else
    {
	return schedule_ObjectsForSequentialPrint_viaFullPortfolio(solver_configuration,
								   printer_geometry,
								   objects_to_print,
								   progress_callback);
    }
}

    
/*----------------------------------------------------------------*/
            
int schedule_ObjectsForSequentialPrint(const SolverConfiguration        &solver_configuration,
				       const std::vector<ObjectToPrint> &objects_to_print,
				       std::vector<ScheduledPlate>      &scheduled_plates,
				       std::function<void(int)>          progress_callback)
{
    #ifdef PROFILE
    clock_t start, finish;
    start = clock();
    #endif

    #ifdef DEBUG
    {
	printf("Sequential scheduling/arranging ...\n");
    }
    #endif

    PrinterType printer_type = SEQ_PRINTER_TYPE_PRUSA_MK3S;

    std::vector<SolvableObject> solvable_objects;
    std::map<int, int> original_index_map;    

    #ifdef DEBUG
    {
	printf("  Preparing objects ...\n");
    }
    #endif
    
    for (unsigned int i = 0; i < objects_to_print.size(); ++i)
    {
	Polygon nozzle_polygon;
	Polygon extruder_polygon;
	Polygon hose_polygon;
	Polygon gantry_polygon;

	original_index_map[i] = objects_to_print[i].id;
	
	for (unsigned int j = 0; j < objects_to_print[i].pgns_at_height.size(); ++j)
	{
	    coord_t height = objects_to_print[i].pgns_at_height[j].first;

	    if (!objects_to_print[i].pgns_at_height[j].second.points.empty())
	    {
		Polygon decimated_polygon;

		if (solver_configuration.decimation_precision != SEQ_DECIMATION_PRECISION_UNDEFINED)
		{
		    decimate_PolygonForSequentialSolver(solver_configuration,
							objects_to_print[i].pgns_at_height[j].second,
							decimated_polygon,
							true);
		}
		else
		{
		    decimated_polygon = objects_to_print[i].pgns_at_height[j].second;
		    decimated_polygon.make_counter_clockwise();
		}
		if (!check_PolygonSizeFitToPlate(solver_configuration, SEQ_SLICER_SCALE_FACTOR, decimated_polygon))
		{
		    #ifdef DEBUG
		    {
			printf("Object too large to fit onto plate [ID:%d RID:%d].\n", original_index_map[i], i);
		    }
		    #endif		    
		    return -1;
		}		

		switch (printer_type)
		{
		case SEQ_PRINTER_TYPE_PRUSA_MK3S:
		{
		    switch (height)
		    {
		    case SEQ_PRUSA_MK3S_NOZZLE_LEVEL:    // nozzle
		    {
			nozzle_polygon = decimated_polygon;		    
			break;
		    }
		    case SEQ_PRUSA_MK3S_EXTRUDER_LEVEL:  // extruder
		    {
			extruder_polygon = decimated_polygon;		    		    
			break;
		    }
		    case SEQ_PRUSA_MK3S_HOSE_LEVEL:      // hose
		    {
			hose_polygon = decimated_polygon;		    		    		    
			break;
		    }
		    case SEQ_PRUSA_MK3S_GANTRY_LEVEL:    // gantry
		    {
			gantry_polygon = decimated_polygon;
			break;
		    }
		    default:
		    {
			throw std::runtime_error("UNSUPPORTED POLYGON HEIGHT");		    
			break;
		    }
		    }
		    break;
		}
		case SEQ_PRINTER_TYPE_PRUSA_MK4:
		{
		    switch (height)
		    {
		    case SEQ_PRUSA_MK4_NOZZLE_LEVEL:    // nozzle
		    {
			nozzle_polygon = decimated_polygon;		    
			break;
		    }
		    case SEQ_PRUSA_MK4_EXTRUDER_LEVEL:  // extruder
		    {
			extruder_polygon = decimated_polygon;		    		    
			break;
		    }
		    case SEQ_PRUSA_MK4_HOSE_LEVEL:      // hose
		    {
			hose_polygon = decimated_polygon;		    		    		    
			break;
		    }
		    case SEQ_PRUSA_MK4_GANTRY_LEVEL:    // gantry
		    {
			gantry_polygon = decimated_polygon;
			break;
		    }
		    default:
		    {
			throw std::runtime_error("UNSUPPORTED POLYGON HEIGHT");		    
			break;
		    }
		    }
		    break;
		}	       
		case SEQ_PRINTER_TYPE_PRUSA_XL:
		{
		    switch (height)
		    {
		    case SEQ_PRUSA_XL_NOZZLE_LEVEL:    // nozzle
		    {
			nozzle_polygon = decimated_polygon;		    
			break;
		    }
		    case SEQ_PRUSA_XL_EXTRUDER_LEVEL:  // extruder
		    {
			extruder_polygon = decimated_polygon;		    		    
			break;
		    }
		    case SEQ_PRUSA_XL_HOSE_LEVEL:      // hose (no hose in XL)
		    {
			hose_polygon = decimated_polygon;		    		    		    
			break;
		    }
		    case SEQ_PRUSA_XL_GANTRY_LEVEL:    // gantry
		    {
			gantry_polygon = decimated_polygon;
			break;
		    }
		    default:
		    {
			throw std::runtime_error("UNSUPPORTED POLYGON HEIGHT");		    
			break;
		    }
		    }
		    break;
		}	      
		default:
		{
		    throw std::runtime_error("UNSUPPORTED PRINTER TYPE");		    
		    break;		    
		}
		}
	    }
	}
	SolvableObject solvable_object;
	
	scaleDown_PolygonForSequentialSolver(nozzle_polygon, solvable_object.polygon);

	std::vector<Slic3r::Polygon> convex_level_polygons;
	convex_level_polygons.push_back(nozzle_polygon);
	convex_level_polygons.push_back(extruder_polygon);	
	std::vector<Slic3r::Polygon> box_level_polygons;
	box_level_polygons.push_back(hose_polygon);
	box_level_polygons.push_back(gantry_polygon);		
	
	std::vector<Slic3r::Polygon> scale_down_unreachable_polygons;

	switch (printer_type)
	{
	case SEQ_PRINTER_TYPE_PRUSA_MK3S:
	{
	    prepare_UnreachableZonePolygons(solver_configuration,
					    convex_level_polygons,
					    box_level_polygons,
					    SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK3S,
					    SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK3S,
					    solvable_object.unreachable_polygons);
	    break;
	}
	case SEQ_PRINTER_TYPE_PRUSA_MK4:
	{
	    prepare_UnreachableZonePolygons(solver_configuration,
					    convex_level_polygons,
					    box_level_polygons,
					    SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK4,
					    SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK4,
					    solvable_object.unreachable_polygons);					    
	    break;
	}
	case SEQ_PRINTER_TYPE_PRUSA_XL:
	{
	    prepare_UnreachableZonePolygons(solver_configuration,
					    convex_level_polygons,
					    box_level_polygons,
					    SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_XL,
					    SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_XL,
					    solvable_object.unreachable_polygons);
	    break;
	}
	default:
	{
	    throw std::runtime_error("UNSUPPORTED PRINTER TYPE");		    
	    break;
	}	
	}
	
	solvable_object.id = objects_to_print[i].id;
	solvable_object.lepox_to_next = objects_to_print[i].glued_to_next;

	solvable_objects.push_back(solvable_object);
    }

    std::vector<int> remaining_polygons;
    std::vector<int> decided_polygons;

    /*
    for (unsigned int index = 0; index < solvable_objects.size(); ++index)
    {
	polygon_index_map.push_back(index);
    }
    */
    
    std::vector<Rational> poly_positions_X;
    std::vector<Rational> poly_positions_Y;
    std::vector<Rational> times_T;

    #ifdef DEBUG
    {
	printf("  Preparing objects ... finished\n");
    }
    #endif

    int progress_object_phases_done = 0;
    int progress_object_phases_total = SEQ_MAKE_EXTRA_PROGRESS((objects_to_print.size() * SEQ_PROGRESS_PHASES_PER_OBJECT));

    bool trans_bed_lepox = false;

    do
    {
	ScheduledPlate scheduled_plate;
		
	decided_polygons.clear();
	remaining_polygons.clear();

	#ifdef DEBUG
	{
	    printf("  Object scheduling/arranging ...\n");
	}
	#endif
	
	bool optimized;
	
	optimized = optimize_SubglobalConsequentialPolygonNonoverlappingBinaryCentered(solver_configuration,
										       poly_positions_X,
										       poly_positions_Y,
										       times_T,
										       solvable_objects,
										       trans_bed_lepox,
										       decided_polygons,
										       remaining_polygons,
										       progress_object_phases_done,
										       progress_object_phases_total,
										       progress_callback);	
	
	#ifdef DEBUG
	{
	    printf("  Object scheduling/arranging ... finished\n");
	}
	#endif
	
	if (optimized)
	{
	    #ifdef DEBUG
	    {	    
		printf("Polygon positions:\n");
		for (unsigned int i = 0; i < decided_polygons.size(); ++i)
		{
		    printf("  [ID:%d,RID:%d] x:%.3f, y:%.3f (t:%.3f)\n",
			   original_index_map[decided_polygons[i]],
			   decided_polygons[i],
			   poly_positions_X[decided_polygons[i]].as_double(),
			   poly_positions_Y[decided_polygons[i]].as_double(),
			   times_T[decided_polygons[i]].as_double());
		}
		printf("Remaining polygons: %ld\n", remaining_polygons.size());
		for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
		{
		    printf("  ID:%d\n", original_index_map[remaining_polygons[i]]);
		}
	    }
	    #endif

	    bool split = false;
	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		if (solvable_objects[i].lepox_to_next && !is_scheduled(i + 1, decided_polygons))
		{
		    split = true;
		    break;
		}
	    }
	    if (split)
	    {
		trans_bed_lepox = true;
		#ifdef DEBUG
		{
		    printf("Lopoxed group split, implies trans-bed lepox\n");
		}
		#endif
	    }
	    else
	    {
		trans_bed_lepox = false;
	    }
	    std::map<double, int> scheduled_polygons;
	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		scheduled_polygons.insert(std::pair<double, int>(times_T[decided_polygons[i]].as_double(), decided_polygons[i]));
	    }

	    for (const auto& scheduled_polygon: scheduled_polygons)
	    {
		coord_t X, Y;
		
		scaleUp_PositionForSlicer(poly_positions_X[scheduled_polygon.second],
					  poly_positions_Y[scheduled_polygon.second],
					  X,
					  Y);
		const auto& original_index = original_index_map.find(scheduled_polygon.second);

		scheduled_plate.scheduled_objects.push_back(ScheduledObject(original_index->second, X, Y));
	    }
	}
	else
	{
	    #ifdef DEBUG
	    {	    	    
		printf("Polygon sequential schedule optimization FAILED.\n");
	    }
	    #endif
	    return -2;
	}
	#ifdef PROFILE
	{
	    finish = clock();
	}
	#endif
	
        #ifdef PROFILE
	{	    
	    printf("Intermediate CPU time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
	}
	#endif

	std::vector<SolvableObject> next_solvable_objects;

	for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
	{
	    next_solvable_objects.push_back(solvable_objects[i]);
	}	
	solvable_objects = next_solvable_objects;
	std::map<int, int> next_original_index_map;

	for (unsigned int index = 0; index < solvable_objects.size(); ++index)
	{
	    next_original_index_map[index] = original_index_map[remaining_polygons[index]];
	}
	original_index_map = next_original_index_map;

	scheduled_plates.push_back(scheduled_plate);
    }
    while (!remaining_polygons.empty());

    progress_callback(SEQ_PROGRESS_RANGE);    

    #ifdef PROFILE
    {
	finish = clock();
    }
    #endif

    #ifdef DEBUG
    {	    
	printf("Sequential scheduling/arranging ... finished\n");
    }
    #endif
    
    #ifdef PROFILE
    {
	printf("Total CPU time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    
    return 0;
}


void setup_ExtruderUnreachableZones(const SolverConfiguration                 &solver_configuration,
				   std::vector<std::vector<Slic3r::Polygon> > &convex_unreachable_zones,
				   std::vector<std::vector<Slic3r::Polygon> > &box_unreachable_zones)
{
    PrinterType printer_type = SEQ_PRINTER_TYPE_PRUSA_MK3S;
	
    switch (printer_type)
    {
    case SEQ_PRINTER_TYPE_PRUSA_MK3S:
    {
	convex_unreachable_zones =  SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK3S;
	box_unreachable_zones =  SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK3S;	
	break;
    }
    case SEQ_PRINTER_TYPE_PRUSA_MK4:
    {
	convex_unreachable_zones =  SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK4;
	box_unreachable_zones =  SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK4;		
	break;
    }
    case SEQ_PRINTER_TYPE_PRUSA_XL:
    {
	convex_unreachable_zones =  SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_XL;
	box_unreachable_zones =  SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_XL;			
	break;
    }        
    default:
    {
	throw std::runtime_error("UNSUPPORTED PRINTER TYPE");		    
	break;		    
    }
    }
}


int schedule_ObjectsForSequentialPrint(const SolverConfiguration                        &solver_configuration,
				       const std::vector<ObjectToPrint>                 &objects_to_print,
				       const std::vector<std::vector<Slic3r::Polygon> > &convex_unreachable_zones,
				       const std::vector<std::vector<Slic3r::Polygon> > &box_unreachable_zones,
				       std::vector<ScheduledPlate>                      &scheduled_plates,
				       std::function<void(int)>                          progress_callback)
{
    #ifdef PROFILE
    clock_t start, finish;
    start = clock();	
    #endif

    #ifdef DEBUG
    {
	printf("Sequential scheduling/arranging ...\n");
    }
    #endif

    std::vector<SolvableObject> solvable_objects;
    std::map<int, int> original_index_map;

    #ifdef DEBUG
    {
	printf("  Preparing objects ...\n");
    }
    #endif
    
    for (unsigned int i = 0; i < objects_to_print.size(); ++i)
    {	
	Polygon nozzle_polygon;
	Polygon extruder_polygon;
	Polygon hose_polygon;
	Polygon gantry_polygon;

	original_index_map[i] = objects_to_print[i].id;

	int ht = 0;
	
	for (unsigned int j = 0; j < objects_to_print[i].pgns_at_height.size(); ++j)
	{
	    if (!objects_to_print[i].pgns_at_height[j].second.points.empty())
	    {
		Polygon decimated_polygon;

		if (solver_configuration.decimation_precision != SEQ_DECIMATION_PRECISION_UNDEFINED)
		{
		    decimate_PolygonForSequentialSolver(solver_configuration,
							objects_to_print[i].pgns_at_height[j].second,
							decimated_polygon,
							true);
		}
		else
		{
		    decimated_polygon = objects_to_print[i].pgns_at_height[j].second;
		    decimated_polygon.make_counter_clockwise();
		}
		
		if (!check_PolygonSizeFitToPlate(solver_configuration, SEQ_SLICER_SCALE_FACTOR, decimated_polygon))
		{
		    #ifdef DEBUG
		    {
			printf("Object too large to fit onto plate [ID:%d RID:%d].\n", original_index_map[i], i);
		    }
		    #endif
		    return -1;
		}		
		
		switch (ht)
		{
		case 0:    // nozzle
		{
		    nozzle_polygon = decimated_polygon;		    
		    break;
		}
		case 1:    // extruder
		{
		    extruder_polygon = decimated_polygon;		    		    
		    break;
		}
		case 2:    // hose
		{
		    hose_polygon = decimated_polygon;		    		    		    
		    break;
		}
		case 3:    // gantry
		{
		    gantry_polygon = decimated_polygon;
		    break;
		}
		default:
		{
		    throw std::runtime_error("UNSUPPORTED POLYGON HEIGHT");		    
		    break;
		}
		}
	    }
	    ++ht;
	}
	SolvableObject solvable_object;
	
	scaleDown_PolygonForSequentialSolver(nozzle_polygon, solvable_object.polygon);

	std::vector<Slic3r::Polygon> convex_level_polygons;
	convex_level_polygons.push_back(nozzle_polygon);	
	convex_level_polygons.push_back(extruder_polygon);
	
	std::vector<Slic3r::Polygon> box_level_polygons;
	box_level_polygons.push_back(hose_polygon);
	box_level_polygons.push_back(gantry_polygon);		
	
	std::vector<Slic3r::Polygon> scale_down_unreachable_polygons;

	prepare_UnreachableZonePolygons(solver_configuration,
				       convex_level_polygons,
				       box_level_polygons,
				       convex_unreachable_zones,
				       box_unreachable_zones,
				       solvable_object.unreachable_polygons);

	solvable_object.id = objects_to_print[i].id;	
	solvable_object.lepox_to_next = objects_to_print[i].glued_to_next;

	solvable_objects.push_back(solvable_object);
    }

    std::vector<int> remaining_polygons;
    std::vector<int> decided_polygons;
    
    std::vector<Rational> poly_positions_X;
    std::vector<Rational> poly_positions_Y;
    std::vector<Rational> times_T;

    #ifdef DEBUG
    {
	printf("  Preparing objects ... finished\n");
    }
    #endif

    int progress_object_phases_done = 0;
    int progress_object_phases_total = SEQ_MAKE_EXTRA_PROGRESS((objects_to_print.size() * SEQ_PROGRESS_PHASES_PER_OBJECT));

    bool trans_bed_lepox = false;
    
    do
    {
	ScheduledPlate scheduled_plate;
		
	decided_polygons.clear();
	remaining_polygons.clear();

	#ifdef DEBUG
	{
	    printf("  Object scheduling/arranging ...\n");
	}
	#endif
	
	bool optimized;
	
	optimized = optimize_SubglobalConsequentialPolygonNonoverlappingBinaryCentered(solver_configuration,
										       poly_positions_X,
										       poly_positions_Y,
										       times_T,
										       solvable_objects,
										       trans_bed_lepox,
										       decided_polygons,
										       remaining_polygons,
										       progress_object_phases_done,
										       progress_object_phases_total,
										       progress_callback);	

	
	#ifdef DEBUG
	{
	    printf("  Object scheduling/arranging ... finished\n");
	}
	#endif
	
	if (optimized)
	{
	    #ifdef DEBUG
	    {	    
		printf("Polygon positions:\n");
		for (unsigned int i = 0; i < decided_polygons.size(); ++i)
		{
		    printf("  [ID:%d,RID:%d] x:%.3f, y:%.3f (t:%.3f)\n",
			   original_index_map[decided_polygons[i]],
			   decided_polygons[i],
			   poly_positions_X[decided_polygons[i]].as_double(),
			   poly_positions_Y[decided_polygons[i]].as_double(),
			   times_T[decided_polygons[i]].as_double());
		}
		printf("Remaining polygons: %ld\n", remaining_polygons.size());
		for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
		{
		    printf("  ID:%d\n", original_index_map[remaining_polygons[i]]);
		}
	    }
	    #endif

	    bool split = false;
	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		if (solvable_objects[i].lepox_to_next && !is_scheduled(i + 1, decided_polygons))
		{
		    split = true;
		    break;
		}
	    }
	    if (split)
	    {
		trans_bed_lepox = true;
		#ifdef DEBUG
		{
		    printf("Lopoxed group split, implies trans-bed lepox\n");
		}
		#endif		
	    }
	    else
	    {
		trans_bed_lepox = false;
	    }
	    std::map<double, int> scheduled_polygons;
	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		scheduled_polygons.insert(std::pair<double, int>(times_T[decided_polygons[i]].as_double(), decided_polygons[i]));
	    }

	    for (const auto& scheduled_polygon: scheduled_polygons)
	    {
		coord_t X, Y;
		
		scaleUp_PositionForSlicer(poly_positions_X[scheduled_polygon.second],
					  poly_positions_Y[scheduled_polygon.second],
					  X,
					  Y);
		const auto& original_index = original_index_map.find(scheduled_polygon.second);

		scheduled_plate.scheduled_objects.push_back(ScheduledObject(original_index->second, X, Y));
	    }
	}
	else
	{
	    #ifdef DEBUG
	    {	    	    
		printf("Polygon sequential schedule optimization FAILED.\n");
	    }
	    #endif
	    return -2;
	}
	#ifdef PROFILE
	{
	    finish = clock();
	}
	#endif
	
        #ifdef PROFILE
	{	    
	    printf("Intermediate CPU time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
	}
	#endif

	std::vector<SolvableObject> next_solvable_objects;
	
	for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
	{
	    next_solvable_objects.push_back(solvable_objects[i]);
	}	
	solvable_objects = next_solvable_objects;
	std::map<int, int> next_original_index_map;

	for (unsigned int index = 0; index < solvable_objects.size(); ++index)
	{
	    next_original_index_map[index] = original_index_map[remaining_polygons[index]];
	}
	original_index_map = next_original_index_map;

	scheduled_plates.push_back(scheduled_plate);
    }
    while (!remaining_polygons.empty());

    progress_callback(SEQ_PROGRESS_RANGE);    

    #ifdef PROFILE
    {
	finish = clock();
    }
    #endif

    #ifdef DEBUG
    {	    
	printf("Sequential scheduling/arranging ... finished\n");
    }
    #endif
    
    #ifdef PROFILE
    {
	printf("Total CPU time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    
    return 0;    
}

/*----------------------------------------------------------------*/

} // namespace Sequential
