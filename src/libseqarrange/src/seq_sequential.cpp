/*================================================================*/
/*
 * Author:  Pavel Surynek, 2023 - 2025
 * Company: Prusa Research
 *
 * File:    seq_sequential.cpp
 *
 * Scheduling algorithms for sequential printing
 * (via SMT model solving).
 */
/*================================================================*/

#include <libslic3r/SVG.hpp>
#include <libslic3r/Geometry/ConvexHull.hpp>

#include "seq_defs.hpp"

#include "seq_model.hpp"
#include "seq_sequential.hpp"
#include "seq_preprocess.hpp"


/*----------------------------------------------------------------*/

using namespace std;
using namespace Slic3r;


/*----------------------------------------------------------------*/

namespace Sequential
{


/*----------------------------------------------------------------*/

std::optional<std::pair<int, int> > check_SequentialPointsOutsidePolygons(const std::vector<Rational>                      &dec_values_X,
									  const std::vector<Rational>                      &dec_values_Y,	
									  const std::vector<Rational>                      &dec_values_T,
									  const std::vector<Slic3r::Polygon>               &polygons,
									  const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons)
{
    #ifdef DEBUG
    {
	printf("Levels U %zu,%zu\n", unreachable_polygons[0].size(), unreachable_polygons[1].size());
	
	int c = 0;
	string svg_filename = "collision_checking.svg";
	SVG checking_svg(svg_filename);
	
	for (unsigned int i = 0; i < unreachable_polygons.size() - 1; ++i)
	{
	    for (unsigned int k = 0; k < unreachable_polygons[i].size(); ++k)
	    {	
		Polygon display_polygon = unreachable_polygons[i][k];
		
		for (unsigned int j = 0; j < display_polygon.points.size(); ++j)
		{	
		    display_polygon.points[j] = Point(SEQ_SVG_SCALE_FACTOR * (display_polygon.points[j].x() + dec_values_X[i].as_double()),
						      SEQ_SVG_SCALE_FACTOR * (display_polygon.points[j].y() + dec_values_Y[i].as_double()));
		}
		
		string color;
		
		switch(c % 8)
		{
		case 0:
		{
		    color = "green";
		    break;
		}
		case 1:
		{
		    color = "blue";
		    break;
		}
		case 2:
		{
		    color = "red";	    
		    break;
		}
		case 3:
		{
		    color = "grey";	    
		    break;
		}
		case 4:
		{
		    color = "cyan";
		    break;
		}
		case 5:
		{
		    color = "magenta";
		    break;
		}
		case 6:
		{
		    color = "yellow";
		    break;
		}
		case 7:
		{
		    color = "black";
		    break;
		}
		case 8:
		{
		    color = "indigo";
		    break;
		}
		}
		checking_svg.draw(display_polygon, color);
		++c;		
	    }
	}
	
	for (unsigned int i = 0; i < polygons.size(); ++i)
	{
	    Polygon display_polygon = polygons[i];
	    
	    for (unsigned int j = 0; j < display_polygon.points.size(); ++j)
	    {	
		display_polygon.points[j] = Point(SEQ_SVG_SCALE_FACTOR * (display_polygon.points[j].x() + dec_values_X[i].as_double()),
						  SEQ_SVG_SCALE_FACTOR * (display_polygon.points[j].y() + dec_values_Y[i].as_double()));
	    }
	    
	    string color;
	    
	    switch(c % 8)
	    {
	    case 0:
	    {
		color = "green";
		break;
	    }
	    case 1:
	    {
		color = "blue";
		break;
	    }
	    case 2:
	    {
		color = "red";	    
		break;
	    }
	    case 3:
	    {
		color = "grey";	    
		break;
	    }
	    case 4:
	    {
		color = "cyan";
		break;
	    }
	    case 5:
	    {
		color = "magenta";
		break;
	    }
	    case 6:
	    {
		color = "yellow";
		break;
	    }
	    case 7:
	    {
		color = "black";
		break;
	    }
	    case 8:
	    {
		color = "indigo";
		break;
	    }
	    }
	    checking_svg.draw(display_polygon, color);
	    ++c;
	}	
	checking_svg.Close();
    }
    #endif

    if (!polygons.empty())
    {
	for (unsigned int i = 0; i < polygons.size() - 1; ++i)
	{
	    for (unsigned int j = i + 1; j < polygons.size(); ++j)
	    {
		if (dec_values_T[i] > dec_values_T[j])
		{
		    for (unsigned int p1 = 0; p1 < polygons[i].points.size(); ++p1)
		    {
			const Point &point1 = polygons[i].points[p1];
		    
		        #ifdef DEBUG
			{
			    printf(">----------------\n");
			}
		        #endif
		    
			for (unsigned int poly2 = 0; poly2 < unreachable_polygons[j].size(); ++poly2)
			{
			    if (unreachable_polygons[j][poly2].points.size() >= 3)
			    {
				bool always_inside_halfplane = true;

		                #ifdef DEBUG
				{
				    printf("....\n");
				}
		                #endif			    
			    
				for (unsigned int p2 = 0; p2 < unreachable_polygons[j][poly2].points.size(); ++p2)
				{
				    const Point &point2 = unreachable_polygons[j][poly2].points[p2];
				    const Point &next_point2 = unreachable_polygons[j][poly2].points[(p2 + 1) % unreachable_polygons[j][poly2].points.size()];
				    
				    Line line(point2, next_point2);
				    Vector normal = line.normal();
				
				    double outside =   (normal.x() * (dec_values_X[i].as_double() + point1.x()))
					             + (normal.y() * (dec_values_Y[i].as_double() + point1.y()))
					             - (normal.x() * dec_values_X[j].as_double())
				                     - (normal.x() * line.a.x())
					             - (normal.y() * dec_values_Y[j].as_double())
					             - (normal.y() * line.a.y());

				    #ifdef DEBUG
				    {
					printf("Tested point: %d, %d\n", point1.x(), point1.y());
					printf("Point: %d, %d\n", point2.x(), point2.y());
					printf("Next point: %d, %d\n", next_point2.x(), next_point2.y());
					printf("X[i]: %.3f, Y[i]: %.3f, X[j]: %.3f, Y[j]: %.3f\n", dec_values_X[i].as_double(), dec_values_Y[i].as_double(), dec_values_X[j].as_double(), dec_values_Y[j].as_double());				    
					printf("Outside 1: %.3f\n", outside);
				    }
				    #endif

				    if (outside > -EPSILON)
				    {
					always_inside_halfplane = false;
					break;
				    }
				}
				if (always_inside_halfplane)
				{
				    return std::pair<int, int>(j, i);
				}
			    }
			}
		    }
		}
		else if (dec_values_T[i] < dec_values_T[j])
		{
		    for (unsigned int p2 = 0; p2 < polygons[j].points.size(); ++p2)
		    {
			const Point &point2 = polygons[j].points[p2];

		        #ifdef DEBUG
			{
			    printf("<----------------\n");
			}
		        #endif
				
			for (unsigned int poly1 = 0; poly1 < unreachable_polygons[i].size(); ++poly1)
			{	       	
			    if (unreachable_polygons[i][poly1].points.size() >= 3)
			    {
				bool always_inside_halfplane = true;
				
		                #ifdef DEBUG
				{
				    printf("....\n");
				}
		                #endif			    			    
						
				for (unsigned int p1 = 0; p1 < unreachable_polygons[i][poly1].points.size(); ++p1)
				{			    
				    const Point &point1 = unreachable_polygons[i][poly1].points[p1];
				    const Point &next_point1 = unreachable_polygons[i][poly1].points[(p1 + 1) % unreachable_polygons[i][poly1].points.size()];
				    
				    Line line(point1, next_point1);
				    Vector normal = line.normal();
				
				    double outside =  (normal.x() * (dec_values_X[j].as_double() + point2.x()))
				                    + (normal.y() * (dec_values_Y[j].as_double() + point2.y()))
				                    - (normal.x() * dec_values_X[i].as_double())
				                    - (normal.x() * line.a.x())
					            - (normal.y() * dec_values_Y[i].as_double())
				                    - (normal.y() * line.a.y());

				    #ifdef DEBUG
				    {
					printf("Tested point: %.3f, %.3f\n", dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y());				    
					printf("Point: %.3f, %.3f\n", point1.x() + dec_values_X[i].as_double(), point1.y() + dec_values_Y[i].as_double());
					printf("Next point: %.3f, %.3f\n", next_point1.x() + dec_values_X[i].as_double(), next_point1.y() + dec_values_Y[i].as_double());				    
					printf("X[i]: %.3f, Y[i]: %.3f, X[j]: %.3f, Y[j]: %.3f\n", dec_values_X[i].as_double(), dec_values_Y[i].as_double(), dec_values_X[j].as_double(), dec_values_Y[j].as_double());
					printf("Outside 2: %.3f\n", outside);
				    }
				    #endif

				    if (outside > -EPSILON)
				    {
					always_inside_halfplane = false;
					break;
				    }				
				}
				if (always_inside_halfplane)
				{
				    return std::pair<int, int>(i, j);
				}
			    }
			}
		    }		
		}
		else
		{
                    #ifdef DEBUG
		    {
			printf("Time collision: %.3f, %.3f\n", dec_values_T[i].as_double(), dec_values_T[j].as_double());
		    }
		    #endif
		    assert(false);		
		}
	    }
	}
    }
    #ifdef DEBUG
    {
	printf("Points DONE !!!\n");
    }
    #endif

    return {};
}


std::optional<std::pair<int, int> > check_SemisequentialPointsOutsidePolygons(const std::vector<Rational>                      &dec_values_X,
									      const std::vector<Rational>                      &dec_values_Y,	
									      const std::vector<Rational>                      &dec_values_T,
									      const std::vector<Slic3r::Polygon>               &polygons,
									      const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons)
{
    /* wipe tower at [0] */
    
    if (!polygons.empty())
    {
	for (unsigned int j = 1; j < polygons.size(); ++j)
	{
	    if (dec_values_T[0] > dec_values_T[j])
	    {
		for (unsigned int p1 = 0; p1 < polygons[0].points.size(); ++p1)
		{
		    const Point &point1 = polygons[0].points[p1];
		    
		    #ifdef DEBUG
		    {
			printf(">----------------\n");
		    }
		    #endif
		    
		    for (unsigned int poly2 = 0; poly2 < unreachable_polygons[j].size(); ++poly2)
		    {
			if (unreachable_polygons[j][poly2].points.size() >= 3)
			{
			    bool always_inside_halfplane = true;

		            #ifdef DEBUG
			    {
				printf("....\n");
			    }
		            #endif			    
			    
			    for (unsigned int p2 = 0; p2 < unreachable_polygons[j][poly2].points.size(); ++p2)
			    {
				const Point &point2 = unreachable_polygons[j][poly2].points[p2];
				const Point &next_point2 = unreachable_polygons[j][poly2].points[(p2 + 1) % unreachable_polygons[j][poly2].points.size()];
				
				Line line(point2, next_point2);
				Vector normal = line.normal();
				
				double outside =   (normal.x() * (dec_values_X[0].as_double() + point1.x()))
				    + (normal.y() * (dec_values_Y[0].as_double() + point1.y()))
				    - (normal.x() * dec_values_X[j].as_double())
				    - (normal.x() * line.a.x())
				    - (normal.y() * dec_values_Y[j].as_double())
				    - (normal.y() * line.a.y());

				#ifdef DEBUG
				{
				    printf("Tested point: %d, %d\n", point1.x(), point1.y());
				    printf("Point: %d, %d\n", point2.x(), point2.y());
				    printf("Next point: %d, %d\n", next_point2.x(), next_point2.y());				    				    
				    printf("X[0]: %.3f, Y[0]: %.3f, X[j]: %.3f, Y[j]: %.3f\n", dec_values_X[0].as_double(), dec_values_Y[0].as_double(), dec_values_X[j].as_double(), dec_values_Y[j].as_double());				    
				    printf("Outside 1: %.3f\n", outside);
				}
				#endif

				if (outside > -EPSILON)
				{
				    always_inside_halfplane = false;
				    break;
				}
			    }
			    if (always_inside_halfplane)
			    {
				return std::pair<int, int>(j, 0);
			    }
			}
		    }
		}
	    }	    
	    else if (dec_values_T[0] < dec_values_T[j])
	    {
		for (unsigned int p2 = 0; p2 < polygons[j].points.size(); ++p2)
		{
		    const Point &point2 = polygons[j].points[p2];
		    
                    #ifdef DEBUG
		    {
			printf("<----------------\n");
		    }
		    #endif
				
		    for (unsigned int poly1 = 0; poly1 < unreachable_polygons[0].size(); ++poly1)
		    {	       	
			if (unreachable_polygons[0][poly1].points.size() >= 3)
			{
			    bool always_inside_halfplane = true;
			    
		            #ifdef DEBUG
			    {
				printf("....\n");
			    }
		            #endif			    			    
			    
			    for (unsigned int p1 = 0; p1 < unreachable_polygons[0][poly1].points.size(); ++p1)
			    {			    
				const Point &point1 = unreachable_polygons[0][poly1].points[p1];
				const Point &next_point1 = unreachable_polygons[0][poly1].points[(p1 + 1) % unreachable_polygons[0][poly1].points.size()];
				
				Line line(point1, next_point1);
				Vector normal = line.normal();
				
				double outside =  (normal.x() * (dec_values_X[j].as_double() + point2.x()))
				    + (normal.y() * (dec_values_Y[j].as_double() + point2.y()))		 
				    - (normal.x() * dec_values_X[0].as_double())
				    - (normal.x() * line.a.x())
				    - (normal.y() * dec_values_Y[0].as_double())
				    - (normal.y() * line.a.y());

				#ifdef DEBUG
				{
				    printf("Tested point: %.3f, %.3f\n", dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y());				    
				    printf("Point: %.3f, %.3f\n", point1.x() + dec_values_X[0].as_double(), point1.y() + dec_values_Y[0].as_double());
				    printf("Next point: %.3f, %.3f\n", next_point1.x() + dec_values_X[0].as_double(), next_point1.y() + dec_values_Y[0].as_double());				    
				    printf("X[0]: %.3f, Y[0]: %.3f, X[j]: %.3f, Y[j]: %.3f\n", dec_values_X[0].as_double(), dec_values_Y[0].as_double(), dec_values_X[j].as_double(), dec_values_Y[j].as_double());
				    printf("Outside 2: %.3f\n", outside);
				}
				#endif
				
				if (outside > -EPSILON)
				{
				    always_inside_halfplane = false;
				    break;
				}				
			    }
			    if (always_inside_halfplane)
			    {
				return std::pair<int, int>(0, j);
			    }
			}
		    }
		}		
	    }
	    else
	    {
                #ifdef DEBUG
		{
		    printf("Time collision: %.3f, %.3f\n", dec_values_T[0].as_double(), dec_values_T[j].as_double());
		}
                #endif
		assert(false);		
	    }
	}
	
	for (unsigned int i = 1; i < polygons.size() - 1; ++i)
	{
	    for (unsigned int j = i + 1; j < polygons.size(); ++j)
	    {
		for (unsigned int p1 = 0; p1 < polygons[i].points.size(); ++p1)
		{
		    const Point &point1 = polygons[i].points[p1];
		    
		    #ifdef DEBUG
		    {
			printf(">----------------\n");
		    }
		    #endif
		   			    
		    bool always_inside_halfplane = true;

		    for (unsigned int p2 = 0; p2 < polygons[j].points.size(); ++p2)
		    {
			const Point &point2 = polygons[j].points[p2];
			const Point &next_point2 = polygons[j].points[(p2 + 1) % polygons[j].points.size()];
				    
			Line line(point2, next_point2);
			Vector normal = line.normal();
				
			double outside =   (normal.x() * (dec_values_X[i].as_double() + point1.x()))
			    + (normal.y() * (dec_values_Y[i].as_double() + point1.y()))
			    - (normal.x() * dec_values_X[j].as_double())
			    - (normal.x() * line.a.x())
			    - (normal.y() * dec_values_Y[j].as_double())
			    - (normal.y() * line.a.y());

			#ifdef DEBUG
			{
			    printf("Tested point: %d, %d\n", point1.x(), point1.y());
			    printf("Point: %d, %d\n", point2.x(), point2.y());
			    printf("Next point: %d, %d\n", next_point2.x(), next_point2.y());				    				    
			    printf("X[i]: %.3f, Y[i]: %.3f, X[j]: %.3f, Y[j]: %.3f\n", dec_values_X[i].as_double(), dec_values_Y[i].as_double(), dec_values_X[j].as_double(), dec_values_Y[j].as_double());				    
			    printf("Outside 1: %.3f\n", outside);
			}
			#endif

			if (outside > -EPSILON)
			{
			    always_inside_halfplane = false;
			    break;
			}
		    }
		    if (always_inside_halfplane)
		    {
			return std::pair<int, int>(j, i);
		    }
		}
	    }
	}
    }
    #ifdef DEBUG
    {
	printf("Points DONE !!!\n");
    }
    #endif

    return {};
}

    
std::optional<std::pair<int, int> > check_SequentialPolygonLineIntersections(const std::vector<Rational>                      &dec_values_X,
									     const std::vector<Rational>                      &dec_values_Y,	
									     const std::vector<Rational>                      &dec_values_T,
									     const std::vector<Slic3r::Polygon>               &polygons,
									     const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons)
{
    if (!polygons.empty())
    {
	for (unsigned int i = 0; i < polygons.size() - 1; ++i)
	{
	    for (unsigned int j = i + 1; j < polygons.size(); ++j)
	    {
		if (dec_values_T[i] > dec_values_T[j])
		{
		    for (unsigned int p1 = 0; p1 < polygons[i].points.size(); ++p1)
		    {		
			const Point &point1 = polygons[i].points[p1];
			const Point &next_point1 = polygons[i].points[(p1 + 1) % polygons[i].points.size()];

			for (unsigned int poly2 = 0; poly2 < unreachable_polygons[j].size(); ++poly2)
			{
			    #ifdef DEBUG
			    {			    
				printf("temporal: %.3f %.3f [ij: %d,%d]\n", dec_values_T[i].as_double(), dec_values_T[j].as_double(), i, j);
				printf("proto X1: %ld, %ld, %ld\n", unreachable_polygons.size(), unreachable_polygons[j].size(), unreachable_polygons[j][poly2].points.size());
			    }
			    #endif
			       
			    for (unsigned int p2 = 0; p2 < unreachable_polygons[j][poly2].points.size(); ++p2)
			    {
				const Point &point2 = unreachable_polygons[j][poly2].points[p2];
				const Point &next_point2 = unreachable_polygons[j][poly2].points[(p2 + 1) % unreachable_polygons[j][poly2].points.size()];
			
                                #ifdef DEBUG
				{
				    printf("testing alpha %d %d (%d,%d): [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f]\n", i, j, p1, p2,
					   dec_values_X[i].as_double() + point1.x(), dec_values_Y[i].as_double() + point1.y(),
					   dec_values_X[i].as_double() + next_point1.x(), dec_values_Y[i].as_double() + next_point1.y(),
					   dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
					   dec_values_X[j].as_double() + next_point2.x(), dec_values_Y[j].as_double() + next_point2.y());
				}
		                #endif

				if (lines_intersect_open(dec_values_X[i].as_double() + point1.x(), dec_values_Y[i].as_double() + point1.y(),
							 next_point1.x() - point1.x(), next_point1.y() - point1.y(),
							 dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
							 next_point2.x() - point2.x(), next_point2.y() - point2.y()))
				
				{
			            #ifdef DEBUG
				    {
					printf("temps: [ij: %d,%d] [%.3f, %.3f]\n", i, j,
					       dec_values_T[i].as_double(),
					       dec_values_T[j].as_double());
						   
					printf("dec_values: [%.3f, %.3f] [%.3f,%.3f]\n",
					       dec_values_X[i].as_double(),
					       dec_values_Y[i].as_double(),
					       dec_values_X[j].as_double(),
					       dec_values_Y[j].as_double());
				    
					printf("intersect 1: [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f]\n",
					       dec_values_X[i].as_double() + point1.x(), dec_values_Y[i].as_double() + point1.y(),
					       dec_values_X[i].as_double() + next_point1.x(), dec_values_Y[i].as_double() + next_point1.y(),
					       dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
					       dec_values_X[j].as_double() + next_point2.x(), dec_values_Y[j].as_double() + next_point2.y());
				    }
			            #endif

				    return std::pair<int, int>(j, i);
				}
			    }
			}
		    }	    
		}
		else
		{
		    if (dec_values_T[i] < dec_values_T[j])
		    {
			for (unsigned int poly1 = 0; poly1 < unreachable_polygons[i].size(); ++poly1)
			{
			    for (unsigned int p1 = 0; p1 < unreachable_polygons[i][poly1].points.size(); ++p1)
			    {
			        #ifdef DEBUG
				{
				    printf("proto2: %ld, %ld, %ld\n", unreachable_polygons.size(), unreachable_polygons[i].size(), unreachable_polygons[i][poly1].points.size());
				}
			        #endif
			    
				const Point &point1 = unreachable_polygons[i][poly1].points[p1];
				const Point &next_point1 = unreachable_polygons[i][poly1].points[(p1 + 1) % unreachable_polygons[i][poly1].points.size()];
				
				for (unsigned int p2 = 0; p2 < polygons[j].points.size(); ++p2)
				{
				    const Point &point2 = polygons[j].points[p2];
				    const Point &next_point2 = polygons[j].points[(p2 + 1) % polygons[j].points.size()];
			
                                    #ifdef DEBUG
				    {
					printf("testing beta: [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f]\n",
					       dec_values_X[i].as_double() + point1.x(), dec_values_Y[i].as_double() + point1.y(),
					       dec_values_X[i].as_double() + next_point1.x(), dec_values_Y[i].as_double() + next_point1.y(),
					       dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
					       dec_values_X[j].as_double() + next_point2.x(), dec_values_Y[j].as_double() + next_point2.y());
				    }
		                    #endif

				    if (lines_intersect_open(dec_values_X[i].as_double() + point1.x(), dec_values_Y[i].as_double() + point1.y(),
							     next_point1.x() - point1.x(), next_point1.y() - point1.y(),
							     dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
							     next_point2.x() - point2.x(), next_point2.y() - point2.y()))
				    {
			                #ifdef DEBUG
					{
					    printf("temps: [ij: %d,%d] [%.3f, %.3f]\n", i, j,
						   dec_values_T[i].as_double(),
						   dec_values_T[j].as_double());
						   
					    printf("dec_values: [%.3f, %.3f] [%.3f,%.3f]\n",
						   dec_values_X[i].as_double(),
						   dec_values_Y[i].as_double(),
						   dec_values_X[j].as_double(),
						   dec_values_Y[j].as_double());
					
					    printf("intersect 2: [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f]\n",
						   dec_values_X[i].as_double() + point1.x(), dec_values_Y[i].as_double() + point1.y(),
						   dec_values_X[i].as_double() + next_point1.x(), dec_values_Y[i].as_double() + next_point1.y(),
						   dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
						   dec_values_X[j].as_double() + next_point2.x(), dec_values_Y[j].as_double() + next_point2.y());
					}
			                #endif

					return std::pair<int, int>(i, j);
				    }
				}
			    }
			}	    		    
		    }
		    else
		    {
		        #ifdef DEBUG
			{
			    printf("Time collision: %.3f, %.3f\n", dec_values_T[i].as_double(), dec_values_T[j].as_double());
			}
		        #endif
			assert(false);
		    }
		}
	    }
	}
    }

    #ifdef DEBUG
    {
	printf("Lines DONE !!!\n");
    }
    #endif    
    
    return {};
}


std::optional<std::pair<int, int> > check_SemisequentialPolygonLineIntersections(const std::vector<Rational>                      &dec_values_X,
										 const std::vector<Rational>                      &dec_values_Y,	
										 const std::vector<Rational>                      &dec_values_T,
										 const std::vector<Slic3r::Polygon>               &polygons,
										 const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons)
{
    /* wipe tower at [0] */
    
    if (!polygons.empty())
    {
	for (unsigned int j = 1; j < polygons.size(); ++j)
	{
	    if (dec_values_T[0] > dec_values_T[j])
	    {
		for (unsigned int p1 = 0; p1 < polygons[0].points.size(); ++p1)
		{		
		    const Point &point1 = polygons[0].points[p1];
		    const Point &next_point1 = polygons[0].points[(p1 + 1) % polygons[0].points.size()];
		    
		    for (unsigned int poly2 = 0; poly2 < unreachable_polygons[j].size(); ++poly2)
		    {
                        #ifdef DEBUG
			{			    
			    printf("temporal: %.3f %.3f [ij: %d,%d]\n", dec_values_T[0].as_double(), dec_values_T[j].as_double(), i, j);
			    printf("proto X1: %ld, %ld, %ld\n", unreachable_polygons.size(), unreachable_polygons[j].size(), unreachable_polygons[j][poly2].points.size());
			}
			#endif
			       
			for (unsigned int p2 = 0; p2 < unreachable_polygons[j][poly2].points.size(); ++p2)
			{
			    const Point &point2 = unreachable_polygons[j][poly2].points[p2];
			    const Point &next_point2 = unreachable_polygons[j][poly2].points[(p2 + 1) % unreachable_polygons[j][poly2].points.size()];
			
                            #ifdef DEBUG
			    {
				printf("testing alpha %d %d (%d,%d): [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f]\n", i, j, p1, p2,
				       dec_values_X[0].as_double() + point1.x(), dec_values_Y[0].as_double() + point1.y(),
				       dec_values_X[0].as_double() + next_point1.x(), dec_values_Y[0].as_double() + next_point1.y(),
				       dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
				       dec_values_X[j].as_double() + next_point2.x(), dec_values_Y[j].as_double() + next_point2.y());
			    }
		            #endif

			    if (lines_intersect_open(dec_values_X[0].as_double() + point1.x(), dec_values_Y[0].as_double() + point1.y(),
						     next_point1.x() - point1.x(), next_point1.y() - point1.y(),
						     dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
						     next_point2.x() - point2.x(), next_point2.y() - point2.y()))
				
			   {
			       #ifdef DEBUG
			       {
				   printf("temps: [ij: %d,%d] [%.3f, %.3f]\n", i, j,
					  dec_values_T[0].as_double(),
					  dec_values_T[j].as_double());
				   
				   printf("dec_values: [%.3f, %.3f] [%.3f,%.3f]\n",
					  dec_values_X[0].as_double(),
					  dec_values_Y[0].as_double(),
					  dec_values_X[j].as_double(),
					  dec_values_Y[j].as_double());
				   
				   printf("intersect 1: [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f]\n",
					  dec_values_X[0].as_double() + point1.x(), dec_values_Y[0].as_double() + point1.y(),
					  dec_values_X[0].as_double() + next_point1.x(), dec_values_Y[0].as_double() + next_point1.y(),
					  dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
					  dec_values_X[j].as_double() + next_point2.x(), dec_values_Y[j].as_double() + next_point2.y());
			       }
			       #endif

			       return std::pair<int, int>(j, 0);
			   }
			}
		    }
		}	    
	    }
	    else
	    {
		if (dec_values_T[0] < dec_values_T[j])
		{
		    for (unsigned int poly1 = 0; poly1 < unreachable_polygons[0].size(); ++poly1)
		    {
			for (unsigned int p1 = 0; p1 < unreachable_polygons[0][poly1].points.size(); ++p1)
			{
                            #ifdef DEBUG
			    {
				printf("proto2: %ld, %ld, %ld\n", unreachable_polygons.size(), unreachable_polygons[0].size(), unreachable_polygons[0][poly1].points.size());
			    }
			    #endif
			    
			    const Point &point1 = unreachable_polygons[0][poly1].points[p1];
			    const Point &next_point1 = unreachable_polygons[0][poly1].points[(p1 + 1) % unreachable_polygons[0][poly1].points.size()];
				
			    for (unsigned int p2 = 0; p2 < polygons[j].points.size(); ++p2)
			    {
				const Point &point2 = polygons[j].points[p2];
				const Point &next_point2 = polygons[j].points[(p2 + 1) % polygons[j].points.size()];
				
                                #ifdef DEBUG
				{
				    printf("testing beta: [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f]\n",
					   dec_values_X[0].as_double() + point1.x(), dec_values_Y[0].as_double() + point1.y(),
					   dec_values_X[0].as_double() + next_point1.x(), dec_values_Y[0].as_double() + next_point1.y(),
					   dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
					   dec_values_X[j].as_double() + next_point2.x(), dec_values_Y[j].as_double() + next_point2.y());
				}
		                #endif

				if (lines_intersect_open(dec_values_X[0].as_double() + point1.x(), dec_values_Y[0].as_double() + point1.y(),
							 next_point1.x() - point1.x(), next_point1.y() - point1.y(),
							 dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
							 next_point2.x() - point2.x(), next_point2.y() - point2.y()))
				{
			            #ifdef DEBUG
				    {
					printf("temps: [ij: %d,%d] [%.3f, %.3f]\n", i, j,
					       dec_values_T[0].as_double(),
					       dec_values_T[j].as_double());
					
					printf("dec_values: [%.3f, %.3f] [%.3f,%.3f]\n",
					       dec_values_X[0].as_double(),
					       dec_values_Y[0].as_double(),
					       dec_values_X[j].as_double(),
					       dec_values_Y[j].as_double());
					
					printf("intersect 2: [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f]\n",
					       dec_values_X[0].as_double() + point1.x(), dec_values_Y[0].as_double() + point1.y(),
					       dec_values_X[0].as_double() + next_point1.x(), dec_values_Y[0].as_double() + next_point1.y(),
					       dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
					       dec_values_X[j].as_double() + next_point2.x(), dec_values_Y[j].as_double() + next_point2.y());
				    }
			            #endif
				    
				    return std::pair<int, int>(0, j);
				}
			    }
			}
		    }	    		    
		}
		else
		{
                    #ifdef DEBUG
		    {
			printf("Time collision: %.3f, %.3f\n", dec_values_T[0].as_double(), dec_values_T[j].as_double());
		    }
		    #endif
		    assert(false);
		}
	    }
	}

	for (unsigned int i = 1; i < polygons.size() - 1; ++i)
	{
	    for (unsigned int j = i + 1; j < polygons.size(); ++j)
	    {
		for (unsigned int p1 = 0; p1 < polygons[i].points.size(); ++p1)
		{		
		    const Point &point1 = polygons[i].points[p1];
		    const Point &next_point1 = polygons[i].points[(p1 + 1) % polygons[i].points.size()];
			       
		    for (unsigned int p2 = 0; p2 < polygons[j].points.size(); ++p2)
		    {
			const Point &point2 = polygons[j].points[p2];
			const Point &next_point2 = polygons[j].points[(p2 + 1) % polygons[j].points.size()];
			
                        #ifdef DEBUG
			{
			    printf("testing alpha %d %d (%d,%d): [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f]\n", i, j, p1, p2,
				   dec_values_X[i].as_double() + point1.x(), dec_values_Y[i].as_double() + point1.y(),
				   dec_values_X[i].as_double() + next_point1.x(), dec_values_Y[i].as_double() + next_point1.y(),
				   dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
				   dec_values_X[j].as_double() + next_point2.x(), dec_values_Y[j].as_double() + next_point2.y());
			}
		        #endif
			
			if (lines_intersect_open(dec_values_X[i].as_double() + point1.x(), dec_values_Y[i].as_double() + point1.y(),
						 next_point1.x() - point1.x(), next_point1.y() - point1.y(),
						 dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
						 next_point2.x() - point2.x(), next_point2.y() - point2.y()))				
			{
			    #ifdef DEBUG
			    {
				printf("temps: [ij: %d,%d] [%.3f, %.3f]\n", i, j,
				       dec_values_T[i].as_double(),
				       dec_values_T[j].as_double());
				
				printf("dec_values: [%.3f, %.3f] [%.3f,%.3f]\n",
				       dec_values_X[i].as_double(),
				       dec_values_Y[i].as_double(),
				       dec_values_X[j].as_double(),
				       dec_values_Y[j].as_double());
				
				printf("intersect 1: [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f] [%.3f,%.3f]\n",
				       dec_values_X[i].as_double() + point1.x(), dec_values_Y[i].as_double() + point1.y(),
				       dec_values_X[i].as_double() + next_point1.x(), dec_values_Y[i].as_double() + next_point1.y(),
				       dec_values_X[j].as_double() + point2.x(), dec_values_Y[j].as_double() + point2.y(),
				       dec_values_X[j].as_double() + next_point2.x(), dec_values_Y[j].as_double() + next_point2.y());
			    }
			    #endif
			    
			    return std::pair<int, int>(j, i);
			}
		    }
		}
	    }
	}	
    }

    #ifdef DEBUG
    {
	printf("Lines DONE !!!\n");
    }
    #endif    
    
    return {};
}


/*----------------------------------------------------------------*/

bool optimize_WeakPolygonNonoverlapping(z3::solver                         &Solver,
					z3::context                        &Context,
					const SolverConfiguration          &solver_configuration,
					const z3::expr_vector              &dec_vars_X,
					const z3::expr_vector              &dec_vars_Y,
					std::vector<double>                &dec_values_X,
					std::vector<double>                &dec_values_Y,
					const string_map                   &dec_var_names_map,
					const std::vector<Slic3r::Polygon> &polygons)
{

    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
    
    int last_solvable_bounding_box_size = -1;

    // general plate polygons are currently not supported
    assert(solver_configuration.plate_bounding_polygon.points.size() == 0);
    
    int maximum_bounding_box_size = MAX(solver_configuration.plate_bounding_box.max.x() - solver_configuration.plate_bounding_box.min.x(),
					solver_configuration.plate_bounding_box.max.y() - solver_configuration.plate_bounding_box.min.y());
    
    for (int bounding_box_size = maximum_bounding_box_size; bounding_box_size > solver_configuration.minimum_bounding_box_size;
	 bounding_box_size -= solver_configuration.bounding_box_size_optimization_step)
    {
	#ifdef DEBUG
	{
	    printf("BB: %d\n", bounding_box_size);
	}
	#endif
	z3::expr_vector bounding_box_assumptions(Context);

	for (unsigned int i = 0; i < polygons.size(); ++i)
	{
	    assume_BedBoundingBox(dec_vars_X[i], dec_vars_Y[i], polygons[i], bounding_box_size, bounding_box_size, bounding_box_assumptions);
	}
	    
	bool sat = false;

	switch (Solver.check(bounding_box_assumptions))
	{
	case z3::sat:
	{	    
	    sat = true;	    
	    break;
	}
	case z3::unsat:	
	{
	    sat = false;	    
	    break;
	}
	case z3::unknown:
	{
	    sat = false;
	    break;
	}
	default:
	{
	    break;
	}
	}
	
	if (sat)
	{		
	    z3::model Model(Solver.get_model());
	    
	    extract_DecisionValuesFromModel(Model,
					    dec_var_names_map,
					    dec_values_X,
					    dec_values_Y);
	    
	    while (true)
	    {		
		bool refined = refine_PolygonWeakNonoverlapping(Solver,
								Context,
								dec_vars_X,
								dec_vars_Y,
								dec_values_X,
								dec_values_Y,
								polygons);
		
		bool refined_sat = false;
		
		if (refined)
		{
		    switch (Solver.check(bounding_box_assumptions))
		    {
		    case z3::sat:
		    {	    
			refined_sat = true;	    
			break;
		    }
		    case z3::unsat:	
		    {
			refined_sat = false;	    
			break;
		    }
		    case z3::unknown:
		    {
			refined_sat = false;
			break;
		    }
		    default:
		    {
			break;
		    }
		    }
		    
		    if (refined_sat)
		    {
			z3::model Model(Solver.get_model());
			
			extract_DecisionValuesFromModel(Model,
							dec_var_names_map,
							dec_values_X,
							dec_values_Y);

                        #ifdef DEBUG
			{
			    printf("Refined positions:\n");
			    for (unsigned int i = 0; i < polygons.size(); ++i)
			    {
				printf("  %.3f, %.3f\n", dec_values_X[i], dec_values_Y[i]);
			    }
			}
			#endif
		    }
		    else
		    {
			break;
		    }
		}
		else
		{
		    last_solvable_bounding_box_size = bounding_box_size;
		    break;
		}
	    }
	}
	else
	{
	    break;
	}		    
    }
    if (last_solvable_bounding_box_size > 0)
    {
	return true;
    }

    return false;
}


bool optimize_WeakPolygonNonoverlapping(z3::solver                         &Solver,
					z3::context                        &Context,
					const SolverConfiguration          &solver_configuration,
					const z3::expr_vector              &dec_vars_X,
					const z3::expr_vector              &dec_vars_Y,
					z3::expr_vector                    &dec_values_X,
					z3::expr_vector                    &dec_values_Y,
					const string_map                   &dec_var_names_map,
					const std::vector<Slic3r::Polygon> &polygons)
{
    Z3_global_param_set("timeout", solver_configuration.optimization_timeout.c_str());        
    int last_solvable_bounding_box_size = -1;

    // general plate polygons are currently not supported
    assert(solver_configuration.plate_bounding_polygon.points.size() == 0);
    
    int maximum_bounding_box_size = MAX(solver_configuration.plate_bounding_box.max.x() - solver_configuration.plate_bounding_box.min.x(),
					solver_configuration.plate_bounding_box.max.y() - solver_configuration.plate_bounding_box.min.y());
    
    for (int bounding_box_size = maximum_bounding_box_size; bounding_box_size > solver_configuration.minimum_bounding_box_size;
	 bounding_box_size -= solver_configuration.bounding_box_size_optimization_step)
    {
        #ifdef DEBUG
	{
	    printf("BB: %d\n", bounding_box_size);
	}
	#endif
	z3::expr_vector bounding_box_assumptions(Context);

	for (unsigned int i = 0; i < polygons.size(); ++i)
	{
	    assume_BedBoundingBox(dec_vars_X[i], dec_vars_Y[i], polygons[i], bounding_box_size, bounding_box_size, bounding_box_assumptions);
	}
	    
	bool sat = false;

	switch (Solver.check(bounding_box_assumptions))
	{
	case z3::sat:
	{	    
	    sat = true;	    
	    break;
	}
	case z3::unsat:	
	{
	    sat = false;	    
	    break;
	}
	case z3::unknown:
	{
	    sat = false;
	    break;
	}
	default:
	{
	    break;
	}
	}
	
	if (sat)
	{		
	    z3::model Model(Solver.get_model());
	    
	    extract_DecisionValuesFromModel(Model,
					    Context,
					    dec_var_names_map,
					    dec_values_X,
					    dec_values_Y);
	    
	    while (true)
	    {		
		bool refined = refine_PolygonWeakNonoverlapping(Solver,
								Context,
								dec_vars_X,
								dec_vars_Y,
								dec_values_X,
								dec_values_Y,
								polygons);
		
		bool refined_sat = false;
		
		if (refined)
		{
		    switch (Solver.check(bounding_box_assumptions))
		    {
		    case z3::sat:
		    {	    
			refined_sat = true;	    
			break;
		    }
		    case z3::unsat:	
		    {
			refined_sat = false;	    
			break;
		    }
		    case z3::unknown:
		    {
			refined_sat = false;
			break;
		    }
		    default:
		    {
			break;
		    }
		    }
		    
		    if (refined_sat)
		    {
			z3::model Model(Solver.get_model());
			
			extract_DecisionValuesFromModel(Model,
							Context,
							dec_var_names_map,
							dec_values_X,
							dec_values_Y);

                        #ifdef DEBUG
			{
			    printf("Refined positions:\n");
			    for (unsigned int i = 0; i < polygons.size(); ++i)
			    {
				printf("  %.3f, %.3f\n", dec_values_X[i].as_double(), dec_values_Y[i].as_double());
			    }
			}
			#endif
		    }
		    else
		    {
			break;
		    }
		}
		else
		{
		    last_solvable_bounding_box_size = bounding_box_size;
		    break;
		}
	    }
	}
	else
	{
	    break;
	}		    
    }
    if (last_solvable_bounding_box_size > 0)
    {
	return true;
    }

    return false;
}


bool optimize_WeakPolygonNonoverlapping(z3::solver                         &Solver,
					z3::context                        &Context,
					const SolverConfiguration          &solver_configuration,
					const z3::expr_vector              &dec_vars_X,
					const z3::expr_vector              &dec_vars_Y,
					std::vector<Rational>              &dec_values_X,
					std::vector<Rational>              &dec_values_Y,
					const string_map                   &dec_var_names_map,
					const std::vector<Slic3r::Polygon> &polygons)
{

    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
    int last_solvable_bounding_box_size = -1;

    // general plate polygons are currently not supported
    assert(solver_configuration.plate_bounding_polygon.points.size() == 0);
    
    int maximum_bounding_box_size = MAX(solver_configuration.plate_bounding_box.max.x() - solver_configuration.plate_bounding_box.min.x(),
					solver_configuration.plate_bounding_box.max.y() - solver_configuration.plate_bounding_box.min.y());
    
    for (int bounding_box_size = maximum_bounding_box_size; bounding_box_size > solver_configuration.minimum_bounding_box_size;
	 bounding_box_size -= solver_configuration.bounding_box_size_optimization_step)
    {
	#ifdef DEBUG
	{
	    printf("BB: %d\n", bounding_box_size);
	}
	#endif
	z3::expr_vector bounding_box_assumptions(Context);

	for (unsigned int i = 0; i < polygons.size(); ++i)
	{
	    assume_BedBoundingBox(dec_vars_X[i], dec_vars_Y[i], polygons[i], bounding_box_size, bounding_box_size, bounding_box_assumptions);
	}
	    
	bool sat = false;

	switch (Solver.check(bounding_box_assumptions))
	{
	case z3::sat:
	{	    
	    sat = true;	    
	    break;
	}
	case z3::unsat:	
	{
	    sat = false;	    
	    break;
	}
	case z3::unknown:
	{
	    sat = false;
	    break;
	}
	default:
	{
	    break;
	}
	}
	
	if (sat)
	{		
	    z3::model Model(Solver.get_model());
	    
	    extract_DecisionValuesFromModel(Model,
					    dec_var_names_map,
					    dec_values_X,
					    dec_values_Y);
	    
	    while (true)
	    {		
		bool refined = refine_PolygonWeakNonoverlapping(Solver,
								Context,
								dec_vars_X,
								dec_vars_Y,
								dec_values_X,
								dec_values_Y,
								polygons);
		
		bool refined_sat = false;
		
		if (refined)
		{
		    switch (Solver.check(bounding_box_assumptions))
		    {
		    case z3::sat:
		    {	    
			refined_sat = true;	    
			break;
		    }
		    case z3::unsat:	
		    {
			refined_sat = false;	    
			break;
		    }
		    case z3::unknown:
		    {
			refined_sat = false;
			break;
		    }
		    default:
		    {
			break;
		    }
		    }
		    
		    if (refined_sat)
		    {
			z3::model Model(Solver.get_model());
			
			extract_DecisionValuesFromModel(Model,
							dec_var_names_map,
							dec_values_X,
							dec_values_Y);

                        #ifdef DEBUG
			{
			    printf("Refined positions:\n");
			    for (unsigned int i = 0; i < polygons.size(); ++i)
			    {
				printf("  %ld/%ld, %ld/%ld\n", dec_values_X[i].numerator, dec_values_X[i].denominator, dec_values_Y[i].numerator, dec_values_Y[i].denominator);
			    }
			}
			#endif
		    }
		    else
		    {
			break;
		    }
		}
		else
		{
		    last_solvable_bounding_box_size = bounding_box_size;
		    break;
		}
	    }
	}
	else
	{
	    break;
	}		    
    }
    if (last_solvable_bounding_box_size > 0)
    {
	return true;
    }

    return false;
}


/*----------------------------------------------------------------*/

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
					const std::vector<Slic3r::Polygon> &polygons)
{
    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());        
    int last_solvable_bounding_box_size = -1;

    // general plate polygons are currently not supported
    assert(solver_configuration.plate_bounding_polygon.points.size() == 0);
    
    int maximum_bounding_box_size = MAX(solver_configuration.plate_bounding_box.max.x() - solver_configuration.plate_bounding_box.min.x(),
					solver_configuration.plate_bounding_box.max.y() - solver_configuration.plate_bounding_box.min.y());
    
    for (int bounding_box_size = maximum_bounding_box_size; bounding_box_size > solver_configuration.minimum_bounding_box_size;
	 bounding_box_size -= solver_configuration.bounding_box_size_optimization_step)
    {
	#ifdef DEBUG
	{
	    printf("BB: %d\n", bounding_box_size);
	}
	#endif
	
	z3::expr_vector bounding_box_assumptions(Context);

	for (unsigned int i = 0; i < undecided.size(); ++i)
	{
	    assume_BedBoundingBox(dec_vars_X[undecided[i]], dec_vars_Y[undecided[i]], polygons[undecided[i]], bounding_box_size, bounding_box_size, bounding_box_assumptions);
	}

	bool sat = false;

	switch (Solver.check(bounding_box_assumptions))
	{
	case z3::sat:
	{	    
	    sat = true;	    
	    break;
	}
	case z3::unsat:	
	{
	    sat = false;	    
	    break;
	}
	case z3::unknown:
	{
	    sat = false;
	    break;
	}
	default:
	{
	    break;
	}
	}
	
	if (sat)
	{
	    z3::model Model(Solver.get_model());

	    extract_DecisionValuesFromModel(Model,
					    Context,
					    dec_var_names_map,
					    dec_values_X,
					    dec_values_Y);
	    
	    while (true)
	    {
		bool refined = refine_PolygonWeakNonoverlapping(Solver,
								Context,
								dec_vars_X,
								dec_vars_Y,
								dec_values_X,
								dec_values_Y,
								fixed,
								undecided,
								polygons);
		
		bool refined_sat = false;
		
		if (refined)
		{
		    switch (Solver.check(bounding_box_assumptions))
		    {
		    case z3::sat:
		    {	    
			refined_sat = true;	    
			break;
		    }
		    case z3::unsat:	
		    {
			refined_sat = false;	    
			break;
		    }
		    case z3::unknown:
		    {
			refined_sat = false;
			break;
		    }
		    default:
		    {
			break;
		    }
		    }
		    
		    if (refined_sat)
		    {
			z3::model Model(Solver.get_model());
			
			extract_DecisionValuesFromModel(Model,
							Context,
							dec_var_names_map,
							dec_values_X,
							dec_values_Y);

                        #ifdef DEBUG
			{
			    printf("Refined positions:\n");
			    for (unsigned int i = 0; i < undecided.size(); ++i)
			    {
				printf("  %.3f, %.3f\n", dec_values_X[undecided[i]].as_double(), dec_values_Y[undecided[i]].as_double());
			    }
			}
			#endif
		    }
		    else
		    {
			break;
		    }
		}
		else
		{
		    last_solvable_bounding_box_size = bounding_box_size;
		    break;
		}
	    }
	}
	else
	{
	    break;
	}		    
    }
    if (last_solvable_bounding_box_size > 0)
    {
	return true;
    }

    return false;    
}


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
					const std::vector<Slic3r::Polygon> &polygons)
{
    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());        
    int last_solvable_bounding_box_size = -1;
    
    std::vector<Rational> local_dec_values_X = dec_values_X;
    std::vector<Rational> local_dec_values_Y = dec_values_Y;

    // general plate polygons are currently not supported
    assert(solver_configuration.plate_bounding_polygon.points.size() == 0);
    
    int maximum_bounding_box_size = MAX(solver_configuration.plate_bounding_box.max.x() - solver_configuration.plate_bounding_box.min.x(),
					solver_configuration.plate_bounding_box.max.y() - solver_configuration.plate_bounding_box.min.y());    
    
    for (int bounding_box_size = maximum_bounding_box_size; bounding_box_size > solver_configuration.minimum_bounding_box_size;
	 bounding_box_size -= solver_configuration.bounding_box_size_optimization_step)
    {
	#ifdef DEBUG
	{
	    printf("BBX: %d\n", bounding_box_size);
	}
	#endif
	
	z3::expr_vector bounding_box_assumptions(Context);

	for (unsigned int i = 0; i < undecided.size(); ++i)
	{
	    assume_BedBoundingBox(dec_vars_X[undecided[i]], dec_vars_Y[undecided[i]], polygons[undecided[i]], bounding_box_size, bounding_box_size, bounding_box_assumptions);
	}

	bool sat = false;

	switch (Solver.check(bounding_box_assumptions))
	{
	case z3::sat:
	{
	    sat = true;	    
	    break;
	}
	case z3::unsat:	
	{
	    sat = false;	    
	    break;
	}
	case z3::unknown:
	{
	    sat = false;
	    break;
	}
	default:
	{
	    break;
	}
	}
	
	if (sat)
	{
	    z3::model Model(Solver.get_model());

	    extract_DecisionValuesFromModel(Model,
					    dec_var_names_map,
					    local_dec_values_X,
					    local_dec_values_Y);
	    
	    while (true)
	    {
		bool refined = refine_PolygonWeakNonoverlapping(Solver,
								Context,
								dec_vars_X,
								dec_vars_Y,
								local_dec_values_X,
								local_dec_values_Y,
								fixed,
								undecided,
								polygons);
	       
		
		if (refined)
		{
		    bool refined_sat = false;

		    switch (Solver.check(bounding_box_assumptions))
		    {
		    case z3::sat:
		    {
			refined_sat = true;	    
			break;
		    }
		    case z3::unsat:	
		    {
			refined_sat = false;	    
			break;
		    }
		    case z3::unknown:
		    {
			refined_sat = false;
			break;
		    }
		    default:
		    {
			break;
		    }
		    }
		    
		    if (refined_sat)
		    {
			z3::model Model(Solver.get_model());
			
			extract_DecisionValuesFromModel(Model,
							dec_var_names_map,
							local_dec_values_X,
							local_dec_values_Y);

                        #ifdef DEBUG
			{
			    printf("Refined positions:\n");
			    for (unsigned int i = 0; i < undecided.size(); ++i)
			    {
				printf("  %ld/%ld, %ld/%ld\n",
				       local_dec_values_X[undecided[i]].numerator,
				       local_dec_values_X[undecided[i]].denominator,
				       local_dec_values_Y[undecided[i]].numerator,
				       local_dec_values_Y[undecided[i]].denominator);
			    }
			}
			#endif
		    }
		    else
		    {
			break;
		    }
		}
		else
		{
		    last_solvable_bounding_box_size = bounding_box_size;

		    dec_values_X = local_dec_values_X;
		    dec_values_Y = local_dec_values_Y;
		    break;
		}
	    }
	}
	else
	{
	    break;
	}		    
    }
    if (last_solvable_bounding_box_size > 0)
    {
	return true;
    }

    return false;    
}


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
						  const std::vector<Slic3r::Polygon> &unreachable_polygons)
{
    std::vector<std::vector<Slic3r::Polygon> > _unreachable_polygons;
    _unreachable_polygons.resize(unreachable_polygons.size());

    for (unsigned int poly = 0; poly < unreachable_polygons.size(); ++poly)
    {
	_unreachable_polygons[poly].push_back(unreachable_polygons[poly]);
    }    
    
    return optimize_SequentialWeakPolygonNonoverlapping(Solver,
							Context,
							solver_configuration,
							dec_vars_X,
							dec_vars_Y,
							dec_vars_T,
							dec_values_X,
							dec_values_Y,
							dec_values_T,
							fixed,
							undecided,
							dec_var_names_map,
							polygons,
							_unreachable_polygons);
}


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
						  const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons)
{
    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
    
    int last_solvable_bounding_box_size = -1;

    std::vector<Rational> local_dec_values_X = dec_values_X;
    std::vector<Rational> local_dec_values_Y = dec_values_Y;
    std::vector<Rational> local_dec_values_T = dec_values_T;

    // general plate polygons are currently not supported
    assert(solver_configuration.plate_bounding_polygon.points.size() == 0);
    
    int maximum_bounding_box_size = MAX(solver_configuration.plate_bounding_box.max.x() - solver_configuration.plate_bounding_box.min.x(),
					solver_configuration.plate_bounding_box.max.y() - solver_configuration.plate_bounding_box.min.y());        
    
    for (int bounding_box_size = maximum_bounding_box_size; bounding_box_size > solver_configuration.minimum_bounding_box_size;
	 bounding_box_size -= solver_configuration.bounding_box_size_optimization_step)
    {
	#ifdef DEBUG
	{
	    printf("BBX: %d\n", bounding_box_size);
	}
	#endif
	
	z3::expr_vector bounding_box_assumptions(Context);

	for (unsigned int i = 0; i < undecided.size(); ++i)
	{
	    assume_BedBoundingBox(dec_vars_X[undecided[i]], dec_vars_Y[undecided[i]], polygons[undecided[i]], bounding_box_size, bounding_box_size, bounding_box_assumptions);
	}

	bool sat = false;
	
	switch (Solver.check(bounding_box_assumptions))
	{
	case z3::sat:
	{
	    sat = true;	    
	    break;
	}
	case z3::unsat:	
	{
	    sat = false;	    
	    break;
	}
	case z3::unknown:
	{
	    sat = false;
	    break;
	}
	default:
	{
	    break;
	}
	}
	
	if (sat)
	{
	    #ifdef DEBUG
	    {
		printf("First SAT\n");
	    }
	    #endif
	    z3::model Model(Solver.get_model());

	    extract_DecisionValuesFromModel(Model,
					    dec_var_names_map,
					    local_dec_values_X,
					    local_dec_values_Y,
					    local_dec_values_T);

	    while (true)
	    {
		bool refined = refine_SequentialPolygonWeakNonoverlapping(Solver,
									  Context,
									  dec_vars_X,
									  dec_vars_Y,
									  dec_vars_T,
									  local_dec_values_X,
									  local_dec_values_Y,
									  local_dec_values_T,
									  fixed,
									  undecided,
									  polygons,
									  unreachable_polygons);
	       
		
		if (refined)
		{
		    bool refined_sat = false;
		    
		    switch (Solver.check(bounding_box_assumptions))
		    {
		    case z3::sat:
		    {
			refined_sat = true;	    
			break;
		    }
		    case z3::unsat:	
		    {
			refined_sat = false;	    
			break;
		    }
		    case z3::unknown:
		    {
			refined_sat = false;
			break;
		    }
		    default:
		    {
			break;
		    }
		    }
		    		    
		    if (refined_sat)
		    {
			z3::model Model(Solver.get_model());
			
			extract_DecisionValuesFromModel(Model,
							dec_var_names_map,
							local_dec_values_X,
							local_dec_values_Y,
							local_dec_values_T);

                        #ifdef DEBUG
			{
			    printf("Refined positions:\n");
			    for (unsigned int i = 0; i < undecided.size(); ++i)
			    {
				printf("  i:%d, undecided[i]:%d: %ld/%ld (%.3f), %ld/%ld (%.3f) [%ld/%ld (%.3f)]\n",
				       i, undecided[i],
				       local_dec_values_X[undecided[i]].numerator,
				       local_dec_values_X[undecided[i]].denominator,
				       local_dec_values_X[undecided[i]].as_double(),  
				       local_dec_values_Y[undecided[i]].numerator,
				       local_dec_values_Y[undecided[i]].denominator,
				       local_dec_values_Y[undecided[i]].as_double(),				       
				       local_dec_values_T[undecided[i]].numerator,
				       local_dec_values_T[undecided[i]].denominator,
				       local_dec_values_T[undecided[i]].as_double());
			    }
			}
			#endif
		    }
		    else
		    {
			if (last_solvable_bounding_box_size > 0)
			{
			    return true;
			}
			else
			{
			    return false;
			}
		    }
		}
		else
		{
		    last_solvable_bounding_box_size = bounding_box_size;

		    dec_values_X = local_dec_values_X;
		    dec_values_Y = local_dec_values_Y;
		    dec_values_T = local_dec_values_T;		    
		    break;
		}
	    }
	}
	else
	{
	    #ifdef DEBUG
	    {
		printf("First UNSAT\n");
	    }
	    #endif
	    if (last_solvable_bounding_box_size > 0)
	    {
		return true;
	    }
	    else
	    {
		return false;
	    }
	}		    
    }
    return false;
}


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
							  const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons)
{
    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());    
    
    int last_solvable_bounding_box_size = -1;

    std::vector<Rational> local_dec_values_X = dec_values_X;
    std::vector<Rational> local_dec_values_Y = dec_values_Y;
    std::vector<Rational> local_dec_values_T = dec_values_T;

    int box_min_x = solver_configuration.plate_bounding_box.min.x();
    int box_max_x = solver_configuration.plate_bounding_box.max.x();
    int box_min_y = solver_configuration.plate_bounding_box.min.y();
    int box_max_y = solver_configuration.plate_bounding_box.max.y();
    
    while (box_min_x < box_max_x && box_min_y < box_max_y)
    {
	#ifdef DEBUG
	{
	    printf("BBX: %d, %d, %d, %d\n", box_min_x, box_max_x, box_min_y, box_max_y);
	}
	#endif
	
	z3::expr_vector bounding_box_assumptions(Context);

	for (unsigned int i = 0; i < undecided.size(); ++i)
	{
	    assume_BedBoundingBox(dec_vars_X[undecided[i]],
				   dec_vars_Y[undecided[i]],
				   polygons[undecided[i]],
				   box_min_x,
				   box_min_y,
				   box_max_x,
				   box_max_y,
				   bounding_box_assumptions);
	}

	bool sat = false;
	
	switch (Solver.check(bounding_box_assumptions))
	{
	case z3::sat:
	{
	    sat = true;	    
	    break;
	}
	case z3::unsat:	
	{
	    sat = false;	    
	    break;
	}
	case z3::unknown:
	{
	    sat = false;
	    break;
	}
	default:
	{
	    break;
	}
	}
	
	if (sat)
	{
	    #ifdef DEBUG
	    {
		printf("First SAT\n");
	    }
	    #endif
	    z3::model Model(Solver.get_model());

	    extract_DecisionValuesFromModel(Model,
					    dec_var_names_map,
					    local_dec_values_X,
					    local_dec_values_Y,
					    local_dec_values_T);

	    while (true)
	    {
		bool refined = refine_SequentialPolygonWeakNonoverlapping(Solver,
									  Context,
									  dec_vars_X,
									  dec_vars_Y,
									  dec_vars_T,
									  local_dec_values_X,
									  local_dec_values_Y,
									  local_dec_values_T,
									  fixed,
									  undecided,
									  polygons,
									  unreachable_polygons);
	       
		
		if (refined)
		{
		    bool refined_sat = false;

		    switch (Solver.check(bounding_box_assumptions))
		    {
		    case z3::sat:
		    {
			refined_sat = true;	    
			break;
		    }
		    case z3::unsat:	
		    {
			refined_sat = false;	    
			break;
		    }
		    case z3::unknown:
		    {
			refined_sat = false;
			break;
		    }
		    default:
		    {
			break;
		    }
		    }
		    		    
		    if (refined_sat)
		    {
			z3::model Model(Solver.get_model());
			
			extract_DecisionValuesFromModel(Model,
							dec_var_names_map,
							local_dec_values_X,
							local_dec_values_Y,
							local_dec_values_T);

                        #ifdef DEBUG
			{
			    printf("Refined positions:\n");
			    for (unsigned int i = 0; i < undecided.size(); ++i)
			    {
				printf("  i:%d, undecided[i]:%d: %ld/%ld (%.3f), %ld/%ld (%.3f) [%ld/%ld (%.3f)]\n",
				       i, undecided[i],
				       local_dec_values_X[undecided[i]].numerator,
				       local_dec_values_X[undecided[i]].denominator,
				       local_dec_values_X[undecided[i]].as_double(),  
				       local_dec_values_Y[undecided[i]].numerator,
				       local_dec_values_Y[undecided[i]].denominator,
				       local_dec_values_Y[undecided[i]].as_double(),				       
				       local_dec_values_T[undecided[i]].numerator,
				       local_dec_values_T[undecided[i]].denominator,
				       local_dec_values_T[undecided[i]].as_double());
			    }
			}
			#endif
		    }
		    else
		    {
			if (last_solvable_bounding_box_size > 0)
			{
			    return true;
			}
			else
			{
			    return false;
			}
		    }
		}
		else
		{
		    last_solvable_bounding_box_size = box_max_x;

		    dec_values_X = local_dec_values_X;
		    dec_values_Y = local_dec_values_Y;
		    dec_values_T = local_dec_values_T;		    
		    break;
		}
	    }
	}
	else
	{
	    #ifdef DEBUG
	    {
		printf("First UNSAT\n");
	    }
	    #endif
	    if (last_solvable_bounding_box_size > 0)
	    {
		return true;
	    }
	    else
	    {
		return false;
	    }
	}


	box_min_x += solver_configuration.bounding_box_size_optimization_step;
	box_max_x -= solver_configuration.bounding_box_size_optimization_step;	
	
	box_min_y += solver_configuration.bounding_box_size_optimization_step;
	box_max_y -= solver_configuration.bounding_box_size_optimization_step;

	if (box_min_x >= box_max_x || box_min_y >= box_max_y)
	{
	    break;
	}	
    }
    return false;
}


