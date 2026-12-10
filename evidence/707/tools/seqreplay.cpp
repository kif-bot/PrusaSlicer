// Replays a seqdump.hpp dump through the libseqarrange of the tree it is built in (#707):
// prints the verdict of check_ScheduledObjectsForSequentialConflict() and the polygons that the
// check prepares for every object (decimated levels, scaled-down object polygon, unreachable zones).
//
// Usage: seqreplay <dump.txt> [polygons]
//   "polygons" also prints the prepared polygons.
//   SEQ_REPLAY_SHIFT="<id> <dx> <dy>" moves the scheduled position of one object (scaled units).
#include <libseqarrange/seq_interface.hpp>
#include "seq_preprocess.hpp"
#include "libseqarrange/seqdump.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace Sequential;

static void print_polygon(const char* label, const seqdump::Poly& p)
{
    std::cout << label << ' ';
    seqdump::write_polygon(std::cout, p);
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::cerr << "usage: seqreplay <dump.txt> [polygons]\n";
        return 2;
    }
    std::ifstream in(argv[1]);
    seqdump::Dump d = seqdump::read(in);
    if (const char* shift = std::getenv("SEQ_REPLAY_SHIFT")) {
        std::istringstream ss(shift);
        int id;
        long long dx, dy;
        ss >> id >> dx >> dy;
        for (auto& s : d.plate.scheduled_objects)
            if (s.id == id) {
                s.x += seqdump::Coord(dx);
                s.y += seqdump::Coord(dy);
            }
    }
    // SEQ_REPLAY_JITTER="<seed> <amplitude>" adds a pseudo-random offset of up to +-amplitude
    // (scaled units) to every hull vertex, the same per object, as float noise would.
    if (const char* jitter = std::getenv("SEQ_REPLAY_JITTER")) {
        std::istringstream ss(jitter);
        unsigned seed;
        long long amplitude;
        ss >> seed >> amplitude;
        unsigned state = seed * 2654435761u + 1u;
        auto next = [&state, amplitude]() {
            state = state * 1664525u + 1013904223u;
            return seqdump::Coord(static_cast<long long>(state >> 8) % (2 * amplitude + 1) - amplitude);
        };
        for (ObjectToPrint& object : d.objects)
            for (auto& [h, p] : object.pgns_at_height)
                for (auto& pt : p.points)
                    { const auto dx = next(); const auto dy = next(); pt.x() += dx; pt.y() += dy; }
    }
    SolverConfiguration solver_configuration(d.geometry);
    // SEQ_REPLAY_NODECIMATE=1 checks the hulls as they are (no decimation).
    if (std::getenv("SEQ_REPLAY_NODECIMATE"))
        solver_configuration.decimation_precision = SEQ_DECIMATION_PRECISION_UNDEFINED;
    const auto conflict = check_ScheduledObjectsForSequentialConflict(
        solver_configuration, d.geometry, d.objects, std::vector<ScheduledPlate>(1, d.plate)
    );
    if (conflict)
        std::cout << "verdict " << conflict->first << '|' << conflict->second << '\n';
    else
        std::cout << "verdict none\n";

    if (argc > 2 && std::string(argv[2]) == "polygons") {
        for (const ObjectToPrint& object : d.objects) {
            std::vector<seqdump::Poly> convex_level, box_level, unreachable;
            std::vector<std::vector<seqdump::Poly>> extruder_convex_level, extruder_box_level;
            seqdump::Poly object_polygon;
            prepare_ExtruderPolygons(
                solver_configuration, d.geometry, object, convex_level, box_level,
                extruder_convex_level, extruder_box_level, false
            );
            prepare_ObjectPolygons(
                solver_configuration, convex_level, box_level, extruder_convex_level,
                extruder_box_level, object_polygon, unreachable
            );
            std::cout << "object " << object.id << '\n';
            for (const auto& [h, p] : object.pgns_at_height) {
                std::cout << "input " << h << ' ';
                seqdump::write_polygon(std::cout, p);
            }
            for (const auto& p : convex_level)
                print_polygon("convex_level", p);
            for (const auto& p : box_level)
                print_polygon("box_level", p);
            print_polygon("object_polygon", object_polygon);
            for (const auto& p : unreachable)
                print_polygon("unreachable", p);
        }
    }
    return 0;
}
