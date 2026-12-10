/*================================================================*/
/*
 * Author:  Pavel Surynek, 2023 - 2025
 * Company: Prusa Research
 *
 * File:    seq_test_interface.cpp
 *
 * Tests of the sequential printing interface for Prusa Slic3r
 */
/*================================================================*/

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

#include <algorithm>
#include <sstream>
#include <iostream>
#include <fstream>
#include <vector>
#include <chrono>
#include <cmath>
#include <optional>
#include <set>
#include <random>
#include <string>

#include "seq_slic3r_types.hpp"
#include "Slic3r/Biz/Algorithms/SVG.hpp"

#include <z3++.h>

#include "libseqarrange/seq_interface.hpp"
#include "seq_utilities.hpp"
#include "seq_preprocess.hpp"
#include "seq_sequential.hpp"

#include "seq_test_interface.hpp"


/*----------------------------------------------------------------*/


using namespace Sequential;


/*----------------------------------------------------------------*/

const coord_t SEQ_PRUSA_MK3S_X_SIZE = 250000000;
const coord_t SEQ_PRUSA_MK3S_Y_SIZE = 210000000;    


/*----------------------------------------------------------------*/

const std::string arrange_data_export_text = "OBJECT_ID131\n\
TOTAL_HEIGHT62265434\n\
POLYGON_AT_HEIGHT0\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000000 16000000\n\
POINT-21000000 12000000\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000000 16000000\n\
POINT-21000000 12000000\n\
POLYGON_AT_HEIGHT18000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
POLYGON_AT_HEIGHT26000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
OBJECT_ID66\n\
TOTAL_HEIGHT10000000\n\
POLYGON_AT_HEIGHT0\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000000 16000000\n\
POINT-21000000 12000000\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
POLYGON_AT_HEIGHT18000000\n\
POLYGON_AT_HEIGHT26000000\n\
OBJECT_ID44\n\
TOTAL_HEIGHT10000000\n\
POLYGON_AT_HEIGHT0\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 11999992\n\
POINT17000000 15999992\n\
POINT-17000000 15999992\n\
POINT-21000000 11999992\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 3999992\n\
POINT-21000000 3999992\n\
POLYGON_AT_HEIGHT18000000\n\
POLYGON_AT_HEIGHT26000000\n\
OBJECT_ID88\n\
TOTAL_HEIGHT10000000\n\
POLYGON_AT_HEIGHT0\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000000 16000000\n\
POINT-21000000 12000000\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
POLYGON_AT_HEIGHT18000000\n\
POLYGON_AT_HEIGHT26000000\n\
OBJECT_ID77\n\
TOTAL_HEIGHT10000000\n\
POLYGON_AT_HEIGHT0\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 12000008\n\
POINT17000000 16000008\n\
POINT-17000000 16000008\n\
POINT-21000000 12000008\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
POLYGON_AT_HEIGHT18000000\n\
POLYGON_AT_HEIGHT26000000\n\
OBJECT_ID120\n\
TOTAL_HEIGHT62265434\n\
POLYGON_AT_HEIGHT0\n\
POINT-21000000 -15999992\n\
POINT21000000 -15999992\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000000 16000000\n\
POINT-21000000 12000000\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-21000000 -15999992\n\
POINT21000000 -15999992\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000000 16000000\n\
POINT-21000000 12000000\n\
POLYGON_AT_HEIGHT18000000\n\
POINT-21000000 -15999992\n\
POINT21000000 -15999992\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
POLYGON_AT_HEIGHT26000000\n\
POINT-21000000 -15999992\n\
POINT21000000 -15999992\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
OBJECT_ID99\n\
TOTAL_HEIGHT62265434\n\
POLYGON_AT_HEIGHT0\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000000 16000000\n\
POINT-21000000 12000000\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000000 16000000\n\
POINT-21000000 12000000\n\
POLYGON_AT_HEIGHT18000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
POLYGON_AT_HEIGHT26000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
OBJECT_ID151\n\
TOTAL_HEIGHT62265434\n\
POLYGON_AT_HEIGHT0\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000000 16000000\n\
POINT-21000000 12000000\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000000 16000000\n\
POINT-21000000 12000000\n\
POLYGON_AT_HEIGHT18000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
POLYGON_AT_HEIGHT26000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
OBJECT_ID162\n\
TOTAL_HEIGHT62265434\n\
POLYGON_AT_HEIGHT0\n\
POINT-30189590 -16000000\n\
POINT30189576 -16000000\n\
POINT30189576 12000000\n\
POINT24439178 16000000\n\
POINT-24439194 16000000\n\
POINT-30189590 12000000\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-30189590 -16000000\n\
POINT30189576 -16000000\n\
POINT30189576 12000000\n\
POINT26286238 14715178\n\
POINT24439178 16000000\n\
POINT-24439194 16000000\n\
POINT-28342532 13284822\n\
POINT-30189590 12000000\n\
POLYGON_AT_HEIGHT18000000\n\
POINT-30189590 -16000000\n\
POINT30189576 -16000000\n\
POINT30189576 4000000\n\
POINT-30189590 4000000\n\
POLYGON_AT_HEIGHT26000000\n\
POINT-30189590 -16000000\n\
POINT30189576 -16000000\n\
POINT30189576 4000000\n\
POINT-30189590 4000000\n\
OBJECT_ID192\n\
TOTAL_HEIGHT62265434\n\
POLYGON_AT_HEIGHT0\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000000 16000000\n\
POINT-21000000 12000000\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000000 16000000\n\
POINT-21000000 12000000\n\
POLYGON_AT_HEIGHT18000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
POLYGON_AT_HEIGHT26000000\n\
POINT-21000000 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
OBJECT_ID203\n\
TOTAL_HEIGHT62265434\n\
POLYGON_AT_HEIGHT0\n\
POINT-21000000 -15999999\n\
POINT21000000 -15999999\n\
POINT21000000 12000002\n\
POINT17000000 16000002\n\
POINT-17000000 16000002\n\
POINT-21000000 12000002\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-21000000 -15999999\n\
POINT21000000 -15999999\n\
POINT21000000 12000002\n\
POINT17000000 16000002\n\
POINT-17000000 16000002\n\
POINT-21000000 12000002\n\
POLYGON_AT_HEIGHT18000000\n\
POINT-21000000 -15999999\n\
POINT21000000 -15999999\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
POLYGON_AT_HEIGHT26000000\n\
POINT-21000000 -15999999\n\
POINT21000000 -15999999\n\
POINT21000000 4000000\n\
POINT-21000000 4000000\n\
OBJECT_ID223\n\
TOTAL_HEIGHT62265434\n\
POLYGON_AT_HEIGHT0\n\
POINT-20999998 -16000000\n\
POINT21000004 -16000000\n\
POINT21000004 12000000\n\
POINT17000004 16000000\n\
POINT-16999998 16000000\n\
POINT-20999998 12000000\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-20999998 -16000000\n\
POINT21000004 -16000000\n\
POINT21000004 12000000\n\
POINT17000004 16000000\n\
POINT-16999998 16000000\n\
POINT-20999998 12000000\n\
POLYGON_AT_HEIGHT18000000\n\
POINT-20999998 -16000000\n\
POINT21000004 -16000000\n\
POINT21000004 4000000\n\
POINT-20999998 4000000\n\
POLYGON_AT_HEIGHT26000000\n\
POINT-20999998 -16000000\n\
POINT21000004 -16000000\n\
POINT21000004 4000000\n\
POINT-20999998 4000000\n\
OBJECT_ID234\n\
TOTAL_HEIGHT62265434\n\
POLYGON_AT_HEIGHT0\n\
POINT-21000002 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000002 16000000\n\
POINT-21000002 12000000\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-21000002 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 12000000\n\
POINT17000000 16000000\n\
POINT-17000002 16000000\n\
POINT-21000002 12000000\n\
POLYGON_AT_HEIGHT18000000\n\
POINT-21000002 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 4000000\n\
POINT-21000002 4000000\n\
POLYGON_AT_HEIGHT26000000\n\
POINT-21000002 -16000000\n\
POINT21000000 -16000000\n\
POINT21000000 4000000\n\
POINT-21000002 4000000\n\
";

const std::string printer_geometry_mk4_compatibility_text = "X_SIZE250000000\n\
Y_SIZE210000000\n\
CONVEX_HEIGHT0\n\
CONVEX_HEIGHT2000000\n\
BOX_HEIGHT18000000\n\
BOX_HEIGHT26000000\n\
POLYGON_AT_HEIGHT0\n\
POINT-500000 -500000\n\
POINT500000 -500000\n\
POINT500000 500000\n\
POINT-500000 500000\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-1000000 -21000000	\n\
POINT37000000 -21000000\n\
POINT37000000  44000000\n\
POINT-1000000  44000000\n\
POLYGON_AT_HEIGHT2000000\n\
POINT-40000000 -45000000\n\
POINT38000000 -45000000\n\
POINT38000000  20000000\n\
POINT-40000000  20000000\n\
POLYGON_AT_HEIGHT18000000\n\
POINT-350000000 -23000000\n\
POINT350000000 -23000000\n\
POINT350000000 -35000000\n\
POINT-350000000 -35000000\n\
POLYGON_AT_HEIGHT26000000\n\
POINT-12000000 -350000000\n\
POINT9000000 -350000000\n\
POINT9000000 -39000000\n\
POINT-12000000 -39000000\n\
POLYGON_AT_HEIGHT26000000\n\
POINT-12000000 -350000000\n\
POINT250000000 -350000000\n\
POINT250000000  -82000000\n\
POINT-12000000  -82000000\n\
";


const std::string printer_geometry_mk4_text = "X_SIZE250000000\n\
Y_SIZE210000000\n\
CONVEX_HEIGHT0\n\
CONVEX_HEIGHT3000000\n\
BOX_HEIGHT11000000\n\
BOX_HEIGHT13000000\n\
POLYGON_AT_HEIGHT0\n\
POINT-500000 -500000\n\
POINT500000 -500000\n\
POINT500000 500000\n\
POINT-500000 500000\n\
POLYGON_AT_HEIGHT3000000\n\
POINT-1000000 -21000000\n\
POINT37000000 -21000000\n\
POINT37000000  44000000\n\
POINT-1000000  44000000\n\
POLYGON_AT_HEIGHT3000000\n\
POINT-40000000 -45000000\n\
POINT38000000 -45000000\n\
POINT38000000  20000000\n\
POINT-40000000  20000000\n\
POLYGON_AT_HEIGHT11000000\n\
POINT-350000000 -23000000\n\
POINT350000000 -23000000\n\
POINT350000000 -35000000\n\
POINT-350000000 -35000000\n\
POLYGON_AT_HEIGHT13000000\n\
POINT-12000000 -350000000\n\
POINT9000000 -350000000\n\
POINT9000000 -39000000\n\
POINT-12000000 -39000000\n\
POLYGON_AT_HEIGHT13000000\n\
POINT-12000000 -350000000\n\
POINT250000000 -350000000\n\
POINT250000000  -82000000\n\
POINT-12000000  -82000000\n\
";


/*
static bool find_and_remove(std::string& src, const std::string& key)
{
    size_t pos = src.find(key);
    if (pos != std::string::npos) {
        src.erase(pos, key.length());
        return true;
    }
    return false;
}
*/

/*
std::vector<ObjectToPrint> load_exported_data(const std::string& filename)
{
    std::vector<ObjectToPrint> objects_to_print;

    std::ifstream in(filename);
    if (!in)
        throw std::runtime_error("NO EXPORTED FILE WAS FOUND");
    std::string line;

    while (in) {        
        std::getline(in, line);
        if (find_and_remove(line, "OBJECT_ID")) {
            objects_to_print.push_back(ObjectToPrint());
            objects_to_print.back().id = std::stoi(line);
        }
        if (find_and_remove(line, "TOTAL_HEIGHT"))
            objects_to_print.back().total_height = std::stoi(line);
        if (find_and_remove(line, "POLYGON_AT_HEIGHT"))
            objects_to_print.back().pgns_at_height.emplace_back(std::make_pair(std::stoi(line), Polygon()));
        if (find_and_remove(line, "POINT")) {
            std::stringstream ss(line);
            std::string val;
            ss >> val;
            Point pt(std::stoi(val), 0);
            ss >> val;
            pt.y() = std::stoi(val);
            objects_to_print.back().pgns_at_height.back().second.append(pt);
        }
    }
    return objects_to_print;
}
*/