bool checkArea_SequentialWeakPolygonNonoverlapping(coord_t                                           box_min_x,
						   coord_t                                           box_min_y,
						   coord_t                                           box_max_x,
						   coord_t                                           box_max_y,
						   const std::vector<int>                           &fixed,
						   const std::vector<int>                           &undecided,
						   const std::vector<Slic3r::Polygon>               &polygons,
						   const std::vector<std::vector<Slic3r::Polygon> > &SEQ_UNUSED(unreachable_polygons))
{
    assert(box_max_x >= box_min_x && box_max_y >= box_min_y);
    
    double check_area = (box_max_x - box_min_x) * (box_max_y - box_min_y);
    double polygon_area = calc_PolygonArea(fixed, undecided, polygons);

    #ifdef DEBUG
    {
	printf("Fast checkging for box: %d, %d, %d, %d\n", box_min_x, box_min_y, box_max_x, box_max_y);    
	printf("Check area: %.3f\n", check_area);
	printf("Polygon area: %.3f\n", polygon_area);
    }
    #endif
    
    if (polygon_area - check_area > EPSILON)
    {
	return false;
    }
    
    return true;
}


bool checkArea_SequentialWeakPolygonNonoverlapping(const Slic3r::Polygon                            &bounding_polygon,
						   const std::vector<int>                           &fixed,
						   const std::vector<int>                           &undecided,
						   const std::vector<Slic3r::Polygon>               &polygons,
						   const std::vector<std::vector<Slic3r::Polygon> > &SEQ_UNUSED(unreachable_polygons))
{
    double polygon_area = calc_PolygonArea(fixed, undecided, polygons);

    #ifdef DEBUG
    {
	printf("Check area: %.3f\n", bounding_polygon.area());
	printf("Polygon area: %.3f\n", polygon_area);
    }
    #endif
    
    if (polygon_area - bounding_polygon.area() > EPSILON)
    {
	return false;
    }
    
    return true;    
}



