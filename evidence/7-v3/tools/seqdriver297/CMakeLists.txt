# Added to a version_2.9.7 source tree by build297.sh (add_subdirectory(seqdriver)).
add_executable(seqdriver seqdriver.cpp)
target_link_libraries(seqdriver PRIVATE libslic3r)
