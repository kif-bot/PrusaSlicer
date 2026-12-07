# #114: `GravityKernel() = default` may leave `active_sink` uninitialised

## Result
Not reproducible on master `3d56913680`.

In 3.0 `GravityKernel::active_sink` is a `Slic3r::Domain::Vec2d`. That type is not a plain Eigen
vector: `Domain::Advanced::Vec` (`bundled_deps/slic3r-domain-types/include/Slic3r/Domain/Types.hpp`)
has a default constructor that sets it to zero ("Eigen vectors are not 0 initialized. Fix that.").
A default constructed `GravityKernel` therefore always has `active_sink == (0, 0)`. The only caller
(`Arrange.cpp`, `std::make_unique<Kernels::GravityKernel>()`) also value-initialises it, and
`on_start_packing()` sets `active_sink` before `placement_fitness()` uses it.

## Reproducer
`GravityKernelTests.cpp` (in this directory) fills the storage with a non-zero byte pattern
(volatile stores), default-initialises a `GravityKernel` in it with placement new, and checks
`active_sink == Vec2d::Zero()` and that both optional sinks are empty.

- `after/gravity-kernel-test-master.txt`: the test passes on master.

Without the zeroing `Domain::Vec2d` constructor (a plain Eigen vector, as in 2.x) the member would
keep the pattern; on master it does not.