void save_import_data(const std::string           &filename,
		      const std::map<double, int> &scheduled_polygons,
		      const map<int, int>         &original_index_map,
		      const vector<Rational>      &poly_positions_X,
		      const vector<Rational>      &poly_positions_Y)
{
    std::ofstream out(filename);
    if (!out)
        throw std::runtime_error("CANNOT CREATE IMPORT FILE");

    for (const auto& scheduled_polygon: scheduled_polygons)
    {
	coord_t X, Y;

	scaleUp_PositionForSlicer(poly_positions_X[scheduled_polygon.second],
				  poly_positions_Y[scheduled_polygon.second],
				  X,
				  Y);
	const auto& original_index = original_index_map.find(scheduled_polygon.second);
	    
//	out << original_index_map[scheduled_polygon.second] << " " << X << " " << Y << endl;
	out << original_index->second << " " << X << " " << Y << endl;	    
    }
}


/*----------------------------------------------------------------*/

TEST_CASE("Interface test 1", "[Sequential Arrangement Interface]")
//void interface_test_1(void)
{
    #ifdef SEQ_DEBUG
    clock_t start, finish;
    #endif
    
    INFO("Testing interface 1 ...");

    #ifdef SEQ_DEBUG
    start = clock();
    #endif

    SolverConfiguration solver_configuration;
    solver_configuration.decimation_precision = SEQ_DECIMATION_PRECISION_HIGH;
    solver_configuration.plate_bounding_box = BoundingBox({0,0}, {SEQ_PRUSA_MK3S_X_SIZE / SEQ_SLICER_SCALE_FACTOR, SEQ_PRUSA_MK3S_Y_SIZE / SEQ_SLICER_SCALE_FACTOR});

    #ifdef SEQ_DEBUG
    {
	printf("Loading objects ...\n");
    }
    #endif
    
    std::vector<ObjectToPrint> objects_to_print = load_exported_data_from_text(arrange_data_export_text);
    REQUIRE(objects_to_print.size() > 0);
    
    #ifdef SEQ_DEBUG
    {
	printf("Loading objects ... finished\n");
    }
    #endif

    std::vector<ScheduledPlate> scheduled_plates;
    #ifdef SEQ_DEBUG
    {
	printf("Scheduling objects for sequential print ...\n");
    }
    #endif
		
    int result = schedule_ObjectsForSequentialPrint(solver_configuration,
						    objects_to_print,
						    scheduled_plates);

    REQUIRE(result == 0);
    if (result == 0)
    {
	#ifdef SEQ_DEBUG
	{
	    printf("Object scheduling for sequential print SUCCESSFUL !\n");
	}
	#endif

        #ifdef SEQ_DEBUG
	{
	    printf("Number of plates: %ld\n", scheduled_plates.size());
	}
	#endif
	REQUIRE(scheduled_plates.size() > 0);

	for (unsigned int plate = 0; plate < scheduled_plates.size(); ++plate)
	{
	    #ifdef SEQ_DEBUG
	    {
		printf("  Number of objects on plate: %ld\n", scheduled_plates[plate].scheduled_objects.size());
	    }
	    #endif
	    REQUIRE(scheduled_plates[plate].scheduled_objects.size() > 0);

	    for (const auto& scheduled_object: scheduled_plates[plate].scheduled_objects)
	    {
                #ifdef SEQ_DEBUG
		{
		    cout << "    ID: " << scheduled_object.id << "  X: " << scheduled_object.x << "  Y: " << scheduled_object.y << endl;
		}
		#endif
		REQUIRE(scheduled_object.x >= solver_configuration.plate_bounding_box.min.x() * SEQ_SLICER_SCALE_FACTOR);
		REQUIRE(scheduled_object.x <= solver_configuration.plate_bounding_box.max.x() * SEQ_SLICER_SCALE_FACTOR);
		REQUIRE(scheduled_object.y >= solver_configuration.plate_bounding_box.min.y() * SEQ_SLICER_SCALE_FACTOR);
		REQUIRE(scheduled_object.y <= solver_configuration.plate_bounding_box.max.y() * SEQ_SLICER_SCALE_FACTOR);
	    }
	}
    }
    else
    {
        #ifdef SEQ_DEBUG
	{
	    printf("Something went WRONG during sequential scheduling (code: %d)\n", result);
	}
	#endif
    }

    #ifdef SEQ_DEBUG
    finish = clock();
    #endif

    #ifdef SEQ_DEBUG
    {
	printf("Time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    INFO("Testing interface 1 ... finished");    
}


TEST_CASE("Interface test 2", "[Sequential Arrangement Interface]")
//void interface_test_2(void)
{
    #ifdef SEQ_DEBUG
    clock_t start, finish;
    #endif
    
    INFO("Testing interface 2 ...");

    #ifdef SEQ_DEBUG
    start = clock();
    #endif

    SolverConfiguration solver_configuration;
    solver_configuration.decimation_precision = SEQ_DECIMATION_PRECISION_HIGH;
    solver_configuration.plate_bounding_box = BoundingBox({0,0}, {SEQ_PRUSA_MK3S_X_SIZE / SEQ_SLICER_SCALE_FACTOR, SEQ_PRUSA_MK3S_Y_SIZE / SEQ_SLICER_SCALE_FACTOR});    

    #ifdef SEQ_DEBUG
    {
	printf("Loading objects ...\n");
    }
    #endif
    std::vector<ObjectToPrint> objects_to_print = load_exported_data_from_text(arrange_data_export_text);

    std::vector<std::vector<Slic3r::Polygon> > convex_unreachable_zones;
    std::vector<std::vector<Slic3r::Polygon> > box_unreachable_zones;    

    #ifdef SEQ_DEBUG
    {
	printf("Preparing extruder unreachable zones ...\n");
    }
    #endif
    setup_ExtruderUnreachableZones(solver_configuration, convex_unreachable_zones, box_unreachable_zones);

    std::vector<ScheduledPlate> scheduled_plates;
    #ifdef SEQ_DEBUG
    {
	printf("Scheduling objects for sequential print ...\n");
    }
    #endif

    int result = schedule_ObjectsForSequentialPrint(solver_configuration,
						    objects_to_print,
						    convex_unreachable_zones,
						    box_unreachable_zones,
						    scheduled_plates);

    REQUIRE(result == 0);    
    if (result == 0)
    {
	#ifdef SEQ_DEBUG
	{
	    printf("Object scheduling for sequential print SUCCESSFUL !\n");
	    printf("Number of plates: %ld\n", scheduled_plates.size());
	}
	#endif
	REQUIRE(scheduled_plates.size() > 0);	

	for (unsigned int plate = 0; plate < scheduled_plates.size(); ++plate)
	{
	    #ifdef SEQ_DEBUG
	    {
		printf("  Number of objects on plate: %ld\n", scheduled_plates[plate].scheduled_objects.size());
	    }
	    #endif
	    REQUIRE(scheduled_plates[plate].scheduled_objects.size() > 0);	    

	    for (const auto& scheduled_object: scheduled_plates[plate].scheduled_objects)
	    {
		#ifdef SEQ_DEBUG
		{
		    cout << "    ID: " << scheduled_object.id << "  X: " << scheduled_object.x << "  Y: " << scheduled_object.y << endl;
		}
		#endif
		REQUIRE(scheduled_object.x >= solver_configuration.plate_bounding_box.min.x() * SEQ_SLICER_SCALE_FACTOR);
		REQUIRE(scheduled_object.x <= solver_configuration.plate_bounding_box.max.x() * SEQ_SLICER_SCALE_FACTOR);
		REQUIRE(scheduled_object.y >= solver_configuration.plate_bounding_box.min.y() * SEQ_SLICER_SCALE_FACTOR);
		REQUIRE(scheduled_object.y <= solver_configuration.plate_bounding_box.max.y() * SEQ_SLICER_SCALE_FACTOR);
	    }
	}
    }
    else
    {
	#ifdef SEQ_DEBUG
	{
	    printf("Something went WRONG during sequential scheduling (code: %d)\n", result);
	}
	#endif
    }          

    #ifdef SEQ_DEBUG
    finish = clock();
    #endif

    #ifdef SEQ_DEBUG
    {
	printf("Time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    INFO("Testing interface 2 ... finished");    
}


TEST_CASE("Interface test 3", "[Sequential Arrangement Interface]")
//void interface_test_3(void)
{
    #ifdef SEQ_DEBUG
    clock_t start, finish;
    #endif
    
    INFO("Testing interface 3 ...");

    #ifdef SEQ_DEBUG
    start = clock();
    #endif
    
    PrinterGeometry printer_geometry =
	{
	    { {0, 0}, {250000000, 0}, {250000000, 210000000}, {0, 210000000} },
	    { 0, 3000000, 22000000},
	    { 11000000, 13000000 },
	    {
		{0, { { {-500000, -500000}, {500000, -500000}, {500000, 500000}, {-500000, 500000} } } },
		{3000000, { { {-9000000, -17000000}, {40000000, -17000000}, {40000000, 44000000}, {-9000000, 44000000} },
			    { {-36000000, -44000000}, {40000000, -44000000}, {40000000, -13000000}, {-36000000, -13000000} } } },
		{22000000, { { {-41000000, -45000000}, {16000000, -45000000}, {16000000, 22000000}, {-41000000, 22000000} },			    
			     { {11000000, -45000000}, {39000000, -45000000}, {39000000, 45000000}, {11000000 , 45000000} } } },
		{11000000, { { {-300000000, -4000000}, {300000000, -4000000}, {300000000, -14000000}, {-300000000, -14000000} } } },
		{13000000, { { {-13000000, -84000000}, {11000000, -84000000}, {11000000, -38000000}, {-13000000, -38000000} },
			     { {11000000, -300000000}, {300000000, -300000000}, {300000000, -84000000}, {11000000, -84000000} } } }
			    
	    }
	};
    
    /*
    int result = load_printer_geometry_from_text(printer_geometry_mk4_text, printer_geometry);
    REQUIRE(result == 0);

    if (result != 0)
    {
        #ifdef SEQ_DEBUG
	{
	    printf("Printer geometry load error.\n");
	}
	#endif
	return;
    }
    */
    
    REQUIRE(printer_geometry.plate.points.size() == 4);

    #ifdef SEQ_DEBUG
    {
	for (const auto& convex_height: printer_geometry.convex_heights)
	{
	    cout << "convex_height:" << convex_height << endl;
	}
    }
    #endif

    #ifdef SEQ_DEBUG
    {
	for (const auto& box_height: printer_geometry.box_heights)
	{
	    cout << "box_height:" << box_height << endl;
	}
    }
    #endif

    #ifdef SEQ_DEBUG
    {
	printf("extruder slices:\n");
    }
    #endif
    REQUIRE(printer_geometry.extruder_slices.size() > 0);

    #ifdef SEQ_DEBUG
    {    
	for (std::map<coord_t, std::vector<Polygon> >::const_iterator extruder_slice = printer_geometry.extruder_slices.begin(); extruder_slice != printer_geometry.extruder_slices.end(); ++extruder_slice)
	{
	    for (const auto &polygon: extruder_slice->second)
	    {
		printf("  polygon height: %d\n", extruder_slice->first);
		
		for (const auto &point: polygon.points)
		{
		    cout << "    " << point.x() << "  " << point.y() << endl;
		}
	    }
	}

    }
    #endif

    #ifdef SEQ_DEBUG
    finish = clock();
    
    {
	printf("Time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    INFO("Testing interface 3 ... finished");    
}    


TEST_CASE("Interface test 4", "[Sequential Arrangement Interface]")
//void interface_test_4(void)
{
    #ifdef SEQ_DEBUG
    clock_t start, finish;
    #endif
    
    INFO("Testing interface 4 ...");

    #ifdef SEQ_DEBUG
    start = clock();
    #endif

    SolverConfiguration solver_configuration;
    solver_configuration.decimation_precision = SEQ_DECIMATION_PRECISION_HIGH;
    solver_configuration.object_group_size = 4;
    solver_configuration.plate_bounding_box = BoundingBox({0,0}, {SEQ_PRUSA_MK3S_X_SIZE / SEQ_SLICER_SCALE_FACTOR, SEQ_PRUSA_MK3S_Y_SIZE / SEQ_SLICER_SCALE_FACTOR});    

    #ifdef SEQ_DEBUG
    {
	printf("Loading objects ...\n");
    }
    #endif
    std::vector<ObjectToPrint> objects_to_print = load_exported_data_from_text(arrange_data_export_text);
    #ifdef SEQ_DEBUG
    {    
	printf("Loading objects ... finished\n");
    }
    #endif

    PrinterGeometry printer_geometry;

    #ifdef SEQ_DEBUG
    {    
	printf("Loading printer geometry ...\n");
    }
    #endif
    int result = load_printer_geometry_from_text(printer_geometry_mk4_compatibility_text, printer_geometry);
    
    REQUIRE(result == 0);    
    if (result != 0)
    {
        #ifdef SEQ_DEBUG
	{	
	    printf("Cannot load printer geometry (code: %d).\n", result);
	}
	#endif
	return;
    }
    solver_configuration.setup(printer_geometry);
    #ifdef SEQ_DEBUG
    {
	printf("Loading printer geometry ... finished\n");
    }
    #endif
    
    std::vector<ScheduledPlate> scheduled_plates;
    #ifdef SEQ_DEBUG
    {    
	printf("Scheduling objects for sequential print ...\n");
    }
    #endif

    scheduled_plates = schedule_ObjectsForSequentialPrint(solver_configuration,
							  printer_geometry,
							  objects_to_print);    

    #ifdef SEQ_DEBUG
    {    
	printf("Object scheduling for sequential print SUCCESSFUL !\n");
    }
    #endif

    #ifdef SEQ_DEBUG
    {    
	printf("Number of plates: %ld\n", scheduled_plates.size());
    }
    #endif
    REQUIRE(scheduled_plates.size() > 0);    

    for (unsigned int plate = 0; plate < scheduled_plates.size(); ++plate)
    {
        #ifdef SEQ_DEBUG
	{	
	    printf("  Number of objects on plate: %ld\n", scheduled_plates[plate].scheduled_objects.size());
	}
	#endif
	REQUIRE(scheduled_plates[plate].scheduled_objects.size() > 0);	
	
	for (const auto& scheduled_object: scheduled_plates[plate].scheduled_objects)
	{
            #ifdef SEQ_DEBUG
	    {	    
		cout << "    ID: " << scheduled_object.id << "  X: " << scheduled_object.x << "  Y: " << scheduled_object.y << endl;
	    }
	    #endif

	    BoundingBox plate_box = get_extents(printer_geometry.plate);
	    
	    REQUIRE(scheduled_object.x >= plate_box.min.x());
	    REQUIRE(scheduled_object.x <= plate_box.max.x());
	    REQUIRE(scheduled_object.y >= plate_box.min.y());
	    REQUIRE(scheduled_object.y <= plate_box.max.y());		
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
    INFO("Testing interface 4 ... finished");
}


TEST_CASE("Interface test 5", "[Sequential Arrangement Interface]")
//void interface_test_5(void)
{
    #ifdef SEQ_DEBUG
    clock_t start, finish;
    #endif
    
    INFO("Testing interface 5 ...");

    #ifdef SEQ_DEBUG
    start = clock();
    #endif

    SolverConfiguration solver_configuration;
    solver_configuration.decimation_precision = SEQ_DECIMATION_PRECISION_LOW;
    solver_configuration.object_group_size = 4;
    solver_configuration.plate_bounding_box = BoundingBox({0,0}, {SEQ_PRUSA_MK3S_X_SIZE / SEQ_SLICER_SCALE_FACTOR, SEQ_PRUSA_MK3S_Y_SIZE / SEQ_SLICER_SCALE_FACTOR});

    #ifdef SEQ_DEBUG
    {    
	printf("Loading objects ...\n");
    }
    #endif
    std::vector<ObjectToPrint> objects_to_print = load_exported_data_from_text(arrange_data_export_text);
    #ifdef SEQ_DEBUG
    {    
	printf("Loading objects ... finished\n");
    }
    #endif

    PrinterGeometry printer_geometry;

    #ifdef SEQ_DEBUG
    {    
	printf("Loading printer geometry ...\n");
    }
    #endif
    int result = load_printer_geometry_from_text(printer_geometry_mk4_compatibility_text, printer_geometry);

    REQUIRE(result == 0);    
    if (result != 0)
    {
        #ifdef SEQ_DEBUG
	{	
	    printf("Cannot load printer geometry (code: %d).\n", result);
	}
	#endif
	return;
    }
    solver_configuration.setup(printer_geometry);
    #ifdef SEQ_DEBUG
    {    
	printf("Loading printer geometry ... finished\n");
    }
    #endif
    
    std::vector<ScheduledPlate> scheduled_plates;

    #ifdef SEQ_DEBUG
    {    
	printf("Scheduling objects for sequential print ...\n");
    }
    #endif
    scheduled_plates = schedule_ObjectsForSequentialPrint(solver_configuration,
							  printer_geometry,
							  objects_to_print,
							  [](int progress) {
                                                                             #ifdef SEQ_DEBUG
							                     { printf("Progress: %d\n", progress); }
                                                                             #endif
									     REQUIRE(progress >= 0);
									     REQUIRE(progress <= 100); });

    #ifdef SEQ_DEBUG
    {    
	printf("Object scheduling for sequential print SUCCESSFUL !\n");
    }
    #endif

    #ifdef SEQ_DEBUG
    {    
	printf("Number of plates: %ld\n", scheduled_plates.size());
    }
    #endif
    REQUIRE(scheduled_plates.size() > 0);    

    for (unsigned int plate = 0; plate < scheduled_plates.size(); ++plate)
    {
        #ifdef SEQ_DEBUG
	{	
	    printf("Number of objects on plate: %ld\n", scheduled_plates[plate].scheduled_objects.size());
	}
	#endif
	REQUIRE(scheduled_plates[plate].scheduled_objects.size() > 0);	
	
	for (const auto& scheduled_object: scheduled_plates[plate].scheduled_objects)
	{
            #ifdef SEQ_DEBUG
	    {	    
		cout << "    ID: " << scheduled_object.id << "  X: " << scheduled_object.x << "  Y: " << scheduled_object.y << endl;
	    }
	    #endif

	    BoundingBox plate_box = get_extents(printer_geometry.plate);
	    
	    REQUIRE(scheduled_object.x >= plate_box.min.x());
	    REQUIRE(scheduled_object.x <= plate_box.max.x());
	    REQUIRE(scheduled_object.y >= plate_box.min.y());
	    REQUIRE(scheduled_object.y <= plate_box.max.y());		
	}
    }
    
    #ifdef SEQ_DEBUG
    finish = clock();    
    {    
	printf("Solving time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    start = clock();    
    #endif


    #ifdef SEQ_DEBUG
    {    
	printf("Checking sequential printability ...\n");
    }
    #endif

    bool printable = check_ScheduledObjectsForSequentialPrintability(solver_configuration,
								     printer_geometry,
								     objects_to_print,
								     scheduled_plates);

    #ifdef SEQ_DEBUG
    {    
	printf("  Scheduled/arranged objects are sequentially printable: %s\n", (printable ? "YES" : "NO"));
    }
    #endif
    REQUIRE(printable);

    #ifdef SEQ_DEBUG
    {    
	printf("Checking sequential printability ... finished\n");
    }
    #endif

    #ifdef SEQ_DEBUG
    finish = clock();    
    {
	printf("Checking time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    
    INFO("Testing interface 5 ... finished");
}


TEST_CASE("Interface test 6", "[Sequential Arrangement Interface]")
//void interface_test_6(void)
{
    #ifdef SEQ_DEBUG
    clock_t start, finish;
    #endif
    
    INFO("Testing interface 6 ...");

    #ifdef SEQ_DEBUG
    start = clock();
    #endif

    SolverConfiguration solver_configuration;
    solver_configuration.decimation_precision = SEQ_DECIMATION_PRECISION_LOW;
    solver_configuration.object_group_size = 4;
    solver_configuration.plate_bounding_box = BoundingBox({0,0}, {SEQ_PRUSA_MK3S_X_SIZE / SEQ_SLICER_SCALE_FACTOR, SEQ_PRUSA_MK3S_Y_SIZE / SEQ_SLICER_SCALE_FACTOR});

    #ifdef SEQ_DEBUG
    {
	printf("Loading objects ...\n");
    }
    #endif
    std::vector<ObjectToPrint> objects_to_print = load_exported_data_from_text(arrange_data_export_text);
    REQUIRE(objects_to_print.size() > 0);
    
    #ifdef SEQ_DEBUG
    {
	printf("Loading objects ... finished\n");
    }
    #endif

    for (auto& object_to_print: objects_to_print)
    {
	object_to_print.glued_to_next = true;
    }

    PrinterGeometry printer_geometry;

    #ifdef SEQ_DEBUG
    {    
	printf("Loading printer geometry ...\n");
    }
    #endif
    int result = load_printer_geometry_from_text(printer_geometry_mk4_compatibility_text, printer_geometry);
    
    REQUIRE(result == 0);    
    if (result != 0)
    {
	#ifdef SEQ_DEBUG
	{
	    printf("Cannot load printer geometry (code: %d).\n", result);
	}
	#endif
	return;
    }
    solver_configuration.setup(printer_geometry);
    #ifdef SEQ_DEBUG
    {
	printf("Loading printer geometry ... finished\n");
    }
    #endif
    
    std::vector<ScheduledPlate> scheduled_plates;
    #ifdef SEQ_DEBUG
    {    
	printf("Scheduling objects for sequential print ...\n");
    }
    #endif

    scheduled_plates = schedule_ObjectsForSequentialPrint(solver_configuration,
							  printer_geometry,
							  objects_to_print,
							  [](int progress) {
                                                                             #ifdef SEQ_DEBUG
							                     { printf("Progress: %d\n", progress); }
                                                                             #endif
							                     REQUIRE(progress >= 0);
									     REQUIRE(progress <= 100); });

    #ifdef SEQ_DEBUG
    {    
	printf("Object scheduling for sequential print SUCCESSFUL !\n");
    }
    #endif

    #ifdef SEQ_DEBUG
    {    
	printf("Number of plates: %ld\n", scheduled_plates.size());
    }
    #endif
    REQUIRE(scheduled_plates.size() > 0);    

    for (unsigned int plate = 0; plate < scheduled_plates.size(); ++plate)
    {
        #ifdef SEQ_DEBUG
	{	
	    printf("  Number of objects on plate: %ld\n", scheduled_plates[plate].scheduled_objects.size());
	}
	#endif
	
	REQUIRE(scheduled_plates[plate].scheduled_objects.size() > 0);	
	
	for (const auto& scheduled_object: scheduled_plates[plate].scheduled_objects)
	{
            #ifdef SEQ_DEBUG
	    {	    
		cout << "    ID: " << scheduled_object.id << "  X: " << scheduled_object.x << "  Y: " << scheduled_object.y << endl;
	    }
	    #endif		
	    BoundingBox plate_box = get_extents(printer_geometry.plate);
	    
	    REQUIRE(scheduled_object.x >= plate_box.min.x());
	    REQUIRE(scheduled_object.x <= plate_box.max.x());
	    REQUIRE(scheduled_object.y >= plate_box.min.y());
	    REQUIRE(scheduled_object.y <= plate_box.max.y());		
	}
    }
    
    #ifdef SEQ_DEBUG
    finish = clock();    
    {    
	printf("Solving time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    start = clock();    
    #endif

    #ifdef SEQ_DEBUG
    {    
	printf("Checking sequential printability ...\n");
    }
    #endif

    bool printable = check_ScheduledObjectsForSequentialPrintability(solver_configuration,
								     printer_geometry,
								     objects_to_print,
								     scheduled_plates);

    #ifdef SEQ_DEBUG
    {    
	printf("  Scheduled/arranged objects are sequentially printable: %s\n", (printable ? "YES" : "NO"));
    }
    #endif
    REQUIRE(printable);    

    #ifdef SEQ_DEBUG
    {    
	printf("Checking sequential printability ... finished\n");
    }
    finish = clock();    
    #endif

    #ifdef SEQ_DEBUG
    {    
	printf("Checking time: %.3f\n", (finish - start) / (double)CLOCKS_PER_SEC);
    }
    #endif
    
    INFO("Testing interface 6 ... finished");
}


/*----------------------------------------------------------------*/

/*----------------------------------------------------------------*/

namespace {

using Slic3r::coord_t;
using Slic3r::Point;

const coord_t SEQ_TEST_MM = 1000000;

Slic3r::Polygon make_RectanglePolygon(double min_x, double min_y, double max_x, double max_y)
{
    const auto c = [](double value) { return coord_t(std::llround(value * SEQ_TEST_MM)); };
    return Slic3r::Polygon{
        Point(c(min_x), c(min_y)),
        Point(c(max_x), c(min_y)),
        Point(c(max_x), c(max_y)),
        Point(c(min_x), c(max_y))
    };
}

// The geometry of the extruder of the Original Prusa CORE One, as the printer gantry data give it.
PrinterGeometry make_CoreOnePrinterGeometry()
{
    const coord_t mm = SEQ_TEST_MM;
    PrinterGeometry printer_geometry;
    printer_geometry.plate                   = make_RectanglePolygon(0., 0., 250., 220.);
    printer_geometry.convex_heights          = {0, 2 * mm, 23 * mm};
    printer_geometry.box_heights             = {33 * mm, 120 * mm, 170 * mm};
    printer_geometry.extruder_slices[0]      = {make_RectanglePolygon(-33., -37., 27., 19.)};
    printer_geometry.extruder_slices[2 * mm] = {make_RectanglePolygon(-40., -69., 27., 20.)};
    printer_geometry.extruder_slices[23 * mm] =
        {make_RectanglePolygon(-44., -52., 35., 23.), make_RectanglePolygon(-37., -98., 26., -47.)};
    printer_geometry.extruder_slices[33 * mm]  = {make_RectanglePolygon(-300., -49., 300., -19.)};
    printer_geometry.extruder_slices[120 * mm] = {make_RectanglePolygon(-300., -300., 300., 10.)};
    printer_geometry.extruder_slices[170 * mm] = {make_RectanglePolygon(-300., -300., 300., 300.)};
    return printer_geometry;
}

// A polygon with the vertices on an ellipse with the semi-axes in mm about the origin, the first
// one at the given angle.
Slic3r::Polygon make_EllipsePolygon(int vertices, double semi_x, double semi_y, double rotation)
{
    Slic3r::Polygon polygon;
    for (int i = 0; i < vertices; ++i) {
        const double angle = rotation + 2. * M_PI * i / vertices;
        polygon.points.emplace_back(
            coord_t(std::llround(semi_x * std::cos(angle) * SEQ_TEST_MM)),
            coord_t(std::llround(semi_y * std::sin(angle) * SEQ_TEST_MM))
        );
    }
    return polygon;
}

// Two nearly round objects like those of a reported project, a tall one printed first and a short
// one behind it: the short one passes the unreachable zone of the tall one within tenths of a
// millimeter, where the decimated polygons depend on float noise.
std::vector<ObjectToPrint> make_TallAndShortObjects()
{
    const coord_t mm = SEQ_TEST_MM;
    ObjectToPrint tall;
    tall.id             = 0;
    tall.total_height   = 146345443;
    tall.pgns_at_height = {
        {0, make_EllipsePolygon(88, 52.5, 52.5, 0.)},
        {2 * mm, make_EllipsePolygon(88, 52.5, 52.5, 0.)},
        {23 * mm, make_EllipsePolygon(77, 42.2, 42.2, 0.)},
        {33 * mm, make_EllipsePolygon(88, 41.9, 41.9, 0.)},
        {120 * mm, make_EllipsePolygon(154, 12.2, 12.2, 0.)},
        {170 * mm, Slic3r::Polygon{}},
    };
    ObjectToPrint short_object;
    short_object.id             = 1;
    short_object.total_height   = 40 * mm;
    short_object.pgns_at_height = {
        {0, make_EllipsePolygon(100, 33.95, 33.95, M_PI)},
        {2 * mm, make_EllipsePolygon(100, 33.95, 33.95, M_PI)},
        {23 * mm, make_EllipsePolygon(82, 21.44, 24.45, M_PI)},
        {33 * mm, make_EllipsePolygon(92, 21.44, 23.33, M_PI)},
        {120 * mm, Slic3r::Polygon{}},
        {170 * mm, Slic3r::Polygon{}},
    };
    return {tall, short_object};
}

// The polygons that the solver receives for an object: the object polygon and the unreachable
// zones, in the coordinates of the solver.
struct SolverPolygons
{
    Slic3r::Polygon footprint;
    std::vector<Slic3r::Polygon> zones;
};

// As the check (extra_safety false) or the arrangement (true) prepare an object.
SolverPolygons prepare_SolverPolygons(
    const SolverConfiguration& solver_configuration,
    const PrinterGeometry& printer_geometry,
    const ObjectToPrint& object,
    bool extra_safety
)
{
    std::vector<Slic3r::Polygon> convex_level_polygons, box_level_polygons;
    std::vector<std::vector<Slic3r::Polygon>> convex_level_references, box_level_references;
    std::vector<std::vector<Slic3r::Polygon>> extruder_convex_level_polygons,
        extruder_box_level_polygons;
    prepare_ExtruderPolygons(
        solver_configuration,
        printer_geometry,
        object,
        convex_level_polygons,
        box_level_polygons,
        convex_level_references,
        box_level_references,
        extruder_convex_level_polygons,
        extruder_box_level_polygons,
        extra_safety
    );
    SolverPolygons polygons;
    prepare_ObjectPolygons(
        solver_configuration,
        convex_level_polygons,
        box_level_polygons,
        convex_level_references,
        box_level_references,
        extruder_convex_level_polygons,
        extruder_box_level_polygons,
        polygons.footprint,
        polygons.zones
    );
    return polygons;
}

// As the check prepared an object before the envelope (and as 2.9.7 does): the decimated
// polygons, the zones of Clipper, without the levels that others consume, and the object polygon,
// every polygon truncated to the grid without a hull.
SolverPolygons prepare_LegacySolverPolygons(
    const SolverConfiguration& solver_configuration,
    const PrinterGeometry& printer_geometry,
    const ObjectToPrint& object
)
{
    const double tolerance = SolverConfiguration::convert_DecimationPrecision2Tolerance(
        solver_configuration.decimation_precision
    );
    std::vector<Slic3r::Polygon> convex_level_polygons, box_level_polygons;
    std::vector<std::vector<Slic3r::Polygon>> extruder_convex_level_polygons,
        extruder_box_level_polygons;
    for (const auto& [height, polygon] : object.pgns_at_height) {
        if (polygon.points.empty()) {
            continue;
        }
        Slic3r::Polygon decimated_polygon = polygon;
        Slic3r::Biz::Algorithms::Polygon::make_counter_clockwise(decimated_polygon);
        if (solver_configuration.decimation_precision != SEQ_DECIMATION_PRECISION_UNDEFINED) {
            decimate_PolygonForSequentialSolver(tolerance, polygon, decimated_polygon, false);
        }
        if (printer_geometry.convex_heights.count(height) > 0) {
            convex_level_polygons.push_back(decimated_polygon);
            extruder_convex_level_polygons.push_back(printer_geometry.extruder_slices.at(height));
        } else {
            box_level_polygons.push_back(decimated_polygon);
            extruder_box_level_polygons.push_back(printer_geometry.extruder_slices.at(height));
        }
    }
    std::vector<std::vector<Slic3r::Polygon>> level_polygons;
    for (size_t i = 0; i < convex_level_polygons.size(); ++i) {
        std::vector<Slic3r::Polygon> level;
        extend_PolygonConvexUnreachableZone(
            solver_configuration,
            convex_level_polygons[i],
            extruder_convex_level_polygons[i],
            level
        );
        level_polygons.push_back(level);
    }
    for (size_t i = 0; i < box_level_polygons.size(); ++i) {
        std::vector<Slic3r::Polygon> level;
        extend_PolygonBoxUnreachableZone(
            solver_configuration,
            box_level_polygons[i],
            extruder_box_level_polygons[i],
            level
        );
        level_polygons.push_back(level);
    }
    SolverPolygons polygons;
    for (const auto& level : simplify_UnreachableZonePolygons(level_polygons)) {
        for (const Slic3r::Polygon& zone : level) {
            Slic3r::Polygon scale_down_zone;
            scaleDown_PolygonForSequentialSolver(zone, scale_down_zone);
            polygons.zones.push_back(scale_down_zone);
        }
    }
    scaleDown_PolygonForSequentialSolver(convex_level_polygons[0], polygons.footprint);
    return polygons;
}

// The verdict of the check on solver polygons of the objects, placed as in the plate; as
// check_ScheduledObjectsForSequentialConflict() runs it.
std::optional<std::pair<int, int>> check_SolverPolygonsConflict(
    const SolverConfiguration& solver_configuration,
    const std::vector<ObjectToPrint>& objects,
    const std::vector<SolverPolygons>& polygons,
    const ScheduledPlate& plate
)
{
    std::vector<Slic3r::Polygon> plate_polygons;
    std::vector<std::vector<Slic3r::Polygon>> plate_unreachable_polygons;
    std::vector<Rational> dec_values_X, dec_values_Y, dec_values_T;
    int time = SEQ_GROUND_PRESENCE_TIME;
    for (const auto& scheduled_object : plate.scheduled_objects) {
        size_t index = 0;
        while (objects[index].id != scheduled_object.id) {
            ++index;
        }
        plate_polygons.push_back(polygons[index].footprint);
        plate_unreachable_polygons.push_back(polygons[index].zones);
        dec_values_X.push_back(scaleDown_CoordinateForSequentialSolver(scheduled_object.x));
        dec_values_Y.push_back(scaleDown_CoordinateForSequentialSolver(scheduled_object.y));
        time += 2 * solver_configuration.temporal_spread * solver_configuration.object_group_size;
        dec_values_T.push_back(Rational(time));
    }
    if (auto conflict = check_PointsOutsidePolygons(
            dec_values_X,
            dec_values_Y,
            dec_values_T,
            plate_polygons,
            plate_unreachable_polygons
        ))
    {
        return conflict;
    }
    return check_PolygonLineIntersections(
        dec_values_X,
        dec_values_Y,
        dec_values_T,
        plate_polygons,
        plate_unreachable_polygons
    );
}

// The verdict of the check before the envelope (as of 2.9.7) on the objects in the plate.
std::optional<std::pair<int, int>> check_LegacyConflict(
    const SolverConfiguration& solver_configuration,
    const PrinterGeometry& printer_geometry,
    const std::vector<ObjectToPrint>& objects,
    const ScheduledPlate& plate
)
{
    std::vector<SolverPolygons> polygons;
    for (const ObjectToPrint& object : objects) {
        polygons.push_back(
            prepare_LegacySolverPolygons(solver_configuration, printer_geometry, object)
        );
    }
    return check_SolverPolygonsConflict(solver_configuration, objects, polygons, plate);
}

// Whether the polygons together cover the polygon (Clipper, exactly on the grid).
bool cover_Polygon(const std::vector<Slic3r::Polygon>& polygons, const Slic3r::Polygon& polygon)
{
    return check_PolygonConsumation({polygon}, polygons);
}

// A noise of up to +-amplitude units from the generator, the same with every standard library.
coord_t draw_Noise(std::mt19937& generator, coord_t amplitude)
{
    return coord_t(generator() % uint32_t(2 * amplitude + 1)) - amplitude;
}

// Whether the check reports a conflict, with the short object moved by (dx, dy) mm and every
// vertex moved by noise of up to +-amplitude units from the seed (none for seed 0). With "legacy",
// the check as it was before the envelope (as of 2.9.7).
bool check_TallAndShortConflict(double dx, double dy, unsigned seed, coord_t amplitude, bool legacy)
{
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);

    std::vector<ObjectToPrint> objects = make_TallAndShortObjects();
    std::mt19937 generator(seed);
    for (ObjectToPrint& object : objects) {
        for (auto& [height, polygon] : object.pgns_at_height) {
            if (seed != 0) {
                for (Point& point : polygon.points) {
                    const coord_t x = draw_Noise(generator, amplitude);
                    const coord_t y = draw_Noise(generator, amplitude);
                    point += Point(x, y);
                }
            }
        }
    }
    ScheduledPlate plate;
    plate.scheduled_objects.emplace_back(0, 86 * SEQ_TEST_MM, coord_t(82.4 * SEQ_TEST_MM));
    plate.scheduled_objects.emplace_back(
        1,
        coord_t(std::llround((181.906428 + dx) * SEQ_TEST_MM)),
        coord_t(std::llround((156.1 + dy) * SEQ_TEST_MM))
    );
    if (legacy) {
        return check_LegacyConflict(solver_configuration, printer_geometry, objects, plate)
            .has_value();
    }
    return check_ScheduledObjectsForSequentialConflict(
               solver_configuration,
               printer_geometry,
               objects,
               std::vector<ScheduledPlate>(1, plate)
    )
        .has_value();
}

// An object of the polygon at the convex heights of the CORE One, none above.
ObjectToPrint make_LowObject(int id, const Slic3r::Polygon& polygon)
{
    const coord_t mm = SEQ_TEST_MM;
    ObjectToPrint object;
    object.id             = id;
    object.total_height   = 10 * mm;
    object.pgns_at_height = {
        {0, polygon},
        {2 * mm, polygon},
        {23 * mm, Slic3r::Polygon{}},
        {33 * mm, Slic3r::Polygon{}},
        {120 * mm, Slic3r::Polygon{}},
        {170 * mm, Slic3r::Polygon{}},
    };
    return object;
}

Slic3r::Polygon make_UnitPolygon(std::initializer_list<std::pair<coord_t, coord_t>> points)
{
    Slic3r::Polygon polygon;
    for (const auto& [x, y] : points) {
        polygon.points.emplace_back(x, y);
    }
    return polygon;
}

} // namespace

TEST_CASE(
    "The check of placed objects keeps its verdict under float noise",
    "[Sequential Arrangement Interface]"
)
{
    // The short object moves away from the tall one along X or Y, from -2 to 4 mm in steps of 0.1
    // mm. For every position, the check runs on the polygons as given and with noise of up to 1e-4
    // mm on every vertex (7 seeds), and so does the check as it was before the envelope (as of
    // 2.9.7). Printed per position: "C" all the checks report the conflict, "-" none does, or the
    // number that do.
    const coord_t amplitude = 100;
    const int seeds         = 8;
    const int steps         = 20; // from -2 mm
    const int far_steps     = 40; // to 4 mm
    for (const bool along_x : {true, false}) {
        INFO("along " << (along_x ? "X" : "Y"));
        std::vector<int> envelope_conflicts, decimation_conflicts;
        std::string envelope_row, decimation_row;
        const auto symbol = [&](int conflicts)
        {
            return conflicts == seeds ?
                std::string(" C") :
                conflicts == 0 ?
                std::string(" -") :
                " " + std::to_string(conflicts);
        };
        for (int step = -steps; step <= far_steps; ++step) {
            const double shift = 0.1 * step;
            int envelope = 0, decimation = 0;
            for (unsigned seed = 0; seed < unsigned(seeds); ++seed) {
                envelope += check_TallAndShortConflict(
                    along_x ? shift : 0.,
                    along_x ? 0. : shift,
                    seed,
                    amplitude,
                    false
                );
                decimation += check_TallAndShortConflict(
                    along_x ? shift : 0.,
                    along_x ? 0. : shift,
                    seed,
                    amplitude,
                    true
                );
            }
            envelope_conflicts.push_back(envelope);
            decimation_conflicts.push_back(decimation);
            envelope_row += symbol(envelope);
            decimation_row += symbol(decimation);
        }
        std::printf(
            "Shift along %s from -2 to 4 mm, envelope:  %s\n",
            along_x ? "X" : "Y",
            envelope_row.c_str()
        );
        std::printf(
            "Shift along %s from -2 to 4 mm, before:    %s\n",
            along_x ? "X" : "Y",
            decimation_row.c_str()
        );

        // The check before the envelope changes its verdict with the noise near its boundary
        // (0.3 to 0.5 mm closer than the reported position), the check now does not; it reports
        // the conflict at the reported position with any noise.
        CHECK(
            std::any_of(
                decimation_conflicts.begin(),
                decimation_conflicts.end(),
                [seeds](int conflicts) { return conflicts > 0 && conflicts < seeds; }
            )
        );
        CHECK(envelope_conflicts[steps] == seeds);
        // Wherever the decimation reports the conflict with some noise, the envelope reports it
        // with any; it changes its verdict once, at most at one position (within the rounding of
        // the solver, 0.1 mm), beyond the farthest conflict of the decimation by the margins.
        int last_decimation = -1, last_envelope = -1, mixed = 0;
        for (int i = 0; i <= steps + far_steps; ++i) {
            if (decimation_conflicts[i] > 0) {
                CHECK(envelope_conflicts[i] == seeds);
                last_decimation = i;
            }
            if (envelope_conflicts[i] > 0) {
                last_envelope = i;
            }
            mixed += envelope_conflicts[i] > 0 && envelope_conflicts[i] < seeds;
        }
        CHECK(mixed <= 1);
        for (int i = 0; i < last_envelope; ++i) {
            CHECK(envelope_conflicts[i] == seeds);
        }
        CHECK(last_envelope >= last_decimation);
        // The envelope is more cautious than the decimation with the worst noise by about its
        // margin for each of the two polygons (2.2 mm, 22 steps), and by the growth and the turn
        // of the old polygon on the side away from the other object (up to 0.9 mm along Y).
        CHECK(last_envelope - last_decimation >= 20);
        CHECK(last_envelope - last_decimation <= (along_x ? 25 : 31));
    }
}

TEST_CASE(
    "The solver polygons of the arrangement contain those of the check, which contain the old ones",
    "[Sequential Arrangement Interface]"
)
{
    // On the grid of the solver: the object polygon and the zones of the arrangement cover those
    // of the check, and those of the check cover those of the check before the envelope. The hulls
    // are the cases where a truncated vertex crossed an oblique edge (the arrangement) and where a
    // vertex of the old polygon inside the new raw polygon became extreme after the truncation.
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);
    const std::vector<Slic3r::Polygon> hulls = {
        make_UnitPolygon(
            {{397061, 3106216},
             {3699078, 587098},
             {9391335, 9726242},
             {4791154, 9749242},
             {1479927, 9200449}}
        ),
        make_UnitPolygon(
            {{894094, 8394147},
             {1547941, 4997201},
             {4993242, 3311818},
             {7653735, 3174391},
             {7874605, 4065683},
             {7240525, 6293051},
             {6358660, 8489662},
             {1788476, 9661079}}
        ),
        make_EllipsePolygon(128, 5., 5., 0.1),
        make_EllipsePolygon(101, 33.95, 33.95, 0.3),
        make_RectanglePolygon(-10., -10., 10., 10.),
    };
    std::mt19937 generator(736);
    int compared = 0;
    for (size_t h = 0; h < hulls.size() + 200; ++h) {
        // The fixed hulls, then random hulls of 3 to 40 points of up to 30 mm.
        Slic3r::Polygon hull;
        if (h < hulls.size()) {
            hull = hulls[h];
        } else {
            Slic3r::Points points;
            const int count = 3 + int(generator() % 38);
            for (int i = 0; i < count; ++i) {
                const coord_t x = coord_t(generator() % 30000000);
                const coord_t y = coord_t(generator() % 30000000);
                points.emplace_back(x - 15000000, y - 15000000);
            }
            hull = Slic3r::Biz::Algorithms::Geometry::convex_hull(points);
            if (hull.points.size() < 3) {
                continue;
            }
        }
        INFO("hull " << h);
        const ObjectToPrint object = make_LowObject(0, hull);
        const SolverPolygons legacy =
            prepare_LegacySolverPolygons(solver_configuration, printer_geometry, object);
        const SolverPolygons check =
            prepare_SolverPolygons(solver_configuration, printer_geometry, object, false);
        const SolverPolygons arrange =
            prepare_SolverPolygons(solver_configuration, printer_geometry, object, true);
        ++compared;
        CHECK(cover_Polygon({check.footprint}, legacy.footprint));
        CHECK(cover_Polygon({arrange.footprint}, check.footprint));
        for (const Slic3r::Polygon& zone : legacy.zones) {
            CHECK(cover_Polygon(check.zones, zone));
        }
        for (const Slic3r::Polygon& zone : check.zones) {
            CHECK(cover_Polygon(arrange.zones, zone));
        }
        // Every truncated vertex of the old polygon is within the polygon of the check.
        for (const Point& point : legacy.footprint.points) {
            CHECK(Slic3r::Biz::Algorithms::Polygon::contains(check.footprint, point, true));
        }
    }
    CHECK(compared > 150);

    // Two objects of the oblique hull, arranged, pass the check.
    std::vector<ObjectToPrint> objects = {make_LowObject(0, hulls[0]), make_LowObject(1, hulls[0])};
    std::vector<ScheduledPlate> plates;
    schedule_ObjectsForSequentialPrint(solver_configuration, printer_geometry, objects, plates);
    REQUIRE(!plates.empty());
    CHECK(
        !check_ScheduledObjectsForSequentialConflict(
             solver_configuration,
             printer_geometry,
             objects,
             plates
        )
             .has_value()
    );
}

TEST_CASE(
    "A point or a line keeps an area on the grid of the solver and the range is checked first",
    "[Sequential Arrangement Interface]"
)
{
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    SolverConfiguration solver_configuration(printer_geometry);

    // Points and lines become a rectangle at least a step wide, which contains them.
    for (const Slic3r::Points& points :
         std::vector<Slic3r::Points>{
             {Point(0, 0)},
             {Point(-10000000, -75000),
              Point(10000000, -75000),
              Point(10000000, 75000),
              Point(-10000000, 75000)},
             {Point(-10000000, 0), Point(10000000, 0)},
             {Point(-12345, 99999), Point(-12345, 99999)},
         })
    {
        const Slic3r::Polygon polygon = convert_PointsForSequentialSolver(points);
        REQUIRE(polygon.points.size() >= 3);
        CHECK(calc_PolygonArea(polygon) > 0.);
        for (const Point& point : points) {
            CHECK(
                Slic3r::Biz::Algorithms::Polygon::contains(
                    polygon,
                    Point(point.x() / SEQ_SLICER_SCALE_FACTOR, point.y() / SEQ_SLICER_SCALE_FACTOR),
                    true
                )
            );
        }
    }

    // A slanted line becomes a strip of a step or two along it, not its bounding box.
    const Slic3r::Polygon diagonal =
        convert_PointsForSequentialSolver({Point(0, 0), Point(50 * SEQ_TEST_MM, 50 * SEQ_TEST_MM)});
    std::printf(
        "Line of 50 x 50 mm on the grid: area %.0f steps, bounding box 250000\n",
        calc_PolygonArea(diagonal)
    );
    CHECK(calc_PolygonArea(diagonal) > 0.);
    CHECK(calc_PolygonArea(diagonal) <= 1001.);

    // A rectangle of 20 x 0.15 mm on the axis, without decimation, printed after a box that it
    // overlaps: the check reports the conflict.
    solver_configuration.decimation_precision = SEQ_DECIMATION_PRECISION_UNDEFINED;
    const Slic3r::Polygon thin                = make_RectanglePolygon(-10., -0.075, 10., 0.075);
    const SolverPolygons thin_polygons        = prepare_SolverPolygons(
        solver_configuration,
        printer_geometry,
        make_LowObject(1, thin),
        false
    );
    REQUIRE(thin_polygons.footprint.points.size() >= 3);
    CHECK(calc_PolygonArea(thin_polygons.footprint) > 0.);
    const SolverPolygons old_thin = prepare_LegacySolverPolygons(
        solver_configuration,
        printer_geometry,
        make_LowObject(1, thin)
    );
    std::printf(
        "Rectangle of 20 x 0.15 mm on the grid: %zu vertices, before: %zu vertices of area %.1f\n",
        thin_polygons.footprint.points.size(),
        old_thin.footprint.points.size(),
        calc_PolygonArea(old_thin.footprint)
    );
    std::vector<ObjectToPrint> objects =
        {make_LowObject(0, make_RectanglePolygon(-15., -15., 15., 15.)), make_LowObject(1, thin)};
    ScheduledPlate plate;
    plate.scheduled_objects.emplace_back(0, 100 * SEQ_TEST_MM, 100 * SEQ_TEST_MM);
    plate.scheduled_objects.emplace_back(1, 100 * SEQ_TEST_MM, 100 * SEQ_TEST_MM);
    CHECK(
        check_ScheduledObjectsForSequentialConflict(
            solver_configuration,
            printer_geometry,
            objects,
            {plate}
        )
            .has_value()
    );

    // Three points on a line about X = 1080 mm: out of the range of the zones, rejected before any
    // hull drops points.
    solver_configuration.decimation_precision = SolverConfiguration().decimation_precision;
    const Slic3r::Polygon far_line =
        make_UnitPolygon({{1079000000, 0}, {1080000000, 0}, {1081000000, 0}});
    std::vector<Slic3r::Polygon> convex_level_polygons, box_level_polygons;
    std::vector<std::vector<Slic3r::Polygon>> extruder_convex_level_polygons,
        extruder_box_level_polygons;
    CHECK_THROWS_AS(
        prepare_ExtruderPolygons(
            solver_configuration,
            printer_geometry,
            make_LowObject(2, far_line),
            convex_level_polygons,
            box_level_polygons,
            extruder_convex_level_polygons,
            extruder_box_level_polygons,
            false
        ),
        ObjectTooLargeException
    );

    // The zones of the overloads for printer types (which do not call prepare_ExtruderPolygons())
    // check the range of Clipper too.
    const Slic3r::Polygon far_box = make_RectanglePolygon(1070., -10., 1090., 10.);
    std::vector<Slic3r::Polygon> unreachable_polygons;
    CHECK_THROWS_AS(
        prepare_UnreachableZonePolygons(
            solver_configuration,
            {far_box, far_box},
            {far_box, far_box},
            {{}, {}},
            {{}, {}},
            SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK3S,
            SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK3S,
            unreachable_polygons
        ),
        ObjectTooLargeException
    );
}

TEST_CASE(
    "The margin of the check changes continuously with the points",
    "[Sequential Arrangement Interface]"
)
{
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);
    const double tolerance = SolverConfiguration::convert_DecimationPrecision2Tolerance(
        solver_configuration.decimation_precision
    );
    const coord_t mm = SEQ_TEST_MM;

    // A square of 20 mm with a point at the middle of the top edge, inside, on it and outside by
    // a unit: the margin and the polygon of the check stay (they jumped by 1.11 mm before).
    std::vector<double> margins;
    std::vector<BoundingBox> boxes;
    for (const coord_t offset : {-1, 0, 1, 1000}) {
        Slic3r::Polygon polygon = make_UnitPolygon(
            {{-10 * mm, -10 * mm},
             {10 * mm, -10 * mm},
             {10 * mm, 10 * mm},
             {0, 10 * mm + offset},
             {-10 * mm, 10 * mm}}
        );
        margins.push_back(calc_PolygonSequentialEnvelopeMargin(tolerance, polygon));
        Slic3r::Polygon check_polygon;
        prepare_PolygonForSequentialSolver(solver_configuration, polygon, check_polygon, false);
        boxes.push_back(get_extents(check_polygon));
        std::printf(
            "Square with a point %ld units off the top edge: margin %.6f mm, check box %.6f mm\n",
            long(offset),
            margins.back() / mm,
            boxes.back().max.y() / double(mm)
        );
    }
    for (size_t i = 1; i < margins.size(); ++i) {
        // A point a micrometer off the edge cuts a micrometer deep: 3.4 micrometers of margin.
        CHECK(std::abs(margins[i] - margins[0]) <= 0.005 * mm);
        CHECK(std::abs(boxes[i].max.y() - boxes[0].max.y()) <= 0.007 * mm);
    }
    CHECK(margins[0] == 0.);

    // Boxes of sides of at least 2 sqrt(2) tolerances get no margin at any rotation, round hulls
    // with vertices closer than the decimation keeps (so not a 24-gon of 150 mm) the full one; a
    // box of 1.5 mm, whose corners the decimation can cut (each within 1.06 mm of the chord of its
    // neighbors), the full one too.
    for (int step = 0; step < 24; ++step) {
        const double rotation = M_PI / 2. * step / 24.;
        for (const double side : {2., 20., 150.}) {
            Slic3r::Polygon box;
            for (int i = 0; i < 4; ++i) {
                const double angle = rotation + M_PI / 4. + M_PI / 2. * i;
                box.points.emplace_back(
                    coord_t(std::llround(side / std::sqrt(2.) * std::cos(angle) * mm)),
                    coord_t(std::llround(side / std::sqrt(2.) * std::sin(angle) * mm))
                );
            }
            INFO("box of " << side << " mm rotated by " << rotation);
            CHECK(calc_PolygonSequentialEnvelopeMargin(tolerance, box) == 0.);
        }
    }
    const double full = tolerance * SEQ_POLYGON_ENVELOPE_MARGIN;
    CHECK(
        calc_PolygonSequentialEnvelopeMargin(
            tolerance,
            make_RectanglePolygon(-0.75, -0.75, 0.75, 0.75)
        )
        == Catch::Approx(full)
    );
    for (const int vertices : {64, 101, 154}) {
        for (const double radius : {5., 33.95, 52.5, 150.}) {
            INFO(vertices << " vertices of radius " << radius);
            CHECK(
                calc_PolygonSequentialEnvelopeMargin(
                    tolerance,
                    make_EllipsePolygon(vertices, radius, radius, 0.2)
                )
                == Catch::Approx(full)
            );
        }
    }

    // Without margin, the check still contains the old polygon on the grid, which may be a step
    // smaller: a square of half side 10.049749 mm is 10.0 mm before and 10.1 mm now.
    const ObjectToPrint grid_box =
        make_LowObject(0, make_RectanglePolygon(-10.049749, -10.049749, 10.049749, 10.049749));
    const SolverPolygons check =
        prepare_SolverPolygons(solver_configuration, printer_geometry, grid_box, false);
    const SolverPolygons legacy =
        prepare_LegacySolverPolygons(solver_configuration, printer_geometry, grid_box);
    CHECK(cover_Polygon({check.footprint}, legacy.footprint));
    const BoundingBox
        check_box  = get_extents(check.footprint),
        legacy_box = get_extents(legacy.footprint);
    std::printf(
        "Square of half side 10.049749 mm on the grid: before %ld..%ld, now %ld..%ld steps\n",
        long(legacy_box.min.x()),
        long(legacy_box.max.x()),
        long(check_box.min.x()),
        long(check_box.max.x())
    );
    CHECK(check_box.max.x() - legacy_box.max.x() <= 1);
}

TEST_CASE(
    "The arrangement grows within the bounds of the object",
    "[Sequential Arrangement Interface]"
)
{
    const coord_t mm                       = SEQ_TEST_MM;
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);

    // The growth of the arrangement is about the center of the object and bounded by its box, as
    // before the envelope (it reached 11.98 mm beyond the object, when the box of the check bounded
    // it, against 2.70 mm before).
    const Slic3r::Polygon hull = make_UnitPolygon(
        {{251379, 6669346},
         {3720978, 7023338},
         {6604696, 8058875},
         {9780977, 9835543},
         {2516155, 8384562},
         {442403, 6949029}}
    );
    Slic3r::Polygon arrange_polygon, old_arrange_polygon;
    prepare_PolygonForSequentialSolver(solver_configuration, hull, arrange_polygon, true);
    decimate_PolygonForSequentialSolver(solver_configuration, hull, old_arrange_polygon, true);
    const BoundingBox hull_box = get_extents(hull);
    const double extension = double(get_extents(arrange_polygon).max.x() - hull_box.max.x()) / mm;
    const double old_extension =
        double(get_extents(old_arrange_polygon).max.x() - hull_box.max.x()) / mm;
    std::printf(
        "Right edge of the arrangement beyond the object: %.3f mm, before %.3f mm\n",
        extension,
        old_extension
    );
    CHECK(extension <= double(calc_PolygonDecimationMaxExtension(hull_box)) / mm + 0.2);

    // The polygon of the check is larger than before, so its zones reach the range of Clipper
    // sooner: a rectangle of 20 x 1 mm at X = 1020 mm with a slice reaching 43.626288 mm passed the
    // range exactly before and is out of it by 0.51 mm now, 1073 mm from the origin.
    PrinterGeometry far_geometry;
    far_geometry.plate              = make_RectanglePolygon(0., 0., 2000., 2000.);
    far_geometry.convex_heights     = {0};
    far_geometry.extruder_slices[0] = {make_RectanglePolygon(-43.626288, -10., 10., 10.)};
    const SolverConfiguration far_configuration(far_geometry);
    ObjectToPrint far_object;
    far_object.id             = 0;
    far_object.total_height   = mm;
    far_object.pgns_at_height = {{0, make_RectanglePolygon(1010., -0.5, 1030., 0.5)}};
    std::vector<Slic3r::Polygon> convex_level_polygons, box_level_polygons;
    std::vector<std::vector<Slic3r::Polygon>> extruder_convex_level_polygons,
        extruder_box_level_polygons;
    CHECK_THROWS_AS(
        prepare_ExtruderPolygons(
            far_configuration,
            far_geometry,
            far_object,
            convex_level_polygons,
            box_level_polygons,
            extruder_convex_level_polygons,
            extruder_box_level_polygons,
            false
        ),
        ObjectTooLargeException
    );
}

TEST_CASE(
    "The solver polygons are convex and the preparation is reported",
    "[Sequential Arrangement Interface]"
)
{
    const coord_t mm = SEQ_TEST_MM;
    // Close vertices along an oblique line near the grid: the conversion keeps a convex polygon.
    Slic3r::Points points;
    for (int i = 0; i < 40; ++i) {
        points.emplace_back(coord_t(i * 70001 + 3), coord_t(i * 29999 + 99997));
    }
    points.emplace_back(0, 5 * mm);
    const Slic3r::Polygon polygon = convert_PointsForSequentialSolver(points);
    REQUIRE(polygon.points.size() >= 3);
    for (size_t i = 0; i < polygon.points.size(); ++i) {
        const Point& a = polygon.points[i];
        const Point& b = polygon.points[(i + 1) % polygon.points.size()];
        const Point& c = polygon.points[(i + 2) % polygon.points.size()];
        CHECK(
            int64_t(b.x() - a.x()) * (c.y() - b.y()) - int64_t(b.y() - a.y()) * (c.x() - b.x()) > 0
        );
    }

    // Vertex counts and times of the preparation and of the check for dense circles and the
    // objects of the reported project.
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);
    std::vector<ObjectToPrint> objects = make_TallAndShortObjects();
    objects.push_back(make_LowObject(2, make_EllipsePolygon(128, 5., 5., 0.)));
    objects.push_back(make_LowObject(3, make_EllipsePolygon(128, 33.95, 33.95, 0.)));
    for (const ObjectToPrint& object : objects) {
        const auto start = std::chrono::steady_clock::now();
        const SolverPolygons check =
            prepare_SolverPolygons(solver_configuration, printer_geometry, object, false);
        const auto middle = std::chrono::steady_clock::now();
        const SolverPolygons arrange =
            prepare_SolverPolygons(solver_configuration, printer_geometry, object, true);
        const auto end = std::chrono::steady_clock::now();
        const SolverPolygons legacy =
            prepare_LegacySolverPolygons(solver_configuration, printer_geometry, object);
        const auto count = [](const SolverPolygons& polygons)
        {
            size_t zone_vertices = 0;
            for (const Slic3r::Polygon& zone : polygons.zones) {
                zone_vertices += zone.points.size();
            }
            return std::to_string(polygons.footprint.points.size())
                + " + "
                + std::to_string(polygons.zones.size())
                + " zones of "
                + std::to_string(zone_vertices);
        };
        std::printf(
            "Object %d: vertices before %s, check %s (%.2f ms), arrangement %s (%.2f ms)\n",
            object.id,
            count(legacy).c_str(),
            count(check).c_str(),
            std::chrono::duration<double, std::milli>(middle - start).count(),
            count(arrange).c_str(),
            std::chrono::duration<double, std::milli>(end - middle).count()
        );
    }
    ScheduledPlate plate;
    plate.scheduled_objects.emplace_back(0, 86 * mm, coord_t(82.4 * mm));
    plate.scheduled_objects.emplace_back(1, coord_t(181.906428 * mm), coord_t(156.1 * mm));
    const auto start = std::chrono::steady_clock::now();
    const bool conflict =
        check_ScheduledObjectsForSequentialConflict(
            solver_configuration,
            printer_geometry,
            make_TallAndShortObjects(),
            {plate}
        )
            .has_value();
    const auto middle = std::chrono::steady_clock::now();
    const bool legacy_conflict =
        check_LegacyConflict(
            solver_configuration,
            printer_geometry,
            make_TallAndShortObjects(),
            plate
        )
            .has_value();
    const auto end = std::chrono::steady_clock::now();
    std::printf(
        "Check of the reported plate: %.2f ms (conflict %d), before %.2f ms (conflict %d)\n",
        std::chrono::duration<double, std::milli>(middle - start).count(),
        int(conflict),
        std::chrono::duration<double, std::milli>(end - middle).count(),
        int(legacy_conflict)
    );
    CHECK(conflict);
}

TEST_CASE("The margin of a dense hull takes bounded work", "[Sequential Arrangement Interface]")
{
    // The estimate of the cut depth evaluates a bounded number of chords and scans the points a
    // bounded number of times, whatever the number of vertices; the preparation of hulls of
    // thousands of vertices (finely tessellated round parts) stays in milliseconds.
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);
    const double tolerance = SolverConfiguration::convert_DecimationPrecision2Tolerance(
        solver_configuration.decimation_precision
    );
    const size_t spans        = std::size(SEQ_POLYGON_CUT_HALF_SPANS);
    const size_t windows      = size_t(SEQ_POLYGON_CUT_DIRECTIONS) * spans;
    const size_t chords_bound = windows * SEQ_POLYGON_CUT_CANDIDATES * SEQ_POLYGON_CUT_CANDIDATES;
    const auto milliseconds   = [](auto start, auto end)
    { return std::chrono::duration<double, std::milli>(end - start).count(); };
    for (const auto& [vertices, radius] : std::vector<
             std::pair<int, double>>{{64, 30.}, {1024, 30.}, {2048, 5.}, {4096, 30.}, {4096, 150.}})
    {
        INFO(vertices << " vertices of radius " << radius);
        const Slic3r::Polygon polygon = make_EllipsePolygon(vertices, radius, radius, 0.1);
        SequentialCutDepthWork work;
        const auto start      = std::chrono::steady_clock::now();
        const double depth    = calc_PolygonSequentialCutDepth(tolerance, polygon, &work);
        const auto margin_end = std::chrono::steady_clock::now();
        Slic3r::Polygon check_polygon, arrange_polygon, legacy_polygon;
        prepare_PolygonForSequentialSolver(solver_configuration, polygon, check_polygon, false);
        const auto check_end = std::chrono::steady_clock::now();
        prepare_PolygonForSequentialSolver(solver_configuration, polygon, arrange_polygon, true);
        const auto arrange_end = std::chrono::steady_clock::now();
        decimate_PolygonForSequentialSolver(tolerance, polygon, legacy_polygon, false);
        const auto legacy_end = std::chrono::steady_clock::now();
        std::printf(
            "Dense hull of %d vertices, radius %.0f mm: cut depth %.3f mm (%zu chords, %zu point "
            "visits, %.2f ms), prepare check %.2f ms, arrangement %.2f ms, before %.3f ms\n",
            vertices,
            radius,
            depth / SEQ_TEST_MM,
            work.chords,
            work.point_visits,
            milliseconds(start, margin_end),
            milliseconds(margin_end, check_end),
            milliseconds(check_end, arrange_end),
            milliseconds(arrange_end, legacy_end)
        );
        CHECK(work.chords <= chords_bound);
        CHECK(work.point_visits == 2 * windows * polygon.points.size());
        // Dense and round: the full margin (64 vertices of 30 mm, 2.9 mm apart, get 0.89 of it).
        if (vertices >= 1024)
            CHECK(
                calc_PolygonSequentialEnvelopeMargin(tolerance, polygon)
                == Catch::Approx(tolerance * SEQ_POLYGON_ENVELOPE_MARGIN)
            );
    }
    // Points on a line (no hull of 3 vertices, which a convex hull of a mesh does not give, but a
    // caller may pass): the support of the two extremes, so the work stays bounded as well.
    for (const auto& [count, slope] : std::vector<std::pair<int, int>>{{20000, 1}, {4096, 0}}) {
        Slic3r::Polygon line;
        for (int i = 0; i < count; ++i) {
            line.points.emplace_back(coord_t(i) * 1000, coord_t(i) * 1000 * slope);
        }
        SequentialCutDepthWork work;
        const auto start   = std::chrono::steady_clock::now();
        const double depth = calc_PolygonSequentialCutDepth(tolerance, line, &work);
        const auto end     = std::chrono::steady_clock::now();
        std::printf(
            "Line of %d points%s: cut depth %.3f mm (%zu chords, %zu point visits, %.2f ms)\n",
            count,
            slope != 0 ? " on a diagonal" : "",
            depth / SEQ_TEST_MM,
            work.chords,
            work.point_visits,
            milliseconds(start, end)
        );
        CHECK(work.chords <= chords_bound);
        CHECK(work.point_visits == 2 * windows * line.points.size());
    }
}

TEST_CASE("The margin of a box tapers between 1.6 and 2.5 mm", "[Sequential Arrangement Interface]")
{
    // The margin of squares at 48 rotations by their side: the full margin up to about 1.6 mm,
    // decreasing to almost none at 2 sqrt(2) tolerances (1.84 mm) and to none from 2.5 mm. The
    // values are those of the description of the margin.
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);
    const double tolerance = SolverConfiguration::convert_DecimationPrecision2Tolerance(
        solver_configuration.decimation_precision
    );
    const double full = tolerance * SEQ_POLYGON_ENVELOPE_MARGIN;
    for (int hundredths = 140; hundredths <= 260; hundredths += 5) {
        const double side = hundredths / 100.;
        double smallest = full, largest = 0.;
        for (int step = 0; step < 48; ++step) {
            const double rotation = M_PI / 2. * step / 48.;
            Slic3r::Polygon box;
            for (int i = 0; i < 4; ++i) {
                const double angle = rotation + M_PI / 4. + M_PI / 2. * i;
                box.points.emplace_back(
                    coord_t(std::llround(side / std::sqrt(2.) * std::cos(angle) * SEQ_TEST_MM)),
                    coord_t(std::llround(side / std::sqrt(2.) * std::sin(angle) * SEQ_TEST_MM))
                );
            }
            const double margin = calc_PolygonSequentialEnvelopeMargin(tolerance, box);
            smallest            = std::min(smallest, margin);
            largest             = std::max(largest, margin);
        }
        std::printf(
            "Square of %.2f mm: margin %.4f to %.4f mm\n",
            side,
            smallest / SEQ_TEST_MM,
            largest / SEQ_TEST_MM
        );
        if (side <= 1.55) {
            CHECK(smallest == Catch::Approx(full));
        }
        if (side >= 1.85) {
            CHECK(largest <= 0.002 * SEQ_TEST_MM);
        }
        if (side >= 2.5) {
            CHECK(largest == 0.);
        }
    }
}

TEST_CASE(
    "The arrangement polygon is wider than before by the margins and a growth step",
    "[Sequential Arrangement Interface]"
)
{
    // The arrangement rejects an object whose polygon does not fit the bed. The polygon now grows
    // until it contains the polygon of the check, which reaches beyond the grown hull by the margin
    // on each side (round objects) and by 2 units of slack (boxes too), so it is wider than before
    // by the margins and up to two growth steps (1 % of the size) for round objects, by up to two
    // growth steps for boxes.
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);
    const double tolerance = SolverConfiguration::convert_DecimationPrecision2Tolerance(
        solver_configuration.decimation_precision
    );
    const double margin = tolerance * SEQ_POLYGON_ENVELOPE_MARGIN;
    for (const auto& [name, polygon] :
         std::vector<std::pair<std::string, Slic3r::Polygon>>{
             {"circle of 20 mm", make_EllipsePolygon(128, 10., 10., 0.1)},
             {"circle of 100 mm", make_EllipsePolygon(128, 50., 50., 0.1)},
             {"circle of 200 mm", make_EllipsePolygon(256, 100., 100., 0.1)},
             {"circle of 240 mm", make_EllipsePolygon(512, 120., 120., 0.1)},
             {"box of 20 mm", make_RectanglePolygon(-10., -10., 10., 10.)},
             {"box of 200 mm", make_RectanglePolygon(-100., -100., 100., 100.)}
         })
    {
        INFO(name);
        Slic3r::Polygon arrange_polygon, legacy_polygon;
        prepare_PolygonForSequentialSolver(solver_configuration, polygon, arrange_polygon, true);
        decimate_PolygonForSequentialSolver(tolerance, polygon, legacy_polygon, true);
        const BoundingBox arrange_box = get_extents(arrange_polygon);
        const BoundingBox legacy_box  = get_extents(legacy_polygon);
        const double wider_x =
            double(
                (arrange_box.max.x() - arrange_box.min.x())
                - (legacy_box.max.x() - legacy_box.min.x())
            )
            / SEQ_TEST_MM;
        const double wider_y =
            double(
                (arrange_box.max.y() - arrange_box.min.y())
                - (legacy_box.max.y() - legacy_box.min.y())
            )
            / SEQ_TEST_MM;
        std::printf(
            "Arrangement polygon of a %s: %.3f x %.3f mm, before %.3f x %.3f mm, wider by %.3f / %.3f mm\n",
            name.c_str(),
            double((arrange_box.max.x() - arrange_box.min.x())) / SEQ_TEST_MM,
            double((arrange_box.max.y() - arrange_box.min.y())) / SEQ_TEST_MM,
            double((legacy_box.max.x() - legacy_box.min.x())) / SEQ_TEST_MM,
            double((legacy_box.max.y() - legacy_box.min.y())) / SEQ_TEST_MM,
            wider_x,
            wider_y
        );
        const double steps = 2.
            * (SEQ_POLYGON_DECIMATION_GROW_FACTOR - 1.)
            * double(legacy_box.max.x() - legacy_box.min.x())
            / SEQ_TEST_MM;
        const double bound =
            name.rfind("box", 0) == 0 ? steps + 0.01 : 2. * margin / SEQ_TEST_MM + steps + 0.1;
        CHECK(wider_x >= 0.);
        CHECK(wider_x <= bound);
        CHECK(wider_y <= bound);
    }
}

TEST_CASE(
    "Under noise the check polygon may turn but always covers the hull and the old polygon",
    "[Sequential Arrangement Interface]"
)
{
    // A centrally symmetric hexagon, whose decimation keeps 4 to 6 vertices under noise of a unit
    // (1e-6 mm): the check polygon follows the old polygon where it reaches beyond the envelope,
    // so it moves, but for every input it contains the hull and the old polygon of that input, so
    // a verdict can change between noisy inputs only between two polygons that both cover the
    // object (never to a polygon smaller than the object).
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);
    const double tolerance = SolverConfiguration::convert_DecimationPrecision2Tolerance(
        solver_configuration.decimation_precision
    );
    const Slic3r::Polygon hexagon = make_UnitPolygon(
        {{-3224558, 265986},
         {-2310559, -788222},
         {913999, -1054209},
         {3224558, -265986},
         {2310559, 788222},
         {-913999, 1054209}}
    );
    Slic3r::Polygon reference;
    prepare_PolygonForSequentialSolver(solver_configuration, hexagon, reference, false);
    const BoundingBox reference_box = get_extents(reference);
    std::mt19937 generator(707);
    coord_t largest_move = 0;
    std::set<size_t> decimated_sizes;
    for (int seed = 0; seed < 200; ++seed) {
        Slic3r::Polygon noisy = hexagon;
        for (Point& point : noisy.points) {
            const coord_t dx = draw_Noise(generator, 1);
            const coord_t dy = draw_Noise(generator, 1);
            point += Point(dx, dy);
        }
        Slic3r::Polygon check_polygon, decimated_polygon;
        prepare_PolygonForSequentialSolver(solver_configuration, noisy, check_polygon, false);
        decimate_PolygonForSequentialSolver(tolerance, noisy, decimated_polygon, false);
        decimated_sizes.insert(decimated_polygon.points.size());
        for (const Point& point : noisy.points) {
            CHECK(Slic3r::Biz::Algorithms::Polygon::contains(check_polygon, point, true));
        }
        for (const Point& point : decimated_polygon.points) {
            CHECK(Slic3r::Biz::Algorithms::Polygon::contains(check_polygon, point, true));
        }
        const BoundingBox box = get_extents(check_polygon);
        largest_move          = std::max(
            {largest_move,
                      std::abs(box.min.x() - reference_box.min.x()),
                      std::abs(box.min.y() - reference_box.min.y()),
                      std::abs(box.max.x() - reference_box.max.x()),
                      std::abs(box.max.y() - reference_box.max.y())}
        );
    }
    std::printf(
        "Hexagon under noise of 1e-6 mm: decimated to %zu to %zu vertices, the check box moves by up to %.3f mm\n",
        *decimated_sizes.begin(),
        *decimated_sizes.rbegin(),
        double(largest_move) / SEQ_TEST_MM
    );
}

TEST_CASE(
    "An object that fits the plate only alone is arranged alone on a plate, centred",
    "[Sequential Arrangement Interface]"
)
{
    // A round object 4 mm smaller than the plate of 250 x 220 mm: its polygon of the arrangement,
    // grown by the margin and the growth steps, does not fit the plate, its own polygon does. Alone
    // on a plate, it needs no clearance to other objects.
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);
    const coord_t mm          = SEQ_TEST_MM;
    const ObjectToPrint round = make_LowObject(3, make_EllipsePolygon(128, 108., 108., 0.));
    CHECK_THROWS_AS(
        prepare_SolverPolygons(solver_configuration, printer_geometry, round, true),
        ObjectTooLargeException
    );
    CHECK_NOTHROW(prepare_SolverPolygons(solver_configuration, printer_geometry, round, false));

    const auto check_centred{
        [&](const ScheduledObject& placed)
        {
            const BoundingBox box = get_extents(round.pgns_at_height.front().second);
            CHECK(std::abs(placed.x + (box.min.x() + box.max.x()) / 2 - 125 * mm) <= 1);
            CHECK(std::abs(placed.y + (box.min.y() + box.max.y()) / 2 - 110 * mm) <= 1);
        }
    };

    // Alone.
    std::vector<ScheduledPlate> plates;
    schedule_ObjectsForSequentialPrint(solver_configuration, printer_geometry, {round}, plates);
    REQUIRE(plates.size() == 1);
    REQUIRE(plates[0].scheduled_objects.size() == 1);
    CHECK(plates[0].scheduled_objects[0].id == 3);
    check_centred(plates[0].scheduled_objects[0]);
    CHECK(
        !check_ScheduledObjectsForSequentialConflict(
             solver_configuration,
             printer_geometry,
             {round},
             plates
        )
             .has_value()
    );

    // With small objects that fit: they are arranged on the first plate, the round object alone on
    // the last one.
    const std::vector<ObjectToPrint> objects = {
        make_LowObject(0, make_RectanglePolygon(-10., -10., 10., 10.)),
        make_LowObject(1, make_RectanglePolygon(-10., -10., 10., 10.)),
        round,
        make_LowObject(2, make_RectanglePolygon(-10., -10., 10., 10.)),
    };
    plates.clear();
    schedule_ObjectsForSequentialPrint(solver_configuration, printer_geometry, objects, plates);
    REQUIRE(plates.size() == 2);
    CHECK(plates[0].scheduled_objects.size() == 3);
    for (const ScheduledObject& placed : plates[0].scheduled_objects) {
        CHECK(placed.id != 3);
    }
    REQUIRE(plates[1].scheduled_objects.size() == 1);
    CHECK(plates[1].scheduled_objects[0].id == 3);
    check_centred(plates[1].scheduled_objects[0]);
    CHECK(
        !check_ScheduledObjectsForSequentialConflict(
             solver_configuration,
             printer_geometry,
             objects,
             plates
        )
             .has_value()
    );

    // A glued chain of which only some objects fit only alone goes alone as a whole, in order.
    std::vector<ObjectToPrint> glued =
        {round, make_LowObject(0, make_RectanglePolygon(-10., -10., 10., 10.))};
    glued[0].glued_to_next = true;
    plates.clear();
    schedule_ObjectsForSequentialPrint(solver_configuration, printer_geometry, glued, plates);
    REQUIRE(plates.size() == 2);
    REQUIRE(plates[0].scheduled_objects.size() == 1);
    REQUIRE(plates[1].scheduled_objects.size() == 1);
    CHECK(plates[0].scheduled_objects[0].id == 3);
    CHECK(plates[1].scheduled_objects[0].id == 0);

    // An object larger than the plate is too large alone as well.
    const ObjectToPrint larger = make_LowObject(4, make_EllipsePolygon(128, 110.5, 110.5, 0.));
    plates.clear();
    CHECK_THROWS_AS(
        schedule_ObjectsForSequentialPrint(
            solver_configuration,
            printer_geometry,
            {larger},
            plates
        ),
        ObjectTooLargeException
    );
}

TEST_CASE(
    "Objects that fit the plate only alone: chains, plate size, origin and range",
    "[Sequential Arrangement Interface]"
)
{
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);
    const coord_t mm = SEQ_TEST_MM;
    const auto round{
        [](int id) { return make_LowObject(id, make_EllipsePolygon(128, 108., 108., 0.)); }
    };
    const auto schedule{
        [&](const PrinterGeometry& geometry, const std::vector<ObjectToPrint>& objects)
        {
            std::vector<ScheduledPlate> plates;
            schedule_ObjectsForSequentialPrint(
                SolverConfiguration(geometry),
                geometry,
                objects,
                plates
            );
            return plates;
        }
    };
    const auto ids{
        [](const std::vector<ScheduledPlate>& plates)
        {
            std::vector<int> out;
            for (const ScheduledPlate& plate : plates) {
                REQUIRE(plate.scheduled_objects.size() == 1);
                out.push_back(plate.scheduled_objects[0].id);
            }
            return out;
        }
    };

    SECTION("Two objects alone, and no other: a plate each, in the order of the input")
    {
        const std::vector<ScheduledPlate> plates = schedule(printer_geometry, {round(7), round(5)});
        CHECK(ids(plates) == std::vector<int>{7, 5});
    }

    SECTION("A glued chain of objects that fit only alone: consecutive plates after the others")
    {
        std::vector<ObjectToPrint> objects = {
            round(1),
            round(2),
            make_LowObject(9, make_RectanglePolygon(-10., -10., 10., 10.)),
            round(3),
        };
        objects[0].glued_to_next = true;
        objects[1].glued_to_next = true;
        objects[2].glued_to_next = false;
        // The chain is 1, 2 and the square 9: alone as a whole, then 3 alone.
        CHECK(ids(schedule(printer_geometry, objects)) == std::vector<int>{1, 2, 9, 3});
        // A chain with an object that does not fit alone is too large.
        std::vector<ObjectToPrint> larger = {
            round(1),
            make_LowObject(2, make_EllipsePolygon(128, 110.5, 110.5, 0.)),
        };
        larger[0].glued_to_next = true;
        CHECK_THROWS_AS(schedule(printer_geometry, larger), ObjectTooLargeException);
        // The chain 1, 2, 3 without the square, which goes to the solver.
        std::swap(objects[2], objects[3]);
        const std::vector<ScheduledPlate> plates = schedule(printer_geometry, objects);
        REQUIRE(plates.size() == 4);
        REQUIRE(plates[0].scheduled_objects.size() == 1);
        CHECK(plates[0].scheduled_objects[0].id == 9);
        CHECK(ids({plates.begin() + 1, plates.end()}) == std::vector<int>{1, 2, 3});
        CHECK(
            !check_ScheduledObjectsForSequentialConflict(
                 solver_configuration,
                 printer_geometry,
                 objects,
                 plates
            )
                 .has_value()
        );
    }

    SECTION("A glued chain of instances that differ: one fits only alone, so all go alone")
    {
        // The instances of a box of 217 x 20 mm on the plate of 250 x 220 mm, the second one
        // rotated by 90 degrees: along Y, it is within the band where it fits only alone.
        std::vector<ObjectToPrint> objects = {
            make_LowObject(1, make_RectanglePolygon(-108.5, -10., 108.5, 10.)),
            make_LowObject(2, make_RectanglePolygon(-10., -108.5, 10., 108.5)),
            make_LowObject(9, make_RectanglePolygon(-10., -10., 10., 10.)),
        };
        objects[0].glued_to_next = true;
        CHECK(check_ObjectFitsSharedPlate(solver_configuration, printer_geometry, objects[0]));
        CHECK(!check_ObjectFitsSharedPlate(solver_configuration, printer_geometry, objects[1]));
        const std::vector<ScheduledPlate> plates = schedule(printer_geometry, objects);
        REQUIRE(plates.size() == 3);
        REQUIRE(plates[0].scheduled_objects.size() == 1);
        CHECK(plates[0].scheduled_objects[0].id == 9);
        CHECK(ids({plates.begin() + 1, plates.end()}) == std::vector<int>{1, 2});
        CHECK(
            !check_ScheduledObjectsForSequentialConflict(
                 solver_configuration,
                 printer_geometry,
                 objects,
                 plates
            )
                 .has_value()
        );
    }

    SECTION("An object of exactly the plate size fits, one unit more does not")
    {
        const ObjectToPrint exact =
            make_LowObject(1, make_RectanglePolygon(-125., -110., 125., 110.));
        const std::vector<ScheduledPlate> plates = schedule(printer_geometry, {exact});
        REQUIRE(ids(plates) == std::vector<int>{1});
        CHECK(plates[0].scheduled_objects[0].x == 125 * mm);
        CHECK(plates[0].scheduled_objects[0].y == 110 * mm);

        Slic3r::Polygon wider = make_RectanglePolygon(-125., -110., 125., 110.);
        wider.points[1].x() += 1;
        wider.points[2].x() += 1;
        CHECK_THROWS_AS(
            schedule(printer_geometry, {make_LowObject(1, wider)}),
            ObjectTooLargeException
        );
    }

    SECTION("A plate off the origin: centred on it")
    {
        PrinterGeometry offset_geometry          = printer_geometry;
        offset_geometry.plate                    = make_RectanglePolygon(100., 50., 350., 270.);
        const std::vector<ScheduledPlate> plates = schedule(offset_geometry, {round(1)});
        REQUIRE(ids(plates) == std::vector<int>{1});
        const BoundingBox box = get_extents(round(1).pgns_at_height.front().second);
        CHECK(
            std::abs(plates[0].scheduled_objects[0].x + (box.min.x() + box.max.x()) / 2 - 225 * mm)
            <= 1
        );
        CHECK(
            std::abs(plates[0].scheduled_objects[0].y + (box.min.y() + box.max.y()) / 2 - 160 * mm)
            <= 1
        );
    }

    SECTION("An object out of the range of the unreachable zones is not placed alone")
    {
        // A box of 20 mm fits the plate, but at 1070 mm from the origin its zones leave the range
        // of the coordinates of Clipper.
        const ObjectToPrint far = make_LowObject(1, make_RectanglePolygon(1070., 0., 1090., 20.));
        CHECK_THROWS_AS(schedule(printer_geometry, {far}), ObjectTooLargeException);
    }
}

TEST_CASE(
    "An object fits a shared plate exactly when the solver places it with another one",
    "[Sequential Arrangement Interface]"
)
{
    // check_ObjectFitsSharedPlate() against the schedule of the object with a small square: true
    // when both share the first plate, false when the object goes alone or is too large.
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);
    const std::vector<std::pair<std::string, Slic3r::Polygon>> shapes = {
        {"round of 100 mm", make_EllipsePolygon(128, 50., 50., 0.)},
        {"round of 216 mm", make_EllipsePolygon(128, 108., 108., 0.)},
        {"round of 221 mm", make_EllipsePolygon(128, 110.5, 110.5, 0.)},
        {"box of 100 x 20 mm", make_RectanglePolygon(-50., -10., 50., 10.)},
        {"box of 248 x 20 mm", make_RectanglePolygon(-124., -10., 124., 10.)},
        {"box of 251 x 20 mm", make_RectanglePolygon(-125.5, -10., 125.5, 10.)},
        {"box of 20 mm far from the origin", make_RectanglePolygon(1070., 0., 1090., 20.)},
    };
    std::vector<bool> fits;
    for (const auto& [name, shape] : shapes) {
        INFO(name);
        const ObjectToPrint object = make_LowObject(1, shape);
        const bool shared =
            check_ObjectFitsSharedPlate(solver_configuration, printer_geometry, object);
        bool together = false;
        try {
            std::vector<ScheduledPlate> plates;
            schedule_ObjectsForSequentialPrint(
                solver_configuration,
                printer_geometry,
                {object, make_LowObject(2, make_RectanglePolygon(-5., -5., 5., 5.))},
                plates
            );
            together = !plates.empty() && plates[0].scheduled_objects.size() == 2;
        } catch (const ObjectTooLargeException&) {
        }
        CHECK(shared == together);
        fits.push_back(shared);
    }
    CHECK(fits == std::vector<bool>{true, false, false, true, false, false, false});
}
