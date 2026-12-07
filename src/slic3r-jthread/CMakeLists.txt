project(slic3r-jthread)

add_library(slic3r-jthread INTERFACE)

target_include_directories(slic3r-jthread INTERFACE include)

# Threads with a given stack size. Boost is not available in every build (e.g. the web one), where
# the threads keep the default stack size.
if (TARGET Boost::thread)
    target_link_libraries(slic3r-jthread INTERFACE Boost::thread)
    target_compile_definitions(slic3r-jthread INTERFACE SLIC3R_JTHREAD_BOOST)
endif ()
