// Time to parse a Connect printer list like parse_connect_printer_list(): parse the body, then
// dump each printer object again. Prints the fastest of 20 runs per list size.
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>

int main()
{
    for (const int count : {10, 100, 500, 2000}) {
        nlohmann::json list{{"printers", nlohmann::json::array()}};
        for (int i = 0; i < count; ++i) {
            nlohmann::json printer{
                {"uuid", "00000000-0000-0000-0000-" + std::to_string(100000000000 + i)},
                {"name", "Printer " + std::to_string(i)},
                {"model", "Model"},
                {"base_model", "Base"},
                {"connect_state", "IDLE"},
                {"location", "Room " + std::to_string(i % 10)},
                {"nozzle_diameter", 0.4},
                {"slots", nlohmann::json::array()},
            };
            for (int slot = 0; slot < 5; ++slot) {
                printer["slots"].push_back(
                    {{"index", slot},
                     {"material", "PLA"},
                     {"color", "#FF8000"},
                     {"temperature", 215},
                     {"remaining", 0.75}}
                );
            }
            for (int field = 0; field < 20; ++field) {
                printer["field_" + std::to_string(field)] = "value " + std::to_string(field * i);
            }
            list["printers"].push_back(std::move(printer));
        }
        const std::string body = list.dump();

        double best_ms = 1e9;
        for (int run = 0; run < 20; ++run) {
            const auto start           = std::chrono::steady_clock::now();
            const nlohmann::json json  = nlohmann::json::parse(body);
            std::size_t dumped         = 0;
            for (const nlohmann::json& printer : json["printers"]) {
                dumped += printer.dump().size();
            }
            const auto end = std::chrono::steady_clock::now();
            best_ms = std::min(best_ms, std::chrono::duration<double, std::milli>(end - start).count());
            if (dumped == 0) {
                return 1;
            }
        }
        std::printf("%5d printers, %8zu bytes: %7.2f ms\n", count, body.size(), best_ms);
    }
    return 0;
}
