// Dump of the inputs of check_ScheduledObjectsForSequentialConflict(), the same text format in the
// 2.9.7 and 3.0 trees (investigation of #707). Header only; placed next to seq_interface.hpp.
//
// SEQ_DUMP=<prefix> makes every call of the hooked check write <prefix>.<n>.txt (n from 0).
#pragma once

#include <libseqarrange/seq_interface.hpp>

#include <cstdlib>
#include <fstream>
#include <istream>
#include <ostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace seqdump {

using Poly  = decltype(Sequential::PrinterGeometry{}.plate);
using Coord = decltype(Sequential::ObjectToPrint{}.total_height);

inline void write_polygon(std::ostream& o, const Poly& p)
{
    o << p.points.size();
    for (const auto& pt : p.points)
        o << ' ' << pt.x() << ' ' << pt.y();
    o << '\n';
}

inline Poly read_polygon(std::istream& in)
{
    size_t n = 0;
    in >> n;
    Poly p;
    for (size_t i = 0; i < n; ++i) {
        long long x = 0, y = 0;
        in >> x >> y;
        p.points.emplace_back(Coord(x), Coord(y));
    }
    return p;
}

struct Dump
{
    Sequential::PrinterGeometry geometry;
    std::vector<Sequential::ObjectToPrint> objects;
    Sequential::ScheduledPlate plate;
};

inline void write(
    std::ostream& o,
    const Sequential::PrinterGeometry& g,
    const std::vector<Sequential::ObjectToPrint>& objects,
    const Sequential::ScheduledPlate& plate
)
{
    o << "plate ";
    write_polygon(o, g.plate);
    o << "convex_heights " << g.convex_heights.size();
    for (auto h : g.convex_heights)
        o << ' ' << h;
    o << "\nbox_heights " << g.box_heights.size();
    for (auto h : g.box_heights)
        o << ' ' << h;
    o << "\nslices " << g.extruder_slices.size() << '\n';
    for (const auto& [h, pgns] : g.extruder_slices) {
        o << h << ' ' << pgns.size() << '\n';
        for (const auto& p : pgns)
            write_polygon(o, p);
    }
    o << "objects " << objects.size() << '\n';
    for (const auto& ob : objects) {
        o << ob.id << ' ' << int(ob.glued_to_next) << ' ' << ob.total_height << ' '
          << ob.pgns_at_height.size() << '\n';
        for (const auto& [h, p] : ob.pgns_at_height) {
            o << h << ' ';
            write_polygon(o, p);
        }
    }
    o << "schedule " << plate.scheduled_objects.size() << '\n';
    for (const auto& s : plate.scheduled_objects)
        o << s.id << ' ' << s.x << ' ' << s.y << '\n';
}

inline void expect(std::istream& in, const char* word)
{
    std::string w;
    in >> w;
    if (w != word)
        throw std::runtime_error(std::string("dump: expected ") + word + ", got " + w);
}

inline Dump read(std::istream& in)
{
    Dump d;
    size_t n = 0;
    expect(in, "plate");
    d.geometry.plate = read_polygon(in);
    expect(in, "convex_heights");
    in >> n;
    for (size_t i = 0; i < n; ++i) {
        long long h;
        in >> h;
        d.geometry.convex_heights.insert(Coord(h));
    }
    expect(in, "box_heights");
    in >> n;
    for (size_t i = 0; i < n; ++i) {
        long long h;
        in >> h;
        d.geometry.box_heights.insert(Coord(h));
    }
    expect(in, "slices");
    in >> n;
    for (size_t i = 0; i < n; ++i) {
        long long h;
        size_t m;
        in >> h >> m;
        auto& v = d.geometry.extruder_slices[Coord(h)];
        for (size_t j = 0; j < m; ++j)
            v.push_back(read_polygon(in));
    }
    expect(in, "objects");
    in >> n;
    for (size_t i = 0; i < n; ++i) {
        Sequential::ObjectToPrint ob;
        int glued;
        long long th;
        size_t m;
        in >> ob.id >> glued >> th >> m;
        ob.glued_to_next = glued != 0;
        ob.total_height  = Coord(th);
        for (size_t j = 0; j < m; ++j) {
            long long h;
            in >> h;
            Poly p = read_polygon(in);
            ob.pgns_at_height.emplace_back(Coord(h), p);
        }
        d.objects.push_back(ob);
    }
    expect(in, "schedule");
    in >> n;
    for (size_t i = 0; i < n; ++i) {
        int id;
        long long x, y;
        in >> id >> x >> y;
        d.plate.scheduled_objects.emplace_back(id, Coord(x), Coord(y));
    }
    return d;
}

inline void dump_if_requested(
    const Sequential::PrinterGeometry& g,
    const std::vector<Sequential::ObjectToPrint>& objects,
    const Sequential::ScheduledPlate& plate
)
{
    static int counter = 0;
    if (const char* prefix = std::getenv("SEQ_DUMP")) {
        std::ofstream f(std::string(prefix) + "." + std::to_string(counter++) + ".txt");
        write(f, g, objects, plate);
    }
}

} // namespace seqdump
