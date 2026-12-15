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
#include <algorithm>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <utility>
#include <vector>
#include <chrono>
#include <cmath>
#include <optional>
#include <set>
#include <random>
#include <string>
#include <tuple>

#include "seq_slic3r_types.hpp"
#include "Slic3r/Biz/Algorithms/ClipperUtils.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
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

TEST_CASE(
    "An object out of the range where it is is solved as its mesh translated by whole solver steps",
    "[Sequential Arrangement Interface]"
)
{
    const coord_t mm  = 1000000;
    const auto square = [](const Point& center, const coord_t half)
    {
        return Slic3r::Polygon{
            Point(center.x() - half, center.y() - half),
            Point(center.x() + half, center.y() - half),
            Point(center.x() + half, center.y() + half),
            Point(center.x() - half, center.y() + half)
        };
    };
    const auto object = [](const int id, const Slic3r::Polygon& polygon)
    {
        ObjectToPrint object_to_print;
        object_to_print.id           = id;
        object_to_print.total_height = 10 * mm;
        object_to_print.pgns_at_height.emplace_back(0, polygon);
        return object_to_print;
    };

    struct Prepared
    {
        ObjectShift shift;
        Slic3r::Polygon polygon;
        std::vector<Slic3r::Polygon> zones;
    };

    // The solver polygon and zones of an object, in solver steps, moved back by the shift.
    const auto prepare =
        [](const SolverConfiguration& solver_configuration,
           const PrinterGeometry& printer_geometry,
           const ObjectToPrint& object_to_print,
           const bool extra_safety,
           const bool about_center)
    {
        std::vector<Slic3r::Polygon> convex, box;
        std::vector<std::vector<Slic3r::Polygon>> extruder_convex, extruder_box;
        Prepared prepared;
        if (about_center) {
            prepared.shift = prepare_ExtruderPolygonsAboutCenter(
                solver_configuration,
                printer_geometry,
                object_to_print,
                convex,
                box,
                extruder_convex,
                extruder_box,
                extra_safety
            );
        } else {
            prepare_ExtruderPolygons(
                solver_configuration,
                printer_geometry,
                object_to_print,
                convex,
                box,
                extruder_convex,
                extruder_box,
                extra_safety
            );
        }
        prepare_ObjectPolygons(
            solver_configuration,
            convex,
            box,
            extruder_convex,
            extruder_box,
            prepared.polygon,
            prepared.zones
        );
        const Point back(
            coord_t(prepared.shift.x / SEQ_SLICER_SCALE_FACTOR),
            coord_t(prepared.shift.y / SEQ_SLICER_SCALE_FACTOR)
        );
        for (Point& point : prepared.polygon.points) {
            point += back;
        }
        for (Slic3r::Polygon& zone : prepared.zones) {
            for (Point& point : zone.points) {
                point += back;
            }
        }
        return prepared;
    };

    PrinterGeometry printer_geometry;
    printer_geometry.plate           = square(Point(125 * mm, 105 * mm), 100 * mm);
    printer_geometry.convex_heights  = {0};
    printer_geometry.extruder_slices = {{0, {square(Point(0, 0), 20 * mm)}}};
    // Without the timeout of the optimisation, so that the arrange of the moved object and of its
    // translated mesh complete the same search and can be compared exactly.
    SolverConfiguration solver_configuration(printer_geometry);
    solver_configuration.optimization_timeout = "0";

    // With the extruder slice (20 mm), the zone of the far square (up to 1065 mm from its origin)
    // leaves the range of the 32-bit Clipper (about 1073.7 mm). The reference is the far mesh
    // translated by the shift, 1060 mm: a whole number of steps of the solver.
    const Point distance(1060 * mm, 0);
    const ObjectToPrint far        = object(1, square(distance, 5 * mm));
    const ObjectToPrint translated = object(1, square(Point(0, 0), 5 * mm));
    const ObjectToPrint small   = object(2, square(Point(0, 0), 2 * mm));

    SECTION("An object that is checked where it is keeps its solver input")
    {
        // Centred at (1040.03, -0.03) mm, off the grid of the solver, 1045 mm from its origin:
        // within the range, close to it.
        const ObjectToPrint boundary = object(3, square(Point(1040 * mm + 30000, -30000), 5 * mm));
        for (const ObjectToPrint& tested : {boundary, translated, small}) {
            for (const bool extra_safety : {false, true}) {
                const Prepared about_center =
                    prepare(solver_configuration, printer_geometry, tested, extra_safety, true);
                const Prepared as_given =
                    prepare(solver_configuration, printer_geometry, tested, extra_safety, false);
                CHECK(about_center.shift == ObjectShift{});
                CHECK(about_center.polygon.points == as_given.polygon.points);
                CHECK(about_center.zones == as_given.zones);
            }
        }
    }

    // The prepared object, moved back by the shift, is exactly the reference: the mesh translated by
    // the shift, a whole number of steps of the solver, prepared where it is.
    const auto check_same =
        [&](const ObjectToPrint& moved, const ObjectToPrint& reference, const bool extra_safety)
    {
        const Prepared shifted =
            prepare(solver_configuration, printer_geometry, moved, extra_safety, true);
        Prepared expected =
            prepare(solver_configuration, printer_geometry, reference, extra_safety, false);
        const ObjectShift shift = calc_ObjectCenterShift(moved);
        CHECK(shifted.shift == shift);
        CHECK(shift.x % SEQ_SLICER_SCALE_FACTOR == 0);
        CHECK(shift.y % SEQ_SLICER_SCALE_FACTOR == 0);
        const Point back(
            coord_t(shift.x / SEQ_SLICER_SCALE_FACTOR),
            coord_t(shift.y / SEQ_SLICER_SCALE_FACTOR)
        );
        for (Point& point : expected.polygon.points) {
            point += back;
        }
        for (Slic3r::Polygon& zone : expected.zones) {
            for (Point& point : zone.points) {
                point += back;
            }
        }
        CHECK(shifted.polygon.points == expected.polygon.points);
        CHECK(shifted.zones == expected.zones);
    };

    SECTION("An object out of the range is prepared as its mesh translated by the shift")
    {
        REQUIRE_THROWS_AS(
            prepare(solver_configuration, printer_geometry, far, false, false),
            ObjectOutOfRangeException
        );
        // Off the grid of the solver: the shift is rounded to whole steps, so the reference keeps
        // the residual of the far mesh within a step and is not centred exactly; it is the far mesh
        // translated by the shift, as any object near its origin is prepared.
        const ObjectToPrint off_grid =
            object(1, square(Point(distance.x() + 30000, -70000), 5 * mm));
        const ObjectToPrint off_grid_translated = object(1, square(Point(30000, 30000), 5 * mm));
        CHECK(
            calc_ObjectCenterShift(off_grid) == ObjectShift{distance.x(), -SEQ_SLICER_SCALE_FACTOR}
        );
        for (const bool extra_safety : {false, true}) {
            check_same(far, translated, extra_safety);
            check_same(off_grid, off_grid_translated, extra_safety);
        }
    }

    SECTION("A quadrilateral that the decimation simplifies depending on its position")
    {
        // A quadrilateral with a vertex near the center: depending on its height, the decimation
        // keeps it or falls back to the bounding rectangle, also depending on where the polygon is.
        // Translated by a fraction of a step of the solver, a far one would be truncated
        // differently; grown, it would pass another shape to the decimation, which can change the
        // vertices it keeps. Either way it could be prepared smaller than its mesh translated near
        // the origin.
        const auto quadrilateral = [&](const int i)
        {
            Slic3r::Polygon polygon{
                Point(-25 * mm, -25 * mm),
                Point(25 * mm, -25 * mm),
                Point(0, 450000 + i * 5000),
                Point(-25 * mm, 25 * mm)
            };
            const BoundingBox box = get_extents(polygon);
            polygon.translate(
                Point(-(box.min.x() + box.max.x()) / 2, -(box.min.y() + box.max.y()) / 2)
            );
            return polygon;
        };
        for (int i = 0; i < 100; ++i) {
            CAPTURE(i);
            Slic3r::Polygon far_polygon = quadrilateral(i);
            far_polygon.translate(distance);
            for (const bool extra_safety : {false, true}) {
                check_same(object(1, far_polygon), object(1, quadrilateral(i)), extra_safety);
            }
        }
        // The verdicts of the check around the quadrilateral whose decimation changes.
        Slic3r::Polygon far_polygon = quadrilateral(74);
        far_polygon.translate(distance);
        const ObjectToPrint far_quadrilateral        = object(1, far_polygon);
        const ObjectToPrint translated_quadrilateral = object(1, quadrilateral(74));
        int conflicts                             = 0;
        for (int x = -50; x <= 50; x += 2) {
            for (int y = -50; y <= 50; y += 2) {
                const auto conflict = [&](const ObjectToPrint& first, const Point& position)
                {
                    ScheduledPlate plate;
                    plate.scheduled_objects.emplace_back(1, position.x(), position.y());
                    plate.scheduled_objects.emplace_back(2, (125 + x) * mm, (105 + y) * mm);
                    return check_ScheduledObjectsForSequentialConflict(
                        solver_configuration,
                        printer_geometry,
                        {first, small},
                        {plate}
                    );
                };
                const Point position(125 * mm, 105 * mm);
                const auto far_conflict = conflict(far_quadrilateral, position - distance);
                CHECK(far_conflict == conflict(translated_quadrilateral, position));
                conflicts += far_conflict.has_value() ? 1 : 0;
            }
        }
        CHECK(conflicts > 0);
        CHECK(conflicts < 51 * 51);
    }

    SECTION("The check gives the verdicts of the translated mesh")
    {
        int conflicts = 0;
        for (const Point& small_position :
             {Point(40 * mm, 40 * mm),
              Point(140 * mm, 110 * mm),
              Point(125 * mm, 120 * mm),
              Point(200 * mm, 180 * mm)})
        {
            const auto plate = [&](const Point& position)
            {
                ScheduledPlate scheduled_plate;
                scheduled_plate.scheduled_objects.emplace_back(1, position.x(), position.y());
                scheduled_plate.scheduled_objects
                    .emplace_back(2, small_position.x(), small_position.y());
                return std::vector<ScheduledPlate>{scheduled_plate};
            };
            const Point position(125 * mm, 110 * mm);
            const auto far_conflict = check_ScheduledObjectsForSequentialConflict(
                solver_configuration,
                printer_geometry,
                {far, small},
                plate(position - distance)
            );
            const auto translated_conflict = check_ScheduledObjectsForSequentialConflict(
                solver_configuration,
                printer_geometry,
                {translated, small},
                plate(position)
            );
            CHECK(far_conflict == translated_conflict);
            conflicts += far_conflict.has_value() ? 1 : 0;
        }
        CHECK(conflicts > 0);
        CHECK(conflicts < 4);
    }

    SECTION("The arrange places it as the translated mesh")
    {
        const std::vector<ScheduledPlate> far_plates = schedule_ObjectsForSequentialPrint(
            solver_configuration,
            printer_geometry,
            {far, small}
        );
        const std::vector<ScheduledPlate> translated_plates = schedule_ObjectsForSequentialPrint(
            solver_configuration,
            printer_geometry,
            {translated, small}
        );
        REQUIRE(far_plates.size() == 1);
        REQUIRE(translated_plates.size() == 1);
        REQUIRE(far_plates[0].scheduled_objects.size() == 2);
        REQUIRE(translated_plates[0].scheduled_objects.size() == 2);
        for (unsigned int i = 0; i < 2; ++i) {
            const ScheduledObject& far_object     = far_plates[0].scheduled_objects[i];
            const ScheduledObject& translated_object = translated_plates[0].scheduled_objects[i];
            REQUIRE(far_object.id == translated_object.id);
            const coord_t shift_x = far_object.id == 1 ? distance.x() : 0;
            CHECK(far_object.x == translated_object.x - shift_x);
            CHECK(far_object.y == translated_object.y);
        }
    }

    SECTION("An object close to an end of coord_t is translated by a shift in 64 bits")
    {
        // A strip 0.05 mm wide whose center, 2147.455 mm from its origin, rounds to 2147.5 mm:
        // beyond coord_t (about 2147.48 mm), at both ends of its range.
        for (const int64_t side : {int64_t{1}, int64_t{-1}}) {
            CAPTURE(side);
            const coord_t low  = coord_t(side > 0 ? 2147430000 : -2147480000);
            const coord_t high = coord_t(side > 0 ? 2147480000 : -2147430000);
            const Slic3r::Polygon strip{
                Point(low, -5 * mm),
                Point(high, -5 * mm),
                Point(high, 5 * mm),
                Point(low, 5 * mm)
            };
            const ObjectToPrint near_end = object(1, strip);
            const ObjectShift shift      = calc_ObjectCenterShift(near_end);
            CHECK(shift == ObjectShift{side * 2147500000, 0});

            // The reference: the mesh translated by the shift, computed in 64 bits.
            Slic3r::Polygon translated_strip;
            for (const Point& point : strip.points) {
                translated_strip.points.emplace_back(coord_t(point.x() - shift.x), point.y());
            }
            CHECK(
                shift_ObjectToPrint(near_end, shift).pgns_at_height[0].second.points
                == translated_strip.points
            );
            const ObjectToPrint reference = object(1, translated_strip);
            for (const bool extra_safety : {false, true}) {
                check_same(near_end, reference, extra_safety);
            }

            // The check gives the verdicts of the reference placed where the far mesh is scheduled
            // plus the shift; only a position that fits coord_t can be scheduled, so the reference
            // is placed at -125 mm for the negative end.
            const Point base(coord_t(side * 125 * mm), 105 * mm);
            int conflicts = 0;
            for (const Point& offset :
                 {Point(0, 0), Point(10 * mm, 0), Point(0, 30 * mm), Point(80 * mm, 80 * mm)})
            {
                const auto conflict = [&](const ObjectToPrint& first, const Point& position)
                {
                    ScheduledPlate plate;
                    plate.scheduled_objects.emplace_back(1, position.x(), position.y());
                    plate.scheduled_objects
                        .emplace_back(2, base.x() + offset.x(), base.y() + offset.y());
                    return check_ScheduledObjectsForSequentialConflict(
                        solver_configuration,
                        printer_geometry,
                        {first, small},
                        {plate}
                    );
                };
                const auto far_conflict =
                    conflict(near_end, Point(coord_t(base.x() - shift.x), base.y()));
                CHECK(far_conflict == conflict(reference, base));
                conflicts += far_conflict.has_value() ? 1 : 0;
            }
            CHECK(conflicts > 0);
            CHECK(conflicts < 4);

            // The arrange places the reference on the plate. Moved back by the shift, that position
            // fits coord_t at the positive end; at the negative end it does not, which is reported.
            const std::vector<ScheduledPlate> reference_plates = schedule_ObjectsForSequentialPrint(
                solver_configuration,
                printer_geometry,
                {reference}
            );
            REQUIRE(reference_plates.size() == 1);
            REQUIRE(reference_plates[0].scheduled_objects.size() == 1);
            const ScheduledObject& reference_object = reference_plates[0].scheduled_objects[0];
            if (side > 0) {
                const std::vector<ScheduledPlate> far_plates = schedule_ObjectsForSequentialPrint(
                    solver_configuration,
                    printer_geometry,
                    {near_end}
                );
                REQUIRE(far_plates.size() == 1);
                REQUIRE(far_plates[0].scheduled_objects.size() == 1);
                const ScheduledObject& far_object = far_plates[0].scheduled_objects[0];
                CHECK(int64_t{far_object.x} == reference_object.x - shift.x);
                CHECK(far_object.y == reference_object.y);
            } else {
                try {
                    schedule_ObjectsForSequentialPrint(
                        solver_configuration,
                        printer_geometry,
                        {near_end}
                    );
                    FAIL("The arrange did not fail");
                } catch (const ObjectOutOfRangeException& error) {
                    CHECK(error.object_id == 1);
                }
            }
        }

        // A vertex that leaves coord_t when moved by the shift is out of the range.
        const ObjectToPrint spanning = object(
            5,
            Slic3r::Polygon{
                Point(std::numeric_limits<coord_t>::min(), 0),
                Point(2147383648, 0),
                Point(2147383648, 10 * mm),
                Point(std::numeric_limits<coord_t>::min(), 10 * mm)
            }
        );
        const ObjectShift spanning_shift = calc_ObjectCenterShift(spanning);
        REQUIRE(spanning_shift == ObjectShift{-SEQ_SLICER_SCALE_FACTOR, 5 * mm});
        try {
            shift_ObjectToPrint(spanning, spanning_shift);
            FAIL("The object was moved");
        } catch (const ObjectOutOfRangeException& error) {
            CHECK(error.object_id == 5);
        }
        // Through the check, with and without the decimation, the object is too large for the
        // plate: its extent, computed in 64 bits, is rejected before the range is considered.
        for (const bool decimation : {true, false}) {
            CAPTURE(decimation);
            SolverConfiguration spanning_configuration = solver_configuration;
            if (!decimation) {
                spanning_configuration.decimation_precision = SEQ_DECIMATION_PRECISION_UNDEFINED;
            }
            try {
                check_ScheduledObjectsForSequentialConflict(
                    spanning_configuration,
                    printer_geometry,
                    {small, spanning},
                    {}
                );
                FAIL("The object was not rejected");
            } catch (const ObjectOutOfRangeException&) {
                FAIL("The object was reported out of the range instead of too large");
            } catch (const ObjectTooLargeException&) {
                SUCCEED("The object is too large for the plate");
            }
        }
    }

    // An object whose polygon at the nozzle height stays within the range and whose polygon at a
    // later height leaves it: the first level is prepared, then dropped, and the object is
    // prepared again moved by a shift in both X and Y (1100 mm, 40 mm). Its bounding box,
    // 995..1205 mm by 25.07..55 mm, keeps a residual of 0.035 mm in Y.
    const coord_t level_height = 5 * mm;
    PrinterGeometry level_geometry;
    level_geometry.plate          = printer_geometry.plate;
    level_geometry.convex_heights = {0};
    level_geometry.box_heights    = {level_height};
    level_geometry.extruder_slices =
        {{0, {square(Point(0, 0), 20 * mm)}}, {level_height, {square(Point(0, 0), 20 * mm)}}};
    const auto two_levels = [&](const int id, const Point& first, const Point& second)
    {
        ObjectToPrint object_to_print;
        object_to_print.id           = id;
        object_to_print.total_height = 10 * mm;
        object_to_print.pgns_at_height.emplace_back(0, square(first, 5 * mm));
        object_to_print.pgns_at_height.emplace_back(level_height, square(second, 5 * mm));
        return object_to_print;
    };
    const ObjectToPrint two_level_far =
        two_levels(1, Point(1000 * mm, 30 * mm + 70000), Point(1200 * mm, 50 * mm));
    const ObjectShift two_level_shift{1100 * mm, 40 * mm};
    // Its mesh translated by the shift, built independently at the translated coordinates.
    const ObjectToPrint two_level_translated =
        two_levels(1, Point(-100 * mm, -10 * mm + 70000), Point(100 * mm, 10 * mm));
    SolverConfiguration level_configuration(level_geometry);
    level_configuration.optimization_timeout = "0";

    SECTION("A later level out of the range drops the levels prepared before the retry")
    {
        // Prepared after another object.
        REQUIRE(calc_ObjectCenterShift(two_level_far) == two_level_shift);
        for (const bool extra_safety : {false, true}) {
            CAPTURE(extra_safety);
            std::vector<Slic3r::Polygon> convex, box, expected_convex, expected_box;
            std::vector<std::vector<Slic3r::Polygon>> extruder_convex, extruder_box,
                expected_extruder_convex, expected_extruder_box;
            prepare_ExtruderPolygons(
                level_configuration,
                level_geometry,
                small,
                convex,
                box,
                extruder_convex,
                extruder_box,
                extra_safety
            );
            {
                // As given, the first level is prepared before the second one is rejected.
                std::vector<Slic3r::Polygon> as_given_convex, as_given_box;
                std::vector<std::vector<Slic3r::Polygon>> as_given_extruder_convex,
                    as_given_extruder_box;
                REQUIRE_THROWS_AS(
                    prepare_ExtruderPolygons(
                        level_configuration,
                        level_geometry,
                        two_level_far,
                        as_given_convex,
                        as_given_box,
                        as_given_extruder_convex,
                        as_given_extruder_box,
                        extra_safety
                    ),
                    ObjectOutOfRangeException
                );
                REQUIRE(as_given_convex.size() == 1);
                REQUIRE(as_given_box.empty());
            }
            CHECK(
                prepare_ExtruderPolygonsAboutCenter(
                    level_configuration,
                    level_geometry,
                    two_level_far,
                    convex,
                    box,
                    extruder_convex,
                    extruder_box,
                    extra_safety
                )
                == two_level_shift
            );
            for (const ObjectToPrint& prepared : {small, two_level_translated}) {
                prepare_ExtruderPolygons(
                    level_configuration,
                    level_geometry,
                    prepared,
                    expected_convex,
                    expected_box,
                    expected_extruder_convex,
                    expected_extruder_box,
                    extra_safety
                );
            }
            REQUIRE(expected_convex.size() == 2);
            REQUIRE(expected_box.size() == 1);
            CHECK(convex == expected_convex);
            CHECK(box == expected_box);
            CHECK(extruder_convex == expected_extruder_convex);
            CHECK(extruder_box == expected_extruder_box);
        }
    }

    SECTION("An arranged position beyond coord_t before the shift is taken back")
    {
        // A plate at X 2080..2120 mm: the solver places the moved object, whose first level is
        // centred 100 mm left of its origin, near X 2200 mm, beyond coord_t; taken back by the
        // shift of 1100 mm, the object origin is near X 1100 mm and fits.
        PrinterGeometry far_plate_geometry = level_geometry;
        far_plate_geometry.plate           = Slic3r::Polygon{
            Point(2080 * mm, 0),
            Point(2120 * mm, 0),
            Point(2120 * mm, 200 * mm),
            Point(2080 * mm, 200 * mm)
        };
        SolverConfiguration far_plate_configuration(far_plate_geometry);
        far_plate_configuration.optimization_timeout = "0";
        const std::vector<ScheduledPlate> plates     = schedule_ObjectsForSequentialPrint(
            far_plate_configuration,
            far_plate_geometry,
            {two_level_far}
        );
        REQUIRE(plates.size() == 1);
        REQUIRE(plates[0].scheduled_objects.size() == 1);
        const ScheduledObject& placed = plates[0].scheduled_objects[0];
        CHECK(placed.id == 1);
        // The first level, 995..1005 mm by 25.07..35.07 mm in the coordinates of the object, lies
        // on the plate.
        const BoundingBox first_level = get_extents(two_level_far.pgns_at_height[0].second);
        CHECK(int64_t{first_level.min.x()} + placed.x >= 2080 * mm);
        CHECK(int64_t{first_level.max.x()} + placed.x <= 2120 * mm);
        CHECK(int64_t{first_level.min.y()} + placed.y >= 0);
        CHECK(int64_t{first_level.max.y()} + placed.y <= 200 * mm);
        // The check takes the schedule that the arrange returns.
        std::optional<std::pair<int, int>> conflict;
        REQUIRE_NOTHROW(
            conflict = check_ScheduledObjectsForSequentialConflict(
                far_plate_configuration,
                far_plate_geometry,
                {two_level_far},
                plates
            )
        );
        CHECK_FALSE(conflict.has_value());
    }

    SECTION("An object moved in X and Y is checked and arranged as its translated mesh")
    {
        // The check, at the same physical placements: the translated mesh at P with the small
        // object at P + offset, the far one at P - shift.
        const Point position(175 * mm, 115 * mm);
        int conflicts = 0;
        int clear     = 0;
        for (const Point& offset :
             {Point(-100 * mm, -10 * mm),
              Point(-70 * mm, -10 * mm),
              Point(-100 * mm, 40 * mm),
              Point(100 * mm, 10 * mm),
              Point(0, 0),
              Point(0, 80 * mm)})
        {
            CAPTURE(offset);
            const auto conflict = [&](const ObjectToPrint& first, const int64_t x, const int64_t y)
            {
                ScheduledPlate plate;
                plate.scheduled_objects.emplace_back(1, coord_t(x), coord_t(y));
                plate.scheduled_objects
                    .emplace_back(2, position.x() + offset.x(), position.y() + offset.y());
                return check_ScheduledObjectsForSequentialConflict(
                    level_configuration,
                    level_geometry,
                    {first, small},
                    {plate}
                );
            };
            const auto far_conflict = conflict(
                two_level_far,
                position.x() - two_level_shift.x,
                position.y() - two_level_shift.y
            );
            CHECK(far_conflict == conflict(two_level_translated, position.x(), position.y()));
            (far_conflict.has_value() ? conflicts : clear) += 1;
        }
        CHECK(conflicts > 0);
        CHECK(clear > 0);

        // The arrange places the far one as the translated mesh, moved back by the shift in X and
        // in Y, and the check takes that schedule.
        const std::vector<ScheduledPlate> far_plates = schedule_ObjectsForSequentialPrint(
            level_configuration,
            level_geometry,
            {two_level_far, small}
        );
        const std::vector<ScheduledPlate> translated_plates = schedule_ObjectsForSequentialPrint(
            level_configuration,
            level_geometry,
            {two_level_translated, small}
        );
        REQUIRE(far_plates.size() == 1);
        REQUIRE(translated_plates.size() == 1);
        REQUIRE(far_plates[0].scheduled_objects.size() == 2);
        REQUIRE(translated_plates[0].scheduled_objects.size() == 2);
        for (unsigned int i = 0; i < 2; ++i) {
            const ScheduledObject& far_object        = far_plates[0].scheduled_objects[i];
            const ScheduledObject& translated_object = translated_plates[0].scheduled_objects[i];
            REQUIRE(far_object.id == translated_object.id);
            const ObjectShift shift = far_object.id == 1 ? two_level_shift : ObjectShift{};
            CHECK(int64_t{far_object.x} == translated_object.x - shift.x);
            CHECK(int64_t{far_object.y} == translated_object.y - shift.y);
        }
        std::optional<std::pair<int, int>> far_conflict;
        REQUIRE_NOTHROW(
            far_conflict = check_ScheduledObjectsForSequentialConflict(
                level_configuration,
                level_geometry,
                {two_level_far, small},
                far_plates
            )
        );
        CHECK_FALSE(far_conflict.has_value());
        CHECK_FALSE(
            check_ScheduledObjectsForSequentialConflict(
                level_configuration,
                level_geometry,
                {two_level_translated, small},
                translated_plates
            )
                .has_value()
        );
    }

    SECTION("An arranged position that leaves coord_t when moved back is out of the range")
    {
        // 2140 mm left of its origin: placed on the plate, the origin is at about 2265 mm, beyond
        // the range of coord_t (about 2147 mm).
        const ObjectToPrint far_left = object(1, square(Point(-2140 * mm, 0), 5 * mm));
        try {
            schedule_ObjectsForSequentialPrint(solver_configuration, printer_geometry, {far_left});
            FAIL("The arrange did not fail");
        } catch (const ObjectOutOfRangeException& error) {
            CHECK(error.object_id == 1);
        }
        // The check takes any scheduled position in coord_t: its sum with the shift, here
        // -4140 mm, is exact, also when it leaves coord_t. The object then lies about 4180 mm from
        // the small one.
        ScheduledPlate plate;
        plate.scheduled_objects.emplace_back(1, -2000 * mm, 105 * mm);
        plate.scheduled_objects.emplace_back(2, 40 * mm, 40 * mm);
        std::optional<std::pair<int, int>> conflict;
        REQUIRE_NOTHROW(
            conflict = check_ScheduledObjectsForSequentialConflict(
                solver_configuration,
                printer_geometry,
                {far_left, small},
                {plate}
            )
        );
        CHECK_FALSE(conflict.has_value());
    }

    SECTION("An object out of the range also when translated is reported with its id")
    {
        PrinterGeometry wide_geometry = printer_geometry;
        wide_geometry.extruder_slices = {{0, {square(Point(0, 0), 1000 * mm)}}};
        const SolverConfiguration wide_configuration(wide_geometry);
        const ObjectToPrint wide = object(7, square(Point(0, 0), 90 * mm));
        try {
            check_ScheduledObjectsForSequentialConflict(
                wide_configuration,
                wide_geometry,
                {small, wide},
                {}
            );
            FAIL("The object was not rejected");
        } catch (const ObjectOutOfRangeException& error) {
            CHECK(error.object_id == 7);
        }
        // The arrange does not place it alone either: it fits the plate, but alone too its zones
        // leave the range. It is reported, alone or glued to an object that fits.
        CHECK(!check_ObjectFitsSharedPlate(wide_configuration, wide_geometry, wide));
        for (const bool glued : {false, true}) {
            INFO("glued " << glued);
            std::vector<ObjectToPrint> objects = {small, wide};
            objects[0].glued_to_next           = glued;
            try {
                schedule_ObjectsForSequentialPrint(wide_configuration, wide_geometry, objects);
                FAIL("The arrange did not fail");
            } catch (const ObjectOutOfRangeException& error) {
                CHECK(error.object_id == 7);
            }
        }
    }
}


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
    "The solver polygons of the arrangement contain those of the check and the old ones",
    "[Sequential Arrangement Interface]"
)
{
    // On the grid of the solver: the object polygon and the zones of the arrangement cover those
    // of the check and those of the check before the envelope (as of 2.9.7), so that an arranged
    // plate passes both. The check covers the old ones for nearly round hulls and boxes; for the
    // others, the old polygon may reach beyond the envelope (#766). The hulls are the cases where
    // a truncated vertex crossed an oblique edge (the arrangement) and where a vertex of the old
    // polygon inside the new raw polygon became extreme after the truncation.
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
    int compared = 0, check_beyond = 0;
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
        // The round hulls and the box among the fixed ones.
        const bool round  = h >= 2 && h < hulls.size();
        bool check_covers = cover_Polygon({check.footprint}, legacy.footprint);
        CHECK(cover_Polygon({arrange.footprint}, legacy.footprint));
        CHECK(cover_Polygon({arrange.footprint}, check.footprint));
        for (const Slic3r::Polygon& zone : legacy.zones) {
            check_covers = check_covers && cover_Polygon(check.zones, zone);
            CHECK(cover_Polygon(arrange.zones, zone));
        }
        for (const Slic3r::Polygon& zone : check.zones) {
            CHECK(cover_Polygon(arrange.zones, zone));
        }
        // Every truncated vertex of the old polygon is within the polygon of the arrangement.
        for (const Point& point : legacy.footprint.points) {
            CHECK(Slic3r::Biz::Algorithms::Polygon::contains(arrange.footprint, point, true));
            if (round) {
                CHECK(Slic3r::Biz::Algorithms::Polygon::contains(check.footprint, point, true));
            }
        }
        if (round) {
            CHECK(check_covers);
        }
        check_beyond += !check_covers;
    }
    std::printf(
        "Hulls compared: %d, the old polygons reach beyond those of the check for %d\n",
        compared,
        check_beyond
    );
    CHECK(compared > 150);
    // Decision B of #766: 2.9.7's polygon reaches beyond the check for some hulls.
    CHECK(check_beyond > 0);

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
    "The solver polygons of a tip or an edge contain those of the check and the old ones",
    "[Sequential Arrangement Interface]"
)
{
    // The slicer gives the outline of a tip or an edge of an object exactly at the height of a
    // slice as its 1 or 2 points. As for any hull: on the grid of the solver, the zones of the
    // arrangement cover those of the check and those of the check before the envelope (as of
    // 2.9.7, the zone of the bounding box of the points), which the check no longer covers for an
    // oblique edge (#766). Compared by the area left uncovered: check_PolygonConsumation() keeps
    // the results of earlier polygons.
    const coord_t mm                       = SEQ_TEST_MM;
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);
    const auto uncovered_area =
        [](const std::vector<Slic3r::Polygon>& polygons, const std::vector<Slic3r::Polygon>& cover)
    {
        double area = 0.;
        for (const Slic3r::Polygon& polygon : Slic3r::Biz::Algorithms::ClipperUtils::diff(
                 Slic3r::Polygons(polygons.begin(), polygons.end()),
                 Slic3r::Polygons(cover.begin(), cover.end())
             ))
        {
            area += Slic3r::Biz::Algorithms::Polygon::area(polygon);
        }
        return area;
    };

    std::vector<Slic3r::Points> outlines = {
        {Point(mm, 2 * mm)},
        {Point(-5 * mm, 0), Point(5 * mm, 0)},
        {Point(-4 * mm, -3 * mm), Point(4 * mm, 5 * mm)},
        {Point(-7, 3), Point(-4, 3)},
    };
    // Random points and segments within the footprint of 20 x 20 mm.
    std::mt19937 generator(824);
    for (int i = 0; i < 40; ++i) {
        Slic3r::Points points;
        for (int j = 0; j <= i % 2; ++j) {
            points.emplace_back(
                coord_t(generator() % 20000000) - 10000000,
                coord_t(generator() % 20000000) - 10000000
            );
        }
        outlines.push_back(points);
    }

    const Slic3r::Polygon footprint = make_RectanglePolygon(-10., -10., 10., 10.);
    for (const coord_t height : {23 * mm, 33 * mm}) {
        for (size_t i = 0; i < outlines.size(); ++i) {
            INFO((height == 23 * mm ? "convex slice of 23 mm" : "box slice of 33 mm"));
            INFO("outline " << i << " of " << outlines[i].size() << " points");
            ObjectToPrint object = make_LowObject(0, footprint);
            for (auto& [level, polygon] : object.pgns_at_height) {
                if (level == height) {
                    polygon = Slic3r::Polygon(outlines[i]);
                }
            }
            const SolverPolygons legacy =
                prepare_LegacySolverPolygons(solver_configuration, printer_geometry, object);
            const SolverPolygons check =
                prepare_SolverPolygons(solver_configuration, printer_geometry, object, false);
            const SolverPolygons arrange =
                prepare_SolverPolygons(solver_configuration, printer_geometry, object, true);
            const SolverPolygons without = prepare_SolverPolygons(
                solver_configuration,
                printer_geometry,
                make_LowObject(0, footprint),
                false
            );
            // The outline adds a zone: the slice reaches beyond the lower ones.
            CHECK(uncovered_area(check.zones, without.zones) > 0.);
            CHECK(uncovered_area(legacy.zones, arrange.zones) == 0.);
            CHECK(uncovered_area(check.zones, arrange.zones) == 0.);
            CHECK(uncovered_area({legacy.footprint}, {arrange.footprint}) == 0.);
            CHECK(uncovered_area({check.footprint}, {arrange.footprint}) == 0.);
        }
    }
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

