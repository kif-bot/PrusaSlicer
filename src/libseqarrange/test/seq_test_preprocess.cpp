/*================================================================*/
/*
 * Author:  Pavel Surynek, 2023 - 2025
 * Company: Prusa Research
 *
 * File:    seq_test_preprocess.cpp
 *
 * Object preprocessing preprocess priting via SMT.
 */
/*================================================================*/

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <math.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <random>
#include <vector>
#include "seq_slic3r_types.hpp"
#include "Slic3r/Biz/Algorithms/SVG.hpp"
#include "Slic3r/Biz/Algorithms/Point.hpp"
#include "Slic3r/Biz/Algorithms/DouglasPeucker.hpp"
#include "Slic3r/Biz/Algorithms/Geometry/ConvexHull.hpp"

#include <z3++.h>

#include "prusaparts.hpp"

#include "seq_defs.hpp"

#include "seq_sequential.hpp"
#include "seq_preprocess.hpp"

#include "seq_test_sequential.hpp"


/*----------------------------------------------------------------*/

using namespace z3;

using namespace Slic3r;
using namespace Slic3r::Geometry;

using namespace Sequential;


#define SCALE_FACTOR                  50000.0


/*----------------------------------------------------------------*/

const coord_t SEQ_PRUSA_MK3S_X_SIZE = 250000000;
const coord_t SEQ_PRUSA_MK3S_Y_SIZE = 210000000;    

/*----------------------------------------------------------------*/

/*
static Polygon scale_UP(const Polygon &polygon)
{
    Polygon poly = polygon;

    for (unsigned int i = 0; i < poly.points.size(); ++i)
    {
	poly.points[i] = Point(poly.points[i].x() * SCALE_FACTOR, poly.points[i].y() * SCALE_FACTOR);
    }

    return poly;
}
*/

static Polygon scale_UP(const Polygon &polygon, double x_pos, double y_pos)
{
    Polygon poly = polygon;

    for (unsigned int i = 0; i < poly.points.size(); ++i)
    {
        using Slic3r::Biz::Algorithms::Point::round;
	    poly.points[i] = Point(round(Vec2d{
            poly.points[i].x() * SCALE_FACTOR + x_pos * SCALE_FACTOR,
			poly.points[i].y() * SCALE_FACTOR + y_pos * SCALE_FACTOR
        }).cast<coord_t>());
    }

    return poly;
}


std::vector<Polygon> test_polygons;