bool checkExtens_SequentialWeakPolygonNonoverlapping(coord_t                                           box_min_x,
						     coord_t                                           box_min_y,
						     coord_t                                           box_max_x,
						     coord_t                                           box_max_y,
						     std::vector<Rational>                            &dec_values_X,
						     std::vector<Rational>                            &dec_values_Y,
						     const std::vector<int>                           &fixed,
						     const std::vector<int>                           &undecided,
						     const std::vector<Slic3r::Polygon>               &polygons,
						     const std::vector<std::vector<Slic3r::Polygon> > &SEQ_UNUSED(unreachable_polygons))
{
    double min_X, max_X, min_Y, max_Y;

    if (!fixed.empty())
    {
	BoundingBox polygon_box = get_extents(polygons[fixed[0]]);
		    
	min_X = dec_values_X[fixed[0]].as_double() + polygon_box.min.x();
	min_Y = dec_values_Y[fixed[0]].as_double() + polygon_box.min.y();
	
	max_X = dec_values_X[fixed[0]].as_double() + polygon_box.max.x();
	max_Y = dec_values_Y[fixed[0]].as_double() + polygon_box.max.y();		    
    
	for (unsigned int i = 1; i < fixed.size(); ++i)
	{	
	    BoundingBox polygon_box = get_extents(polygons[fixed[i]]);

	    double next_min_X = dec_values_X[fixed[i]].as_double() + polygon_box.min.x();
			
	    if (next_min_X < min_X)
	    {
		min_X = next_min_X;
	    }
	    double next_min_Y = dec_values_Y[fixed[i]].as_double() + polygon_box.min.y();

	    if (next_min_Y < min_Y)
	    {
		min_Y = next_min_Y;
	    }

	    double next_max_X = dec_values_X[fixed[i]].as_double() + polygon_box.max.x();

	    if (next_max_X > max_X)
	    {
		max_X = next_max_X;
	    }	    
	    double next_max_Y = dec_values_Y[fixed[i]].as_double() + polygon_box.max.y();

	    if (next_max_Y > max_Y)
	    {
		max_Y = next_max_Y;
	    }	    	    
	}
	
	#ifdef DEBUG
	{
	    printf("Box:%d,%d,%d,%d\n", box_min_x, box_max_x, box_min_y, box_max_y);
	    printf("Fix:%.3f,%.3f,%.3f,%.3f\n", min_X, max_X, min_Y, max_Y);
	}
	#endif
	
	if (min_X < box_min_x || max_X > box_max_x || min_Y < box_min_y || max_Y > box_max_y)
	{
	    return false;
	}
    }
    return true;
}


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
								const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons)
{
    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());    
   
    coord_t last_solvable_bounding_box_size = -1;

    std::vector<Rational> local_dec_values_X = dec_values_X;
    std::vector<Rational> local_dec_values_Y = dec_values_Y;
    std::vector<Rational> local_dec_values_T = dec_values_T;        

    coord_t half_x_min = box_half_x_min;
    coord_t half_x_max = box_half_x_max;

    coord_t half_y_min = box_half_y_min;;
    coord_t half_y_max = box_half_y_max;

    while (ABS(half_x_max - half_x_min) > 1 && ABS(half_y_max - half_y_min) > 1)
    {
	#ifdef DEBUG
	{
	    printf("Halves: %d, %d, %d, %d\n", half_x_min, half_x_max, half_y_min, half_y_max);
	}
	#endif

	bool size_solvable = false;
	
	z3::expr_vector bounding_box_assumptions(Context);

	coord_t box_min_x = (half_x_max + half_x_min) / 2;
	coord_t box_max_x = solver_configuration.plate_bounding_box.max.x() - box_min_x;
	coord_t box_min_y = (half_y_max + half_y_min) / 2;
	coord_t box_max_y = solver_configuration.plate_bounding_box.max.y() - box_min_y;

	#ifdef DEBUG
	{
	    printf("BBX: %d, %d, %d, %d\n", box_min_x, box_max_x, box_min_y, box_max_y);
	}
	#endif

	for (unsigned int i = 0; i < undecided.size(); ++i)
	{
	    assume_BedBoundingBox(dec_vars_X[undecided[i]],
				  dec_vars_Y[undecided[i]],
				  polygons[undecided[i]],
				  box_min_x,
				  box_min_y,
				  box_max_x,
				  box_max_y,
				  bounding_box_assumptions);
	}	

	bool sat = false;

	if (checkArea_SequentialWeakPolygonNonoverlapping(box_min_x,
							  box_min_y,
							  box_max_x,
							  box_max_y,
							  fixed,
							  undecided,	       
							  polygons,
							  unreachable_polygons))
	{
	    switch (Solver.check(bounding_box_assumptions))
	    {
	    case z3::sat:
	    {
		sat = true;	    
		break;
	    }
	    case z3::unsat:	
	    {
		sat = false;	    
		break;
	    }
	    case z3::unknown:
	    {
		sat = false;
		break;
	    }
	    default:
	    {
		break;
	    }
	    }
	}
	else
	{
	    sat = false;
	}

	if (sat)
	{
	    #ifdef DEBUG
	    {
		printf("First SAT\n");
	    }
	    #endif
	    z3::model Model(Solver.get_model());

	    extract_DecisionValuesFromModel(Model,
					    dec_var_names_map,
					    local_dec_values_X,
					    local_dec_values_Y,
					    local_dec_values_T);

	    while (true)
	    {
		bool refined = refine_SequentialPolygonWeakNonoverlapping(Solver,
									  Context,
									  dec_vars_X,
									  dec_vars_Y,
									  dec_vars_T,
									  local_dec_values_X,
									  local_dec_values_Y,
									  local_dec_values_T,
									  fixed,
									  undecided,
									  polygons,
									  unreachable_polygons);
		
		if (refined)
		{
		    bool refined_sat = false;

		    if (checkArea_SequentialWeakPolygonNonoverlapping(box_min_x,
								      box_min_y,
								      box_max_x,
								      box_max_y,
								      fixed,
								      undecided,	       
								      polygons,
								      unreachable_polygons))
		    {
			switch (Solver.check(bounding_box_assumptions))
			{
			case z3::sat:
			{
			    refined_sat = true;	    
			    break;
			}
			case z3::unsat:	
			{
			    refined_sat = false;	    
			    break;
			}
			case z3::unknown:
			{
			    refined_sat = false;
			    break;
			}
			default:
			{
			    break;
			}
			}
		    }
		    else
		    {
			refined_sat = false;
		    }
		    		    		    
		    if (refined_sat)
		    {
			z3::model Model(Solver.get_model());

			extract_DecisionValuesFromModel(Model,
							dec_var_names_map,
							local_dec_values_X,
							local_dec_values_Y,
							local_dec_values_T);

                        #ifdef DEBUG
			{
			    printf("Refined positions:\n");
			    for (unsigned int i = 0; i < undecided.size(); ++i)
			    {
				printf("  i:%d, undecided[i]:%d: %ld/%ld (%.3f), %ld/%ld (%.3f) [%ld/%ld (%.3f)]\n",
				       i, undecided[i],
				       local_dec_values_X[undecided[i]].numerator,
				       local_dec_values_X[undecided[i]].denominator,
				       local_dec_values_X[undecided[i]].as_double(),  
				       local_dec_values_Y[undecided[i]].numerator,
				       local_dec_values_Y[undecided[i]].denominator,
				       local_dec_values_Y[undecided[i]].as_double(),				       
				       local_dec_values_T[undecided[i]].numerator,
				       local_dec_values_T[undecided[i]].denominator,
				       local_dec_values_T[undecided[i]].as_double());
			    }
			}
			#endif
		    }
		    else
		    {
			size_solvable = false;
			break;
		    }
		}
		else
		{
		    last_solvable_bounding_box_size = box_max_x;

		    dec_values_X = local_dec_values_X;
		    dec_values_Y = local_dec_values_Y;
		    dec_values_T = local_dec_values_T;		    

		    size_solvable = true;
		    break;
		}
	    }
	}
	else
	{
            #ifdef DEBUG
	    {
		printf("First UNSAT\n");
	    }
	    #endif
	    
	    if (last_solvable_bounding_box_size > 0)
	    {
		size_solvable = false;
	    }
	    else
	    {
		size_solvable = false;		
	    }
	}

	coord_t half_x_med = (half_x_max + half_x_min) / 2;
	coord_t half_y_med = (half_y_max + half_y_min) / 2;
		    
	if (size_solvable)
	{
	    #ifdef DEBUG
	    {
		printf("Solvable\n");
	    }
	    #endif
	    half_x_min = half_x_med;
	    half_y_min = half_y_med;	    
	}
	else
	{
	    #ifdef DEBUG
	    {
		printf("Unsolvable\n");
	    }
	    #endif
	    half_x_max = half_x_med;
	    half_y_max = half_y_med;	    
	}
	#ifdef DEBUG
	{
	    printf("Halves augmented: X:[%d,%d] Y:[%d,%d]\n", half_x_min, half_x_max, half_y_min, half_y_max);
	}
	#endif       
    }
   
    if (last_solvable_bounding_box_size > 0)
    {
	box_half_x_max = half_x_max;
	box_half_y_max = half_y_max;
	
	return true;
    }    
    return false;
}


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
								   const z3::expr_vector                            &presence_constraints,
								   const ProgressRange                              &progress_range,								   
								   std::function<void(int)>                          progress_callback)
{
    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
    
    #ifdef DEBUG
    {    
	printf("Progress range: %d -- %d\n", progress_range.progress_min, progress_range.progress_max);
    }
    #endif
    
    coord_t last_solvable_bounding_box_size = -1;

    std::vector<Rational> local_dec_values_X = dec_values_X;
    std::vector<Rational> local_dec_values_Y = dec_values_Y;
    std::vector<Rational> local_dec_values_T = dec_values_T;

    coord_t half_x_min = box_half_x_min;
    coord_t half_x_max = box_half_x_max;

    coord_t half_y_min = box_half_y_min;
    coord_t half_y_max = box_half_y_max;

    int progress_total_estimation = MAX(1, std::log2(ABS(half_x_max - half_x_min)));
    int progress = 0;
            
    while (ABS(half_x_max - half_x_min) > 1 && ABS(half_y_max - half_y_min) > 1)
    {	
	#ifdef DEBUG
      	{
	    printf("Halves: %d, %d, %d, %d\n", half_x_min, half_x_max, half_y_min, half_y_max);
	}
	#endif

	bool size_solvable = false;
	
	z3::expr_vector bounding_box_assumptions(Context);

	coord_t box_x_size = half_x_max - half_x_min;
	coord_t box_y_size = half_y_max - half_y_min;
    
	coord_t box_min_x = solver_configuration.plate_bounding_box.min.x() + box_x_size / 2;
	coord_t box_max_x = solver_configuration.plate_bounding_box.max.x() - box_x_size / 2;
    
	coord_t box_min_y = solver_configuration.plate_bounding_box.min.y() + box_y_size / 2;
	coord_t box_max_y = solver_configuration.plate_bounding_box.max.y() - box_y_size / 2;

	/*
	coord_t box_min_x = (half_x_max + half_x_min) / 2;	
	coord_t box_max_x = solver_configuration.plate_bounding_box.max.x() - box_min_x;
	coord_t box_min_y = (half_y_max + half_y_min) / 2;
	coord_t box_max_y = solver_configuration.plate_bounding_box.max.y() - box_min_y;
	*/
	
	#ifdef DEBUG
	{
	    printf("BBX: %d, %d, %d, %d\n", box_min_x, box_max_x, box_min_y, box_max_y);
	}
	#endif

	z3::expr_vector	complete_assumptions(Context);

	for (unsigned int i = 0; i < presence_constraints.size(); ++i)
	{
	    complete_assumptions.push_back(presence_constraints[i]);
	}

	for (unsigned int i = 0; i < undecided.size(); ++i)
	{
	    assume_BedBoundingBox(dec_vars_X[undecided[i]],
				  dec_vars_Y[undecided[i]],
				  polygons[undecided[i]],
				  box_min_x,
				  box_min_y,
				  box_max_x,
				  box_max_y,
				  complete_assumptions);
	}	

	bool sat = false;

	if (checkArea_SequentialWeakPolygonNonoverlapping(box_min_x,
							  box_min_y,
							  box_max_x,
							  box_max_y,
							  fixed,
							  undecided,	       
							  polygons,
							  unreachable_polygons))
	{	    
	    switch (Solver.check(complete_assumptions))
	    {
	    case z3::sat:
	    {
		sat = true;	    
		break;
	    }
	    case z3::unsat:	
	    {
		sat = false;	    
		break;
	    }
	    case z3::unknown:
	    {
		sat = false;
		break;
	    }
	    default:
	    {
		break;
	    }
	    }
	}
	else
	{
	    sat = false;
	}

	if (sat)
	{
	    #ifdef DEBUG
	    {
		printf("First SAT\n");
	    }
	    #endif
	    z3::model Model(Solver.get_model());

	    extract_DecisionValuesFromModel(Model,
					    dec_var_names_map,
					    local_dec_values_X,
					    local_dec_values_Y,
					    local_dec_values_T);

	    int total_refines = 0;

	    while (true)
	    {
		bool refined = refine_ConsequentialPolygonWeakNonoverlapping(Solver,
									     Context,
									     dec_vars_X,
									     dec_vars_Y,
									     dec_vars_T,
									     local_dec_values_X,
									     local_dec_values_Y,
									     local_dec_values_T,
									     fixed,
									     undecided,
									     polygons,
									     unreachable_polygons);
		if (refined)
		{
		    ++total_refines;

		    bool refined_sat = false;

		    if (total_refines < solver_configuration.max_refines)
		    {
			if (checkArea_SequentialWeakPolygonNonoverlapping(box_min_x,
									  box_min_y,
									  box_max_x,
									  box_max_y,
									  fixed,
									  undecided,	       
									  polygons,
									  unreachable_polygons))
			{			    
			    switch (Solver.check(complete_assumptions))
			    {
			    case z3::sat:
			    {
				refined_sat = true;	    
				break;
			    }
			    case z3::unsat:	
			    {
				refined_sat = false;	    
				break;
			    }
			    case z3::unknown:
			    {
				refined_sat = false;
				break;
			    }
			    default:
			    {
				break;
			    }
			    }
			}
			else
			{
			    refined_sat = false;
			}
		    }

		    progress_callback(progress_range.progress_min + (progress_range.progress_max - progress_range.progress_min) * progress / progress_total_estimation);
		    		    
		    if (refined_sat)
		    {
			z3::model Model(Solver.get_model());

			extract_DecisionValuesFromModel(Model,
							dec_var_names_map,
							local_dec_values_X,
							local_dec_values_Y,
							local_dec_values_T);

                        #ifdef DEBUG
			{
			    printf("Refined positions:\n");
			    for (unsigned int i = 0; i < undecided.size(); ++i)
			    {
				printf("  i:%d, undecided[i]:%d: %ld/%ld (%.3f), %ld/%ld (%.3f) [%ld/%ld (%.3f)]\n",
				       i, undecided[i],
				       local_dec_values_X[undecided[i]].numerator,
				       local_dec_values_X[undecided[i]].denominator,
				       local_dec_values_X[undecided[i]].as_double(),  
				       local_dec_values_Y[undecided[i]].numerator,
				       local_dec_values_Y[undecided[i]].denominator,
				       local_dec_values_Y[undecided[i]].as_double(),				       
				       local_dec_values_T[undecided[i]].numerator,
				       local_dec_values_T[undecided[i]].denominator,
				       local_dec_values_T[undecided[i]].as_double());
			    }
			}
			#endif
		    }
		    else
		    {
			size_solvable = false;
			break;
		    }
		}
		else
		{
		    last_solvable_bounding_box_size = box_max_x;

		    dec_values_X = local_dec_values_X;
		    dec_values_Y = local_dec_values_Y;
		    dec_values_T = local_dec_values_T;		    

		    size_solvable = true;
		    break;
		}
	    }
	}
	else
	{
            #ifdef DEBUG
	    {
		printf("First UNSAT\n");
	    }
	    #endif
	    
	    size_solvable = false;
	}

	coord_t half_x_med = (half_x_max + half_x_min) / 2;
	coord_t half_y_med = (half_y_max + half_y_min) / 2;
		    
	if (size_solvable)
	{
	    #ifdef DEBUG
	    {
		printf("Solvable\n");
	    }
	    #endif
	    half_x_min = half_x_med;
	    half_y_min = half_y_med;
	}
	else
	{
	    #ifdef DEBUG
	    {
		printf("Unsolvable\n");
	    }	    
	    #endif
	    half_x_max = half_x_med;
	    half_y_max = half_y_med;	    
	}
	#ifdef DEBUG
	{
	    printf("Halves augmented: X:[%d,%d] Y:[%d,%d]\n", half_x_min, half_x_max, half_y_min, half_y_max);
	}
	#endif

	progress = MIN(progress + 1, progress_total_estimation);
	progress_callback(progress_range.progress_min + (progress_range.progress_max - progress_range.progress_min) * progress / progress_total_estimation);
    }
    progress_callback(progress_range.progress_max);    
    
    if (last_solvable_bounding_box_size > 0)
    {
	box_half_x_max = half_x_max;
	box_half_y_max = half_y_max;
	
	return true;
    }
    return false;
}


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
									    std::function<void(int)>                          progress_callback)
{
    BoundingBox reset_inner_half_box = BoundingBox{ { solver_configuration.plate_bounding_box.max.x(), solver_configuration.plate_bounding_box.max.y() },
						    { solver_configuration.plate_bounding_box.max.x(), solver_configuration.plate_bounding_box.max.y() } };
    /*
    inner_half_box = BoundingBox{ { solver_configuration.plate_bounding_box.max.x(), inner_half_box.max.y() },
				  { solver_configuration.plate_bounding_box.max.x(), inner_half_box.max.y() } };    
    */
    if (inner_half_box.min.x() < 0)
    {
	inner_half_box = reset_inner_half_box;
    }    

    bool optimized =  optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepYX(Solver,
										       Context,
										       solver_configuration,
										       inner_half_box, 
										       dec_vars_X,
										       dec_vars_Y,
										       dec_vars_T,
										       dec_values_X,
										       dec_values_Y,
										       dec_values_T,
										       fixed,
										       undecided,
										       dec_var_names_map,
										       polygons,
										       unreachable_polygons,
										       presence_constraints,
										       progress_range,
										       progress_callback);

    if (!optimized)
    {
	inner_half_box = reset_inner_half_box;
    }

    return optimized;
}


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
									    std::function<void(int)>                          progress_callback)
{
    BoundingBox reset_inner_half_box = BoundingBox{ { solver_configuration.plate_bounding_box.max.x(), solver_configuration.plate_bounding_box.min.y() },
						    { solver_configuration.plate_bounding_box.max.x(), solver_configuration.plate_bounding_box.min.y() } };

    if (inner_half_box.min.x() < 0)
    {
	inner_half_box = reset_inner_half_box;
    }        

    bool optimized = optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepYX(Solver,
										      Context,
										      solver_configuration,
										      inner_half_box, 
										      dec_vars_X,
										      dec_vars_Y,
										      dec_vars_T,
										      dec_values_X,
										      dec_values_Y,
										      dec_values_T,
										      fixed,
										      undecided,
										      dec_var_names_map,
										      polygons,
										      unreachable_polygons,
										      presence_constraints,
										      progress_range,
										      progress_callback);

    if (!optimized)
    {
	inner_half_box = reset_inner_half_box;
    }
    return optimized;    
}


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
									    std::function<void(int)>                          progress_callback)
{
    BoundingBox reset_inner_half_box = BoundingBox{ { solver_configuration.plate_bounding_box.min.x(), solver_configuration.plate_bounding_box.max.y() },
						    { solver_configuration.plate_bounding_box.min.x(), solver_configuration.plate_bounding_box.max.y() } };

    if (inner_half_box.min.x() < 0)
    {
	inner_half_box = reset_inner_half_box;
    }            

    bool optimized = optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepYX(Solver,
										      Context,
										      solver_configuration,
										      inner_half_box, 
										      dec_vars_X,
										      dec_vars_Y,
										      dec_vars_T,
										      dec_values_X,
										      dec_values_Y,
										      dec_values_T,
										      fixed,
										      undecided,
										      dec_var_names_map,
										      polygons,
										      unreachable_polygons,
										      presence_constraints,
										      progress_range,
										      progress_callback);
    if (!optimized)
    {
	inner_half_box = reset_inner_half_box;
    }
    return optimized;
}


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
									    std::function<void(int)>                          progress_callback)
{
    BoundingBox reset_inner_half_box = BoundingBox{ { solver_configuration.plate_bounding_box.min.x(), solver_configuration.plate_bounding_box.min.y() },
						    { solver_configuration.plate_bounding_box.min.x(), solver_configuration.plate_bounding_box.min.y() } };

    if (inner_half_box.min.x() < 0)
    {
	inner_half_box = reset_inner_half_box;
    }        
   
    bool optimized = optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticSweepYX(Solver,
										      Context,
										      solver_configuration,
										      inner_half_box, 
										      dec_vars_X,
										      dec_vars_Y,
										      dec_vars_T,
										      dec_values_X,
										      dec_values_Y,
										      dec_values_T,
										      fixed,
										      undecided,
										      dec_var_names_map,
										      polygons,
										      unreachable_polygons,
										      presence_constraints,
										      progress_range,
										      progress_callback);
    if (!optimized)
    {
	inner_half_box = reset_inner_half_box;
    }

    return optimized;    
}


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
								      std::function<void(int)>                          progress_callback)
{
    enum 
    {
	SWEEPING_PHASE_UNDEFINED,
	SWEEPING_PHASE_X_AXIS,
	SWEEPING_PHASE_Y_AXIS
    } sweeping_phase = SWEEPING_PHASE_UNDEFINED;

    enum
    {
	Y_HALVING_IN_UNDEFINED,
	Y_HALVING_IN_MIN,
	Y_HALVING_IN_MAX
    } y_halving = Y_HALVING_IN_UNDEFINED;

    enum
    {
	X_HALVING_IN_UNDEFINED,
	X_HALVING_IN_MIN,
	X_HALVING_IN_MAX
    } x_halving = X_HALVING_IN_UNDEFINED;
    
    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
    
    #ifdef DEBUG
    {    
	printf("Progress range: %d -- %d\n", progress_range.progress_min, progress_range.progress_max);
    }
    #endif
    
    bool solving_result = false;

    std::vector<Rational> local_dec_values_X = dec_values_X;
    std::vector<Rational> local_dec_values_Y = dec_values_Y;
    std::vector<Rational> local_dec_values_T = dec_values_T;

    BoundingBox _inner_half_box = inner_half_box;
    /*
    BoundingBox{ { solver_configuration.plate_bounding_box.max.x(), solver_configuration.plate_bounding_box.max.y() },
	         { solver_configuration.plate_bounding_box.max.x(), solver_configuration.plate_bounding_box.max.y() } };
    */
    BoundingBox _outer_half_box = solver_configuration.plate_bounding_box;    

    if (_inner_half_box.max.y() == _outer_half_box.max.y())
    {
	y_halving = Y_HALVING_IN_MIN;
    }
    else
    {
	if (_inner_half_box.min.y() == _outer_half_box.min.y())
	{
	    y_halving = Y_HALVING_IN_MAX;
	}
	else
	{
	    assert(false);
	}
    }

    if (_inner_half_box.max.x() == _outer_half_box.max.x())
    {
	x_halving = X_HALVING_IN_MIN;
    }
    else
    {
	if (_inner_half_box.min.x() == _outer_half_box.min.x())
	{
	    x_halving = X_HALVING_IN_MAX;
	}
	else
	{
	    assert(false);
	}
    }    

    int progress_total_estimation = MAX(1, std::log2(1 + MAX(ABS(_outer_half_box.min.x() - _inner_half_box.min.x()), ABS(_outer_half_box.max.x() - _inner_half_box.max.x()))
						       + MAX(ABS(_outer_half_box.min.y() - _inner_half_box.min.y()), ABS(_outer_half_box.max.y() - _inner_half_box.max.y()))));
    int progress = 0;

    sweeping_phase = SWEEPING_PHASE_Y_AXIS;

    while (   ABS(_outer_half_box.min.y() - _inner_half_box.min.y()) > 1
	   || ABS(_outer_half_box.max.y() - _inner_half_box.max.y()) > 1
	   || ABS(_outer_half_box.min.x() - _inner_half_box.min.x()) > 1
	   || ABS(_outer_half_box.max.x() - _inner_half_box.max.x()) > 1)
    {
	if (ABS(_outer_half_box.min.y() - _inner_half_box.min.y()) <= 1 && ABS(_outer_half_box.max.y() - _inner_half_box.max.y()) <= 1)
	{
	    #ifdef DEBUG
	    {
		printf("Switching phase\n");
	    }
	    #endif
	    sweeping_phase = SWEEPING_PHASE_X_AXIS;
	}
	
	#ifdef DEBUG
      	{
	    printf("Diffs: %d,%d,%d,%d\n", ABS(_outer_half_box.min.x() - _inner_half_box.min.x()),
		   ABS(_outer_half_box.max.x() - _inner_half_box.max.x()),
		   ABS(_outer_half_box.min.y() - _inner_half_box.min.y()),
		   ABS(_outer_half_box.max.y() - _inner_half_box.max.y()));
	    
	    printf("Inner half box: %d, %d, %d, %d\n", _inner_half_box.min.x(), _inner_half_box.min.y(), _inner_half_box.max.x(), _inner_half_box.max.y());
	    printf("Outer half box: %d, %d, %d, %d\n", _outer_half_box.min.x(), _outer_half_box.min.y(), _outer_half_box.max.x(), _outer_half_box.max.y());
	}
	#endif

	bool size_solvable = false;

	coord_t box_min_x = 0;
	coord_t box_max_x = 0;

	coord_t box_min_y = 0;
	coord_t box_max_y = 0;	
	
	switch (sweeping_phase)
	{
	case SWEEPING_PHASE_X_AXIS:
	{
	    switch (x_halving)
	    {
	    case X_HALVING_IN_MIN:
	    {
		box_min_x = (_outer_half_box.min.x() + _inner_half_box.min.x()) / 2;
		box_max_x = _outer_half_box.max.x();		
		break;
	    }
	    case X_HALVING_IN_MAX:
	    {
		box_min_x = _outer_half_box.min.x();
		box_max_x = (_outer_half_box.max.x() + _inner_half_box.max.x()) / 2;				
		break;
	    }
	    default:
	    {
		assert(false);
	    }
	    }	    
	    box_min_y = _outer_half_box.min.y();
	    box_max_y = _outer_half_box.max.y();
	    break;
	}
	case SWEEPING_PHASE_Y_AXIS:
	{
	    box_min_x = _outer_half_box.min.x();
	    box_max_x = _outer_half_box.max.x();

	    switch (y_halving)
	    {
	    case Y_HALVING_IN_MIN:
	    {
		box_min_y = (_outer_half_box.min.y() + _inner_half_box.min.y()) / 2;
		box_max_y = _outer_half_box.max.y();		
		break;
	    }
	    case Y_HALVING_IN_MAX:
	    {
		box_min_y = _outer_half_box.min.y();
		box_max_y = (_outer_half_box.max.y() + _inner_half_box.max.y()) / 2;
		break;
	    }
	    default:
	    {
		assert(false);
	    }
	    }
	    break;
	}
	default:
	{
	    assert(false);
	}
	}
	
	#ifdef DEBUG
	{
	    printf("BBX: %d, %d, %d, %d\n", box_min_x, box_max_x, box_min_y, box_max_y);
	}
	#endif

	z3::expr_vector	complete_assumptions(Context);

	for (unsigned int i = 0; i < presence_constraints.size(); ++i)
	{
	    complete_assumptions.push_back(presence_constraints[i]);
	}

	for (unsigned int i = 0; i < undecided.size(); ++i)
	{
	    assume_BedBoundingBox(dec_vars_X[undecided[i]],
				  dec_vars_Y[undecided[i]],
				  polygons[undecided[i]],
				  box_min_x,
				  box_min_y,
				  box_max_x,
				  box_max_y,
				  complete_assumptions);
	}	

	bool sat = false;

	if (checkArea_SequentialWeakPolygonNonoverlapping(box_min_x,
							  box_min_y,
							  box_max_x,
							  box_max_y,
							  fixed,
							  undecided,	       
							  polygons,
							  unreachable_polygons))
	{	    
	    switch (Solver.check(complete_assumptions))
	    {
	    case z3::sat:
	    {
		sat = true;	    
		break;
	    }
	    case z3::unsat:	
	    {
		sat = false;	    
		break;
	    }
	    case z3::unknown:
	    {
		sat = false;
		break;
	    }
	    default:
	    {
		break;
	    }
	    }
	}
	else
	{
	    sat = false;
	}

	if (sat)
	{
	    #ifdef DEBUG
	    {
		printf("First SAT\n");
	    }
	    #endif
	    z3::model Model(Solver.get_model());

	    extract_DecisionValuesFromModel(Model,
					    dec_var_names_map,
					    local_dec_values_X,
					    local_dec_values_Y,
					    local_dec_values_T);

	    int total_refines = 0;

	    while (true)
	    {
		bool refined = false;
		
		if (solver_configuration.semi_sequential_wipe_tower)
		{
		   refined = refine_SemisequentialPolygonWeakNonoverlapping(Solver,
									    Context,
									    dec_vars_X,
									    dec_vars_Y,
									    dec_vars_T,
									    local_dec_values_X,
									    local_dec_values_Y,
									    local_dec_values_T,
									    fixed,
									    undecided,
									    polygons,
									    unreachable_polygons);		    
		}
		else
		{
		   refined = refine_ConsequentialPolygonWeakNonoverlapping(Solver,
									   Context,
									   dec_vars_X,
									   dec_vars_Y,
									   dec_vars_T,
									   local_dec_values_X,
									   local_dec_values_Y,
									   local_dec_values_T,
									   fixed,
									   undecided,
									   polygons,
									   unreachable_polygons);
		}
		
		if (refined)
		{
		    ++total_refines;

		    bool refined_sat = false;

		    if (total_refines < solver_configuration.max_refines)
		    {
			if (checkArea_SequentialWeakPolygonNonoverlapping(box_min_x,
									  box_min_y,
									  box_max_x,
									  box_max_y,
									  fixed,
									  undecided,	       
									  polygons,
									  unreachable_polygons))
			{			    
			    switch (Solver.check(complete_assumptions))
			    {
			    case z3::sat:
			    {
				refined_sat = true;	    
				break;
			    }
			    case z3::unsat:	
			    {
				refined_sat = false;	    
				break;
			    }
			    case z3::unknown:
			    {
				refined_sat = false;
				break;
			    }
			    default:
			    {
				break;
			    }
			    }
			}
			else
			{
			    refined_sat = false;
			}
		    }
		    
		    progress_callback(progress_range.progress_min + (progress_range.progress_max - progress_range.progress_min) * progress / progress_total_estimation);
		    		    
		    if (refined_sat)
		    {
			z3::model Model(Solver.get_model());

			extract_DecisionValuesFromModel(Model,
							dec_var_names_map,
							local_dec_values_X,
							local_dec_values_Y,
							local_dec_values_T);

                        #ifdef DEBUG
			{
			    printf("Refined positions:\n");
			    for (unsigned int i = 0; i < undecided.size(); ++i)
			    {
				printf("  i:%d, undecided[i]:%d: %ld/%ld (%.3f), %ld/%ld (%.3f) [%ld/%ld (%.3f)]\n",
				       i, undecided[i],
				       local_dec_values_X[undecided[i]].numerator,
				       local_dec_values_X[undecided[i]].denominator,
				       local_dec_values_X[undecided[i]].as_double(),  
				       local_dec_values_Y[undecided[i]].numerator,
				       local_dec_values_Y[undecided[i]].denominator,
				       local_dec_values_Y[undecided[i]].as_double(),
				       local_dec_values_T[undecided[i]].numerator,
				       local_dec_values_T[undecided[i]].denominator,
				       local_dec_values_T[undecided[i]].as_double());
			    }
			}
			#endif
		    }
		    else
		    {
			size_solvable = false;
			break;
		    }
		}
		else
		{
		    dec_values_X = local_dec_values_X;
		    dec_values_Y = local_dec_values_Y;
		    dec_values_T = local_dec_values_T;		    

		    solving_result = size_solvable = true;
		    break;
		}
	    }
	}
	else
	{
            #ifdef DEBUG
	    {
		printf("First UNSAT\n");
	    }
	    #endif
	    
	    size_solvable = false;
	}
	        		    
	if (size_solvable)
	{
	    #ifdef DEBUG
	    {
		printf("Solvable\n");
	    }
	    #endif
	    switch (sweeping_phase)
	    {
	    case SWEEPING_PHASE_X_AXIS:
	    {
		_outer_half_box = { {box_min_x, _outer_half_box.min.y()}, {box_max_x, _outer_half_box.max.y()} };
		break;
	    }
	    case SWEEPING_PHASE_Y_AXIS:
	    {
		_outer_half_box = { {_outer_half_box.min.x(), box_min_y}, {_outer_half_box.max.x(), box_max_y} };
		break;
	    }
	    default:
	    {
		assert(false);
	    }
	    }
	}
	else
	{
	    #ifdef DEBUG
	    {
		printf("Unsolvable\n");
	    }	    
	    #endif
	    switch (sweeping_phase)
	    {
	    case SWEEPING_PHASE_X_AXIS:
	    {
		_inner_half_box = { {box_min_x, _inner_half_box.min.y()}, {box_max_x, _inner_half_box.max.y()} };
		break;
	    }
	    case SWEEPING_PHASE_Y_AXIS:
	    {
		_inner_half_box = { {_inner_half_box.min.x(), box_min_y}, {_inner_half_box.max.x(), box_max_y} };
		break;
	    }
	    default:
	    {
		assert(false);
	    }
	    }
	}
	
	#ifdef DEBUG
	{
	    printf("Augmented inner half box: %d, %d, %d, %d\n", _inner_half_box.min.x(), _inner_half_box.min.y(), _inner_half_box.max.x(), _inner_half_box.max.y());
	    printf("Augmented outer half box: %d, %d, %d, %d\n", _outer_half_box.min.x(), _outer_half_box.min.y(), _outer_half_box.max.x(), _outer_half_box.max.y());		    
	}
	#endif

	progress = MIN(progress + 1, progress_total_estimation);
	progress_callback(progress_range.progress_min + (progress_range.progress_max - progress_range.progress_min) * progress / progress_total_estimation);
    }
    assert(sweeping_phase == SWEEPING_PHASE_X_AXIS);

    progress_callback(progress_range.progress_max);
    inner_half_box = _inner_half_box;

    return solving_result;    
}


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
								       std::function<void(int)>                          progress_callback)
{
    BoundingBox reset_inner_half_box;
    
    coord_t box_center_x = (solver_configuration.plate_bounding_box.min.x() + solver_configuration.plate_bounding_box.max.x()) / 2;
    coord_t box_center_y = (solver_configuration.plate_bounding_box.min.y() + solver_configuration.plate_bounding_box.max.y()) / 2;
	
    reset_inner_half_box =  BoundingBox({box_center_x, box_center_y}, {box_center_x, box_center_y});

    if (inner_half_box.min.x() < 0)
    {
	inner_half_box = reset_inner_half_box;
    }

    bool optimized = optimize_ConsequentialWeakPolygonNonoverlappingBinaryCentered(Solver,
										   Context,
										   solver_configuration,
										   inner_half_box,
										   dec_vars_X,
										   dec_vars_Y,
										   dec_vars_T,
										   dec_values_X,
										   dec_values_Y,
										   dec_values_T,
										   fixed,
										   undecided,
										   dec_var_names_map,
										   polygons,
										   unreachable_polygons,
										   presence_constraints,
										   progress_range,
										   progress_callback);

    if (!optimized)
    {
	inner_half_box = reset_inner_half_box;
    }
    
    return optimized;
}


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
								   std::function<void(int)>                          progress_callback)
{
    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
    
    #ifdef DEBUG
    {    
	printf("Progress range: %d -- %d\n", progress_range.progress_min, progress_range.progress_max);
    }
    #endif
    
    bool solving_result = false;

    std::vector<Rational> local_dec_values_X = dec_values_X;
    std::vector<Rational> local_dec_values_Y = dec_values_Y;
    std::vector<Rational> local_dec_values_T = dec_values_T;

    BoundingBox _inner_half_box = inner_half_box;
    BoundingBox _outer_half_box = solver_configuration.plate_bounding_box;

    int progress_total_estimation = MAX(1, std::log2(1 + MAX(MAX(ABS(_outer_half_box.min.x() - _inner_half_box.min.x()), ABS(_outer_half_box.max.x() - _inner_half_box.max.x())),
							     MAX(ABS(_outer_half_box.min.y() - _inner_half_box.min.y()), ABS(_outer_half_box.max.y() - _inner_half_box.max.y())))));
    int progress = 0;

    while (   ABS(_outer_half_box.min.x() - _inner_half_box.min.x()) > 1
	   || ABS(_outer_half_box.max.x() - _inner_half_box.max.x()) > 1
	   || ABS(_outer_half_box.min.y() - _inner_half_box.min.y()) > 1
	   || ABS(_outer_half_box.max.y() - _inner_half_box.max.y()) > 1)
    {	
	#ifdef DEBUG
      	{
	    printf("Diffs: %d,%d,%d,%d\n", ABS(_outer_half_box.min.x() - _inner_half_box.min.x()),
		   ABS(_outer_half_box.max.x() - _inner_half_box.max.x()),
		   ABS(_outer_half_box.min.y() - _inner_half_box.min.y()),
		   ABS(_outer_half_box.max.y() - _inner_half_box.max.y()));
	    
	    printf("Inner half box: %d, %d, %d, %d\n", _inner_half_box.min.x(), _inner_half_box.min.y(), _inner_half_box.max.x(), _inner_half_box.max.y());
	    printf("Outer half box: %d, %d, %d, %d\n", _outer_half_box.min.x(), _outer_half_box.min.y(), _outer_half_box.max.x(), _outer_half_box.max.y());
	}
	#endif

	bool size_solvable = false;
	
	coord_t box_min_x = (_outer_half_box.min.x() + _inner_half_box.min.x()) / 2;
	coord_t box_max_x = (_outer_half_box.max.x() + _inner_half_box.max.x()) / 2;

	coord_t box_min_y = (_outer_half_box.min.y() + _inner_half_box.min.y()) / 2;
	coord_t box_max_y = (_outer_half_box.max.y() + _inner_half_box.max.y()) / 2;	

	#ifdef DEBUG
	{
	    printf("BBX: %d, %d, %d, %d\n", box_min_x, box_max_x, box_min_y, box_max_y);
	}
	#endif

	z3::expr_vector	complete_assumptions(Context);

	for (unsigned int i = 0; i < presence_constraints.size(); ++i)
	{
	    complete_assumptions.push_back(presence_constraints[i]);
	}

	for (unsigned int i = 0; i < undecided.size(); ++i)
	{
	    assume_BedBoundingBox(dec_vars_X[undecided[i]],
				  dec_vars_Y[undecided[i]],
				  polygons[undecided[i]],
				  box_min_x,
				  box_min_y,
				  box_max_x,
				  box_max_y,
				  complete_assumptions);
	}	

	bool sat = false;

	if (checkArea_SequentialWeakPolygonNonoverlapping(box_min_x,
							  box_min_y,
							  box_max_x,
							  box_max_y,
							  fixed,
							  undecided,	       
							  polygons,
							  unreachable_polygons))
	{
	    switch (Solver.check(complete_assumptions))
	    {
	    case z3::sat:
	    {
		sat = true;	    
		break;
	    }
	    case z3::unsat:	
	    {
		sat = false;	    
		break;
	    }
	    case z3::unknown:
	    {
		sat = false;
		break;
	    }
	    default:
	    {
		break;
	    }
	    }
	}
	else
	{
	    sat = false;
	}

	if (sat)
	{
	    #ifdef DEBUG
	    {
		printf("First SAT\n");
	    }
	    #endif
	    z3::model Model(Solver.get_model());

	    #ifdef DEBUG
	    {
		printf("Before extract\n");
		for (unsigned int i = 0; i < local_dec_values_X.size(); ++i)
		{
		    printf("[%d] X:%.3f, Y:%.3f, T:%.3f\n",
			   i,
			   local_dec_values_X[i].as_double(),
			   local_dec_values_Y[i].as_double(),
			   local_dec_values_T[i].as_double());
		}
	    }
	    #endif
	    
	    extract_DecisionValuesFromModel(Model,
					    dec_var_names_map,
					    local_dec_values_X,
					    local_dec_values_Y,
					    local_dec_values_T);

	    #ifdef DEBUG
	    {
		printf("After extract\n");		
		for (unsigned int i = 0; i < local_dec_values_X.size(); ++i)
		{
		    printf("[%d] X:%.3f, Y:%.3f, T:%.3f\n",
			   i,
			   local_dec_values_X[i].as_double(),
			   local_dec_values_Y[i].as_double(),
			   local_dec_values_T[i].as_double());
		}
	    }
	    #endif	    

	    int total_refines = 0;

	    while (true)
	    {
		bool refined = false;
		
		if (solver_configuration.semi_sequential_wipe_tower)
		{
		    refined = refine_SemisequentialPolygonWeakNonoverlapping(Solver,
									     Context,
									     dec_vars_X,
									     dec_vars_Y,
									     dec_vars_T,
									     local_dec_values_X,
									     local_dec_values_Y,
									     local_dec_values_T,
									     fixed,
									     undecided,
									     polygons,
									     unreachable_polygons);
		}
		else
		{
		    refined = refine_ConsequentialPolygonWeakNonoverlapping(Solver,
									    Context,
									    dec_vars_X,
									    dec_vars_Y,
									    dec_vars_T,
									    local_dec_values_X,
									    local_dec_values_Y,
									    local_dec_values_T,
									    fixed,
									    undecided,
									    polygons,
									    unreachable_polygons);		    
		}

		if (refined)
		{
		    ++total_refines;

		    bool refined_sat = false;

		    if (total_refines < solver_configuration.max_refines)
		    {
			if (checkArea_SequentialWeakPolygonNonoverlapping(box_min_x,
									  box_min_y,
									  box_max_x,
									  box_max_y,
									  fixed,
									  undecided,	       
									  polygons,
									  unreachable_polygons))
			{
			    switch (Solver.check(complete_assumptions))
			    {
			    case z3::sat:
			    {
				refined_sat = true;	    
				break;
			    }
			    case z3::unsat:	
			    {
				refined_sat = false;	    
				break;
			    }
			    case z3::unknown:
			    {
				refined_sat = false;
				break;
			    }
			    default:
			    {
				break;
			    }
			    }
			}
			else
			{
			    refined_sat = false;
			}
		    }
		    
		    progress_callback(progress_range.progress_min + (progress_range.progress_max - progress_range.progress_min) * progress / progress_total_estimation);

		    if (refined_sat)
		    {
			z3::model Model(Solver.get_model());

			extract_DecisionValuesFromModel(Model,
							dec_var_names_map,
							local_dec_values_X,
							local_dec_values_Y,
							local_dec_values_T);

                        #ifdef DEBUG
			{
			    printf("Refined positions:\n");
			    for (unsigned int i = 0; i < undecided.size(); ++i)
			    {
				printf("  i:%d, undecided[i]:%d: %ld/%ld (%.3f), %ld/%ld (%.3f) [%ld/%ld (%.3f)]\n",
				       i, undecided[i],
				       local_dec_values_X[undecided[i]].numerator,
				       local_dec_values_X[undecided[i]].denominator,
				       local_dec_values_X[undecided[i]].as_double(),  
				       local_dec_values_Y[undecided[i]].numerator,
				       local_dec_values_Y[undecided[i]].denominator,
				       local_dec_values_Y[undecided[i]].as_double(),				       
				       local_dec_values_T[undecided[i]].numerator,
				       local_dec_values_T[undecided[i]].denominator,
				       local_dec_values_T[undecided[i]].as_double());
			    }
			}
			#endif
		    }
		    else
		    {
			size_solvable = false;
			break;
		    }
		}
		else
		{
		    dec_values_X = local_dec_values_X;
		    dec_values_Y = local_dec_values_Y;
		    dec_values_T = local_dec_values_T;		    

		    solving_result = size_solvable = true;
		    break;
		}
	    }
	}
	else
	{
            #ifdef DEBUG
	    {
		printf("First UNSAT\n");
	    }
	    #endif
	    
	    size_solvable = false;
	}

	BoundingBox med_half_box({box_min_x, box_min_y}, {box_max_x, box_max_y});
	        		    
	if (size_solvable)
	{
	    #ifdef DEBUG
	    {
		printf("Solvable\n");
	    }
	    #endif
	    _outer_half_box = med_half_box;	    	    
	}
	else
	{
	    #ifdef DEBUG
	    {
		printf("Unsolvable\n");
	    }	    
	    #endif
	    _inner_half_box = med_half_box;	    
	}
	
	#ifdef DEBUG
	{
	    printf("Augmented inner half box: %d, %d, %d, %d\n", _inner_half_box.min.x(), _inner_half_box.min.y(), _inner_half_box.max.x(), _inner_half_box.max.y());
	    printf("Augmented outer half box: %d, %d, %d, %d\n", _outer_half_box.min.x(), _outer_half_box.min.y(), _outer_half_box.max.x(), _outer_half_box.max.y());		    
	}
	#endif

	progress = MIN(progress + 1, progress_total_estimation);
	progress_callback(progress_range.progress_min + (progress_range.progress_max - progress_range.progress_min) * progress / progress_total_estimation);
    }
    progress_callback(progress_range.progress_max);
    inner_half_box = _inner_half_box;

    return solving_result;
}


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
										std::function<void(int)>                          progress_callback)
{
    BoundingBox plate_bounding_box = get_extents(solver_configuration.plate_bounding_polygon);
    BoundingBox reset_inner_half_box = BoundingBox{ { plate_bounding_box.min.x(), plate_bounding_box.min.y() },
						    { plate_bounding_box.min.x(), plate_bounding_box.min.y() } };

    if (inner_half_box.min.x() < 0)
    {
	inner_half_box = reset_inner_half_box;
    }            
        
    bool optimized =  optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepYX(Solver,
											   Context,
											   solver_configuration,
											   inner_half_box,
											   inner_half_polygon,
											   dec_vars_X,
											   dec_vars_Y,
											   dec_vars_T,
											   dec_values_X,
											   dec_values_Y,
											   dec_values_T,
											   fixed,
											   undecided,
											   dec_var_names_map,
											   polygons,
											   unreachable_polygons,
											   presence_constraints,
											   progress_range,
											   progress_callback);
    if (!optimized)
    {
	inner_half_box = reset_inner_half_box;
    }

    return optimized;
}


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
										std::function<void(int)>                          progress_callback)
{
    BoundingBox plate_bounding_box = get_extents(solver_configuration.plate_bounding_polygon);
    BoundingBox reset_inner_half_box = BoundingBox{ { plate_bounding_box.min.x(), plate_bounding_box.max.y() },
						    { plate_bounding_box.min.x(), plate_bounding_box.max.y() } };

    if (inner_half_box.min.x() < 0)
    {
	inner_half_box = reset_inner_half_box;
    }                
    
    bool optimized = optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepYX(Solver,
											   Context,
											   solver_configuration,
											   inner_half_box,
											   inner_half_polygon,
											   dec_vars_X,
											   dec_vars_Y,
											   dec_vars_T,
											   dec_values_X,
											   dec_values_Y,
											   dec_values_T,
											   fixed,
											   undecided,
											   dec_var_names_map,
											   polygons,
											   unreachable_polygons,
											   presence_constraints,
											   progress_range,
											   progress_callback);
    if (!optimized)
    {
	inner_half_box = reset_inner_half_box;
    }

    return optimized;
}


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
										std::function<void(int)>                          progress_callback)
{
    BoundingBox plate_bounding_box = get_extents(solver_configuration.plate_bounding_polygon);
    BoundingBox reset_inner_half_box = BoundingBox{ { plate_bounding_box.max.x(), plate_bounding_box.min.y() },
						    { plate_bounding_box.max.x(), plate_bounding_box.min.y() } };

    if (inner_half_box.min.x() < 0)
    {
	inner_half_box = reset_inner_half_box;
    }        
    
    bool optimized = optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepYX(Solver,
											  Context,
											  solver_configuration,
											  inner_half_box,
											  inner_half_polygon,
											  dec_vars_X,
											  dec_vars_Y,
											  dec_vars_T,
											  dec_values_X,
											  dec_values_Y,
											  dec_values_T,
											  fixed,
											  undecided,
											  dec_var_names_map,
											  polygons,
											  unreachable_polygons,
											  presence_constraints,
											  progress_range,
											  progress_callback);
    if (!optimized)
    {
	inner_half_box = reset_inner_half_box;
    }
    return optimized;
}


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
										std::function<void(int)>                          progress_callback)
{
    BoundingBox plate_bounding_box = get_extents(solver_configuration.plate_bounding_polygon);
    BoundingBox reset_inner_half_box = BoundingBox{ { plate_bounding_box.max.x(), plate_bounding_box.max.y() },
						    { plate_bounding_box.max.x(), plate_bounding_box.max.y() } };

    if (inner_half_box.min.x() < 0)
    {
	inner_half_box = reset_inner_half_box;
    }
    
    bool optimized = optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticSweepYX(Solver,
											  Context,
											  solver_configuration,
											  inner_half_box,
											  inner_half_polygon,
											  dec_vars_X,
											  dec_vars_Y,
											  dec_vars_T,
											  dec_values_X,
											  dec_values_Y,
											  dec_values_T,
											  fixed,
											  undecided,
											  dec_var_names_map,
											  polygons,
											  unreachable_polygons,
											  presence_constraints,
											  progress_range,
											  progress_callback);

    if (!optimized)
    {
	inner_half_box = reset_inner_half_box;
    }
    return optimized;
}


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
									  std::function<void(int)>                          progress_callback)
{
    assert(solver_configuration.plate_bounding_polygon.is_counter_clockwise());
    assert(solver_configuration.plate_bounding_polygon.points.size() > 0);

    enum 
    {
	SWEEPING_PHASE_UNDEFINED,
	SWEEPING_PHASE_X_AXIS,
	SWEEPING_PHASE_Y_AXIS
    } sweeping_phase = SWEEPING_PHASE_UNDEFINED;

    enum
    {
	Y_HALVING_IN_UNDEFINED,
	Y_HALVING_IN_MIN,
	Y_HALVING_IN_MAX
    } y_halving = Y_HALVING_IN_UNDEFINED;

    enum
    {
	X_HALVING_IN_UNDEFINED,
	X_HALVING_IN_MIN,
	X_HALVING_IN_MAX
    } x_halving = X_HALVING_IN_UNDEFINED;
    
    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
    
    #ifdef DEBUG
    {    
	printf("Progress range: %d -- %d\n", progress_range.progress_min, progress_range.progress_max);
    }
    #endif
    
    bool solving_result = false;

    std::vector<Rational> local_dec_values_X = dec_values_X;
    std::vector<Rational> local_dec_values_Y = dec_values_Y;
    std::vector<Rational> local_dec_values_T = dec_values_T;


    BoundingBox _inner_half_box = inner_half_box;
    /*
    BoundingBox{ { solver_configuration.plate_bounding_box.max.x(), solver_configuration.plate_bounding_box.max.y() },
	{ solver_configuration.plate_bounding_box.max.x(), solver_configuration.plate_bounding_box.max.y() } };
    */
    Polygon _outer_half_polygon = solver_configuration.plate_bounding_polygon;
    BoundingBox _outer_half_box = get_extents(solver_configuration.plate_bounding_polygon);    

    if (_inner_half_box.max.y() == _outer_half_box.max.y())
    {
	y_halving = Y_HALVING_IN_MIN;
    }
    else
    {
	if (_inner_half_box.min.y() == _outer_half_box.min.y())
	{
	    y_halving = Y_HALVING_IN_MAX;
	}
	else
	{
	    assert(false);
	}
    }

    if (_inner_half_box.max.x() == _outer_half_box.max.x())
    {
	x_halving = X_HALVING_IN_MIN;
    }
    else
    {
	if (_inner_half_box.min.x() == _outer_half_box.min.x())
	{
	    x_halving = X_HALVING_IN_MAX;
	}
	else
	{
	    assert(false);
	}
    }    

    int progress_total_estimation = MAX(1, std::log2(1 + MAX(ABS(_outer_half_box.min.x() - _inner_half_box.min.x()), ABS(_outer_half_box.max.x() - _inner_half_box.max.x()))
						       + MAX(ABS(_outer_half_box.min.y() - _inner_half_box.min.y()), ABS(_outer_half_box.max.y() - _inner_half_box.max.y()))));
    int progress = 0;

    sweeping_phase = SWEEPING_PHASE_Y_AXIS;

    while (   ABS(_outer_half_box.min.y() - _inner_half_box.min.y()) > 1
	   || ABS(_outer_half_box.max.y() - _inner_half_box.max.y()) > 1
	   || ABS(_outer_half_box.min.x() - _inner_half_box.min.x()) > 1
	   || ABS(_outer_half_box.max.x() - _inner_half_box.max.x()) > 1)
    {
	if (ABS(_outer_half_box.min.y() - _inner_half_box.min.y()) <= 1 && ABS(_outer_half_box.max.y() - _inner_half_box.max.y()) <= 1)
	{
	    #ifdef DEBUG
	    {
		printf("Switching phase\n");
	    }
	    #endif
	    sweeping_phase = SWEEPING_PHASE_X_AXIS;
	}
	
	#ifdef DEBUG
      	{
	    printf("Diffs: %d,%d,%d,%d\n", ABS(_outer_half_box.min.x() - _inner_half_box.min.x()),
		   ABS(_outer_half_box.max.x() - _inner_half_box.max.x()),
		   ABS(_outer_half_box.min.y() - _inner_half_box.min.y()),
		   ABS(_outer_half_box.max.y() - _inner_half_box.max.y()));
	    
	    printf("Inner half box: %d, %d, %d, %d\n", _inner_half_box.min.x(), _inner_half_box.min.y(), _inner_half_box.max.x(), _inner_half_box.max.y());
	    printf("Outer half box: %d, %d, %d, %d\n", _outer_half_box.min.x(), _outer_half_box.min.y(), _outer_half_box.max.x(), _outer_half_box.max.y());
	}
	#endif
	
	Polygon bounding_polygon;
      
	for (unsigned int i = 0; i < _outer_half_polygon.points.size(); ++i)
	{
	    bounding_polygon.points.insert(bounding_polygon.points.begin() + i, Point(_outer_half_polygon[i].x(), _outer_half_polygon[i].y()));
	}
	
	
	bool size_solvable = false;

	coord_t box_min_x = 0;
	coord_t box_max_x = 0;

	coord_t box_min_y = 0;
	coord_t box_max_y = 0;		
	
	switch (sweeping_phase)
	{
	case SWEEPING_PHASE_X_AXIS:
	{
	    switch (x_halving)
	    {
	    case X_HALVING_IN_MIN:
	    {
		box_min_x = (_outer_half_box.min.x() + _inner_half_box.min.x()) / 2;
		box_max_x = _outer_half_box.max.x();		
		break;
	    }
	    case X_HALVING_IN_MAX:
	    {
		box_min_x = _outer_half_box.min.x();
		box_max_x = (_outer_half_box.max.x() + _inner_half_box.max.x()) / 2;				
		break;
	    }
	    default:
	    {
		assert(false);
	    }
	    }	    
	    box_min_y = _outer_half_box.min.y();
	    box_max_y = _outer_half_box.max.y();
	    break;
	}
	case SWEEPING_PHASE_Y_AXIS:
	{
	    box_min_x = _outer_half_box.min.x();
	    box_max_x = _outer_half_box.max.x();

	    switch (y_halving)
	    {
	    case Y_HALVING_IN_MIN:
	    {
		box_min_y = (_outer_half_box.min.y() + _inner_half_box.min.y()) / 2;
		box_max_y = _outer_half_box.max.y();		
		break;
	    }
	    case Y_HALVING_IN_MAX:
	    {
		box_min_y = _outer_half_box.min.y();
		box_max_y = (_outer_half_box.max.y() + _inner_half_box.max.y()) / 2;
		break;
	    }
	    default:
	    {
		assert(false);
	    }
	    }
	    break;
	}
	default:
	{
	    assert(false);
	}
	}
	
	#ifdef DEBUG
	{
	    printf("BBX: %d, %d, %d, %d\n", box_min_x, box_max_x, box_min_y, box_max_y);
	}
	#endif

	z3::expr_vector	complete_assumptions(Context);

	for (unsigned int i = 0; i < presence_constraints.size(); ++i)
	{
	    complete_assumptions.push_back(presence_constraints[i]);
	}

	for (unsigned int i = 0; i < undecided.size(); ++i)
	{
	    assume_BedBoundingBox(dec_vars_X[undecided[i]],
				  dec_vars_Y[undecided[i]],
				  polygons[undecided[i]],
				  box_min_x,
				  box_min_y,
				  box_max_x,
				  box_max_y,
				  complete_assumptions);
	    
	    assume_BedBoundingPolygon(Context,
				      dec_vars_X[undecided[i]],
				      dec_vars_Y[undecided[i]],
				      polygons[undecided[i]],
				      bounding_polygon,
				      complete_assumptions);    
	}

	bool sat = false;

	if (   checkArea_SequentialWeakPolygonNonoverlapping(box_min_x,
							     box_min_y,
							     box_max_x,
							     box_max_y,
							     fixed,
							     undecided,	       
							     polygons,
							     unreachable_polygons)
	    && checkArea_SequentialWeakPolygonNonoverlapping(bounding_polygon,
							     fixed,
							     undecided,	       
							     polygons,
							     unreachable_polygons))
	{
	    switch (Solver.check(complete_assumptions))
	    {
	    case z3::sat:
	    {
		sat = true;	    
		break;
	    }
	    case z3::unsat:	
	    {
		sat = false;	    
		break;
	    }
	    case z3::unknown:
	    {
		sat = false;
		break;
	    }
	    default:
	    {
		break;
	    }
	    }
	}
	else
	{
	    sat = false;
	}

	if (sat)
	{
	    #ifdef DEBUG
	    {
		printf("First SAT\n");
	    }
	    #endif
	    z3::model Model(Solver.get_model());

	    extract_DecisionValuesFromModel(Model,
					    dec_var_names_map,
					    local_dec_values_X,
					    local_dec_values_Y,
					    local_dec_values_T);

	    int total_refines = 0;

	    while (true)
	    {
		bool refined = false;

		if (solver_configuration.semi_sequential_wipe_tower)
		{
		    refined = refine_SemisequentialPolygonWeakNonoverlapping(Solver,
									     Context,
									     dec_vars_X,
									     dec_vars_Y,
									     dec_vars_T,
									     local_dec_values_X,
									     local_dec_values_Y,
									     local_dec_values_T,
									     fixed,
									     undecided,
									     polygons,
									     unreachable_polygons);
		}
		else
		{
		    refined = refine_ConsequentialPolygonWeakNonoverlapping(Solver,
									    Context,
									    dec_vars_X,
									    dec_vars_Y,
									    dec_vars_T,
									    local_dec_values_X,
									    local_dec_values_Y,
									    local_dec_values_T,
									    fixed,
									    undecided,
									    polygons,
									    unreachable_polygons);		    
		}
		
		if (refined)
		{
		    ++total_refines;

		    bool refined_sat = false;

		    if (total_refines < solver_configuration.max_refines)
		    {
			if (   checkArea_SequentialWeakPolygonNonoverlapping(box_min_x,
									     box_min_y,
									     box_max_x,
									     box_max_y,
									     fixed,
									     undecided,	       
									     polygons,
									     unreachable_polygons)
			    && checkArea_SequentialWeakPolygonNonoverlapping(bounding_polygon,
									     fixed,
									     undecided,	       
									     polygons,
									     unreachable_polygons))
			{			    
			    switch (Solver.check(complete_assumptions))
			    {
			    case z3::sat:
			    {
				refined_sat = true;	    
				break;
			    }
			    case z3::unsat:	
			    {
				refined_sat = false;	    
				break;
			    }
			    case z3::unknown:
			    {
				refined_sat = false;
				break;
			    }
			    default:
			    {
				break;
			    }
			    }
			}
			else
			{
			    refined_sat = false;
			}
		    }		    
		    progress_callback(progress_range.progress_min + (progress_range.progress_max - progress_range.progress_min) * progress / progress_total_estimation);
		    		    
		    if (refined_sat)
		    {
			z3::model Model(Solver.get_model());

			extract_DecisionValuesFromModel(Model,
							dec_var_names_map,
							local_dec_values_X,
							local_dec_values_Y,
							local_dec_values_T);

                        #ifdef DEBUG
			{
			    printf("Refined positions:\n");
			    for (unsigned int i = 0; i < undecided.size(); ++i)
			    {
				printf("  i:%d, undecided[i]:%d: %ld/%ld (%.3f), %ld/%ld (%.3f) [%ld/%ld (%.3f)]\n",
				       i, undecided[i],
				       local_dec_values_X[undecided[i]].numerator,
				       local_dec_values_X[undecided[i]].denominator,
				       local_dec_values_X[undecided[i]].as_double(),  
				       local_dec_values_Y[undecided[i]].numerator,
				       local_dec_values_Y[undecided[i]].denominator,
				       local_dec_values_Y[undecided[i]].as_double(),
				       local_dec_values_T[undecided[i]].numerator,
				       local_dec_values_T[undecided[i]].denominator,
				       local_dec_values_T[undecided[i]].as_double());
			    }
			}
			#endif
		    }
		    else
		    {
			size_solvable = false;
			break;
		    }
		}
		else
		{
		    dec_values_X = local_dec_values_X;
		    dec_values_Y = local_dec_values_Y;
		    dec_values_T = local_dec_values_T;		    

		    solving_result = size_solvable = true;
		    break;
		}
	    }
	}
	else
	{
            #ifdef DEBUG
	    {
		printf("First UNSAT\n");
	    }
	    #endif
	    
	    size_solvable = false;
	}

	if (size_solvable)
	{
	    #ifdef DEBUG
	    {
		printf("Solvable\n");
	    }
	    #endif
	    switch (sweeping_phase)
	    {
	    case SWEEPING_PHASE_X_AXIS:
	    {
		_outer_half_box = { {box_min_x, _outer_half_box.min.y()}, {box_max_x, _outer_half_box.max.y()} };
		break;
	    }
	    case SWEEPING_PHASE_Y_AXIS:
	    {
		_outer_half_box = { {_outer_half_box.min.x(), box_min_y}, {_outer_half_box.max.x(), box_max_y} };
		break;
	    }
	    default:
	    {
		assert(false);
	    }
	    }	    
	}
	else
	{
	    #ifdef DEBUG
	    {
		printf("Unsolvable\n");
	    }	    
	    #endif
	    switch (sweeping_phase)
	    {
	    case SWEEPING_PHASE_X_AXIS:
	    {
		_inner_half_box = { {box_min_x, _inner_half_box.min.y()}, {box_max_x, _inner_half_box.max.y()} };
		break;
	    }
	    case SWEEPING_PHASE_Y_AXIS:
	    {
		_inner_half_box = { {_inner_half_box.min.x(), box_min_y}, {_inner_half_box.max.x(), box_max_y} };
		break;
	    }
	    default:
	    {
		assert(false);
	    }
	    }	    
	}
	
	#ifdef DEBUG
	{
	    printf("Augmented half polygon: ");
	    for (unsigned int i = 0; i < _inner_half_polygon.points.size(); ++i)
	    {
		printf("[%d,%d] ", _inner_half_polygon.points[i].x(), _inner_half_polygon.points[i].y());
	    }
	    printf("\n");

	    printf("Augmented half polygon: ");
	    for (unsigned int i = 0; i < _outer_half_polygon.points.size(); ++i)
	    {
		printf("[%d,%d] ", _outer_half_polygon.points[i].x(), _outer_half_polygon.points[i].y());
	    }
	    printf("\n");		    
	}
	#endif

	progress = MIN(progress + 1, progress_total_estimation);
	progress_callback(progress_range.progress_min + (progress_range.progress_max - progress_range.progress_min) * progress / progress_total_estimation);
    }
    progress_callback(progress_range.progress_max);
    inner_half_box = _inner_half_box;    

    return solving_result;
}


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
									   std::function<void(int)>                          progress_callback)
{
    Polygon reset_inner_half_polygon;
    
    coord_t sum_x = 0;
    coord_t sum_y = 0;	
    
    for (unsigned int i = 0; i < solver_configuration.plate_bounding_polygon.points.size(); ++i)
    {
	sum_x += solver_configuration.plate_bounding_polygon.points[i].x();
	sum_y += solver_configuration.plate_bounding_polygon.points[i].y();	    
    }
    coord_t polygon_center_x = sum_x / solver_configuration.plate_bounding_polygon.points.size();
    coord_t polygon_center_y = sum_y / solver_configuration.plate_bounding_polygon.points.size();
    
    for (unsigned int i = 0; i < solver_configuration.plate_bounding_polygon.points.size(); ++i)
    {
	reset_inner_half_polygon.points.insert(inner_half_polygon.points.begin() + i, Point(polygon_center_x, polygon_center_y));
    }

    if (inner_half_polygon.points.empty())
    {
	inner_half_polygon = reset_inner_half_polygon;
    }    
    
    bool optimized = optimize_ConsequentialWeakPolygonNonoverlappingBinaryCentered(Solver,
										   Context,
										   solver_configuration,
										   inner_half_box,
										   inner_half_polygon,
										   dec_vars_X,
										   dec_vars_Y,
										   dec_vars_T,
										   dec_values_X,
										   dec_values_Y,
										   dec_values_T,
										   fixed,
										   undecided,
										   dec_var_names_map,
										   polygons,
										   unreachable_polygons,
										   presence_constraints,
										   progress_range,
										   progress_callback);

    if (!optimized)
    {
	inner_half_polygon = reset_inner_half_polygon;
    }   
    return optimized;
}