namespace {

// The largest difference of the supports of two polygons in 64 directions.
double calc_SupportDistance(const Slic3r::Polygon& polygon, const Slic3r::Polygon& other)
{
    const auto support = [](const Slic3r::Polygon& p, double angle)
    {
        double value = -std::numeric_limits<double>::infinity();
        for (const Point& point : p.points) {
            value = std::max(value, std::cos(angle) * point.x() + std::sin(angle) * point.y());
        }
        return value;
    };
    double distance = 0.;
    for (int k = 0; k < 64; ++k) {
        const double angle = 2. * M_PI * k / 64.;
        distance = std::max(distance, std::abs(support(polygon, angle) - support(other, angle)));
    }
    return distance;
}

// The verdicts of an object of the solver polygons, printed first in the middle of the plate, and
// of a square of 2 mm printed after it at the positions (mm from the middle).
std::vector<bool> check_ProbeConflicts(
    const SolverConfiguration& solver_configuration,
    const SolverPolygons& object_polygons,
    const SolverPolygons& probe_polygons,
    const std::vector<Vec2d>& positions
)
{
    const std::vector<ObjectToPrint> objects = {
        make_LowObject(0, make_RectanglePolygon(-1., -1., 1., 1.)),
        make_LowObject(1, make_RectanglePolygon(-1., -1., 1., 1.))
    };
    std::vector<bool> conflicts;
    for (const Vec2d& position : positions) {
        ScheduledPlate plate;
        plate.scheduled_objects.emplace_back(0, 125 * SEQ_TEST_MM, 110 * SEQ_TEST_MM);
        plate.scheduled_objects.emplace_back(
            1,
            coord_t(std::llround((125. + position.x()) * SEQ_TEST_MM)),
            coord_t(std::llround((110. + position.y()) * SEQ_TEST_MM))
        );
        conflicts.push_back(
            check_SolverPolygonsConflict(
                solver_configuration,
                objects,
                {object_polygons, probe_polygons},
                plate
            )
                .has_value()
        );
    }
    return conflicts;
}

} // namespace

