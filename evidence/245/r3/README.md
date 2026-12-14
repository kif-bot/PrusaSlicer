# #245 round 3: reject a painting split with an invalid special side

Branch `epic/27-245-bambu-painting`, head `d6805cb8f8` (round 2 was `219f356368`).
Built in the project's Linux build container, `cmake --build build -j8`, `ctest -j4`.

## Red (`red-*`)
`to_red.patch` restores the `Model3mf.cpp` of `219f356368`: the validator without the special-side check.
The test "3MF triangle painting which is no complete split tree is loaded unpainted" fails only for the new values `4444F`, `444E`, `44D` and `4444B`, with 5 failed assertions each (20 of 314).
The old validator accepts them, so those triangles are loaded painted. Every other value of the test passes.

## Green
| run | result |
|---|---|
| invalid-painting test | 1/1 test case, 322 assertions |
| `[Painting]` | 10/10 test cases, 731 assertions |
| `[3mf]` | 24/24, 838 assertions |
| full ctest | 22/22, no rerun needed |