bool optimize_ConsequentialWeakPolygonNonoverlappingBinaryCentered(z3::solver                                       &Solver,
								   z3::context                                      &Context,
								   const SolverConfiguration                        &solver_configuration,
								   BoundingBox                                      &SEQ_UNUSED(inner_half_box),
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
								   std::function<void(int)>                          progress_callback)
{
    assert(solver_configuration.plate_bounding_polygon.is_counter_clockwise());
    assert(solver_configuration.plate_bounding_polygon.points.size() > 0);
	   
    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
    
    #ifdef DEBUG
    {    
	printf("Progress range: %d -- %d\n", progress_range.progress_min, progress_range.progress_max);
    }
    #endif
    
    bool solving_result = false;

    std::vector<Rational> local_dec_values_X = dec_values_X;
    std::vector<Rational> local_dec_values_Y = dec_values_Y;
    std::vector<Rational> local_dec_values_T = dec_values_T;

    assert(inner_half_polygon.points.size() == solver_configuration.plate_bounding_polygon.points.size());
    
    Polygon _inner_half_polygon = inner_half_polygon;
    Polygon _outer_half_polygon = solver_configuration.plate_bounding_polygon;

    assert(_inner_half_polygon.points.size() == _outer_half_polygon.points.size());

    coord_t max_diff = ABS(_outer_half_polygon.points[0].x() - _inner_half_polygon.points[0].x());
    for (unsigned int i = 1; i < _outer_half_polygon.points.size(); ++i)
    {
	coord_t diff = ABS(_outer_half_polygon.points[i].x() - _inner_half_polygon.points[i].x());
	if (diff > max_diff)
	{
	    max_diff = diff;
	}
    }
    for (unsigned int i = 0; i < _outer_half_polygon.points.size(); ++i)
    {
	coord_t diff = ABS(_outer_half_polygon.points[i].y() - _inner_half_polygon.points[i].y());
	if (diff > max_diff)
	{
	    max_diff = diff;
	}
    }    
    
    int progress_total_estimation = MAX(1, std::log2(1 + max_diff));
    int progress = 0;
            
    while ([&_outer_half_polygon, &_inner_half_polygon]
    {
	for (unsigned int i = 0; i < _outer_half_polygon.points.size(); ++i)
	{
	
	    if (   ABS(_outer_half_polygon.points[i].x() - _inner_half_polygon.points[i].x()) > 1
		|| ABS(_outer_half_polygon.points[i].y() - _inner_half_polygon.points[i].y()) > 1)
	    {
		return true;
	    }
	}
	return false;
    }())
    {	    
	#ifdef DEBUG
      	{
	    printf("Diffs: ");
	    for (unsigned int i = 0; i < _outer_half_polygon.points.size(); ++i)
	    {
		printf("[%d, %d] ",
		       ABS(_outer_half_polygon.points[i].x() - _inner_half_polygon.points[i].x()),
		       ABS(_outer_half_polygon.points[i].y() - _inner_half_polygon.points[i].y()));
	    }
	    printf("\n");
	
	    printf("Inner half polygon: ");
	    for (unsigned int i = 0; i < _inner_half_polygon.points.size(); ++i)
	    {
		printf("[%d,%d] ", _inner_half_polygon.points[i].x(), _inner_half_polygon.points[i].y());
	    }
	    printf("\n");

	    printf("Outer half polygon: ");
	    for (unsigned int i = 0; i < _outer_half_polygon.points.size(); ++i)
	    {
		printf("[%d,%d] ", _outer_half_polygon.points[i].x(), _outer_half_polygon.points[i].y());
	    }
	    printf("\n");		    
	}
	#endif

	bool size_solvable = false;
	
	Polygon bounding_polygon;

	for (unsigned int i = 0; i < _outer_half_polygon.points.size(); ++i)
	{
	    bounding_polygon.points.insert(bounding_polygon.points.begin() + i, Point((_outer_half_polygon[i].x() + _inner_half_polygon[i].x()) / 2,
										      (_outer_half_polygon[i].y() + _inner_half_polygon[i].y()) / 2));
	}
	    
	#ifdef DEBUG
	{
	    printf("BBX: ");
	    for (unsigned int i = 0; i < bounding_polygon.points.size(); ++i)
	    {
		printf("[%d,%d] ", bounding_polygon.points[i].x(), bounding_polygon.points[i].y());
	    }
	    printf("\n");	    
	}
	#endif

	z3::expr_vector	complete_assumptions(Context);

	for (unsigned int i = 0; i < presence_constraints.size(); ++i)
	{
	    complete_assumptions.push_back(presence_constraints[i]);
	}

	for (unsigned int i = 0; i < undecided.size(); ++i)
	{
	    assume_BedBoundingPolygon(Context,
				      dec_vars_X[undecided[i]],
				      dec_vars_Y[undecided[i]],
				      polygons[undecided[i]],
				      bounding_polygon,
				      complete_assumptions);
	}	

	bool sat = false;

	if (checkArea_SequentialWeakPolygonNonoverlapping(bounding_polygon,
							  fixed,
							  undecided,	       
							  polygons,
							  unreachable_polygons))
	{
	    switch (Solver.check(complete_assumptions))
	    {
	    case z3::sat:
	    {
		sat = true;	    
		break;
	    }
	    case z3::unsat:	
	    {
		sat = false;	    
		break;
	    }
	    case z3::unknown:
	    {
		sat = false;
		break;
	    }
	    default:
	    {
		break;
	    }
	    }
	}
	else
	{
	    sat = false;
	}

	if (sat)
	{
	    #ifdef DEBUG
	    {
		printf("First SAT\n");
	    }
	    #endif
	    z3::model Model(Solver.get_model());

	    extract_DecisionValuesFromModel(Model,
					    dec_var_names_map,
					    local_dec_values_X,
					    local_dec_values_Y,
					    local_dec_values_T);

	    int total_refines = 0;

	    while (true)
	    {
		bool refined = false;		

		if (solver_configuration.semi_sequential_wipe_tower)
		{
		    refined = refine_SemisequentialPolygonWeakNonoverlapping(Solver,
									     Context,
									     dec_vars_X,
									     dec_vars_Y,
									     dec_vars_T,
									     local_dec_values_X,
									     local_dec_values_Y,
									     local_dec_values_T,
									     fixed,
									     undecided,
									     polygons,
									     unreachable_polygons);
		}
		else
		{
		    refined = refine_ConsequentialPolygonWeakNonoverlapping(Solver,
									    Context,
									    dec_vars_X,
									    dec_vars_Y,
									    dec_vars_T,
									    local_dec_values_X,
									    local_dec_values_Y,
									    local_dec_values_T,
									    fixed,
									    undecided,
									    polygons,
									    unreachable_polygons);		    
		}
		
		if (refined)
		{
		    ++total_refines;

		    bool refined_sat = false;

		    if (total_refines < solver_configuration.max_refines)
		    {
			if (checkArea_SequentialWeakPolygonNonoverlapping(bounding_polygon,
									  fixed,
									  undecided,	       
									  polygons,
									  unreachable_polygons))
			{			    
			    switch (Solver.check(complete_assumptions))
			    {
			    case z3::sat:
			    {
				refined_sat = true;	    
				break;
			    }
			    case z3::unsat:	
			    {
				refined_sat = false;	    
				break;
			    }
			    case z3::unknown:
			    {
				refined_sat = false;
				break;
			    }
			    default:
			    {
				break;
			    }
			    }
			}
			else
			{
			    refined_sat = false;
			}
		    }
		    
		    progress_callback(progress_range.progress_min + (progress_range.progress_max - progress_range.progress_min) * progress / progress_total_estimation);
		    		    
		    if (refined_sat)
		    {
			z3::model Model(Solver.get_model());

			extract_DecisionValuesFromModel(Model,
							dec_var_names_map,
							local_dec_values_X,
							local_dec_values_Y,
							local_dec_values_T);

                        #ifdef DEBUG
			{
			    printf("Refined positions:\n");
			    for (unsigned int i = 0; i < undecided.size(); ++i)
			    {
				printf("  i:%d, undecided[i]:%d: %ld/%ld (%.3f), %ld/%ld (%.3f) [%ld/%ld (%.3f)]\n",
				       i, undecided[i],
				       local_dec_values_X[undecided[i]].numerator,
				       local_dec_values_X[undecided[i]].denominator,
				       local_dec_values_X[undecided[i]].as_double(),  
				       local_dec_values_Y[undecided[i]].numerator,
				       local_dec_values_Y[undecided[i]].denominator,
				       local_dec_values_Y[undecided[i]].as_double(),				       
				       local_dec_values_T[undecided[i]].numerator,
				       local_dec_values_T[undecided[i]].denominator,
				       local_dec_values_T[undecided[i]].as_double());
			    }
			}
			#endif
		    }
		    else
		    {
			size_solvable = false;
			break;
		    }
		}
		else
		{
		    dec_values_X = local_dec_values_X;
		    dec_values_Y = local_dec_values_Y;
		    dec_values_T = local_dec_values_T;		    

		    solving_result = size_solvable = true;
		    break;
		}
	    }
	}
	else
	{
            #ifdef DEBUG
	    {
		printf("First UNSAT\n");
	    }
	    #endif
	    
	    size_solvable = false;
	}

	if (size_solvable)
	{
	    #ifdef DEBUG
	    {
		printf("Solvable\n");
	    }
	    #endif
	    _outer_half_polygon = bounding_polygon;
	}
	else
	{
	    #ifdef DEBUG
	    {
		printf("Unsolvable\n");
	    }	    
	    #endif
	    _inner_half_polygon = bounding_polygon;
	}
	
	#ifdef DEBUG
	{
	    printf("Augmented half polygon: ");
	    for (unsigned int i = 0; i < _inner_half_polygon.points.size(); ++i)
	    {
		printf("[%d,%d] ", _inner_half_polygon.points[i].x(), _inner_half_polygon.points[i].y());
	    }
	    printf("\n");

	    printf("Augmented half polygon: ");
	    for (unsigned int i = 0; i < _outer_half_polygon.points.size(); ++i)
	    {
		printf("[%d,%d] ", _outer_half_polygon.points[i].x(), _outer_half_polygon.points[i].y());
	    }
	    printf("\n");		    
	}
	#endif

	progress = MIN(progress + 1, progress_total_estimation);
	progress_callback(progress_range.progress_min + (progress_range.progress_max - progress_range.progress_min) * progress / progress_total_estimation);
    }
    progress_callback(progress_range.progress_max);
    inner_half_polygon = _inner_half_polygon;    

    return solving_result;
}