TEST_CASE(
    "The check polygon and its verdict do not move under noise of 1e-6 mm",
    "[Sequential Arrangement Interface]"
)
{
    // Hulls whose decimation (as of 2.9.7) has a tie, which noise of a unit (1e-6 mm) decides
    // (#766), and random elongated hulls. For 200 seeds of such noise of every vertex, the object
    // polygon of the check stays within a step of the solver (0.1 mm) in each coordinate of that
    // without noise, and so does the verdict for a square of 2 mm printed after the object, along
    // 8 rays within 3 mm of the boundary of the conflict: it differs from that without noise only
    // next to a change of that verdict. The check before the envelope (as of 2.9.7) turns for the
    // tie hulls.
    const coord_t mm                       = SEQ_TEST_MM;
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);
    const coord_t tolerance = coord_t(
        SolverConfiguration::
            convert_DecimationPrecision2Tolerance(solver_configuration.decimation_precision)
    );

    std::vector<std::pair<std::string, Slic3r::Polygon>> hulls = {
        // A centrally symmetric hexagon whose decimation keeps 4 to 6 vertices: grown by 1 to 139
        // steps.
        {"hexagon of #766",
         make_UnitPolygon(
             {{-3224558, 265986},
              {-2310559, -788222},
              {913999, -1054209},
              {3224558, -265986},
              {2310559, 788222},
              {-913999, 1054209}}
         )},
        // An elongated tip whose vertex below the chord between the ends is at the tolerance: the
        // decimation keeps 4 or 5 vertices and grows them by 1 or 40 steps.
        {"elongated tip",
         make_UnitPolygon(
             {{-20 * mm, 0}, {0, -tolerance}, {20 * mm, 0}, {5 * mm, 3 * mm}, {-5 * mm, 3 * mm}}
         )},
        // The same with a single vertex above: decimated to 3 vertices (replaced by the bounding
        // rectangle) or to 4.
        {"3 or 4 vertices",
         make_UnitPolygon({{-20 * mm, 0}, {0, -tolerance}, {20 * mm, 0}, {0, 3 * mm}})},
    };
    const size_t tie_hulls = hulls.size();
    std::mt19937 generator(766);
    while (hulls.size() < tie_hulls + 10) {
        Slic3r::Points points;
        const int count = 3 + int(generator() % 10);
        for (int i = 0; i < count; ++i) {
            points.emplace_back(
                coord_t(generator() % uint32_t(40 * mm)) - 20 * mm,
                coord_t(generator() % uint32_t(6 * mm)) - 3 * mm
            );
        }
        Slic3r::Polygon hull = Slic3r::Biz::Algorithms::Geometry::convex_hull(points);
        if (hull.points.size() >= 3) {
            hulls.emplace_back("random hull " + std::to_string(hulls.size() - tie_hulls), hull);
        }
    }

    const SolverPolygons probe = prepare_SolverPolygons(
        solver_configuration,
        printer_geometry,
        make_LowObject(1, make_RectanglePolygon(-1., -1., 1., 1.)),
        false
    );
    std::vector<Vec2d> directions;
    for (int k = 0; k < 8; ++k) {
        directions.emplace_back(std::cos(M_PI * k / 4.), std::sin(M_PI * k / 4.));
    }
    for (size_t h = 0; h < hulls.size(); ++h) {
        const auto& [name, hull] = hulls[h];
        INFO(name);
        const SolverPolygons reference = prepare_SolverPolygons(
            solver_configuration,
            printer_geometry,
            make_LowObject(0, hull),
            false
        );
        const SolverPolygons legacy_reference = prepare_LegacySolverPolygons(
            solver_configuration,
            printer_geometry,
            make_LowObject(0, hull)
        );

        // The positions within 3 mm of the farthest conflict along each ray, without noise.
        std::vector<Vec2d> positions;
        for (const Vec2d& direction : directions) {
            std::vector<Vec2d> ray;
            for (int step = 0; step <= 1500; ++step) {
                ray.push_back(0.1 * step * direction);
            }
            const std::vector<bool> conflicts =
                check_ProbeConflicts(solver_configuration, reference, probe, ray);
            int last = 0;
            for (int step = 0; step <= 1500; ++step) {
                if (conflicts[step]) {
                    last = step;
                }
            }
            REQUIRE(last < 1470);
            for (int step = last - 30; step <= last + 30; ++step) {
                positions.push_back(0.1 * step * direction);
            }
        }
        const std::vector<bool> expected =
            check_ProbeConflicts(solver_configuration, reference, probe, positions);
        const std::vector<bool> legacy_expected =
            check_ProbeConflicts(solver_configuration, legacy_reference, probe, positions);
        // Next to a change of the verdict along the ray (61 positions each).
        const auto at_change = [&](const std::vector<bool>& verdicts, size_t i)
        {
            const bool first = i % 61 == 0, last = i % 61 == 60;
            return (!first && verdicts[i - 1] != verdicts[i])
                || (!last && verdicts[i + 1] != verdicts[i]);
        };

        double largest_move = 0., legacy_largest_move = 0.;
        int turned = 0, legacy_turned = 0;
        std::mt19937 noise(7660 + unsigned(h));
        for (int seed = 0; seed < 200; ++seed) {
            Slic3r::Polygon noisy = hull;
            for (Point& point : noisy.points) {
                const coord_t dx = draw_Noise(noise, 1);
                const coord_t dy = draw_Noise(noise, 1);
                point += Point(dx, dy);
            }
            const SolverPolygons polygons = prepare_SolverPolygons(
                solver_configuration,
                printer_geometry,
                make_LowObject(0, noisy),
                false
            );
            const SolverPolygons legacy = prepare_LegacySolverPolygons(
                solver_configuration,
                printer_geometry,
                make_LowObject(0, noisy)
            );
            largest_move = std::
                max(largest_move, calc_SupportDistance(polygons.footprint, reference.footprint));
            legacy_largest_move = std::max(
                legacy_largest_move,
                calc_SupportDistance(legacy.footprint, legacy_reference.footprint)
            );
            const std::vector<bool> verdicts =
                check_ProbeConflicts(solver_configuration, polygons, probe, positions);
            const std::vector<bool> legacy_verdicts =
                check_ProbeConflicts(solver_configuration, legacy, probe, positions);
            for (size_t i = 0; i < positions.size(); ++i) {
                turned += verdicts[i] != expected[i] && !at_change(expected, i);
                legacy_turned +=
                    legacy_verdicts[i] != legacy_expected[i] && !at_change(legacy_expected, i);
            }
        }
        std::printf(
            "%s under noise of 1e-6 mm, 200 seeds: the check polygon moves by up to %.1f steps, %d verdicts turn; before the envelope %.1f steps, %d verdicts\n",
            name.c_str(),
            largest_move,
            turned,
            legacy_largest_move,
            legacy_turned
        );
        // A truncated vertex may move by a step in each coordinate (1.4 steps diagonally).
        CHECK(largest_move <= 1.5);
        CHECK(turned == 0);
        if (h < tie_hulls) {
            CHECK(legacy_largest_move > 5.);
            CHECK(legacy_turned > 0);
        }
    }
}

