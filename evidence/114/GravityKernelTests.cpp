#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <new>
#include "Slic3r/Biz/Arrange/Kernels/GravityKernel.hpp"

using Slic3r::Biz::Arrange::Kernels::GravityKernel;
using Slic3r::Domain::Vec2d;

TEST_CASE("A default constructed gravity kernel has its active sink at the origin", "[Arrange][GravityKernel]")
{
    // Fill the storage with a non-zero pattern first, so that a member the default constructor
    // leaves uninitialised shows up as garbage instead of a lucky zero. The stores are volatile,
    // as the compiler may drop plain stores to storage in which an object is constructed next.
    alignas(GravityKernel) std::byte storage[sizeof(GravityKernel)];
    volatile std::byte* const pattern{storage};
    for (std::size_t i = 0; i < sizeof(storage); ++i) {
        pattern[i] = std::byte{0xA5};
    }

    // Default-initialisation (no parentheses), as for a local variable or a member.
    GravityKernel* kernel{new (storage) GravityKernel};

    CHECK_FALSE(kernel->sink.has_value());
    CHECK_FALSE(kernel->item_sink.has_value());
    CHECK(kernel->active_sink == Vec2d::Zero());

    kernel->~GravityKernel();
}