/*----------------------------------------------------------------*/

void augment_TemporalSpread(const SolverConfiguration &solver_configuration,
			    std::vector<Rational>     &dec_values_T,
			    const std::vector<int>    &decided_polygons)
{
    std::map<double, int, std::less<double>> sorted_polygons;

    #ifdef DEBUG
    {
	printf("Origo\n");
	for (unsigned int i = 0; i < dec_values_T.size(); ++i)
	{
	    printf("%.3f\n", dec_values_T[i].as_double());
	}
    }
    #endif
	
    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
    {
	sorted_polygons[dec_values_T[decided_polygons[i]].as_double()] = decided_polygons[i];
    }
    
    int time = SEQ_GROUND_PRESENCE_TIME + 2 * solver_configuration.temporal_spread * solver_configuration.object_group_size;

    for (const auto& sorted_polygon: sorted_polygons)
    {
	dec_values_T[sorted_polygon.second] = Rational(time);
	time += 2 * solver_configuration.temporal_spread * solver_configuration.object_group_size;
    }

    #ifdef DEBUG
    {
	printf("Augment\n");
	for (unsigned int i = 0; i < dec_values_T.size(); ++i)
	{
	    printf("%.3f\n", dec_values_T[i].as_double());
	}
    }
    #endif
}


bool optimize_SubglobalPolygonNonoverlapping(const SolverConfiguration          &solver_configuration,
					     std::vector<Rational>              &dec_values_X,
					     std::vector<Rational>              &dec_values_Y,
					     const std::vector<Slic3r::Polygon> &polygons,
					     const std::vector<int>             &undecided_polygons,
					     std::vector<int>                   &decided_polygons,
					     std::vector<int>                   &remaining_polygons)   
{
    vector<int> undecided;

    decided_polygons.clear();
    remaining_polygons.clear();
    
    dec_values_X.resize(polygons.size());
    dec_values_Y.resize(polygons.size());
    
    for (unsigned int curr_polygon = 0; curr_polygon < polygons.size(); /* nothing */)
    {
	bool optimized = false;

	int remaining_polygon = 0;
	for(int object_group_size = MIN((unsigned int)solver_configuration.object_group_size, polygons.size() - curr_polygon); object_group_size > 0; --object_group_size)
	{
	    z3::context z_context;
	    z3::solver z_solver(z_context);
	
	    z3::expr_vector local_dec_vars_X(z_context);
	    z3::expr_vector local_dec_vars_Y(z_context);
	    
	    vector<Rational> local_values_X;
	    vector<Rational> local_values_Y;

	    local_values_X.resize(polygons.size());
	    local_values_Y.resize(polygons.size());

	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
                #ifdef DEBUG
		{
		    printf("Decided: %d %.3f, %.3f\n", decided_polygons[i], dec_values_X[decided_polygons[i]].as_double(), dec_values_Y[decided_polygons[i]].as_double());
		}
		#endif
		local_values_X[decided_polygons[i]] = dec_values_X[decided_polygons[i]];
		local_values_Y[decided_polygons[i]] = dec_values_Y[decided_polygons[i]];
	    }
	
	    string_map dec_var_names_map;

	    undecided.clear();

	    for (int i = object_group_size - 1; i >= 0; --i)
	    {
		undecided.push_back(curr_polygon + i + remaining_polygon);
	    }
	    
	    #ifdef DEBUG
	    {
		printf("Undecided\n");
		for (unsigned int j = 0; j < undecided.size(); ++j)
		{
		    printf("  %d\n", undecided[j]);
		}
		printf("Decided\n");
		for (unsigned int j = 0; j < decided_polygons.size(); ++j)
		{
		    printf("  %d\n", decided_polygons[j]);
		}
		printf("Locals\n");
		for (unsigned int j = 0; j < polygons.size(); ++j)
		{
		    printf("X: %ld,%ld  Y: %ld,%ld  \n",
			   local_values_X[j].numerator,
			   local_values_X[j].denominator,
			   local_values_Y[j].numerator,
			   local_values_Y[j].denominator);			   
		}				
	    }
	    #endif

	    build_WeakPolygonNonoverlapping(z_solver,
					    z_context,
					    polygons,
					    local_dec_vars_X,
					    local_dec_vars_Y,
					    local_values_X,
					    local_values_Y,
					    decided_polygons,
					    undecided,				    
					    dec_var_names_map);

            #ifdef DEBUG
	    {
		printf("%ld,%ld\n", local_values_X.size(), local_values_Y.size());

		for (unsigned int i = 0; i < polygons.size(); ++i)
		{
		    printf("poly: %ld\n", polygons[i].points.size());
		    for (unsigned int j = 0; j < polygons[i].points.size(); ++j)
		    {
			printf("    %d,%d\n", polygons[i].points[j].x(), polygons[i].points[j].y());
		    }
		}
	    }
	    #endif

	    optimized = optimize_WeakPolygonNonoverlapping(z_solver,
							   z_context,
							   solver_configuration,
							   local_dec_vars_X,
							   local_dec_vars_Y,
							   local_values_X,
							   local_values_Y,
							   decided_polygons,
							   undecided,
							   dec_var_names_map,
							   polygons);

	    if (optimized)
	    {
		for (unsigned int i = 0; i < undecided.size(); ++i)
		{
		    dec_values_X[undecided[i]] = local_values_X[undecided[i]];
		    dec_values_Y[undecided[i]] = local_values_Y[undecided[i]];
		    decided_polygons.push_back(undecided[i]);
		}
		if (curr_polygon + solver_configuration.object_group_size < polygons.size())		
		{
		    curr_polygon += solver_configuration.object_group_size;
		}
		else
		{
		    return true;
		}
		break;
	    }
	    else
	    {
                #ifdef DEBUG
		{
		    printf("Remaining polygon: %d\n", curr_polygon + remaining_polygon);
		}
		#endif
		remaining_polygons.push_back(undecided_polygons[curr_polygon + remaining_polygon++]);
	    }
	}
	if (!optimized)
	{
	    if (curr_polygon <= 0)
	    {		
		return false;
	    }
	    else
	    {
		if (curr_polygon + solver_configuration.object_group_size < polygons.size())
		{
		    curr_polygon += solver_configuration.object_group_size;
		}
		else
		{
		    return true;
		}
	    }
	}
    }
    return true;
}