TEST_CASE(
    "The check polygon covers the hull with its margin and the old polygon of nearly round hulls",
    "[Sequential Arrangement Interface]"
)
{
    // Under noise of 1e-6 mm the check polygon contains the hull of every input, reaches beyond
    // the hull grown by a growth step by the margin of the envelope, and contains the decimated
    // polygon (as of 2.9.7) of a nearly round hull. The decimated polygon of the hexagon of #766
    // reaches beyond the check under some noise: the check no longer follows it (#766).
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
    for (const auto& [name, polygon, round] :
         std::vector<std::tuple<std::string, Slic3r::Polygon, bool>>{
             {"hexagon of #766", hexagon, false},
             {"circle of 10 mm", make_EllipsePolygon(128, 5., 5., 0.1), true},
             {"circle of 67.9 mm", make_EllipsePolygon(101, 33.95, 33.95, 0.3), true},
         })
    {
        INFO(name);
        std::mt19937 generator(707);
        int decimated_outside = 0;
        for (int seed = 0; seed < 200; ++seed) {
            Slic3r::Polygon noisy = polygon;
            for (Point& point : noisy.points) {
                const coord_t dx = draw_Noise(generator, 1);
                const coord_t dy = draw_Noise(generator, 1);
                point += Point(dx, dy);
            }
            Slic3r::Polygon check_polygon, decimated_polygon;
            prepare_PolygonForSequentialSolver(solver_configuration, noisy, check_polygon, false);
            decimate_PolygonForSequentialSolver(tolerance, noisy, decimated_polygon, false);
            for (const Point& point : noisy.points) {
                CHECK(Slic3r::Biz::Algorithms::Polygon::contains(check_polygon, point, false));
            }
            // The hull grown by a growth step about the center of its box and by the margin, in
            // the directions of the envelope (its support lines touch the envelope).
            const BoundingBox box = get_extents(noisy);
            const Vec2d center    = 0.5 * (box.min.cast<double>() + box.max.cast<double>());
            const double margin   = calc_PolygonSequentialEnvelopeMargin(tolerance, noisy);
            for (int k = 0; k < SEQ_POLYGON_ENVELOPE_DIRECTIONS; ++k) {
                const double angle = 2. * M_PI * k / SEQ_POLYGON_ENVELOPE_DIRECTIONS;
                const Vec2d direction(std::cos(angle), std::sin(angle));
                double hull_support  = -std::numeric_limits<double>::infinity();
                double check_support = -std::numeric_limits<double>::infinity();
                for (const Point& point : noisy.points) {
                    hull_support =
                        std::max(hull_support, direction.dot(point.cast<double>() - center));
                }
                for (const Point& point : check_polygon.points) {
                    check_support =
                        std::max(check_support, direction.dot(point.cast<double>() - center));
                }
                CHECK(
                    check_support
                    >= std::max(0., hull_support) * SEQ_POLYGON_DECIMATION_GROW_FACTOR + margin - 2.
                );
            }
            bool inside = true;
            for (const Point& point : decimated_polygon.points) {
                inside = inside
                    && Slic3r::Biz::Algorithms::Polygon::contains(check_polygon, point, true);
            }
            if (round) {
                CHECK(inside);
            }
            decimated_outside += !inside;
        }
        std::printf(
            "%s under noise of 1e-6 mm: the decimated polygon reaches beyond the check for %d of 200 seeds\n",
            name.c_str(),
            decimated_outside
        );
        if (!round) {
            CHECK(decimated_outside > 0);
        }
    }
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

    // An object far from its origin: its zones leave the range of the coordinates of Clipper
    // where it is, so that it is prepared about its center.
    const auto far{
        [](const ObjectToPrint& object, const double x_mm)
        {
            ObjectToPrint moved = object;
            for (auto& [height, polygon] : moved.pgns_at_height) {
                for (Point& point : polygon.points) {
                    point.x() += coord_t(std::llround(x_mm * SEQ_TEST_MM));
                }
            }
            return moved;
        }
    };
    const ObjectToPrint square = make_LowObject(9, make_RectanglePolygon(-10., -10., 10., 10.));

    SECTION("A box of 20 mm far from its origin shares a plate with the others")
    {
        // At 1070 mm from the origin, its zones leave the range where it is.
        const ObjectToPrint box = make_LowObject(1, make_RectanglePolygon(1070., 0., 1090., 20.));
        CHECK_THROWS_AS(
            prepare_SolverPolygons(solver_configuration, printer_geometry, box, false),
            ObjectOutOfRangeException
        );
        CHECK(check_ObjectFitsSharedPlate(solver_configuration, printer_geometry, box));
        const std::vector<ScheduledPlate> plates = schedule(printer_geometry, {box, square});
        REQUIRE(plates.size() == 1);
        REQUIRE(plates[0].scheduled_objects.size() == 2);
        for (const ScheduledObject& placed : plates[0].scheduled_objects) {
            if (placed.id == 1) {
                CHECK(placed.x + 1070 * mm >= 0);
                CHECK(placed.x + 1090 * mm <= 250 * mm);
            }
        }
        CHECK(
            !check_ScheduledObjectsForSequentialConflict(
                 solver_configuration,
                 printer_geometry,
                 {box, square},
                 plates
            )
                 .has_value()
        );
    }

    SECTION("An object far from its origin that fits only alone is placed alone, centred")
    {
        // 1060 mm from the origin, the round object is out of the range where it is, and about
        // its center it fits the plate only alone.
        const ObjectToPrint far_round = far(round(1), 1060.);
        CHECK_THROWS_AS(
            prepare_SolverPolygons(solver_configuration, printer_geometry, far_round, false),
            ObjectOutOfRangeException
        );
        CHECK(!check_ObjectFitsSharedPlate(solver_configuration, printer_geometry, far_round));
        const std::vector<ObjectToPrint> objects = {far_round, square};
        const std::vector<ScheduledPlate> plates = schedule(printer_geometry, objects);
        REQUIRE(plates.size() == 2);
        REQUIRE(ids({plates[1]}) == std::vector<int>{1});
        REQUIRE(ids({plates[0]}) == std::vector<int>{9});
        const BoundingBox box = get_extents(far_round.pgns_at_height.front().second);
        CHECK(
            std::abs(plates[1].scheduled_objects[0].x + (box.min.x() + box.max.x()) / 2 - 125 * mm)
            <= 1
        );
        CHECK(
            std::abs(plates[1].scheduled_objects[0].y + (box.min.y() + box.max.y()) / 2 - 110 * mm)
            <= 1
        );
        CHECK(
            !check_ScheduledObjectsForSequentialConflict(
                 solver_configuration,
                 printer_geometry,
                 objects,
                 plates
            )
                 .has_value()
        );

        // Glued to a square far from its origin on the other side: the chain goes alone.
        std::vector<ObjectToPrint> glued               = {far_round, far(square, -1060.)};
        glued[0].glued_to_next                         = true;
        const std::vector<ScheduledPlate> glued_plates = schedule(printer_geometry, glued);
        CHECK(ids(glued_plates) == std::vector<int>{1, 9});
        CHECK(
            !check_ScheduledObjectsForSequentialConflict(
                 solver_configuration,
                 printer_geometry,
                 glued,
                 glued_plates
            )
                 .has_value()
        );
    }

    SECTION("An object alone whose position leaves coord_t is reported with its id")
    {
        // 2030 mm left of its origin, the round object fits only alone; centred on the plate, its
        // origin is at about 2155 mm, beyond the range of coord_t (about 2147 mm).
        const ObjectToPrint far_round = far(round(4), -2030.);
        try {
            schedule(printer_geometry, {square, far_round});
            FAIL("The arrange did not fail");
        } catch (const ObjectOutOfRangeException& error) {
            CHECK(error.object_id == 4);
        }
        // Also as the second object of a glued chain that goes alone.
        std::vector<ObjectToPrint> glued = {square, far_round};
        glued[0].glued_to_next           = true;
        try {
            schedule(printer_geometry, glued);
            FAIL("The arrange did not fail");
        } catch (const ObjectOutOfRangeException& error) {
            CHECK(error.object_id == 4);
        }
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
    // The box far from the origin is arranged about its center.
    CHECK(fits == std::vector<bool>{true, false, false, true, false, false, true});
}

TEST_CASE(
    "The zones of the overloads for printer types check the range of the box levels",
    "[Sequential Arrangement Interface]"
)
{
    // A 50 x 20 mm box at X 800..850 mm: with the convex levels of the MK3S (at most 10 mm) its
    // zones stay within the range of the 32-bit Clipper (about 1073.7 mm), but the box levels add
    // the gantry (250 mm on each side of the nozzle) to it: the sum leaves the range.
    const SolverConfiguration solver_configuration;
    const Slic3r::Polygon box = make_RectanglePolygon(800., -10., 850., 10.);
    std::vector<Slic3r::Polygon> unreachable_polygons;
    CHECK_NOTHROW(prepare_UnreachableZonePolygons(
        solver_configuration,
        {box, box},
        {Slic3r::Polygon{}, Slic3r::Polygon{}},
        {{}, {}},
        {{}, {}},
        SEQ_UNREACHABLE_POLYGON_CONVEX_LEVELS_MK3S,
        SEQ_UNREACHABLE_POLYGON_BOX_LEVELS_MK3S,
        unreachable_polygons
    ));
    unreachable_polygons.clear();
    CHECK_THROWS_AS(
        prepare_UnreachableZonePolygons(
            solver_configuration,
            {box, box},
            {box, box},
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
    "The check moves an object about its center exactly when the arrangement does",
    "[Sequential Arrangement Interface]"
)
{
    // Objects swept in steps of 0.1 mm across the limit of the range of their zones with the CORE
    // One slices (about 1073.7 mm less the largest slice). Close to the limit, the larger polygons
    // of the arrangement leave the range where those of the check stay within it. The check then
    // takes the shift of the arrangement, so that both truncate the object to the grid of the
    // solver alike. The bound that triggers the question depends on the size of the object (the
    // extension of the decimation is 10 % of it, at least 10 mm), on the decimation of outlines of
    // many vertices, and on the box levels: a square, a round object and a tall object are swept.
    const PrinterGeometry printer_geometry = make_CoreOnePrinterGeometry();
    const SolverConfiguration solver_configuration(printer_geometry);
    const coord_t mm = SEQ_TEST_MM;

    // The shifts of the check and of the arrangement of the object whose far edge in X is at each
    // step from @p from to @p to mm; counts the objects that the arrangement takes where they are,
    // moves, and moves in the band where the check alone would take them where they are.
    struct Sweep
    {
        int in_place = 0, moved = 0, band = 0;
    };

    const auto sweep =
        [&](const std::function<ObjectToPrint(double)>& object_at,
            const double from,
            const double to)
    {
        Sweep counts;
        for (int step = 0; from + 0.1 * step <= to + 1e-9; ++step) {
            const double far = from + 0.1 * step;
            INFO("far edge at " << far << " mm");
            const ObjectToPrint object = object_at(far);
            std::vector<Slic3r::Polygon> convex_level_polygons, box_level_polygons;
            std::vector<std::vector<Slic3r::Polygon>> extruder_convex_level_polygons,
                extruder_box_level_polygons;
            const auto clear = [&]()
            {
                convex_level_polygons.clear();
                box_level_polygons.clear();
                extruder_convex_level_polygons.clear();
                extruder_box_level_polygons.clear();
            };
            const auto shift_of = [&](const bool extra_safety) -> std::optional<ObjectShift>
            {
                clear();
                try {
                    return prepare_ExtruderPolygonsAboutCenter(
                        solver_configuration,
                        printer_geometry,
                        object,
                        convex_level_polygons,
                        box_level_polygons,
                        extruder_convex_level_polygons,
                        extruder_box_level_polygons,
                        extra_safety
                    );
                } catch (const ObjectTooLargeException&) {
                    return std::nullopt;
                }
            };
            const std::optional<ObjectShift> check   = shift_of(false);
            const std::optional<ObjectShift> arrange = shift_of(true);
            REQUIRE(check.has_value());
            REQUIRE(arrange.has_value());
            CHECK(check->x == arrange->x);
            CHECK(check->y == arrange->y);
            // Whether the check alone would take the object where it is.
            bool check_in_place = true;
            try {
                clear();
                prepare_ExtruderPolygons(
                    solver_configuration,
                    printer_geometry,
                    object,
                    convex_level_polygons,
                    box_level_polygons,
                    extruder_convex_level_polygons,
                    extruder_box_level_polygons,
                    false
                );
            } catch (const ObjectOutOfRangeException&) {
                check_in_place = false;
            }
            if (*arrange == ObjectShift{}) {
                ++counts.in_place;
            } else {
                ++counts.moved;
                counts.band += check_in_place ? 1 : 0;
            }
        }
        WARN(
            "in place "
            << counts.in_place
            << ", moved "
            << counts.moved
            << ", of which in the band "
            << counts.band
        );
        // The sweep crosses the limit, and the band where only the arrangement leaves the range.
        CHECK(counts.in_place > 0);
        CHECK(counts.moved > 0);
        CHECK(counts.band > 0);
        return counts;
    };

    SECTION("A 20 mm square at the convex levels")
    {
        // The largest slice reaches 69 mm: the limit is at about 1004.7 mm.
        const Sweep counts = sweep(
            [](const double far)
            { return make_LowObject(1, make_RectanglePolygon(far - 20., -10., far, 10.)); },
            990.,
            1010.
        );
        CHECK(counts.moved > counts.band);
    }

    SECTION("A round object of 200 mm and 128 vertices at the convex levels")
    {
        // The extension of the decimation is 20 mm.
        sweep(
            [](const double far)
            {
                Slic3r::Polygon round = make_EllipsePolygon(128, 100., 100., 0.);
                round.translate(Point(coord_t(std::llround((far - 100.) * SEQ_TEST_MM)), 0));
                return make_LowObject(1, round);
            },
            975.,
            1010.
        );
    }

    SECTION("A tall 100 mm square at every level including the box levels")
    {
        // The box levels reach 300 mm: the limit is at about 773.7 mm.
        sweep(
            [&](const double far)
            {
                const Slic3r::Polygon square = make_RectanglePolygon(far - 100., -50., far, 50.);
                ObjectToPrint object;
                object.id           = 1;
                object.total_height = 200 * mm;
                for (const coord_t height : {0, 2 * mm, 23 * mm, 33 * mm, 120 * mm, 170 * mm}) {
                    object.pgns_at_height.emplace_back(height, square);
                }
                return object;
            },
            755.,
            785.
        );
    }
}
