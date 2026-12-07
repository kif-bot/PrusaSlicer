#ifndef slic3r_SLA_SuppotstIslands_UniformSupportIsland_hpp_
#define slic3r_SLA_SuppotstIslands_UniformSupportIsland_hpp_

#include <libslic3r/ExPolygon.hpp>
#include "libslic3r/SLA/SupportIslands/SampleConfig.hpp"
#include "SupportIslandPoint.hpp"
#include "libslic3r/SLA/SupportPointGenerator.hpp" // Peninsula

namespace Slic3r::sla {

/// <summary>
/// Distribute support points across island area defined by ExPolygon.
/// </summary>
/// <param name="island">Shape of island</param>
/// <param name="permanent">Place supported by already existing supports</param>
/// <param name="config">Configuration of support density</param>
/// <returns>Support points laying inside of the island</returns>
SupportIslandPoints uniform_support_island(
    const ExPolygon &island, const Points &permanent, const SampleConfig &config);

/// <summary>
/// Distribute support points across peninsula
/// </summary>
/// <param name="peninsula">half island with anotation of the coast and land outline</param>
/// <param name="permanent">Place supported by already existing supports</param>
/// <param name="config">Density distribution parameters</param>
/// <returns>Support points laying inside of the peninsula</returns>
SupportIslandPoints uniform_support_peninsula(
    const Peninsula &peninsula, const Points& permanent, const SampleConfig &config);

/// <summary>
/// Remove support points at the position of another support point. Of such points, the one which
/// can not move is kept.
/// </summary>
/// <param name="supports">In/Out support points</param>
void remove_duplicit_positions(SupportIslandPoints& supports);

/// <summary>
/// Maximal count of moves of one support point in move_duplicit_positions()
/// </summary>
constexpr size_t max_count_of_duplicit_moves = 32;

/// <summary>
/// Move apart support points at one position after aligning: move one of them to the half of its
/// last move, or the other one when it does not move. Each point moves at most
/// max_count_of_duplicit_moves times. When neither point of the pair moves, one of them is
/// removed, keeping the one which can not move.
/// </summary>
/// <param name="supports">In/Out aligned support points</param>
/// <param name="prev_position">Positions of the support points before aligning</param>
void move_duplicit_positions(SupportIslandPoints& supports, const Points& prev_position);

/// <summary>
/// Check for tests that developer do not forget disable visualization after debuging.
/// </summary>
bool is_uniform_support_island_visualization_disabled();

} // namespace Slic3r::sla
#endif // slic3r_SLA_SuppotstIslands_UniformSupportIsland_hpp_