bool optimize_SubglobalSequentialPolygonNonoverlapping(const SolverConfiguration          &solver_configuration,
						       std::vector<Rational>              &dec_values_X,
						       std::vector<Rational>              &dec_values_Y,
						       std::vector<Rational>              &dec_values_T,
						       const std::vector<Slic3r::Polygon> &polygons,
						       const std::vector<Slic3r::Polygon> &unreachable_polygons,
						       const std::vector<int>             &undecided_polygons,
						       std::vector<int>                   &decided_polygons,
						       std::vector<int>                   &remaining_polygons)
{
    std::vector<std::vector<Slic3r::Polygon> > _unreachable_polygons;
    _unreachable_polygons.resize(unreachable_polygons.size());

    for (unsigned int poly = 0; poly < unreachable_polygons.size(); ++poly)
    {
	_unreachable_polygons[poly].push_back(unreachable_polygons[poly]);
    }

    return optimize_SubglobalSequentialPolygonNonoverlapping(solver_configuration,
							     dec_values_X,
							     dec_values_Y,
							     dec_values_T,
							     polygons,
							     _unreachable_polygons,
							     undecided_polygons,
							     decided_polygons,
							     remaining_polygons);
}


bool optimize_SubglobalSequentialPolygonNonoverlapping(const SolverConfiguration                        &solver_configuration,
						       std::vector<Rational>                            &dec_values_X,
						       std::vector<Rational>                            &dec_values_Y,
						       std::vector<Rational>                            &dec_values_T,
						       const std::vector<Slic3r::Polygon>               &polygons,
						       const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
						       const std::vector<int>                           &undecided_polygons,
						       std::vector<int>                                 &decided_polygons,
						       std::vector<int>                                 &remaining_polygons)
{
    vector<int> undecided;

    decided_polygons.clear();
    remaining_polygons.clear();
    
    dec_values_X.resize(polygons.size());
    dec_values_Y.resize(polygons.size());
    dec_values_T.resize(polygons.size());    
    
    for (unsigned int curr_polygon = 0; curr_polygon < polygons.size(); /* nothing */)
    {
	bool optimized = false;

	int remaining_polygon = 0;
	for(int object_group_size = MIN((unsigned int)solver_configuration.object_group_size, polygons.size() - curr_polygon); object_group_size > 0; --object_group_size)
	{
	    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
	    
	    z3::context z_context;
	    z3::solver z_solver(z_context);
	
	    z3::expr_vector local_dec_vars_X(z_context);
	    z3::expr_vector local_dec_vars_Y(z_context);
	    z3::expr_vector local_dec_vars_T(z_context);	    
	    
	    vector<Rational> local_values_X;
	    vector<Rational> local_values_Y;
	    vector<Rational> local_values_T;	    

	    local_values_X.resize(polygons.size());
	    local_values_Y.resize(polygons.size());
	    local_values_T.resize(polygons.size());	    

	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		#ifdef DEBUG
		{
		    printf("Decided: %d %.3f, %.3f, %.3f\n",
			   decided_polygons[i],
			   dec_values_X[decided_polygons[i]].as_double(),
			   dec_values_Y[decided_polygons[i]].as_double(),
			   dec_values_T[decided_polygons[i]].as_double());
		}
		#endif
		
		local_values_X[decided_polygons[i]] = dec_values_X[decided_polygons[i]];
		local_values_Y[decided_polygons[i]] = dec_values_Y[decided_polygons[i]];
		local_values_T[decided_polygons[i]] = dec_values_T[decided_polygons[i]];		
	    }
	
	    string_map dec_var_names_map;

	    undecided.clear();

	    for (int i = object_group_size - 1; i >= 0; --i)
	    {
		undecided.push_back(curr_polygon + i + remaining_polygon);
	    }
	    
	    #ifdef DEBUG
	    {
		printf("Undecided\n");
		for (unsigned int j = 0; j < undecided.size(); ++j)
		{
		    printf("  %d\n", undecided[j]);
		}
		printf("Decided\n");
		for (unsigned int j = 0; j < decided_polygons.size(); ++j)
		{
		    printf("  %d\n", decided_polygons[j]);
		}
		printf("Locals\n");
		for (unsigned int j = 0; j < polygons.size(); ++j)
		{
		    printf("X: %ld,%ld  Y: %ld,%ld  T: %ld,%ld\n",
			   local_values_X[j].numerator,
			   local_values_X[j].denominator,
			   local_values_Y[j].numerator,
			   local_values_Y[j].denominator,
			   local_values_T[j].numerator,
			   local_values_T[j].denominator);			   
			   
		}		
	    }
	    #endif

	    build_SequentialWeakPolygonNonoverlapping(z_solver,
						      z_context,
						      polygons,
						      unreachable_polygons,
						      local_dec_vars_X,
						      local_dec_vars_Y,
						      local_dec_vars_T,
						      local_values_X,
						      local_values_Y,
						      local_values_T,
						      decided_polygons,
						      undecided,				    
						      dec_var_names_map);

	    
	    introduce_SequentialTemporalOrderingAgainstFixed(z_solver,
							     z_context,
							     local_dec_vars_T,
							     local_values_T,
							     decided_polygons,
							     undecided,
							     solver_configuration.temporal_spread,
							     polygons);

	    #ifdef DEBUG
	    {
		printf("%ld,%ld\n", local_values_X.size(), local_values_Y.size());
		
		for (unsigned int i = 0; i < polygons.size(); ++i)
		{
		    printf("poly: %ld\n", polygons[i].points.size());
		    for (unsigned int j = 0; j < polygons[i].points.size(); ++j)
		    {
			printf("    %d,%d\n", polygons[i].points[j].x(), polygons[i].points[j].y());
		    }
		}
	    }
	    #endif

	    optimized = optimize_SequentialWeakPolygonNonoverlapping(z_solver,
								     z_context,
								     solver_configuration,
								     local_dec_vars_X,
								     local_dec_vars_Y,
								     local_dec_vars_T,
								     local_values_X,
								     local_values_Y,
								     local_values_T,
								     decided_polygons,
								     undecided,
								     dec_var_names_map,
								     polygons,
								     unreachable_polygons);


	    if (optimized)
	    {				
		for (unsigned int i = 0; i < undecided.size(); ++i)
		{
		    dec_values_X[undecided[i]] = local_values_X[undecided[i]];
		    dec_values_Y[undecided[i]] = local_values_Y[undecided[i]];		    
		    dec_values_T[undecided[i]] = local_values_T[undecided[i]];		    
		    decided_polygons.push_back(undecided[i]);
		}
		augment_TemporalSpread(solver_configuration, dec_values_T, decided_polygons);

		if (curr_polygon + solver_configuration.object_group_size < polygons.size())								
		{
		    curr_polygon += solver_configuration.object_group_size;
		}
		else
		{
		    return true;
		}
		break;
	    }
	    else
	    {
		#ifdef DEBUG
		{
		    printf("Remaining polygon: %d\n", curr_polygon + remaining_polygon);
		}
		#endif
		remaining_polygons.push_back(undecided_polygons[curr_polygon + remaining_polygon++]);
	    }
	}
	if (!optimized)
	{
	    if (curr_polygon <= 0)
	    {		
		return false;
	    }
	    else
	    {
		if (curr_polygon + solver_configuration.object_group_size < polygons.size())						
		{
		    curr_polygon += solver_configuration.object_group_size;
		}
		else
		{
		    return true;
		}
	    }
	}
    }
    return true;    
}


bool optimize_SubglobalSequentialPolygonNonoverlappingCentered(const SolverConfiguration          &solver_configuration,
							       std::vector<Rational>              &dec_values_X,
							       std::vector<Rational>              &dec_values_Y,
							       std::vector<Rational>              &dec_values_T,
							       const std::vector<Slic3r::Polygon> &polygons,
							       const std::vector<Slic3r::Polygon> &unreachable_polygons,
							       const std::vector<int>             &undecided_polygons,
							       std::vector<int>                   &decided_polygons,
							       std::vector<int>                   &remaining_polygons)
{
    std::vector<std::vector<Slic3r::Polygon> > _unreachable_polygons;
    _unreachable_polygons.resize(unreachable_polygons.size());

    for (unsigned int poly = 0; poly < unreachable_polygons.size(); ++poly)
    {
	_unreachable_polygons[poly].push_back(unreachable_polygons[poly]);
    }

    return optimize_SubglobalSequentialPolygonNonoverlappingCentered(solver_configuration,
								     dec_values_X,
								     dec_values_Y,
								     dec_values_T,
								     polygons,
								     _unreachable_polygons,
								     undecided_polygons,
								     decided_polygons,
								     remaining_polygons);
}


