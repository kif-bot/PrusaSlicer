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

#include <sstream>
#include <iostream>
#include <fstream>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "seq_slic3r_types.hpp"
#include "Slic3r/Biz/Algorithms/SVG.hpp"

#include <z3++.h>

#include "libseqarrange/seq_interface.hpp"
#include "seq_utilities.hpp"
#include "seq_preprocess.hpp"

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
        try {
            check_ScheduledObjectsForSequentialConflict(
                SolverConfiguration(wide_geometry),
                wide_geometry,
                {small, object(7, square(Point(0, 0), 90 * mm))},
                {}
            );
            FAIL("The object was not rejected");
        } catch (const ObjectOutOfRangeException& error) {
            CHECK(error.object_id == 7);
        }
    }
}