TEST_CASE("Preprocessing test 1", "[Sequential Arrangement Preprocessing]")
{
    #ifdef SEQ_DEBUG
    clock_t start, finish;
    #endif
    
    INFO("Testing preprocessing 1 ...");

    SolverConfiguration solver_configuration;
    solver_configuration.plate_bounding_box = BoundingBox({0,0}, {SEQ_PRUSA_MK3S_X_SIZE / SEQ_SLICER_SCALE_FACTOR, SEQ_PRUSA_MK3S_Y_SIZE / SEQ_SLICER_SCALE_FACTOR});
    #ifdef SEQ_DEBUG
    start = clock();
    #endif
    for (unsigned int i = 0; i < PRUSA_PART_POLYGONS.size(); ++i)
    {
	Polygon scale_down_polygon;
	scaleDown_PolygonForSequentialSolver(PRUSA_PART_POLYGONS[i], scale_down_polygon);       
	test_polygons.push_back(scale_down_polygon);
    }
    REQUIRE(!test_polygons.empty());

    for (unsigned int i = 0; i < test_polygons.size(); ++i)
    {
	Biz::Algorithms::SVG::SVG preview_svg("preprocess_test_1.svg");
	Polygon display_polygon = scale_UP(test_polygons[i], 1000, 1000);
	preview_svg.draw(display_polygon, "blue");
	preview_svg.Close();
    }
    #ifdef SEQ_DEBUG
    finish = clock();
    #endif

    #ifdef SEQ_DEBUG
    {
	printf("Time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    INFO("Testing preprocessing 1 ... finished");    
}


//TEST_CASE("Preprocessing test 2", "[Sequential Arrangement Preprocessing]")
void preprocessing_test_2(void)
{
    #ifdef SEQ_DEBUG
    clock_t start, finish;
    #endif
    
    INFO("Testing preprocess 2 ...");

    #ifdef SEQ_DEBUG
    start = clock();
    #endif

    SolverConfiguration solver_configuration;
    solver_configuration.plate_bounding_box = BoundingBox({0,0}, {SEQ_PRUSA_MK3S_X_SIZE / SEQ_SLICER_SCALE_FACTOR, SEQ_PRUSA_MK3S_Y_SIZE / SEQ_SLICER_SCALE_FACTOR});

    vector<Polygon> polygons;
    vector<Polygon> unreachable_polygons;
    
    for (unsigned int i = 0; i < 8 /*PRUSA_PART_POLYGONS.size()*/; ++i)
    {
	Polygon scale_down_polygon;
	scaleDown_PolygonForSequentialSolver(PRUSA_PART_POLYGONS[i], scale_down_polygon);
	Slic3r::Biz::Algorithms::Polygon::make_counter_clockwise(scale_down_polygon);
	polygons.push_back(scale_down_polygon);
	unreachable_polygons.push_back(scale_down_polygon);
    }
    
    vector<int> remaining_polygons;
    vector<int> polygon_index_map;
    vector<int> decided_polygons;

    for (unsigned int index = 0; index < polygons.size(); ++index)
    {
	polygon_index_map.push_back(index);
    }
    
    vector<Rational> poly_positions_X;
    vector<Rational> poly_positions_Y;
    vector<Rational> times_T;    
    
    do
    {
	decided_polygons.clear();
	remaining_polygons.clear();
	
	bool optimized = optimize_SubglobalSequentialPolygonNonoverlappingBinaryCentered(solver_configuration,
											 poly_positions_X,
											 poly_positions_Y,
											 times_T,
											 polygons,
											 unreachable_polygons,
											 polygon_index_map,
											 decided_polygons,
											 remaining_polygons);

	#ifdef SEQ_DEBUG
	{
	    printf("----> Optimization finished <----\n");
	}
	#endif
	REQUIRE(optimized);	
	
	if (optimized)
	{
	    #ifdef SEQ_DEBUG
	    {
		printf("Polygon positions:\n");
		for (unsigned int i = 0; i < decided_polygons.size(); ++i)
		{
		    printf("  [%d] %.3f, %.3f (%.3f)\n", decided_polygons[i], poly_positions_X[decided_polygons[i]].as_double(), poly_positions_Y[decided_polygons[i]].as_double(), times_T[decided_polygons[i]].as_double());
		}
		printf("Remaining polygons: %ld\n", remaining_polygons.size());
		for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
		{
		    printf("  %d\n", remaining_polygons[i]);
		}
	    }
	    #endif
	
	    Biz::Algorithms::SVG::SVG preview_svg("preprocess_test_2.svg");

	    if (!unreachable_polygons.empty())
	    {
		for (unsigned int i = 0; i < decided_polygons.size(); ++i)
		{
		    #ifdef SEQ_DEBUG
		    {
			printf("----> %.3f,%.3f\n", poly_positions_X[decided_polygons[i]].as_double(), poly_positions_Y[decided_polygons[i]].as_double());		    
			for (unsigned int k = 0; k < polygons[decided_polygons[i]].points.size(); ++k)
			{
			    printf("    xy: %d, %d\n", polygons[decided_polygons[i]].points[k].x(), polygons[decided_polygons[i]].points[k].y());
			}
		    }
		    #endif

		    #ifdef SEQ_DEBUG
		    {
			for (unsigned int k = 0; k < unreachable_polygons[decided_polygons[i]].points.size(); ++k)
			{
			    printf("    Pxy: %d, %d\n", unreachable_polygons[decided_polygons[i]].points[k].x(), unreachable_polygons[decided_polygons[i]].points[k].y());
			}
		    }
		    #endif
			
		    Polygon display_unreachable_polygon = scale_UP(unreachable_polygons[decided_polygons[i]],
								   poly_positions_X[decided_polygons[i]].as_double(),
								   poly_positions_Y[decided_polygons[i]].as_double());
		    preview_svg.draw(display_unreachable_polygon, "lightgrey");   
		}
	    }	    

	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		Polygon display_polygon = scale_UP(polygons[decided_polygons[i]],
						   poly_positions_X[decided_polygons[i]].as_double(),
						   poly_positions_Y[decided_polygons[i]].as_double());
		
		string color;
		
		switch(i)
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
		case 9:
		{
		    color = "olive";
		    break;
		}
		case 10:
		{
		    color = "aqua";
		    break;
		}
		case 11:
		{
		    color = "violet";
		    break;
		}			    	    	    
		default:
		{
		    break;
		}
		}
		
		preview_svg.draw(display_polygon, color);
	    }
	    
	    preview_svg.Close();
	}
	else
	{
	    #ifdef SEQ_DEBUG
	    {
		printf("Polygon optimization FAILED.\n");
	    }
	    #endif
	}
	#ifdef SEQ_DEBUG
	finish = clock();
	#endif

        #ifdef SEQ_DEBUG
	{
	    printf("Intermediate time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
	}
	#endif
	
	vector<Polygon> next_polygons;
	vector<Polygon> next_unreachable_polygons;

	#ifdef SEQ_DEBUG
	{
	    for (unsigned int i = 0; i < polygon_index_map.size(); ++i)
	    {
		printf("  %d\n", polygon_index_map[i]);
	    }
	}
	#endif
	for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
	{
	    next_polygons.push_back(polygons[remaining_polygons[i]]);	    	    
	    next_unreachable_polygons.push_back(unreachable_polygons[remaining_polygons[i]]);
	}
		
	polygons.clear();
	unreachable_polygons.clear();
	polygon_index_map.clear();	
	
	polygons = next_polygons;
	unreachable_polygons = next_unreachable_polygons;

	for (unsigned int index = 0; index < polygons.size(); ++index)
	{
	    polygon_index_map.push_back(index);
	}
    }
    while (!remaining_polygons.empty());

    #ifdef SEQ_DEBUG
    finish = clock();
    #endif

    #ifdef SEQ_DEBUG
    {
	printf("Time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    INFO("Testing preprocess 2 ... finished");    
}    


TEST_CASE("Preprocessing test 3", "[Sequential Arrangement Preprocessing]")
{
    #ifdef SEQ_DEBUG
    clock_t start, finish;
    #endif

    SolverConfiguration solver_configuration;
    solver_configuration.plate_bounding_box = BoundingBox({0,0}, {SEQ_PRUSA_MK3S_X_SIZE / SEQ_SLICER_SCALE_FACTOR, SEQ_PRUSA_MK3S_Y_SIZE / SEQ_SLICER_SCALE_FACTOR});
    
    INFO("Testing preprocessing 3 ...");

    #ifdef SEQ_DEBUG
    start = clock();
    #endif

    std::vector<Slic3r::Polygon> nozzle_unreachable_polygons;
    std::vector<Slic3r::Polygon> extruder_unreachable_polygons;
    std::vector<Slic3r::Polygon> hose_unreachable_polygons;
    std::vector<Slic3r::Polygon> gantry_unreachable_polygons;            

    for (unsigned int p = 0; p < PRUSA_PART_POLYGONS.size(); ++p)
    {
	{
	    nozzle_unreachable_polygons.clear();
	    
	    extend_PolygonConvexUnreachableZone(solver_configuration,
						PRUSA_PART_POLYGONS[p],
						SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK3S,
						nozzle_unreachable_polygons);
	    REQUIRE(nozzle_unreachable_polygons.size() > 0);
	    
	    Biz::Algorithms::SVG::SVG preview_svg("preprocess_test_3.svg");

	    for (unsigned int j = 0; j < SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK3S.size(); ++j)
	    {
		preview_svg.draw(SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK3S[j], "lightgrey");
	    }
	    
	    if (!nozzle_unreachable_polygons.empty())
	    {
		for (unsigned int j = 0; j < nozzle_unreachable_polygons.size(); ++j)
		{
		    preview_svg.draw(nozzle_unreachable_polygons[j], "lightgrey");		    
		}		
	    }
	    preview_svg.draw(PRUSA_PART_POLYGONS[p], "blue");
	
	    preview_svg.Close();
	}

	{
	    nozzle_unreachable_polygons.clear();
	    
	    extend_PolygonBoxUnreachableZone(solver_configuration,
					    PRUSA_PART_POLYGONS[p],
					    SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK3S,
					    nozzle_unreachable_polygons);
	    REQUIRE(nozzle_unreachable_polygons.size() > 0);	    
	    
	    Biz::Algorithms::SVG::SVG preview_svg("preprocess_test_3.svg");	    

	    for (unsigned int j = 0; j < SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK3S.size(); ++j)
	    {
		preview_svg.draw(SEQ_UNREACHABLE_POLYGON_NOZZLE_LEVEL_MK3S[j], "lightgrey");
	    }
	
	    if (!nozzle_unreachable_polygons.empty())
	    {
		for (unsigned int j = 0; j < nozzle_unreachable_polygons.size(); ++j)
		{
		    preview_svg.draw(nozzle_unreachable_polygons[j], "lightgrey");		    
		}		
	    }
	    preview_svg.draw(PRUSA_PART_POLYGONS[p], "red");
	
	    preview_svg.Close();
	}

	{
	    extruder_unreachable_polygons.clear();
	    
	    extend_PolygonConvexUnreachableZone(solver_configuration,
					       PRUSA_PART_POLYGONS[p],
					       SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK3S,
					       extruder_unreachable_polygons);
	    REQUIRE(extruder_unreachable_polygons.size() > 0);
	    
	    Biz::Algorithms::SVG::SVG preview_svg("preprocess_test_3.svg");

	    for (unsigned int j = 0; j < SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK3S.size(); ++j)
	    {
		preview_svg.draw(SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK3S[j], "lightgrey");
	    }
	    
	    if (!extruder_unreachable_polygons.empty())
	    {
		for (unsigned int j = 0; j < extruder_unreachable_polygons.size(); ++j)
		{
		    preview_svg.draw(extruder_unreachable_polygons[j], "lightgrey");		    
		}		
	    }
	    preview_svg.draw(PRUSA_PART_POLYGONS[p], "green");
	
	    preview_svg.Close();
	}

	{
	    extruder_unreachable_polygons.clear();
	    
	    extend_PolygonBoxUnreachableZone(solver_configuration,
					    PRUSA_PART_POLYGONS[p],
					    SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK3S,
					    extruder_unreachable_polygons);
	    REQUIRE(extruder_unreachable_polygons.size() > 0);	    
	    
	    Biz::Algorithms::SVG::SVG preview_svg("preprocess_test_3.svg");	    

	    for (unsigned int j = 0; j < SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK3S.size(); ++j)
	    {
		preview_svg.draw(SEQ_UNREACHABLE_POLYGON_EXTRUDER_LEVEL_MK3S[j], "lightgrey");
	    }
	
	    if (!extruder_unreachable_polygons.empty())
	    {
		for (unsigned int j = 0; j < extruder_unreachable_polygons.size(); ++j)
		{
		    preview_svg.draw(extruder_unreachable_polygons[j], "lightgrey");		    
		}		
	    }
	    preview_svg.draw(PRUSA_PART_POLYGONS[p], "magenta");
	
	    preview_svg.Close();
	}

	{
	    hose_unreachable_polygons.clear();
	    
	    extend_PolygonConvexUnreachableZone(solver_configuration,
					       PRUSA_PART_POLYGONS[p],
					       SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK3S,
					       hose_unreachable_polygons);
	    REQUIRE(hose_unreachable_polygons.size() > 0);
		    
	    Biz::Algorithms::SVG::SVG preview_svg("preprocess_test_3.svg");

	    for (unsigned int j = 0; j < SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK3S.size(); ++j)
	    {
		preview_svg.draw(SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK3S[j], "lightgrey");
	    }
	    
	    if (!hose_unreachable_polygons.empty())
	    {
		for (unsigned int j = 0; j < hose_unreachable_polygons.size(); ++j)
		{
		    preview_svg.draw(hose_unreachable_polygons[j], "lightgrey");		    
		}		
	    }
	    preview_svg.draw(PRUSA_PART_POLYGONS[p], "yellow");
	
	    preview_svg.Close();
	}

	{
	    hose_unreachable_polygons.clear();
	    
	    extend_PolygonBoxUnreachableZone(solver_configuration,
					    PRUSA_PART_POLYGONS[p],
					    SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK3S,
					    hose_unreachable_polygons);
	    REQUIRE(hose_unreachable_polygons.size() > 0);
	    
	    Biz::Algorithms::SVG::SVG preview_svg("preprocess_test_3.svg");	    

	    for (unsigned int j = 0; j < SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK3S.size(); ++j)
	    {
		preview_svg.draw(SEQ_UNREACHABLE_POLYGON_HOSE_LEVEL_MK3S[j], "lightgrey");
	    }
	
	    if (!hose_unreachable_polygons.empty())
	    {
		for (unsigned int j = 0; j < hose_unreachable_polygons.size(); ++j)
		{
		    preview_svg.draw(hose_unreachable_polygons[j], "lightgrey");		    
		}		
	    }
	    preview_svg.draw(PRUSA_PART_POLYGONS[p], "orange");
	
	    preview_svg.Close();
	}

	{
	    gantry_unreachable_polygons.clear();
	    
	    extend_PolygonConvexUnreachableZone(solver_configuration,
					       PRUSA_PART_POLYGONS[p],
					       SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK3S,
					       gantry_unreachable_polygons);
	    REQUIRE(gantry_unreachable_polygons.size() > 0);
	    
	    Biz::Algorithms::SVG::SVG preview_svg("preprocess_test_3.svg");

	    for (unsigned int j = 0; j < SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK3S.size(); ++j)
	    {
		preview_svg.draw(SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK3S[j], "lightgrey");
	    }
	    
	    if (!gantry_unreachable_polygons.empty())
	    {
		for (unsigned int j = 0; j < gantry_unreachable_polygons.size(); ++j)
		{
		    preview_svg.draw(gantry_unreachable_polygons[j], "lightgrey");		    
		}		
	    }
	    preview_svg.draw(PRUSA_PART_POLYGONS[p], "grey");
	
	    preview_svg.Close();
	}

	{
	    gantry_unreachable_polygons.clear();
	    
	    extend_PolygonBoxUnreachableZone(solver_configuration,
					    PRUSA_PART_POLYGONS[p],
					    SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK3S,
					    gantry_unreachable_polygons);
	    REQUIRE(gantry_unreachable_polygons.size() > 0);	    
	    
	    Biz::Algorithms::SVG::SVG preview_svg("preprocess_test_3.svg");	    

	    for (unsigned int j = 0; j < SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK3S.size(); ++j)
	    {
		preview_svg.draw(SEQ_UNREACHABLE_POLYGON_GANTRY_LEVEL_MK3S[j], "lightgrey");
	    }
	
	    if (!gantry_unreachable_polygons.empty())
	    {
		for (unsigned int j = 0; j < gantry_unreachable_polygons.size(); ++j)
		{
		    preview_svg.draw(gantry_unreachable_polygons[j], "lightgrey");		    
		}		
	    }
	    preview_svg.draw(PRUSA_PART_POLYGONS[p], "black");
	
	    preview_svg.Close();
	}			
    }    
    #ifdef SEQ_DEBUG
    finish = clock();
    #endif

    #ifdef SEQ_DEBUG
    {
	printf("Time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    INFO("Testing preprocess 3 ... finished");
}


//TEST_CASE("Preprocessing test 4", "[Sequential Arrangement Preprocessing]")
void preprocessing_test_4(void)
{
    #ifdef SEQ_DEBUG
    clock_t start, finish;
    #endif
    
    INFO("Testing preprocess 4 ...");

    #ifdef SEQ_DEBUG
    start = clock();
    #endif

    SolverConfiguration solver_configuration;
    solver_configuration.plate_bounding_box = BoundingBox({0,0}, {SEQ_PRUSA_MK3S_X_SIZE / SEQ_SLICER_SCALE_FACTOR, SEQ_PRUSA_MK3S_Y_SIZE / SEQ_SLICER_SCALE_FACTOR});    

    std::vector<Slic3r::Polygon> polygons;
    std::vector<std::vector<Slic3r::Polygon> > unreachable_polygons;
    
    for (int i = 0; i < 12; ++i)
    {
	Polygon scale_down_polygon;
	scaleDown_PolygonForSequentialSolver(PRUSA_PART_POLYGONS[i], scale_down_polygon);
	polygons.push_back(scale_down_polygon);

	std::vector<Slic3r::Polygon> convex_level_polygons;
	convex_level_polygons.push_back(PRUSA_PART_POLYGONS[i]);
	convex_level_polygons.push_back(PRUSA_PART_POLYGONS[i]);	
	std::vector<Slic3r::Polygon> box_level_polygons;
	box_level_polygons.push_back(PRUSA_PART_POLYGONS[i]);
	box_level_polygons.push_back(PRUSA_PART_POLYGONS[i]);		
	
	std::vector<Slic3r::Polygon> scale_down_unreachable_polygons;
	prepare_UnreachableZonePolygons(solver_configuration,
				       convex_level_polygons,
				       box_level_polygons,
				       SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK3S,
				       SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK3S,
				       scale_down_unreachable_polygons);
	unreachable_polygons.push_back(scale_down_unreachable_polygons);
    }
    
    vector<int> remaining_polygons;
    vector<int> polygon_index_map;
    vector<int> decided_polygons;

    for (unsigned int index = 0; index < polygons.size(); ++index)
    {
	polygon_index_map.push_back(index);
    }
    
    vector<Rational> poly_positions_X;
    vector<Rational> poly_positions_Y;
    vector<Rational> times_T;    
    
    do
    {
	decided_polygons.clear();
	remaining_polygons.clear();
	
	bool optimized = optimize_SubglobalSequentialPolygonNonoverlappingBinaryCentered(solver_configuration,
											 poly_positions_X,
											 poly_positions_Y,
											 times_T,
											 polygons,
											 unreachable_polygons,
											 polygon_index_map,
											 decided_polygons,
											 remaining_polygons);

	#ifdef SEQ_DEBUG
	{
	    printf("----> Optimization finished <----\n");
	}
	#endif
	REQUIRE(optimized);
	
	if (optimized)
	{
            #ifdef SEQ_DEBUG
	    {
		printf("Polygon positions:\n");
		for (unsigned int i = 0; i < decided_polygons.size(); ++i)
		{
		    printf("  [%d] %.3f, %.3f (%.3f)\n", decided_polygons[i], poly_positions_X[decided_polygons[i]].as_double(), poly_positions_Y[decided_polygons[i]].as_double(), times_T[decided_polygons[i]].as_double());
		}
		printf("Remaining polygons: %ld\n", remaining_polygons.size());
		for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
		{
		    printf("  %d\n", remaining_polygons[i]);
		}
	    }
	    #endif
	
	    Biz::Algorithms::SVG::SVG preview_svg("preprocess_test_4.svg");

	    if (!unreachable_polygons.empty())
	    {
		for (unsigned int i = 0; i < decided_polygons.size(); ++i)
		{
		    #ifdef SEQ_DEBUG
		    {	
			printf("----> %.3f,%.3f\n", poly_positions_X[decided_polygons[i]].as_double(), poly_positions_Y[decided_polygons[i]].as_double());		    
			for (unsigned int k = 0; k < polygons[decided_polygons[i]].points.size(); ++k)
			{
			    printf("    xy: %d, %d\n", polygons[decided_polygons[i]].points[k].x(), polygons[decided_polygons[i]].points[k].y());
			}
		    }
		    #endif
		    
		    for (unsigned int j = 0; j < unreachable_polygons[decided_polygons[i]].size(); ++j)
		    {
			#ifdef SEQ_DEBUG
			{
			    for (unsigned int k = 0; k < unreachable_polygons[decided_polygons[i]][j].points.size(); ++k)
			    {
				printf("    Pxy: %d, %d\n", unreachable_polygons[decided_polygons[i]][j].points[k].x(), unreachable_polygons[decided_polygons[i]][j].points[k].y());
			    }
			}
			#endif
			
			Polygon display_unreachable_polygon = scale_UP(unreachable_polygons[decided_polygons[i]][j],
								       poly_positions_X[decided_polygons[i]].as_double(),
								       poly_positions_Y[decided_polygons[i]].as_double());
			preview_svg.draw(display_unreachable_polygon, "lightgrey");   			    			    
		    }
		}
	    }	    

	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		Polygon display_polygon = scale_UP(polygons[decided_polygons[i]],
						   poly_positions_X[decided_polygons[i]].as_double(),
						   poly_positions_Y[decided_polygons[i]].as_double());
		string color;
		
		switch(i)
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
		case 9:
		{
		    color = "olive";
		    break;
		}
		case 10:
		{
		    color = "aqua";
		    break;
		}
		case 11:
		{
		    color = "violet";
		    break;
		}			    	    	    
		default:
		{
		    break;
		}
		}
		
		preview_svg.draw(display_polygon, color);
	    }
	    preview_svg.Close();
	}
	else
	{
	    #ifdef SEQ_DEBUG
	    {
		printf("Polygon optimization FAILED.\n");
	    }
	    #endif	    
	}
        #ifdef SEQ_DEBUG
	finish = clock();
	#endif

	#ifdef SEQ_DEBUG
	{
	    printf("Intermediate time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
	}
	#endif
	
	vector<Polygon> next_polygons;
	vector<vector<Polygon> > next_unreachable_polygons;

	#ifdef SEQ_DEBUG
	{
	    for (unsigned int i = 0; i < polygon_index_map.size(); ++i)
	    {
		printf("  %d\n", polygon_index_map[i]);
	    }
	}
	#endif
	for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
	{
	    next_polygons.push_back(polygons[remaining_polygons[i]]);	    	    
	    next_unreachable_polygons.push_back(unreachable_polygons[remaining_polygons[i]]);
	}
		
	polygons.clear();
	unreachable_polygons.clear();
	polygon_index_map.clear();	
	
	polygons = next_polygons;
	unreachable_polygons = next_unreachable_polygons;

	for (unsigned int index = 0; index < polygons.size(); ++index)
	{
	    polygon_index_map.push_back(index);
	}
    }
    while (!remaining_polygons.empty());

    #ifdef SEQ_DEBUG
    finish = clock();
    #endif

    #ifdef SEQ_DEBUG
    {
	printf("Time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    INFO("Testing preprocess 4 ... finished");
}    


TEST_CASE("Preprocessing test 5", "[Sequential Arrangement Preprocessing]")
{
    #ifdef SEQ_DEBUG
    clock_t start, finish;
    #endif
    
    INFO("Testing preprocess 5 ...");

    #ifdef SEQ_DEBUG
    start = clock();
    #endif

    SolverConfiguration solver_configuration;
    solver_configuration.plate_bounding_box = BoundingBox({0,0}, {SEQ_PRUSA_MK3S_X_SIZE / SEQ_SLICER_SCALE_FACTOR, SEQ_PRUSA_MK3S_Y_SIZE / SEQ_SLICER_SCALE_FACTOR});    

    std::vector<Slic3r::Polygon> polygons;
    std::vector<std::vector<Slic3r::Polygon> > unreachable_polygons;
    
    for (unsigned int i = 0; i < PRUSA_PART_POLYGONS.size(); ++i)
    {
	Polygon simplified_polygon, scale_down_polygon;
	
	decimate_PolygonForSequentialSolver(solver_configuration,
					    PRUSA_PART_POLYGONS[i],
					    simplified_polygon,
					    false);
	REQUIRE(simplified_polygon.size() > 0);
	
	std::vector<Slic3r::Polygon> convex_level_polygons;
	convex_level_polygons.push_back(PRUSA_PART_POLYGONS[i]);
	convex_level_polygons.push_back(PRUSA_PART_POLYGONS[i]);	
	std::vector<Slic3r::Polygon> box_level_polygons;
	box_level_polygons.push_back(PRUSA_PART_POLYGONS[i]);
	box_level_polygons.push_back(PRUSA_PART_POLYGONS[i]);		
	
	std::vector<Slic3r::Polygon> scale_down_unreachable_polygons;
	prepare_UnreachableZonePolygons(solver_configuration,
				       convex_level_polygons,
				       box_level_polygons,
				       SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK3S,
				       SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK3S,
				       scale_down_unreachable_polygons);
	REQUIRE(scale_down_unreachable_polygons.size() > 0);
	unreachable_polygons.push_back(scale_down_unreachable_polygons);
	
	Biz::Algorithms::SVG::SVG preview_svg("preprocess_test_5.svg");

	preview_svg.draw(simplified_polygon, "lightgrey");	
	preview_svg.draw(PRUSA_PART_POLYGONS[i], "blue");	    
	
	preview_svg.Close();
    }

    #ifdef SEQ_DEBUG
    finish = clock();
    #endif

    #ifdef SEQ_DEBUG
    {
	printf("Time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    INFO("Testing preprocess 5 ... finished");
}


//TEST_CASE("Preprocessing test 6", "[Sequential Arrangement Preprocessing]")
void preprocessing_test_6(void)
{
    #ifdef SEQ_DEBUG
    clock_t start, finish;
    #endif
    
    INFO("Testing preprocess 6 ...");

    #ifdef SEQ_DEBUG
    start = clock();
    #endif

    SolverConfiguration solver_configuration;
    solver_configuration.plate_bounding_box = BoundingBox({0,0}, {SEQ_PRUSA_MK3S_X_SIZE / SEQ_SLICER_SCALE_FACTOR, SEQ_PRUSA_MK3S_Y_SIZE / SEQ_SLICER_SCALE_FACTOR});    

    std::vector<Slic3r::Polygon> polygons;
    std::vector<std::vector<Slic3r::Polygon> > unreachable_polygons;
    for (unsigned int i = 0; i < 12 /*PRUSA_PART_POLYGONS.size()*/; ++i)
    {
	Polygon decimated_polygon;
	decimate_PolygonForSequentialSolver(solver_configuration,
					    PRUSA_PART_POLYGONS[i],
					    decimated_polygon,
					    false);		
	
	Polygon scale_down_polygon;
	scaleDown_PolygonForSequentialSolver(decimated_polygon, scale_down_polygon);
	polygons.push_back(scale_down_polygon);

	std::vector<Slic3r::Polygon> convex_level_polygons;
	convex_level_polygons.push_back(PRUSA_PART_POLYGONS[i]);
	convex_level_polygons.push_back(PRUSA_PART_POLYGONS[i]);	
	std::vector<Slic3r::Polygon> box_level_polygons;
	box_level_polygons.push_back(PRUSA_PART_POLYGONS[i]);
	box_level_polygons.push_back(PRUSA_PART_POLYGONS[i]);		
	
	std::vector<Slic3r::Polygon> scale_down_unreachable_polygons;
	prepare_UnreachableZonePolygons(solver_configuration,
				       convex_level_polygons,
				       box_level_polygons,
				       SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK3S,
				       SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK3S,
				       scale_down_unreachable_polygons);
	unreachable_polygons.push_back(scale_down_unreachable_polygons);
    }
    
    vector<int> remaining_polygons;
    vector<int> polygon_index_map;
    vector<int> decided_polygons;

    for (unsigned int index = 0; index < polygons.size(); ++index)
    {
	polygon_index_map.push_back(index);
    }
    
    vector<Rational> poly_positions_X;
    vector<Rational> poly_positions_Y;
    vector<Rational> times_T;    
    
    do
    {
	decided_polygons.clear();
	remaining_polygons.clear();
	
	bool optimized = optimize_SubglobalSequentialPolygonNonoverlappingBinaryCentered(solver_configuration,
											 poly_positions_X,
											 poly_positions_Y,
											 times_T,
											 polygons,
											 unreachable_polygons,
											 polygon_index_map,
											 decided_polygons,
											 remaining_polygons);

	#ifdef SEQ_DEBUG
	{
	    printf("----> Optimization finished <----\n");
	}
	#endif
	REQUIRE(optimized);
	
	if (optimized)
	{
	    #ifdef SEQ_DEBUG
	    {
		printf("Polygon positions:\n");
		for (unsigned int i = 0; i < decided_polygons.size(); ++i)
		{
		    printf("  [%d] %.3f, %.3f (%.3f)\n", decided_polygons[i], poly_positions_X[decided_polygons[i]].as_double(), poly_positions_Y[decided_polygons[i]].as_double(), times_T[decided_polygons[i]].as_double());
		}
		printf("Remaining polygons: %ld\n", remaining_polygons.size());
		for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
		{
		    printf("  %d\n", remaining_polygons[i]);
		}
	    }
	    #endif
	
	    Biz::Algorithms::SVG::SVG preview_svg("preprocess_test_6.svg");

	    if (!unreachable_polygons.empty())
	    {
		for (unsigned int i = 0; i < decided_polygons.size(); ++i)
		{
		    #ifdef SEQ_DEBUG
                    {
			printf("----> %.3f,%.3f\n", poly_positions_X[decided_polygons[i]].as_double(), poly_positions_Y[decided_polygons[i]].as_double());		    
			for (unsigned int k = 0; k < polygons[decided_polygons[i]].points.size(); ++k)
			{
			    printf("    xy: %d, %d\n", polygons[decided_polygons[i]].points[k].x(), polygons[decided_polygons[i]].points[k].y());
			}
		    }
		    #endif		    
		    for (unsigned int j = 0; j < unreachable_polygons[decided_polygons[i]].size(); ++j)
		    {
			#ifdef SEQ_DEBUG
                        {
			    for (unsigned int k = 0; k < unreachable_polygons[decided_polygons[i]][j].points.size(); ++k)
			    {
				printf("    Pxy: %d, %d\n", unreachable_polygons[decided_polygons[i]][j].points[k].x(), unreachable_polygons[decided_polygons[i]][j].points[k].y());
			    }
			}
                        #endif
			Polygon display_unreachable_polygon = scale_UP(unreachable_polygons[decided_polygons[i]][j],
								      poly_positions_X[decided_polygons[i]].as_double(),
								      poly_positions_Y[decided_polygons[i]].as_double());
			preview_svg.draw(display_unreachable_polygon, "lightgrey");   
		    }
		}
	    }	    

	    for (unsigned int i = 0; i < decided_polygons.size(); ++i)
	    {
		Polygon display_polygon = scale_UP(polygons[decided_polygons[i]],
						   poly_positions_X[decided_polygons[i]].as_double(),
						   poly_positions_Y[decided_polygons[i]].as_double());
		
		string color;
		
		switch(i)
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
		case 9:
		{
		    color = "olive";
		    break;
		}
		case 10:
		{
		    color = "aqua";
		    break;
		}
		case 11:
		{
		    color = "violet";
		    break;
		}			    	    	    
		default:
		{
		    break;
		}
		}
		
		preview_svg.draw(display_polygon, color);
	    }
	    
	    preview_svg.Close();
	}
	else
	{
	    #ifdef SEQ_DEBUG
	    {
		printf("Polygon optimization FAILED.\n");
	    }
	    #endif
	}
	#ifdef SEQ_DEBUG
	finish = clock();
	#endif
	
	#ifdef SEQ_DEBUG
	{
	    printf("Intermediate time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
	}
	#endif
	
	vector<Polygon> next_polygons;
	vector<vector<Polygon> > next_unreachable_polygons;

	#ifdef SEQ_DEBUG
	{
	    for (unsigned int i = 0; i < polygon_index_map.size(); ++i)
	    {
		printf("  %d\n", polygon_index_map[i]);
	    }
	}
	#endif
	for (unsigned int i = 0; i < remaining_polygons.size(); ++i)
	{
	    next_polygons.push_back(polygons[remaining_polygons[i]]);	    	    
	    next_unreachable_polygons.push_back(unreachable_polygons[remaining_polygons[i]]);
	}
		
	polygons.clear();
	unreachable_polygons.clear();
	polygon_index_map.clear();	
	
	polygons = next_polygons;
	unreachable_polygons = next_unreachable_polygons;

	for (unsigned int index = 0; index < polygons.size(); ++index)
	{
	    polygon_index_map.push_back(index);
	}
    }
    while (!remaining_polygons.empty());

    #ifdef SEQ_DEBUG
    finish = clock();
    #endif

    #ifdef SEQ_DEBUG
    {
	printf("Time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    INFO("Testing preprocess 6 ... finished");    
}    


TEST_CASE(
    "Decimation terminates when the growth center lies on a kept edge",
    "[Sequential Arrangement Preprocessing]"
)
{
    // A shallow vertex 0.1 mm off the diagonal from (0, 0) to (100, 100) mm: the decimation drops
    // it and keeps the diagonal, on which the center of the bounding box (50, 50) lies, so growing
    // about the center never covers the vertex. The decimation must still end with a polygon that
    // contains the original one.
    const coord_t mm = 1000000;
    const Slic3r::Polygon polygon{
        Point(0, 0),
        Point(60 * mm, 0),
        Point(100 * mm, 25 * mm),
        Point(100 * mm, 100 * mm),
        Point(50 * mm, 50 * mm + mm / 10)
    };
    SolverConfiguration solver_configuration;

    for (const bool extra_safety : {false, true}) {
        INFO("extra safety " << extra_safety);
        Slic3r::Polygon decimated_polygon;
        decimate_PolygonForSequentialSolver(
            solver_configuration,
            polygon,
            decimated_polygon,
            extra_safety
        );
        REQUIRE(decimated_polygon.points.size() >= 3);
        for (const Point& point : polygon.points) {
            CHECK(Slic3r::Biz::Algorithms::Polygon::contains(decimated_polygon, point));
        }
    }
}


TEST_CASE("Decimation growth stops at its bounds", "[Sequential Arrangement Preprocessing]")
{
    const coord_t mm             = 1000000;
    const coord_t max_coordinate = SEQ_POLYGON_DECIMATION_MAX_COORDINATE;
    const coord_t extension      = SEQ_POLYGON_DECIMATION_MAX_EXTENSION;
    // The bounding box of an original polygon that leaves only the bound of the coordinates.
    const BoundingBox
        everywhere(Point(-max_coordinate, -max_coordinate), Point(max_coordinate, max_coordinate));

    // A square about the origin grows about the origin without a shift.
    const auto square = [](const coord_t half)
    {
        return Slic3r::
            Polygon{Point(-half, -half), Point(half, -half), Point(half, half), Point(-half, half)};
    };

    SECTION("The guard")
    {
        const Slic3r::Polygon small{Point(0, 0), Point(10 * mm, 0), Point(10 * mm, 10 * mm)};
        CHECK(can_grow_PolygonForContainedness(5 * mm, 5 * mm, get_extents(small), small));

        // The bound of the coordinates.
        CHECK(can_grow_PolygonForContainedness(
            0,
            0,
            everywhere,
            square(coord_t(max_coordinate / 1.006))
        ));
        CHECK_FALSE(can_grow_PolygonForContainedness(
            0,
            0,
            everywhere,
            square(coord_t(max_coordinate / 1.004))
        ));
        // The shift toward the center counts too.
        CHECK_FALSE(can_grow_PolygonForContainedness(
            -max_coordinate / 2,
            0,
            everywhere,
            square(coord_t(max_coordinate / 1.5))
        ));

        // The bound relative to the original polygon, a square with a half side of 50 mm: at least
        // 10 mm.
        const BoundingBox original_box = get_extents(square(50 * mm));
        REQUIRE(calc_PolygonDecimationMaxExtension(original_box) == extension);
        CHECK(can_grow_PolygonForContainedness(0, 0, original_box, square(50 * mm)));
        CHECK(can_grow_PolygonForContainedness(
            0,
            0,
            original_box,
            square(coord_t((50 * mm + extension) / 1.006))
        ));
        CHECK_FALSE(can_grow_PolygonForContainedness(
            0,
            0,
            original_box,
            square(coord_t((50 * mm + extension) / 1.004))
        ));
        // A square with a half side of 150 mm: 10 % of its side, 30 mm.
        const BoundingBox large_box = get_extents(square(150 * mm));
        REQUIRE(calc_PolygonDecimationMaxExtension(large_box) == 30 * mm);
        CHECK(can_grow_PolygonForContainedness(0, 0, large_box, square(coord_t(180 * mm / 1.006))));
        CHECK_FALSE(
            can_grow_PolygonForContainedness(0, 0, large_box, square(coord_t(180 * mm / 1.004)))
        );
    }

    // The vertices that the decimation keeps of the hull with a vertex at (50, 50.1) mm: the growth
    // about the center (50, 50) never covers that vertex.
    const Slic3r::Polygon
        kept{Point(0, 0), Point(60 * mm, 0), Point(100 * mm, 25 * mm), Point(100 * mm, 100 * mm)};
    const Point dropped(50 * mm, 50 * mm + mm / 10);
    const BoundingBox kept_box = get_extents(kept);

    SECTION("The growth of a kept diagonal through the center stops beyond the original polygon")
    {
        // It stops when it would go further than the extension beyond the bounding box of the
        // original polygon, within a few dozen steps (the box of 100 mm grows by 10 mm a side
        // after about 37 steps).
        Slic3r::Polygon polygon = kept;
        int growths = 0;
        while (can_grow_PolygonForContainedness(50 * mm, 50 * mm, kept_box, polygon)) {
            REQUIRE(growths < SEQ_POLYGON_DECIMATION_MAX_GROWTHS);
            grow_PolygonForContainedness(50 * mm, 50 * mm, polygon);
            ++growths;
            const BoundingBox box = get_extents(polygon);
            REQUIRE(box.min.x() >= kept_box.min.x() - extension);
            REQUIRE(box.min.y() >= kept_box.min.y() - extension);
            REQUIRE(box.max.x() <= kept_box.max.x() + extension);
            REQUIRE(box.max.y() <= kept_box.max.y() + extension);
            REQUIRE_FALSE(Slic3r::Biz::Algorithms::Polygon::contains(polygon, dropped));
        }
        CHECK(growths > 0);
        CHECK(growths <= 40);
        std::printf("Growths of the kept diagonal within the extension: %d\n", growths);
    }

    SECTION("The growth of a kept diagonal through the center stops at the coordinate bound")
    {
        // The backstop, without the bound relative to the original polygon: it stops close to the
        // bound of the coordinates, before the step limit, and no step leaves the bound.
        Slic3r::Polygon polygon = kept;
        int growths             = 0;
        while (can_grow_PolygonForContainedness(50 * mm, 50 * mm, everywhere, polygon)) {
            REQUIRE(growths < SEQ_POLYGON_DECIMATION_MAX_GROWTHS);
            grow_PolygonForContainedness(50 * mm, 50 * mm, polygon);
            ++growths;
            for (const Point& point : polygon.points) {
                REQUIRE(std::abs(point.x()) <= max_coordinate);
                REQUIRE(std::abs(point.y()) <= max_coordinate);
            }
            REQUIRE_FALSE(Slic3r::Biz::Algorithms::Polygon::contains(polygon, dropped));
        }
        CHECK(growths < SEQ_POLYGON_DECIMATION_MAX_GROWTHS);
        coord_t largest = 0;
        for (const Point& point : polygon.points) {
            largest =
                std::max({largest, coord_t(std::abs(point.x())), coord_t(std::abs(point.y()))});
        }
        CHECK(
            largest * SEQ_POLYGON_DECIMATION_GROW_FACTOR * SEQ_POLYGON_DECIMATION_GROW_FACTOR
            > max_coordinate
        );
    }

    SECTION("The decimation of the hull stays within the extension")
    {
        const Slic3r::Polygon polygon{
            Point(0, 0),
            Point(60 * mm, 0),
            Point(100 * mm, 25 * mm),
            Point(100 * mm, 100 * mm),
            dropped
        };
        SolverConfiguration solver_configuration;
        for (const bool extra_safety : {false, true}) {
            INFO("extra safety " << extra_safety);
            Slic3r::Polygon decimated_polygon;
            decimate_PolygonForSequentialSolver(
                solver_configuration,
                polygon,
                decimated_polygon,
                extra_safety
            );
            const BoundingBox box         = get_extents(decimated_polygon);
            const BoundingBox polygon_box = get_extents(polygon);
            const coord_t margin          = extension + 2 * SEQ_SLICER_SCALE_FACTOR;
            CHECK(box.min.x() >= polygon_box.min.x() - margin);
            CHECK(box.min.y() >= polygon_box.min.y() - margin);
            CHECK(box.max.x() <= polygon_box.max.x() + margin);
            CHECK(box.max.y() <= polygon_box.max.y() + margin);
        }
    }

    SECTION("A polygon beyond the coordinate bound is not grown")
    {
        const Slic3r::Polygon polygon{
            Point(0, 0),
            Point(1500 * mm, 0),
            Point(1500 * mm, 10 * mm),
            Point(750 * mm, 20 * mm),
            Point(0, 10 * mm)
        };
        SolverConfiguration solver_configuration;
        for (const bool extra_safety : {false, true}) {
            Slic3r::Polygon decimated_polygon;
            decimate_PolygonForSequentialSolver(
                solver_configuration,
                polygon,
                decimated_polygon,
                extra_safety
            );
            Slic3r::Polygon hull = Slic3r::Biz::Algorithms::Geometry::convex_hull(polygon.points);
            Slic3r::Biz::Algorithms::Polygon::make_counter_clockwise(hull);
            CHECK(decimated_polygon.points == hull.points);
        }
    }

    SECTION("The range of the unreachable zones")
    {
        const std::vector<Slic3r::Polygon> gantry{square(400 * mm)};
        CHECK(check_PolygonUnreachableZoneRange(square(600 * mm), gantry));
        CHECK_FALSE(check_PolygonUnreachableZoneRange(square(800 * mm), gantry));
        CHECK(check_PolygonUnreachableZoneRange(square(800 * mm), {}));
        // The ceiling is the range test of the bundled Clipper, 65536 * 16383.
        REQUIRE(SEQ_CLIPPER_MAX_COORDINATE == 1073676288);
        const coord_t gantry_half = 400 * mm;
        CHECK(check_PolygonUnreachableZoneRange(
            square(coord_t(SEQ_CLIPPER_MAX_COORDINATE - gantry_half)),
            gantry
        ));
        CHECK_FALSE(check_PolygonUnreachableZoneRange(
            square(coord_t(SEQ_CLIPPER_MAX_COORDINATE - gantry_half + 1)),
            gantry
        ));
    }

    SECTION("Extra safety falls back to the rectangle when a vertex stays on the boundary")
    {
        // Without the vertex at (50, 50.1) mm, the first growth contains the hull, but the vertices
        // (0, 0) and (100, 100) stay on the diagonal through the center, so the truncated polygon
        // never contains them strictly.
        const Slic3r::Polygon polygon{
            Point(0, 0),
            Point(60 * mm, 0),
            Point(100 * mm, 25 * mm),
            Point(100 * mm, 100 * mm)
        };
        SolverConfiguration solver_configuration;

        Slic3r::Polygon first_polygon;
        decimate_PolygonForSequentialSolver(solver_configuration, polygon, first_polygon, false);
        for (const Point& point : polygon.points) {
            REQUIRE(Slic3r::Biz::Algorithms::Polygon::contains(first_polygon, point));
        }

        Slic3r::Polygon decimated_polygon;
        decimate_PolygonForSequentialSolver(solver_configuration, polygon, decimated_polygon, true);

        const BoundingBox first_box = get_extents(first_polygon);
        const coord_t margin        = 2 * SEQ_SLICER_SCALE_FACTOR;
        const Slic3r::Polygon rectangle{
            Point(first_box.min.x() - margin, first_box.min.y() - margin),
            Point(first_box.max.x() + margin, first_box.min.y() - margin),
            Point(first_box.max.x() + margin, first_box.max.y() + margin),
            Point(first_box.min.x() - margin, first_box.max.y() + margin)
        };
        CHECK(decimated_polygon.points == rectangle.points);

        const Slic3r::Polygon truncated_polygon =
            truncate_PolygonAsSeenBySequentialSolver(SEQ_SLICER_SCALE_FACTOR, decimated_polygon);
        for (const Point& point : first_polygon.points) {
            CHECK(Slic3r::Biz::Algorithms::Polygon::contains(truncated_polygon, point, false));
        }
    }
}


// The decimation without the bounds of the growth, stopped where it would overflow; false when it
// does not end (then the bounded decimation falls back).
static bool decimate_PolygonWithoutBounds(
    const Slic3r::Polygon& polygon,
    Slic3r::Polygon& decimated_polygon,
    bool extra_safety,
    int& growths
)
{
    const double tolerance = SolverConfiguration::convert_DecimationPrecision2Tolerance(
        SolverConfiguration().decimation_precision
    );
    decimated_polygon = polygon;
    Slic3r::Biz::Algorithms::Polygon::make_counter_clockwise(decimated_polygon);
    Slic3r::Biz::Algorithms::DouglasPeucker::douglas_peucker(decimated_polygon, tolerance);
    if (decimated_polygon.points.size() < 4) {
        return false;
    }
    const BoundingBox box  = get_extents(polygon);
    const coord_t center_x = (box.min.x() + box.max.x()) / 2;
    const coord_t center_y = (box.min.y() + box.max.y()) / 2;
    const auto grow        = [&]()
    {
        for (const Point& point : decimated_polygon.points) {
            if (std::abs(point.x() * SEQ_POLYGON_DECIMATION_GROW_FACTOR) > 1e9
                || std::abs(point.y() * SEQ_POLYGON_DECIMATION_GROW_FACTOR) > 1e9)
            {
                return false;
            }
        }
        grow_PolygonForContainedness(center_x, center_y, decimated_polygon);
        ++growths;
        return true;
    };
    growths       = 0;
    bool contains = false;
    while (!contains) {
        if (!grow()) {
            return false;
        }
        contains = true;
        for (const Point& point : polygon.points) {
            contains =
                contains && Slic3r::Biz::Algorithms::Polygon::contains(decimated_polygon, point);
        }
    }
    if (extra_safety) {
        const Slic3r::Polygon prefinal_polygon = decimated_polygon;
        while (true) {
            if (!grow()) {
                return false;
            }
            const Slic3r::Polygon truncated_polygon = truncate_PolygonAsSeenBySequentialSolver(
                SEQ_SLICER_SCALE_FACTOR,
                decimated_polygon
            );
            bool trunc_contains = true;
            for (const Point& point : prefinal_polygon.points) {
                trunc_contains = trunc_contains
                    && Slic3r::Biz::Algorithms::Polygon::contains(truncated_polygon, point, false);
            }
            if (trunc_contains) {
                return true;
            }
        }
    }
    return true;
}


TEST_CASE(
    "Decimation of polygons whose growth ends is unchanged by its bounds",
    "[Sequential Arrangement Preprocessing]"
)
{
    // Convex hulls of random points and regular polygons, from 1 to 300 mm, anywhere within 150 mm
    // of the origin: where the growth without bounds ends within the extension, the bounded
    // decimation gives the same polygon; beyond it, the bounded decimation contains the polygon and
    // stays within the extension. Also prints how far the growth without bounds went, relative to
    // the larger side of the polygon, for all, the random and the regular polygons.
    const coord_t mm = 1000000;
    std::mt19937 generator(98);
    std::uniform_real_distribution<double> unit(0., 1.);
    SolverConfiguration solver_configuration;

    double max_extension_mm = 0.;
    int max_growths         = 0;
    int compared            = 0;
    int not_ending          = 0;
    int beyond_1mm          = 0;
    std::vector<double> ratios, random_ratios, regular_ratios;
    int beyond_extension = 0;
    for (int i = 0; i < 4000; ++i) {
        const double width    = 1. + 299. * unit(generator);
        const double height   = 1. + 299. * unit(generator);
        const double offset_x = 300. * unit(generator) - 150.;
        const double offset_y = 300. * unit(generator) - 150.;
        Slic3r::Points points;
        if (i % 2 == 0) {
            const int count = 3 + int(37 * unit(generator));
            for (int j = 0; j < count; ++j) {
                points.emplace_back(
                    coord_t((offset_x + width * (unit(generator) - 0.5)) * mm),
                    coord_t((offset_y + height * (unit(generator) - 0.5)) * mm)
                );
            }
        } else {
            const int count       = 5 + int(124 * unit(generator));
            const double rotation = 2. * M_PI * unit(generator);
            for (int j = 0; j < count; ++j) {
                const double angle = rotation + 2. * M_PI * j / count;
                points.emplace_back(
                    coord_t((offset_x + width / 2. * std::cos(angle)) * mm),
                    coord_t((offset_y + height / 2. * std::sin(angle)) * mm)
                );
            }
        }
        const Slic3r::Polygon polygon = Slic3r::Biz::Algorithms::Geometry::convex_hull(points);
        if (polygon.points.size() < 3) {
            continue;
        }
        const BoundingBox polygon_box = get_extents(polygon);
        for (const bool extra_safety : {false, true}) {
            Slic3r::Polygon reference;
            int growths = 0;
            if (!decimate_PolygonWithoutBounds(polygon, reference, extra_safety, growths)) {
                not_ending += reference.points.size() >= 4;
                continue;
            }
            const BoundingBox box = get_extents(reference);
            const double extension_mm =
                std::max(
                    {polygon_box.min.x() - box.min.x(),
                     polygon_box.min.y() - box.min.y(),
                     box.max.x() - polygon_box.max.x(),
                     box.max.y() - polygon_box.max.y()}
                )
                / double(mm);
            max_extension_mm = std::max(max_extension_mm, extension_mm);
            const double size_mm =
                std::max(
                    polygon_box.max.x() - polygon_box.min.x(),
                    polygon_box.max.y() - polygon_box.min.y()
                )
                / double(mm);
            ratios.push_back(extension_mm / size_mm);
            (i % 2 == 0 ? random_ratios : regular_ratios).push_back(extension_mm / size_mm);
            max_growths = std::max(max_growths, growths);
            beyond_1mm += extension_mm > 1.;

            Slic3r::Polygon decimated_polygon;
            decimate_PolygonForSequentialSolver(
                solver_configuration,
                polygon,
                decimated_polygon,
                extra_safety
            );
            INFO(
                "polygon "
                << i
                << ", extra safety "
                << extra_safety
                << ", extension "
                << extension_mm
                << " mm"
            );
            if (extension_mm * mm <= calc_PolygonDecimationMaxExtension(polygon_box)) {
                CHECK(decimated_polygon.points == reference.points);
                ++compared;
            } else {
                ++beyond_extension;
                // With extra safety, the polygon as the solver truncates it contains the original one.
                const Slic3r::Polygon seen_polygon = extra_safety ?
                    truncate_PolygonAsSeenBySequentialSolver(
                        SEQ_SLICER_SCALE_FACTOR,
                        decimated_polygon
                    ) :
                    decimated_polygon;
                for (const Point& point : polygon.points) {
                    CHECK(Slic3r::Biz::Algorithms::Polygon::contains(seen_polygon, point));
                }
                const BoundingBox decimated_box = get_extents(decimated_polygon);
                const coord_t margin =
                    calc_PolygonDecimationMaxExtension(polygon_box) + 2 * SEQ_SLICER_SCALE_FACTOR;
                CHECK(decimated_box.min.x() >= polygon_box.min.x() - margin);
                CHECK(decimated_box.min.y() >= polygon_box.min.y() - margin);
                CHECK(decimated_box.max.x() <= polygon_box.max.x() + margin);
                CHECK(decimated_box.max.y() <= polygon_box.max.y() + margin);
            }
        }
    }
    std::printf(
        "Decimations compared: %d, beyond the extension: %d, beyond 1 mm: %d, not ending: %d, most growths: %d, largest extension: %.3f mm\n",
        compared,
        beyond_extension,
        beyond_1mm,
        not_ending,
        max_growths,
        max_extension_mm
    );
    CHECK(beyond_extension * 20 < compared);
    for (std::vector<double>* values : {&ratios, &random_ratios, &regular_ratios}) {
        std::sort(values->begin(), values->end());
        const auto at = [&](double q)
        {
            return values->empty() ?
                0. :
                (*values)[std::min(values->size() - 1, size_t(q * values->size()))];
        };
        std::printf(
            "Extension / size: %zu values, median %.4f, 90%% %.4f, 99%% %.4f, 99.9%% %.4f, max %.4f\n",
            values->size(),
            at(0.5),
            at(0.9),
            at(0.99),
            at(0.999),
            values->empty() ? 0. : values->back()
        );
    }
    CHECK(compared > 1000);
}

// A number in [0, 1) from the generator, the same with every standard library (unlike the
// distributions of <random>).
static double draw_Unit(std::mt19937& generator)
{
    return double(generator()) / 4294967296.;
}

// Convex hulls of random points and regular polygons, as in the comparison above.
static std::vector<Slic3r::Polygon> make_RandomHulls(int count)
{
    const coord_t mm = 1000000;
    std::mt19937 generator(98);
    const auto unit = [&generator]() { return draw_Unit(generator); };
    std::vector<Slic3r::Polygon> hulls;
    for (int i = 0; i < count; ++i) {
        const double width    = 1. + 299. * unit();
        const double height   = 1. + 299. * unit();
        const double offset_x = 300. * unit() - 150.;
        const double offset_y = 300. * unit() - 150.;
        Slic3r::Points points;
        if (i % 2 == 0) {
            const int vertices = 3 + int(37 * unit());
            for (int j = 0; j < vertices; ++j) {
                const double x = offset_x + width * (unit() - 0.5);
                const double y = offset_y + height * (unit() - 0.5);
                points.emplace_back(coord_t(x * mm), coord_t(y * mm));
            }
        } else {
            const int vertices    = 5 + int(124 * unit());
            const double rotation = 2. * M_PI * unit();
            for (int j = 0; j < vertices; ++j) {
                const double angle = rotation + 2. * M_PI * j / vertices;
                points.emplace_back(
                    coord_t((offset_x + width / 2. * std::cos(angle)) * mm),
                    coord_t((offset_y + height / 2. * std::sin(angle)) * mm)
                );
            }
        }
        Slic3r::Polygon hull = Slic3r::Biz::Algorithms::Geometry::convex_hull(points);
        if (hull.points.size() >= 3) {
            Slic3r::Biz::Algorithms::Polygon::make_counter_clockwise(hull);
            hulls.push_back(hull);
        }
    }
    return hulls;
}

// Every vertex moved by a pseudo-random offset of up to +-amplitude units in each coordinate, as
// float noise of the input does.
static Slic3r::Polygon
jitter_Polygon(const Slic3r::Polygon& polygon, std::mt19937& generator, coord_t amplitude)
{
    const auto offset = [&]()
    { return coord_t(generator() % uint32_t(2 * amplitude + 1)) - amplitude; };
    Slic3r::Polygon jittered = polygon;
    for (Point& point : jittered.points) {
        const coord_t x = offset();
        const coord_t y = offset();
        point += Point(x, y);
    }
    return jittered;
}

// The largest value of the dot product of the vertices with the unit vector in the given angle.
static double calc_PolygonSupport(const Slic3r::Polygon& polygon, double angle)
{
    double support = -std::numeric_limits<double>::infinity();
    for (const Point& point : polygon.points) {
        support = std::max(support, std::cos(angle) * point.x() + std::sin(angle) * point.y());
    }
    return support;
}

// The largest distance of a vertex of the polygon outside the convex counter-clockwise outer one.
static double calc_PolygonOutside(const Slic3r::Polygon& outer, const Slic3r::Polygon& polygon)
{
    double outside = 0.;
    for (const Point& point : polygon.points) {
        if (Slic3r::Biz::Algorithms::Polygon::contains(outer, point)) {
            continue;
        }
        double distance = std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < outer.points.size(); ++i) {
            const Vec2d a  = outer.points[i].cast<double>();
            const Vec2d b  = outer.points[(i + 1) % outer.points.size()].cast<double>();
            const Vec2d p  = point.cast<double>();
            const double t = std::clamp((p - a).dot(b - a) / (b - a).squaredNorm(), 0., 1.);
            distance       = std::min(distance, (p - a - t * (b - a)).norm());
        }
        outside = std::max(outside, distance);
    }
    return outside;
}

TEST_CASE(
    "The polygon of the check is the envelope, which follows the vertices",
    "[Sequential Arrangement Preprocessing]"
)
{
    // The check of placed objects uses the envelope alone. The envelope contains the hull and
    // moves with its vertices by no more than they move, for every hull, so the polygon of the
    // check does too. It contains the decimated polygon (as of 2.9.7) of the nearly round hulls,
    // whose decimation depends on noise, but not of the hulls whose decimation grows beyond it
    // (thin and irregular ones, ties, fewer than 4 vertices; #766): printed is how far the
    // decimated polygon then reaches beyond the check. Also prints how far the envelope, the
    // decimated polygon and the polygon of the check reach beyond the bounding box of the hull,
    // relative to its larger side.
    const coord_t mm        = 1000000;
    const coord_t amplitude = 100; // 1e-4 mm
    const SolverConfiguration solver_configuration;
    const double tolerance = SolverConfiguration::convert_DecimationPrecision2Tolerance(
        solver_configuration.decimation_precision
    );
    std::mt19937 generator(707);

    int hulls = 0, compared = 0, beyond_envelope = 0, across_noise_outside = 0, round_hulls = 0;
    double max_across_noise_mm = 0., max_margin_change = 0.;
    std::vector<double> envelope_ratios, decimation_ratios, check_ratios, beyond_mm, beyond_ratios;
    for (const Slic3r::Polygon& hull : make_RandomHulls(4000)) {
        ++hulls;
        const BoundingBox hull_box = get_extents(hull);
        const double size          = double(
            std::max(hull_box.max.x() - hull_box.min.x(), hull_box.max.y() - hull_box.min.y())
        );
        const auto extension = [&](const Slic3r::Polygon& polygon)
        {
            const BoundingBox box = get_extents(polygon);
            return double(std::max(
                {hull_box.min.x() - box.min.x(),
                 hull_box.min.y() - box.min.y(),
                 box.max.x() - hull_box.max.x(),
                 box.max.y() - hull_box.max.y()}
            ));
        };

        const Slic3r::Polygon envelope = calc_PolygonSequentialEnvelope(tolerance, hull);
        REQUIRE(envelope.points.size() >= 3);
        REQUIRE(envelope.points.size() <= size_t(SEQ_POLYGON_ENVELOPE_DIRECTIONS));
        for (const Point& point : hull.points) {
            CHECK(Slic3r::Biz::Algorithms::Polygon::contains(envelope, point, false));
        }
        // One growth step of the half diagonal, the margin and the corners between directions.
        CHECK(
            extension(envelope)
            <= 0.005 * 0.75 * size + SEQ_POLYGON_ENVELOPE_MARGIN * tolerance + 0.002 * size + 3.
        );

        Slic3r::Polygon decimated_polygon, check_polygon;
        decimate_PolygonForSequentialSolver(tolerance, hull, decimated_polygon, false);
        prepare_PolygonForSequentialSolver(solver_configuration, hull, check_polygon, false);
        CHECK(check_polygon.points == envelope.points);
        const double beyond_distance = calc_PolygonOutside(check_polygon, decimated_polygon);
        const bool beyond            = beyond_distance > 0.;
        // Nearly round hulls, as of turned parts: the decimation depends on float noise there, and
        // stays within the envelope.
        const double aspect = double(hull_box.max.x() - hull_box.min.x())
            / double(hull_box.max.y() - hull_box.min.y());
        if (hull.points.size() >= 24 && aspect >= 0.8 && aspect <= 1.25) {
            ++round_hulls;
            INFO(
                "nearly round hull of "
                << hull.points.size()
                << " vertices, size "
                << size / mm
                << " mm, aspect "
                << aspect
                << ", decimated beyond the envelope by "
                << beyond_distance / mm
                << " mm, decimation extension "
                << extension(decimated_polygon) / mm
                << " mm"
            );
            CHECK_FALSE(beyond);
        }
        if (beyond) {
            beyond_mm.push_back(beyond_distance / mm);
            beyond_ratios.push_back(beyond_distance / size);
        }
        beyond_envelope += beyond;
        envelope_ratios.push_back(extension(envelope) / size);
        decimation_ratios.push_back(extension(decimated_polygon) / size);
        check_ratios.push_back(extension(check_polygon) / size);

        for (int seed = 0; seed < 4; ++seed) {
            const Slic3r::Polygon polygon =
                seed == 0 ? hull : jitter_Polygon(hull, generator, amplitude);
            const Slic3r::Polygon jittered_envelope =
                calc_PolygonSequentialEnvelope(tolerance, polygon);
            // The support lines move by at most the growth of the largest move of a vertex
            // (amplitude * sqrt(2)), and the center of the bounding box by half a unit more, and by
            // the change of the margin, measured here.
            const double margin_change = std::abs(
                calc_PolygonSequentialEnvelopeMargin(tolerance, polygon)
                - calc_PolygonSequentialEnvelopeMargin(tolerance, hull)
            );
            max_margin_change = std::max(max_margin_change, margin_change);
            for (int k = 0; k < SEQ_POLYGON_ENVELOPE_DIRECTIONS; ++k) {
                const double angle = 2. * M_PI * (k + 0.5) / SEQ_POLYGON_ENVELOPE_DIRECTIONS;
                CHECK(
                    std::abs(
                        calc_PolygonSupport(jittered_envelope, angle)
                        - calc_PolygonSupport(envelope, angle)
                    )
                    <= 1.01 * (1.5 * amplitude + 2.) + 4. + margin_change
                );
            }

            Slic3r::Polygon jittered_decimated, jittered_check;
            decimate_PolygonForSequentialSolver(tolerance, polygon, jittered_decimated, false);
            prepare_PolygonForSequentialSolver(
                solver_configuration,
                polygon,
                jittered_check,
                false
            );
            ++compared;
            CHECK(jittered_check.points == jittered_envelope.points);
            for (const Point& point : polygon.points) {
                CHECK(Slic3r::Biz::Algorithms::Polygon::contains(jittered_check, point, false));
            }
            // The decimated polygon of this noise within the polygon of the check without noise,
            // up to the move of the vertices (where the decimation keeps all of them, the margin
            // is none): for the nearly round hulls. Otherwise the decimated polygon may reach
            // beyond the check, with or without noise.
            const double across = calc_PolygonOutside(check_polygon, jittered_decimated);
            if (across > 1.01 * 1.5 * amplitude + 4.) {
                ++across_noise_outside;
                max_across_noise_mm = std::max(max_across_noise_mm, across / mm);
                CHECK((beyond || calc_PolygonOutside(jittered_envelope, jittered_decimated) > 0.));
            }
        }
    }
    std::printf(
        "Hulls: %d, nearly round: %d, decimated beyond the check (the envelope): %d; decimations under noise: %d, outside the check polygon without noise: %d, by at most %.4f mm\n",
        hulls,
        round_hulls,
        beyond_envelope,
        compared,
        across_noise_outside,
        max_across_noise_mm
    );
    for (std::vector<double>* values : {&beyond_mm, &beyond_ratios}) {
        std::sort(values->begin(), values->end());
        const auto at = [&](double q)
        {
            return values->empty() ?
                0. :
                (*values)[std::min(values->size() - 1, size_t(q * values->size()))];
        };
        std::printf(
            "Decimated beyond the check (the envelope), %s: median %.4f, 90%% %.4f, 99%% %.4f, max %.4f\n",
            values == &beyond_mm ? "mm" : "relative to the size",
            at(0.5),
            at(0.9),
            at(0.99),
            values->empty() ? 0. : values->back()
        );
    }
    for (std::vector<double>* values : {&envelope_ratios, &decimation_ratios, &check_ratios}) {
        std::sort(values->begin(), values->end());
        const auto at = [&](double q)
        { return (*values)[std::min(values->size() - 1, size_t(q * values->size()))]; };
        std::printf(
            "%s extension / size: %zu values, median %.4f, 90%% %.4f, 99%% %.4f, max %.4f\n",
            values == &envelope_ratios ?
                "Envelope" :
                values == &decimation_ratios ?
                "Decimation" :
                "Check polygon",
            values->size(),
            at(0.5),
            at(0.9),
            at(0.99),
            values->back()
        );
    }
    std::printf(
        "Largest change of the margin under noise of %ld units: %.6f mm\n",
        long(amplitude),
        max_margin_change / mm
    );
    // The margin changes continuously: noise of 1e-4 mm moves it by far less than the margin.
    CHECK(max_margin_change < 0.05 * mm);
    CHECK(compared > 10000);
    // 335 of the 4000 hulls (the generator is portable up to the last unit of sin and cos).
    CHECK(round_hulls >= 330);
}

/*----------------------------------------------------------------*/