bool optimize_SubglobalSequentialPolygonNonoverlappingCentered(const SolverConfiguration                        &solver_configuration,
							       std::vector<Rational>                            &dec_values_X,
							       std::vector<Rational>                            &dec_values_Y,
							       std::vector<Rational>                            &dec_values_T,
							       const std::vector<Slic3r::Polygon>               &polygons,
							       const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
							       const std::vector<int>                           &undecided_polygons,
							       std::vector<int>                                 &decided_polygons,
							       std::vector<int>                                 &remaining_polygons)
{
    vector<int> undecided;

    decided_polygons.clear();
    remaining_polygons.clear();
    
    dec_values_X.resize(polygons.size());
    dec_values_Y.resize(polygons.size());
    dec_values_T.resize(polygons.size());    
    
    for (unsigned int curr_polygon = 0; curr_polygon < polygons.size(); /* nothing */)
    {
	bool optimized = false;

	int remaining_polygon = 0;
	for(int object_group_size = MIN((unsigned int)solver_configuration.object_group_size, polygons.size() - curr_polygon); object_group_size > 0; --object_group_size)
	{
	    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
	    
	    z3::context z_context;
	    z3::solver z_solver(z_context);
	
	    z3::expr_vector local_dec_vars_X(z_context);
	    z3::expr_vector local_dec_vars_Y(z_context);
	    z3::expr_vector local_dec_vars_T(z_context);	    
	    
	    vector<Rational> local_values_X;
	    vector<Rational> local_values_Y;
	    vector<Rational> local_values_T;	    

	    local_values_X.resize(polygons.size());
	    local_values_Y.resize(polygons.size());
	    local_values_T.resize(polygons.size());	    

	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		#ifdef DEBUG
		{
		    printf("Decided: %d %.3f, %.3f, %.3f\n",
			   decided_polygons[i],
			   dec_values_X[decided_polygons[i]].as_double(),
			   dec_values_Y[decided_polygons[i]].as_double(),
			   dec_values_T[decided_polygons[i]].as_double());
		}
		#endif
		
		local_values_X[decided_polygons[i]] = dec_values_X[decided_polygons[i]];
		local_values_Y[decided_polygons[i]] = dec_values_Y[decided_polygons[i]];
		local_values_T[decided_polygons[i]] = dec_values_T[decided_polygons[i]];		
	    }
	
	    string_map dec_var_names_map;

	    undecided.clear();

	    /*
	    for (unsigned int i = 0; i < object_group_size; ++i)
	    {
		undecided.push_back(curr_polygon + i);		
	    }
	    */

	    for (int i = object_group_size - 1; i >= 0; --i)
	    {
		undecided.push_back(curr_polygon + i + remaining_polygon);
	    }
	    
	    #ifdef DEBUG
	    {
		printf("Undecided\n");
		for (unsigned int j = 0; j < undecided.size(); ++j)
		{
		    printf("  %d\n", undecided[j]);
		}
		printf("Decided\n");
		for (unsigned int j = 0; j < decided_polygons.size(); ++j)
		{
		    printf("  %d\n", decided_polygons[j]);
		}
		printf("Locals\n");
		for (unsigned int j = 0; j < polygons.size(); ++j)
		{
		    printf("X: %ld,%ld  Y: %ld,%ld  T: %ld,%ld\n",
			   local_values_X[j].numerator,
			   local_values_X[j].denominator,
			   local_values_Y[j].numerator,
			   local_values_Y[j].denominator,
			   local_values_T[j].numerator,
			   local_values_T[j].denominator);			   
			   
		}		
	    }
	    #endif

	    build_SequentialWeakPolygonNonoverlapping(z_solver,
						      z_context,
						      polygons,
						      unreachable_polygons,
						      local_dec_vars_X,
						      local_dec_vars_Y,
						      local_dec_vars_T,
						      local_values_X,
						      local_values_Y,
						      local_values_T,
						      decided_polygons,
						      undecided,				    
						      dec_var_names_map);

	    
	    introduce_SequentialTemporalOrderingAgainstFixed(z_solver,
							     z_context,
							     local_dec_vars_T,
							     local_values_T,
							     decided_polygons,
							     undecided,
							     solver_configuration.temporal_spread,
							     polygons);

	    #ifdef DEBUG
	    {
		printf("%ld,%ld\n", local_values_X.size(), local_values_Y.size());

		for (unsigned int i = 0; i < polygons.size(); ++i)
		{
		    printf("poly: %ld\n", polygons[i].points.size());
		    for (unsigned int j = 0; j < polygons[i].points.size(); ++j)
		    {
			printf("    %d,%d\n", polygons[i].points[j].x(), polygons[i].points[j].y());
		    }
		}
	    }
	    #endif

	    optimized = optimize_SequentialWeakPolygonNonoverlappingCentered(z_solver,
									     z_context,
									     solver_configuration,
									     local_dec_vars_X,
									     local_dec_vars_Y,
									     local_dec_vars_T,
									     local_values_X,
									     local_values_Y,
									     local_values_T,
									     decided_polygons,
									     undecided,
									     dec_var_names_map,
									     polygons,
									     unreachable_polygons);

	    
	    if (optimized)
	    {			
		for (unsigned int i = 0; i < undecided.size(); ++i)
		{
		    dec_values_X[undecided[i]] = local_values_X[undecided[i]];
		    dec_values_Y[undecided[i]] = local_values_Y[undecided[i]];		    
		    dec_values_T[undecided[i]] = local_values_T[undecided[i]];		    
		    decided_polygons.push_back(undecided[i]);
		}
		augment_TemporalSpread(solver_configuration, dec_values_T, decided_polygons);

		if (curr_polygon + solver_configuration.object_group_size < polygons.size())								
		{
		    curr_polygon += solver_configuration.object_group_size;
		}
		else
		{
		    return true;
		}
		break;
	    }
	    else
	    {
		#ifdef DEBUG
		{
		    printf("Remaining polygon: %d\n", curr_polygon + remaining_polygon);
		}
		#endif
		remaining_polygons.push_back(undecided_polygons[curr_polygon + remaining_polygon++]);
	    }
	}
	if (!optimized)
	{
	    if (curr_polygon <= 0)
	    {		
		return false;
	    }
	    else
	    {
		if (curr_polygon + solver_configuration.object_group_size < polygons.size())						
		{
		    curr_polygon += solver_configuration.object_group_size;
		}
		else
		{
		    return true;
		}
	    }
	}
    }
    return true;    
}


bool optimize_SubglobalSequentialPolygonNonoverlappingBinaryCentered(const SolverConfiguration          &solver_configuration,
								     std::vector<Rational>              &dec_values_X,
								     std::vector<Rational>              &dec_values_Y,
								     std::vector<Rational>              &dec_values_T,
								     const std::vector<Slic3r::Polygon> &polygons,
								     const std::vector<Slic3r::Polygon> &unreachable_polygons,
								     const std::vector<int>             &undecided_polygons,
								     std::vector<int>                   &decided_polygons,
								     std::vector<int>                   &remaining_polygons)
{
    std::vector<std::vector<Slic3r::Polygon> > _unreachable_polygons;
    _unreachable_polygons.resize(unreachable_polygons.size());

    for (unsigned int poly = 0; poly < unreachable_polygons.size(); ++poly)
    {
	_unreachable_polygons[poly].push_back(unreachable_polygons[poly]);
    }

    return optimize_SubglobalSequentialPolygonNonoverlappingBinaryCentered(solver_configuration,
									   dec_values_X,
									   dec_values_Y,
									   dec_values_T,
									   polygons,
									   _unreachable_polygons,
									   undecided_polygons,
									   decided_polygons,
									   remaining_polygons);
}


