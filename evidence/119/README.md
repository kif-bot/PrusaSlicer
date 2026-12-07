# #119

See [evidence/12](../12/README.md). The unit test "Text using the surface is updated when no other part of the object has a surface" aborts before the fix at `EmbossJob.cpp:335 ASSERT(!sources.empty())` and passes after it. That covers only a text whose other volumes are modifiers. The reported crash with a printable die (inside CGAL corefinement) is not reproduced, so the issue stays open.
