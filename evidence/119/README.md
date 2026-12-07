# #119

See [evidence/12](../12/README.md). The unit test "Text using the surface is updated when no other part of the object has a surface" aborts before the fix at `EmbossJob.cpp:335 ASSERT(!sources.empty())` and passes after it. The test's object holds the text, a modifier and a model part without triangles, so no volume provides a surface. That is all the test covers. The reported crash with a printable die (inside CGAL corefinement) is not reproduced, so the issue stays open.