bool optimize_SubglobalSequentialPolygonNonoverlappingBinaryCentered(const SolverConfiguration                        &solver_configuration,
								     std::vector<Rational>                            &dec_values_X,
								     std::vector<Rational>                            &dec_values_Y,
								     std::vector<Rational>                            &dec_values_T,
								     const std::vector<Slic3r::Polygon>               &polygons,
								     const std::vector<std::vector<Slic3r::Polygon> > &unreachable_polygons,
								     const std::vector<int>                           &undecided_polygons,
								     std::vector<int>                                 &decided_polygons,
								     std::vector<int>                                 &remaining_polygons)
{
    vector<int> undecided;

    decided_polygons.clear();
    remaining_polygons.clear();
    
    dec_values_X.resize(polygons.size());
    dec_values_Y.resize(polygons.size());
    dec_values_T.resize(polygons.size());

    coord_t box_x_size = solver_configuration.plate_bounding_box.max.x() - solver_configuration.plate_bounding_box.min.x();
    coord_t box_y_size = solver_configuration.plate_bounding_box.max.y() - solver_configuration.plate_bounding_box.min.y();
    
    coord_t box_half_x_min = solver_configuration.plate_bounding_box.min.x() + box_x_size / 4;
    coord_t box_half_x_max = solver_configuration.plate_bounding_box.max.x() - box_x_size / 4;
    
    coord_t box_half_y_min = solver_configuration.plate_bounding_box.min.y() + box_y_size / 4;
    coord_t box_half_y_max = solver_configuration.plate_bounding_box.max.y() - box_y_size / 4;
    
    for (unsigned int curr_polygon = 0; curr_polygon < polygons.size(); /* nothing */)
    {
	bool optimized = false;

	for(int object_group_size = MIN((unsigned int)solver_configuration.object_group_size, polygons.size() - curr_polygon); object_group_size > 0; --object_group_size)
	{
	    z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
	    
	    z3::context z_context;
	    z3::solver z_solver(z_context);
	
	    z3::expr_vector local_dec_vars_X(z_context);
	    z3::expr_vector local_dec_vars_Y(z_context);
	    z3::expr_vector local_dec_vars_T(z_context);	    
	    
	    vector<Rational> local_values_X;
	    vector<Rational> local_values_Y;
	    vector<Rational> local_values_T;	    

	    local_values_X.resize(polygons.size());
	    local_values_Y.resize(polygons.size());
	    local_values_T.resize(polygons.size());	    

	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		#ifdef DEBUG
		{
		    printf("Decided: %d %.3f, %.3f, %.3f\n",
			   decided_polygons[i],
			   dec_values_X[decided_polygons[i]].as_double(),
			   dec_values_Y[decided_polygons[i]].as_double(),
			   dec_values_T[decided_polygons[i]].as_double());
		}
		#endif
		
		local_values_X[decided_polygons[i]] = dec_values_X[decided_polygons[i]];
		local_values_Y[decided_polygons[i]] = dec_values_Y[decided_polygons[i]];
		local_values_T[decided_polygons[i]] = dec_values_T[decided_polygons[i]];		
	    }
	
	    string_map dec_var_names_map;

	    undecided.clear();

	    for (int i = 0; i < object_group_size; ++i)
	    {
		undecided.push_back(curr_polygon + i);
	    }
	    
	    #ifdef DEBUG
	    {
		printf("Undecided\n");
		for (unsigned int j = 0; j < undecided.size(); ++j)
		{
		    printf("  %d\n", undecided[j]);
		}
		printf("Decided\n");
		for (unsigned int j = 0; j < decided_polygons.size(); ++j)
		{
		    printf("  %d\n", decided_polygons[j]);
		}
		printf("Locals\n");
		for (unsigned int j = 0; j < polygons.size(); ++j)
		{
		    printf("X: %ld,%ld  Y: %ld,%ld  T: %ld,%ld\n",
			   local_values_X[j].numerator,
			   local_values_X[j].denominator,
			   local_values_Y[j].numerator,
			   local_values_Y[j].denominator,
			   local_values_T[j].numerator,
			   local_values_T[j].denominator);			   
			   
		}
	    }
	    #endif

	    build_SequentialWeakPolygonNonoverlapping(z_solver,
						      z_context,
						      polygons,
						      unreachable_polygons,
						      local_dec_vars_X,
						      local_dec_vars_Y,
						      local_dec_vars_T,
						      local_values_X,
						      local_values_Y,
						      local_values_T,
						      decided_polygons,
						      undecided,				    
						      dec_var_names_map);
	    
	    introduce_SequentialTemporalOrderingAgainstFixed(z_solver,
							     z_context,
							     local_dec_vars_T,
							     local_values_T,
							     decided_polygons,
							     undecided,
							     solver_configuration.temporal_spread,
							     polygons);

	    #ifdef DEBUG
	    {
		printf("%ld,%ld\n", local_values_X.size(), local_values_Y.size());

		for (unsigned int i = 0; i < polygons.size(); ++i)
		{
		    printf("poly: %ld\n", polygons[i].points.size());
		    for (unsigned int j = 0; j < polygons[i].points.size(); ++j)
		    {
			printf("    %d,%d\n", polygons[i].points[j].x(), polygons[i].points[j].y());
		    }
		}
	    }
	    #endif

	    optimized = optimize_SequentialWeakPolygonNonoverlappingBinaryCentered(z_solver,
										   z_context,
										   solver_configuration,
										   box_half_x_min,
										   box_half_y_min,
										   box_half_x_max,
										   box_half_y_max,
										   local_dec_vars_X,
										   local_dec_vars_Y,
										   local_dec_vars_T,
										   local_values_X,
										   local_values_Y,
										   local_values_T,
										   decided_polygons,
										   undecided,
										   dec_var_names_map,
										   polygons,
										   unreachable_polygons);

	    
	    if (optimized)
	    {				
		for (unsigned int i = 0; i < undecided.size(); ++i)
		{
		    dec_values_X[undecided[i]] = local_values_X[undecided[i]];
		    dec_values_Y[undecided[i]] = local_values_Y[undecided[i]];		    
		    dec_values_T[undecided[i]] = local_values_T[undecided[i]];		    
		    decided_polygons.push_back(undecided[i]);
		}
		augment_TemporalSpread(solver_configuration, dec_values_T, decided_polygons);

		if (curr_polygon + solver_configuration.object_group_size < polygons.size())
		{
		    curr_polygon += solver_configuration.object_group_size;
		}
		else
		{
		    return true;
		}
		break;
	    }
	    else
	    {
		#ifdef DEBUG
		{
		    printf("Remaining polygon: %d\n", curr_polygon + object_group_size - 1);
		}
		#endif
		remaining_polygons.push_back(undecided_polygons[curr_polygon + object_group_size - 1]);
	    }
	}
	if (!optimized)
	{
	    if (curr_polygon <= 0)
	    {
		return false;
	    }
	    else
	    {
		if (curr_polygon + solver_configuration.object_group_size < polygons.size())
		{		    
		    curr_polygon += solver_configuration.object_group_size;

		    for (; curr_polygon < polygons.size(); ++curr_polygon)
		    {
			remaining_polygons.push_back(undecided_polygons[curr_polygon]);
		    }
		    return true;		   
		}
		else
		{
		    return true;
		}
	    }
	}
    }
    return true;    
}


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
									int                                 progress_object_phases_done,
									int                                 progress_total_object_phases,
									std::function<void(int)>            progress_callback)
{
    std::vector<std::vector<Slic3r::Polygon> > _unreachable_polygons;
    _unreachable_polygons.resize(unreachable_polygons.size());

    for (unsigned int poly = 0; poly < unreachable_polygons.size(); ++poly)
    {
	_unreachable_polygons[poly].push_back(unreachable_polygons[poly]);
    }

    return optimize_SubglobalConsequentialPolygonNonoverlappingBinaryCentered(solver_configuration,
									      dec_values_X,
									      dec_values_Y,
									      dec_values_T,
									      polygons,
									      _unreachable_polygons,
									      lepox_to_next,
									      trans_bed_lepox,
									      undecided_polygons,
									      decided_polygons,
									      remaining_polygons,
									      progress_object_phases_done,
									      progress_total_object_phases,
									      progress_callback);
}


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
									std::function<void(int)>                          progress_callback)
{
    std::vector<int> undecided;

    decided_polygons.clear();
    std::vector<int> decided_polygons_without_wipe;
    
    remaining_polygons.clear();
    
    dec_values_X.resize(polygons.size());
    dec_values_Y.resize(polygons.size());
    dec_values_T.resize(polygons.size());
    
    coord_t box_center_x = (solver_configuration.plate_bounding_box.min.x() + solver_configuration.plate_bounding_box.max.x()) / 2;
    coord_t box_center_y = (solver_configuration.plate_bounding_box.min.y() + solver_configuration.plate_bounding_box.max.y()) / 2;
    
    BoundingBox inner_half_box({box_center_x, box_center_y}, {box_center_x, box_center_y});
    
    for (unsigned int curr_polygon = 0; curr_polygon < polygons.size(); /* nothing */)
    {	    
	bool optimized = false;
	z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
	    
	z3::context z_context;
	z3::solver z_solver(z_context);
	
	z3::expr_vector local_dec_vars_X(z_context);
	z3::expr_vector local_dec_vars_Y(z_context);
	z3::expr_vector local_dec_vars_T(z_context);	    
	
	vector<Rational> local_values_X;
	vector<Rational> local_values_Y;
	vector<Rational> local_values_T;	    
	
	local_values_X.resize(polygons.size());
	local_values_Y.resize(polygons.size());
	local_values_T.resize(polygons.size());	    
	
	for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	{
            #ifdef DEBUG
	    {
		printf("Decided: %d %.3f, %.3f, %.3f\n",
		       decided_polygons[i],
		       dec_values_X[decided_polygons[i]].as_double(),
		       dec_values_Y[decided_polygons[i]].as_double(),
		       dec_values_T[decided_polygons[i]].as_double());
	    }
	    #endif
	    
	    local_values_X[decided_polygons[i]] = dec_values_X[decided_polygons[i]];
	    local_values_Y[decided_polygons[i]] = dec_values_Y[decided_polygons[i]];
	    local_values_T[decided_polygons[i]] = dec_values_T[decided_polygons[i]];		
	}

	string_map dec_var_names_map;		    
	int object_group_size = MIN((unsigned int)solver_configuration.object_group_size, polygons.size() - curr_polygon);

	undecided.clear();	
	for (int i = 0; i < object_group_size; ++i)
	{
	    undecided.push_back(curr_polygon + i);
	}

	build_ConsequentialWeakPolygonNonoverlapping(solver_configuration,
						     z_solver,
						     z_context,
						     polygons,
						     unreachable_polygons,
						     local_dec_vars_X,
						     local_dec_vars_Y,
						     local_dec_vars_T,
						     local_values_X,
						     local_values_Y,
						     local_values_T,
						     decided_polygons,
						     undecided,				    
						     dec_var_names_map);

	introduce_ConsequentialTemporalOrderingAgainstFixed(z_solver,
							    z_context,
							    local_dec_vars_T,
							    local_values_T,
							    decided_polygons,
							    undecided,
							    solver_configuration.temporal_spread,
							    polygons);

	introduce_ConsequentialTemporalLepoxAgainstFixed(z_solver,
							 z_context,
							 local_dec_vars_T,
							 local_values_T,
							 decided_polygons,
							 undecided,
							 solver_configuration.temporal_spread,
							 polygons,
							 lepox_to_next,
							 trans_bed_lepox);
	
	std::vector<int> missing;
	std::vector<int> remaining_local;	
    
	while(object_group_size > 0)
	{	    
	    z3::expr_vector presence_assumptions(z_context);
	    assume_ConsequentialObjectPresence(z_context, local_dec_vars_T, undecided, missing, presence_assumptions);
	    
	    #ifdef DEBUG
	    {
		printf("Undecided\n");
		for (unsigned int j = 0; j < undecided.size(); ++j)
		{
		    printf("  %d\n", undecided[j]);
		}
		printf("Decided\n");
		for (unsigned int j = 0; j < decided_polygons.size(); ++j)
		{
		    printf("  %d\n", decided_polygons[j]);
		}
		printf("Locals\n");
		for (unsigned int j = 0; j < polygons.size(); ++j)
		{
		    printf("X: %ld,%ld  Y: %ld,%ld  T: %ld,%ld\n",
			   local_values_X[j].numerator,
			   local_values_X[j].denominator,
			   local_values_Y[j].numerator,
			   local_values_Y[j].denominator,
			   local_values_T[j].numerator,
			   local_values_T[j].denominator);	   
		}		
	    }
	    #endif

	    #ifdef DEBUG
	    {
		printf("%ld,%ld\n", local_values_X.size(), local_values_Y.size());

		for (unsigned int i = 0; i < polygons.size(); ++i)
		{
		    printf("poly: %ld\n", polygons[i].points.size());
		    for (unsigned int j = 0; j < polygons[i].points.size(); ++j)
		    {
			printf("    %d,%d\n", polygons[i].points[j].x(), polygons[i].points[j].y());
		    }
		}
	    }
	    #endif

	    progress_callback((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases);

	    optimized = optimize_ConsequentialWeakPolygonNonoverlappingBinaryCentered(z_solver,
										      z_context,
										      solver_configuration,
										      inner_half_box,
										      local_dec_vars_X,
										      local_dec_vars_Y,
										      local_dec_vars_T,
										      local_values_X,
										      local_values_Y,
										      local_values_T,
										      decided_polygons,
										      undecided,
										      dec_var_names_map,
										      polygons,
										      unreachable_polygons,
										      presence_assumptions,
										      (progress_object_phases_done < progress_total_object_phases ?
										       ProgressRange((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases,
												     (SEQ_PROGRESS_RANGE * (progress_object_phases_done + 1)) / progress_total_object_phases) :
										       ProgressRange(SEQ_PROGRESS_RANGE, SEQ_PROGRESS_RANGE)),
										      progress_callback);	    
	    
	    if (optimized)
	    {				
		for (unsigned int i = 0; i < undecided.size(); ++i)
		{
		    dec_values_X[undecided[i]] = local_values_X[undecided[i]];
		    dec_values_Y[undecided[i]] = local_values_Y[undecided[i]];		    
		    dec_values_T[undecided[i]] = local_values_T[undecided[i]];		    
		    decided_polygons.push_back(undecided[i]);

		    if (progress_object_phases_done < progress_total_object_phases)
		    {
			int progress_phase_starter = progress_object_phases_done % SEQ_PROGRESS_PHASES_PER_OBJECT;
			progress_object_phases_done += progress_phase_starter > 0 ? SEQ_PROGRESS_PHASES_PER_OBJECT - progress_phase_starter : SEQ_PROGRESS_PHASES_PER_OBJECT;
		    }
		}
		augment_TemporalSpread(solver_configuration, dec_values_T, decided_polygons);

		if (curr_polygon + solver_configuration.object_group_size >= polygons.size())		
		{
		    std::reverse(remaining_local.begin(), remaining_local.end());
		    remaining_polygons.insert(remaining_polygons.end(), remaining_local.begin(), remaining_local.end());
		    
		    progress_callback((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases);
		    return true;		    
		}
		curr_polygon += object_group_size;

		progress_callback((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases);
		break;
	    }
	    else
	    {
		#ifdef DEBUG
		{
		    printf("Remaining polygon: %d\n", curr_polygon + object_group_size - 1);
		}
		#endif
		if (progress_object_phases_done < progress_total_object_phases)
		{
		    ++progress_object_phases_done;
		}
		remaining_local.push_back(undecided_polygons[curr_polygon + object_group_size - 1]);
	    }
	    missing.push_back(undecided.back());
	    undecided.pop_back();	    

	    --object_group_size;
	    progress_callback((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases);
	}

	std::reverse(remaining_local.begin(), remaining_local.end());
	remaining_polygons.insert(remaining_polygons.end(), remaining_local.begin(), remaining_local.end());
	
	if (!optimized)
	{
	    if (curr_polygon <= 0)
	    {
		return false;
	    }
	    else
	    {
		if (curr_polygon + solver_configuration.object_group_size < polygons.size())				
		{		    
		    curr_polygon += solver_configuration.object_group_size;

		    for (; curr_polygon < polygons.size(); ++curr_polygon)
		    {
			remaining_polygons.push_back(undecided_polygons[curr_polygon]);
		    }
		}
		return true;		   
	    }
	}
    }
    assert(remaining_polygons.empty());
	
    return true;    
}


bool optimize_SubglobalConsequentialPolygonNonoverlappingBinaryCentered(const SolverConfiguration         &solver_configuration,
									std::vector<Rational>             &dec_values_X,
									std::vector<Rational>             &dec_values_Y,
									std::vector<Rational>             &dec_values_T,
									const std::vector<SolvableObject> &solvable_objects,
									bool                               trans_bed_lepox,
									std::vector<int>                  &decided_polygons,
									std::vector<int>                  &remaining_polygons,
									int                               &progress_object_phases_done,
									int                                progress_total_object_phases,
									std::function<void(int)>           progress_callback)
{
    return optimize_SubglobalConsequentialPolygonNonoverlappingViaTactic(solver_configuration,
									 dec_values_X,
									 dec_values_Y,
									 dec_values_T,
									 solvable_objects,
									 trans_bed_lepox,
									 decided_polygons,
									 remaining_polygons,
									 progress_object_phases_done,
									 progress_total_object_phases,
									 optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
									 optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered,
									 progress_callback);
}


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
								   std::function<void(int)>           progress_callback)
{
    int wipe_tower_index = -1;
    
    for (size_t i = 0; i < solvable_objects.size(); ++i)
    {
	if (solvable_objects[i].id < 0)
	{
	    wipe_tower_index = i;
	    break;
	}
    }

    if (wipe_tower_index < 0)
    {
	return optimize_SubglobalConsequentialPolygonWithoutWipeTowerNonoverlappingViaTactic(solver_configuration,
											     dec_values_X,
											     dec_values_Y,
											     dec_values_T,
											     solvable_objects,
											     trans_bed_lepox,
											     decided_polygons,
											     remaining_polygons,
											     progress_object_phases_done,
											     progress_total_object_phases,
											     box_optimization_Tactic,
											     polygon_optimization_Tactic,
											     progress_callback);
    }
    else
    {
	return optimize_SubglobalConsequentialPolygonWithWipeTowerNonoverlappingViaTactic(solver_configuration,
											  dec_values_X,
											  dec_values_Y,
											  dec_values_T,
											  solvable_objects,
											  trans_bed_lepox,
											  decided_polygons,
											  remaining_polygons,
											  progress_object_phases_done,
											  progress_total_object_phases,
											  box_optimization_Tactic,
											  polygon_optimization_Tactic,
											  progress_callback);
    }
}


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
											std::function<void(int)>           progress_callback)
{
    return optimize_SubglobalConsequentialPolygonWithoutWipeTowerNonoverlappingViaTactic(solver_configuration,
											 dec_values_X,
											 dec_values_Y,
											 dec_values_T,
											 solvable_objects,
											 trans_bed_lepox,
											 decided_polygons,
											 remaining_polygons,
											 progress_object_phases_done,
											 progress_total_object_phases,
											 optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
											 optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered,
											 progress_callback);
}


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
										   std::function<void(int)>           progress_callback)
{   
    std::vector<int> undecided;    
    decided_polygons.clear();
    
    remaining_polygons.clear();
    
    dec_values_X.resize(solvable_objects.size());
    dec_values_Y.resize(solvable_objects.size());
    dec_values_T.resize(solvable_objects.size());

    BoundingBox inner_half_box = { {-1, -1}, {-1, -1} };
    Polygon inner_half_polygon;

    /*
    if (solver_configuration.plate_bounding_polygon.points.size() > 0)
    {
	coord_t sum_x = 0;
	coord_t sum_y = 0;	
	
	for (unsigned int i = 0; i < solver_configuration.plate_bounding_polygon.points.size(); ++i)
	{
	    sum_x += solver_configuration.plate_bounding_polygon.points[i].x();
	    sum_y += solver_configuration.plate_bounding_polygon.points[i].y();	    
	}
	coord_t polygon_center_x = sum_x / solver_configuration.plate_bounding_polygon.points.size();
	coord_t polygon_center_y = sum_y / solver_configuration.plate_bounding_polygon.points.size();

	for (unsigned int i = 0; i < solver_configuration.plate_bounding_polygon.points.size(); ++i)
	{
	    inner_half_polygon.points.insert(inner_half_polygon.points.begin() + i, Point(polygon_center_x, polygon_center_y));
	}
    }
    else
    {
	coord_t box_center_x = (solver_configuration.plate_bounding_box.min.x() + solver_configuration.plate_bounding_box.max.x()) / 2;
	coord_t box_center_y = (solver_configuration.plate_bounding_box.min.y() + solver_configuration.plate_bounding_box.max.y()) / 2;
	
	inner_half_box = BoundingBox({box_center_x, box_center_y}, {box_center_x, box_center_y});
    }
    */
    
    std::vector<Slic3r::Polygon> polygons;
    std::vector<std::vector<Slic3r::Polygon> > unreachable_polygons;
    std::vector<bool> lepox_to_next;
    
    for (const auto& solvable_object: solvable_objects)
    {
	polygons.push_back(solvable_object.polygon);
	unreachable_polygons.push_back(solvable_object.unreachable_polygons);
	lepox_to_next.push_back(solvable_object.lepox_to_next);
    }

    unsigned int curr_polygon;    
    for (curr_polygon = 0; curr_polygon < solvable_objects.size(); /* nothing */)
    {
	bool optimized = false;
	z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
	    
	z3::context z_context;
	z3::solver z_solver(z_context);
	
	z3::expr_vector local_dec_vars_X(z_context);
	z3::expr_vector local_dec_vars_Y(z_context);
	z3::expr_vector local_dec_vars_T(z_context);	    
	
	vector<Rational> local_values_X;
	vector<Rational> local_values_Y;
	vector<Rational> local_values_T;	    
	
	local_values_X.resize(solvable_objects.size());
	local_values_Y.resize(solvable_objects.size());
	local_values_T.resize(solvable_objects.size());	    
	
	for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	{
            #ifdef DEBUG
	    {
		printf("Decided: %d %.3f, %.3f, %.3f\n",
		       decided_polygons[i],
		       dec_values_X[decided_polygons[i]].as_double(),
		       dec_values_Y[decided_polygons[i]].as_double(),
		       dec_values_T[decided_polygons[i]].as_double());
	    }
	    #endif
	    
	    local_values_X[decided_polygons[i]] = dec_values_X[decided_polygons[i]];
	    local_values_Y[decided_polygons[i]] = dec_values_Y[decided_polygons[i]];
	    local_values_T[decided_polygons[i]] = dec_values_T[decided_polygons[i]];		
	}

	string_map dec_var_names_map;		    
	int object_group_size = MIN((unsigned int)solver_configuration.object_group_size, solvable_objects.size() - curr_polygon);

	undecided.clear();	
	for (int i = 0; i < object_group_size; ++i)
	{
	    undecided.push_back(curr_polygon + i);
	}
	
	build_ConsequentialWeakPolygonNonoverlapping(solver_configuration,
						     z_solver,
						     z_context,
						     polygons,
						     unreachable_polygons,
						     local_dec_vars_X,
						     local_dec_vars_Y,
						     local_dec_vars_T,
						     local_values_X,
						     local_values_Y,
						     local_values_T,
						     decided_polygons,
						     undecided,				    
						     dec_var_names_map);

	introduce_ConsequentialTemporalOrderingAgainstFixed(z_solver,
							    z_context,
							    local_dec_vars_T,
							    local_values_T,
							    decided_polygons,
							    undecided,
							    solver_configuration.temporal_spread,
							    polygons);
	
	std::vector<int> remaining_local;
    
	while(object_group_size > 0)
	{
	    z3::expr_vector presence_and_lepox_assumptions(z_context);
	    assume_ConsequentialObjectPresence(z_context, local_dec_vars_T, undecided, remaining_local, presence_and_lepox_assumptions);
	    assume_ConsequentialTemporalLepoxAgainstFixed(z_solver,
							  z_context,
							  local_dec_vars_T,
							  local_values_T,
							  decided_polygons,
							  undecided,
							  solver_configuration.temporal_spread,
							  polygons,
							  lepox_to_next,
							  trans_bed_lepox,
							  presence_and_lepox_assumptions);	    	    
	    
	    #ifdef DEBUG
	    {
		printf("Undecided\n");
		for (unsigned int j = 0; j < undecided.size(); ++j)
		{
		    printf("  %d\n", undecided[j]);
		}
		printf("Decided\n");
		for (unsigned int j = 0; j < decided_polygons.size(); ++j)
		{
		    printf("  %d\n", decided_polygons[j]);
		}
		printf("Locals\n");
		for (unsigned int j = 0; j < decided_polygons.size(); ++j)
		{
		    printf("X: %ld,%ld  Y: %ld,%ld  T: %ld,%ld\n",
			   local_values_X[j].numerator,
			   local_values_X[j].denominator,
			   local_values_Y[j].numerator,
			   local_values_Y[j].denominator,
			   local_values_T[j].numerator,
			   local_values_T[j].denominator);	   
		}		
	    }
	    #endif

	    #ifdef DEBUG
	    {
		printf("%ld,%ld\n", local_values_X.size(), local_values_Y.size());

		for (unsigned int i = 0; i < solvable_objects.size(); ++i)
		{
		    printf("poly: %ld\n", polygons[i].points.size());
		    for (unsigned int j = 0; j < polygons[i].points.size(); ++j)
		    {
			printf("    %d,%d\n", polygons[i].points[j].x(), polygons[i].points[j].y());
		    }
		}
	    }
	    #endif

	    progress_callback((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases);

	    if (solver_configuration.plate_bounding_polygon.points.size() > 0)
	    {
		optimized = polygon_optimization_Tactic(z_solver,
							z_context,
							solver_configuration,
							inner_half_box,
							inner_half_polygon,
							local_dec_vars_X,
							local_dec_vars_Y,
							local_dec_vars_T,
							local_values_X,
							local_values_Y,
							local_values_T,
							decided_polygons,
							undecided,
							dec_var_names_map,
							polygons,
							unreachable_polygons,
							presence_and_lepox_assumptions,
							(progress_object_phases_done < progress_total_object_phases ?
							 ProgressRange((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases,
								       (SEQ_PROGRESS_RANGE * (progress_object_phases_done + 1)) / progress_total_object_phases) :
							 ProgressRange(SEQ_PROGRESS_RANGE, SEQ_PROGRESS_RANGE)),
							progress_callback);		
	    }
	    else
	    {
		optimized = box_optimization_Tactic(z_solver,
						    z_context,
						    solver_configuration,
						    inner_half_box,
						    local_dec_vars_X,
						    local_dec_vars_Y,
						    local_dec_vars_T,
						    local_values_X,
						    local_values_Y,
						    local_values_T,
						    decided_polygons,
						    undecided,
						    dec_var_names_map,
						    polygons,
						    unreachable_polygons,
						    presence_and_lepox_assumptions,
						    (progress_object_phases_done < progress_total_object_phases ?
						     ProgressRange((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases,
								   (SEQ_PROGRESS_RANGE * (progress_object_phases_done + 1)) / progress_total_object_phases) :
						     ProgressRange(SEQ_PROGRESS_RANGE, SEQ_PROGRESS_RANGE)),
						    progress_callback);
	    }
	    
	    if (optimized)
	    {
		for (unsigned int i = 0; i < undecided.size(); ++i)
		{
		    dec_values_X[undecided[i]] = local_values_X[undecided[i]];
		    dec_values_Y[undecided[i]] = local_values_Y[undecided[i]];		    
		    dec_values_T[undecided[i]] = local_values_T[undecided[i]];		    
		    decided_polygons.push_back(undecided[i]);

		    if (progress_object_phases_done < progress_total_object_phases)
		    {
			int progress_phase_starter = progress_object_phases_done % SEQ_PROGRESS_PHASES_PER_OBJECT;
			progress_object_phases_done += progress_phase_starter > 0 ? SEQ_PROGRESS_PHASES_PER_OBJECT - progress_phase_starter : SEQ_PROGRESS_PHASES_PER_OBJECT;
		    }
		}
		augment_TemporalSpread(solver_configuration, dec_values_T, decided_polygons);

		if (curr_polygon + object_group_size >= solvable_objects.size())
		{
		    std::reverse(remaining_local.begin(), remaining_local.end());
		    remaining_polygons.insert(remaining_polygons.end(), remaining_local.begin(), remaining_local.end());
		    
		    progress_callback((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases);
		    return true;
		}		
		curr_polygon += object_group_size;
		progress_callback((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases);
		break;
	    }
	    else
	    {
		#ifdef DEBUG
		{
		    printf("Remaining polygon: %d\n", curr_polygon + object_group_size - 1);
		}
		#endif
		if (progress_object_phases_done < progress_total_object_phases)
		{
		    ++progress_object_phases_done;
		}
		remaining_local.push_back(undecided.back());
		undecided.pop_back();	    

		--object_group_size;
		progress_callback((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases);
	    }
	}

	std::reverse(remaining_local.begin(), remaining_local.end());
	remaining_polygons.insert(remaining_polygons.end(), remaining_local.begin(), remaining_local.end());

	if (optimized)
	{
	    if (object_group_size < solver_configuration.object_group_size)
	    {
		int group_size_diff = solver_configuration.object_group_size - object_group_size;
		if (curr_polygon + group_size_diff < solvable_objects.size())
		{
		    curr_polygon += group_size_diff;
		    break;
		}
		else
		{
		    return true;
		}
	    }
	}
	else
	{
	    if (curr_polygon <= 0)
	    {
		return false;
	    }
	    else
	    {
		if (curr_polygon + solver_configuration.object_group_size < solvable_objects.size())		
		{
		    curr_polygon += solver_configuration.object_group_size;
		    break;
		}
		else
		{
		    return true;
		}
	    }
	}
    }
    for (; curr_polygon < solvable_objects.size(); ++curr_polygon)
    {
	remaining_polygons.push_back(curr_polygon);			
    }
    #ifdef DEBUG
    {
	for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
	{
	    printf("Remaining: %d\n", remaining_polygons[i]);
	}
    }
    #endif
	
    return true;    
}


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
										     std::function<void(int)>           progress_callback)
{
    return optimize_SubglobalConsequentialPolygonWithWipeTowerNonoverlappingViaTactic(solver_configuration,
										      dec_values_X,
										      dec_values_Y,
										      dec_values_T,
										      solvable_objects,
										      trans_bed_lepox,
										      decided_polygons,
										      remaining_polygons,
										      progress_object_phases_done,
										      progress_total_object_phases,
										      optimize_ConsequentialWeakPolygonNonoverlapping_BoxTacticCentered,
										      optimize_ConsequentialWeakPolygonNonoverlapping_PolygonTacticCentered,
										      progress_callback);
}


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
										std::function<void(int)>           progress_callback)
{
    #ifdef DEBUG
    {
	printf("With WIPE\n");	
	for (size_t i = 0; i < solvable_objects.size(); ++i)
	{
	    printf("id: %d\n", solvable_objects[i].id);
	}	
    }
    #endif

    int wipe_tower_index = -1;
    
    for (size_t i = 0; i < solvable_objects.size(); ++i)
    {
	if (solvable_objects[i].id < 0)
	{
	    wipe_tower_index = i;
	    break;
	}
    }    

    assert(wipe_tower_index >= 0); /* wipe tower must be there */    
    assert(solver_configuration.object_group_size >= 2); /* minimum is wipe tower plus one object */
    
    std::vector<int> undecided;
    std::vector<int> undecided_without_wipe_tower;
    
    decided_polygons.clear();    
    remaining_polygons.clear();
    
    dec_values_X.resize(solvable_objects.size());
    dec_values_Y.resize(solvable_objects.size());
    dec_values_T.resize(solvable_objects.size());

    BoundingBox inner_half_box = { {-1, -1}, {-1, -1} };
    Polygon inner_half_polygon;    

    /*
    if (solver_configuration.plate_bounding_polygon.points.size() > 0)
    {
	coord_t sum_x = 0;
	coord_t sum_y = 0;	
	
	for (unsigned int i = 0; i < solver_configuration.plate_bounding_polygon.points.size(); ++i)
	{
	    sum_x += solver_configuration.plate_bounding_polygon.points[i].x();
	    sum_y += solver_configuration.plate_bounding_polygon.points[i].y();	    
	}
	coord_t polygon_center_x = sum_x / solver_configuration.plate_bounding_polygon.points.size();
	coord_t polygon_center_y = sum_y / solver_configuration.plate_bounding_polygon.points.size();

	for (unsigned int i = 0; i < solver_configuration.plate_bounding_polygon.points.size(); ++i)
	{
	    inner_half_polygon.points.insert(inner_half_polygon.points.begin() + i, Point(polygon_center_x, polygon_center_y));
	}
    }
    else
    {
	coord_t box_center_x = (solver_configuration.plate_bounding_box.min.x() + solver_configuration.plate_bounding_box.max.x()) / 2;
	coord_t box_center_y = (solver_configuration.plate_bounding_box.min.y() + solver_configuration.plate_bounding_box.max.y()) / 2;
	
	inner_half_box = BoundingBox({box_center_x, box_center_y}, {box_center_x, box_center_y});
    }
    */
    
    std::vector<Slic3r::Polygon> polygons;
    std::vector<std::vector<Slic3r::Polygon> > unreachable_polygons;
    std::vector<bool> lepox_to_next;
    
    for (const auto& solvable_object: solvable_objects)
    {
	polygons.push_back(solvable_object.polygon);
	unreachable_polygons.push_back(solvable_object.unreachable_polygons);
	lepox_to_next.push_back(solvable_object.lepox_to_next);
    }

    int curr_polygon;    
    for (curr_polygon = 0; curr_polygon < (int)solvable_objects.size(); /* nothing */) 
    {	
	bool optimized = false;
	z3::set_param("timeout", solver_configuration.optimization_timeout.c_str());
	    
	z3::context z_context;
	z3::solver z_solver(z_context);
	
	z3::expr_vector local_dec_vars_X(z_context);
	z3::expr_vector local_dec_vars_Y(z_context);
	z3::expr_vector local_dec_vars_T(z_context);	    
	
	vector<Rational> local_values_X;
	vector<Rational> local_values_Y;
	vector<Rational> local_values_T;	    
	
	local_values_X.resize(solvable_objects.size());
	local_values_Y.resize(solvable_objects.size());
	local_values_T.resize(solvable_objects.size());	    
	
	for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	{
            #ifdef DEBUG
	    {
		printf("Decided TOP: %d %.3f, %.3f, %.3f\n",
		       decided_polygons[i],
		       dec_values_X[decided_polygons[i]].as_double(),
		       dec_values_Y[decided_polygons[i]].as_double(),
		       dec_values_T[decided_polygons[i]].as_double());
	    }
	    #endif
	    
	    local_values_X[decided_polygons[i]] = dec_values_X[decided_polygons[i]];
	    local_values_Y[decided_polygons[i]] = dec_values_Y[decided_polygons[i]];
	    local_values_T[decided_polygons[i]] = dec_values_T[decided_polygons[i]];		
	}

	string_map dec_var_names_map;	

	undecided.clear();
	undecided_without_wipe_tower.clear();
	
	undecided.push_back(wipe_tower_index); /* wipe tower going to be scheduled, will be at undecided[0] */

	bool final_object_group = false;	
	int object_group_size = 0;
	int object_group_end = curr_polygon;	
	for (; object_group_end < (int)solvable_objects.size() && object_group_size < solver_configuration.object_group_size - 1; ++object_group_end)
	{
	    if (object_group_end != wipe_tower_index)
	    {
		undecided.push_back(object_group_end);
		undecided_without_wipe_tower.push_back(object_group_end);
		++object_group_size;
	    }
	}
	int object_group_end_save = object_group_end;
	
	if (   (unsigned int)object_group_end >= solvable_objects.size()
	    || (object_group_end == (int)solvable_objects.size() - 1 && object_group_end == wipe_tower_index))
	{
	    final_object_group = true;
	}
	
	
	if (solver_configuration.semi_sequential_wipe_tower)
	{
	    build_SemisequentialWeakPolygonNonoverlapping(solver_configuration,
							  z_solver,
							  z_context,
							  polygons,
							  unreachable_polygons,
							  local_dec_vars_X,
							  local_dec_vars_Y,
							  local_dec_vars_T,
							  local_values_X,
							  local_values_Y,
							  local_values_T,
							  decided_polygons,
							  undecided,				    
							  dec_var_names_map);	    
	}
	else
	{	    
	    build_ConsequentialWeakPolygonNonoverlapping(solver_configuration,
							 z_solver,
							 z_context,
							 polygons,
							 unreachable_polygons,
							 local_dec_vars_X,
							 local_dec_vars_Y,
							 local_dec_vars_T,
							 local_values_X,
							 local_values_Y,
							 local_values_T,
							 decided_polygons,
							 undecided,				    
							 dec_var_names_map);
	}

	introduce_ConsequentialTemporalOrderingAgainstFixed(z_solver,
							    z_context,
							    local_dec_vars_T,
							    local_values_T,
							    decided_polygons,
							    undecided_without_wipe_tower,
							    solver_configuration.temporal_spread,
							    polygons);
	
	introduce_ConsequentialTemporalOrderingOfWipeTower(z_solver,
							   z_context,
							   local_dec_vars_T,
							   local_values_T,
							   decided_polygons,
							   undecided,
							   solver_configuration.temporal_spread,
							   polygons);	
	std::vector<int> remaining_local;	
    
	while(object_group_end > curr_polygon)
	{
	    z3::expr_vector presence_and_lepox_assumptions(z_context);

	    assume_ConsequentialObjectPresence(z_context, local_dec_vars_T, undecided, remaining_local, presence_and_lepox_assumptions);
	    assume_ConsequentialTemporalLepoxAgainstFixed(z_solver,
							  z_context,
							  local_dec_vars_T,
							  local_values_T,
							  decided_polygons,
							  undecided_without_wipe_tower,
							  solver_configuration.temporal_spread,
							  polygons,
							  lepox_to_next,
							  trans_bed_lepox,
							  presence_and_lepox_assumptions);	    	    
	    
	    #ifdef DEBUG
	    {
		printf("Before solving\n");		
		printf("Undecided\n");
		for (unsigned int j = 0; j < undecided.size(); ++j)
		{
		    printf("  %d\n", undecided[j]);
		}
		printf("Decided\n");
		for (unsigned int j = 0; j < decided_polygons.size(); ++j)
		{
		    printf("  %d\n", decided_polygons[j]);
		}
		printf("Locals\n");
		for (unsigned int j = 0; j < decided_polygons.size(); ++j)
		{
		    printf("[%d] X: %ld,%ld  Y: %ld,%ld  T: %ld,%ld [%.3f]\n",
			   j,
			   local_values_X[j].numerator,
			   local_values_X[j].denominator,
			   local_values_Y[j].numerator,
			   local_values_Y[j].denominator,
			   local_values_T[j].numerator,
			   local_values_T[j].denominator,
			   local_values_T[j].as_double());	   		    
		}		
	    }
	    #endif

	    #ifdef DEBUG
	    {
		printf("%ld,%ld\n", local_values_X.size(), local_values_Y.size());

		for (unsigned int i = 0; i < solvable_objects.size() - 1; ++i)
		{
		    printf("poly: %ld\n", polygons[i].points.size());
		    for (unsigned int j = 0; j < polygons[i].points.size(); ++j)
		    {
			printf("    %d,%d\n", polygons[i].points[j].x(), polygons[i].points[j].y());
		    }
		}
	    }
	    #endif

	    progress_callback((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases);

	    if (solver_configuration.plate_bounding_polygon.points.size() > 0)
	    {
		optimized = polygon_optimization_Tactic(z_solver,
							z_context,
							solver_configuration,
							inner_half_box,
							inner_half_polygon,
							local_dec_vars_X,
							local_dec_vars_Y,
							local_dec_vars_T,
							local_values_X,
							local_values_Y,
							local_values_T,
							decided_polygons,
							undecided,
							dec_var_names_map,
							polygons,
							unreachable_polygons,
							presence_and_lepox_assumptions,
							(progress_object_phases_done < progress_total_object_phases ?
							 ProgressRange((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases,
								       (SEQ_PROGRESS_RANGE * (progress_object_phases_done + 1)) / progress_total_object_phases) :
							 ProgressRange(SEQ_PROGRESS_RANGE, SEQ_PROGRESS_RANGE)),
							progress_callback);		
	    }
	    else
	    {
		optimized = box_optimization_Tactic(z_solver,
						    z_context,
						    solver_configuration,
						    inner_half_box,
						    local_dec_vars_X,
						    local_dec_vars_Y,
						    local_dec_vars_T,
						    local_values_X,
						    local_values_Y,
						    local_values_T,
						    decided_polygons,
						    undecided,
						    dec_var_names_map,
						    polygons,
						    unreachable_polygons,
						    presence_and_lepox_assumptions,
						    (progress_object_phases_done < progress_total_object_phases ?
						     ProgressRange((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases,
								   (SEQ_PROGRESS_RANGE * (progress_object_phases_done + 1)) / progress_total_object_phases) :
						     ProgressRange(SEQ_PROGRESS_RANGE, SEQ_PROGRESS_RANGE)),
						    progress_callback);
	    }

	    if (optimized)
	    {
		dec_values_X[undecided[0]] = local_values_X[undecided[0]];
		dec_values_Y[undecided[0]] = local_values_Y[undecided[0]];		    
		dec_values_T[undecided[0]] = local_values_T[undecided[0]];		
		
		for (unsigned int i = 1; i < undecided.size(); ++i) /* keep wipe tower undecided */
		{		    
		    dec_values_X[undecided[i]] = local_values_X[undecided[i]];
		    dec_values_Y[undecided[i]] = local_values_Y[undecided[i]];		    
		    dec_values_T[undecided[i]] = local_values_T[undecided[i]];
		    decided_polygons.push_back(undecided[i]);		    

		    if (progress_object_phases_done < progress_total_object_phases)
		    {
			int progress_phase_starter = progress_object_phases_done % SEQ_PROGRESS_PHASES_PER_OBJECT;
			progress_object_phases_done += progress_phase_starter > 0 ? SEQ_PROGRESS_PHASES_PER_OBJECT - progress_phase_starter : SEQ_PROGRESS_PHASES_PER_OBJECT;
		    }
		}
		std::vector<int> decided_polygons_with_wipe = decided_polygons;
		decided_polygons_with_wipe.push_back(undecided[0]);		
		augment_TemporalSpread(solver_configuration, dec_values_T, decided_polygons_with_wipe);

		#ifdef DEBUG
		{
		    printf("After solving\n");
		    printf("Undecided\n");
		    for (unsigned int j = 0; j < undecided.size(); ++j)
		    {
			printf("  %d\n", undecided[j]);
		    }
		    printf("Decided\n");
		    for (unsigned int j = 0; j < decided_polygons.size(); ++j)
		    {
			printf("  %d\n", decided_polygons[j]);
		    }
		    printf("Locals\n");
		    for (unsigned int j = 0; j < decided_polygons.size(); ++j)
		    {
			printf("X: %.3f  Y: %.3f  T: %.3f\n",
			       local_values_X[decided_polygons[j]].as_double(),
			       local_values_Y[decided_polygons[j]].as_double(),			       
			       local_values_T[decided_polygons[j]].as_double());	   
		    }		
		}
		#endif

		if (final_object_group && object_group_end - curr_polygon >= solver_configuration.object_group_size - 1)
		{		    		    
		    std::reverse(remaining_local.begin(), remaining_local.end());
		    remaining_polygons.insert(remaining_polygons.end(), remaining_local.begin(), remaining_local.end());
		    
		    progress_callback((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases);
		    decided_polygons.push_back(undecided[0]);
		    return true;
		}
		progress_callback((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases);
		break;
	    }
	    else
	    {
		#ifdef DEBUG
		{
		    printf("Remaining polygon: %d\n", object_group_end - 1);
		    printf("Remaining undecided: %d\n", undecided.back());
		}
		#endif
		if (progress_object_phases_done < progress_total_object_phases)
		{
		    ++progress_object_phases_done;
		}
		
		remaining_local.push_back(undecided.back());
		undecided.pop_back();
		undecided_without_wipe_tower.pop_back();
		
		while (--object_group_end == wipe_tower_index);
		progress_callback((SEQ_PROGRESS_RANGE * progress_object_phases_done) / progress_total_object_phases);
	    }
	}

	std::reverse(remaining_local.begin(), remaining_local.end());
	remaining_polygons.insert(remaining_polygons.end(), remaining_local.begin(), remaining_local.end());

	if (optimized)
	{
	    if (object_group_end - curr_polygon < solver_configuration.object_group_size - 1)
	    {
		decided_polygons.push_back(undecided[0]);		
		if (!final_object_group)
		{
		    curr_polygon = object_group_end_save;
		    break;
		}
		else
		{
		    return true;
		}
	    }
	    else
	    {
		curr_polygon = object_group_end_save;		
	    }
	}
	else
	{
	    if (curr_polygon <= 1)
	    {
		return false;
	    }
	    else
	    {
		decided_polygons.push_back(undecided[0]);		    
		
		if (!final_object_group)
		{
		    curr_polygon = object_group_end_save;
		    break;
		}
		else
		{
		    return true;
		}
	    }
	}
    }
    for (; curr_polygon < (int)solvable_objects.size(); ++curr_polygon)
    {
	if (curr_polygon != wipe_tower_index)
	{
	    remaining_polygons.push_back(curr_polygon);
	}
    }
    #ifdef DEBUG
    {
	for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
	{
	    printf("Remaining: %d\n", remaining_polygons[i]);
	}
    }
    #endif
        
    return true;    
}


/*----------------------------------------------------------------*/

} // namespace Sequential
