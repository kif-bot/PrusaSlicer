project(slic3r-biz-lua)

add_library(slic3r-biz-lua STATIC
        include/Slic3r/Biz/Lua/LuaEngine.hpp
        src/Slic3r/Biz/Lua/LuaEngine.cpp
        include/Slic3r/Biz/Lua/LuaException.hpp
        src/Slic3r/Biz/Lua/LuaException.cpp
        src/Slic3r/Biz/Lua/Base64Module.cpp
        src/Slic3r/Biz/Lua/JsonModule.cpp
        src/Slic3r/Biz/Lua/Sandbox.hpp
        src/Slic3r/Biz/Lua/Sandbox.cpp
)
target_include_directories(slic3r-biz-lua PUBLIC include)
target_include_directories(slic3r-biz-lua PRIVATE src)

find_package(Lua REQUIRED)

if(Lua_FOUND AND NOT TARGET Lua::Lua)
    add_library(Lua::Lua INTERFACE IMPORTED)
    set_target_properties(Lua::Lua PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${LUA_INCLUDE_DIR}"
            INTERFACE_LINK_LIBRARIES "${LUA_LIBRARIES}"
    )
endif()

# Lua randomizes the seed of its string hashes per state (luai_makeseed), which makes the
# iteration order of tables with string keys differ between runs. The Lua of the dependency
# bundle (deps/+Lua) defines a fixed seed in luaconf.h; refuse any other Lua (for example a
# system one picked up by find_package), since plugin results would not be reproducible.
include(CheckSymbolExists)
include(CMakePushCheckState)
cmake_push_check_state(RESET)
get_target_property(_slic3r_lua_includes Lua::Lua INTERFACE_INCLUDE_DIRECTORIES)
set(CMAKE_REQUIRED_INCLUDES ${_slic3r_lua_includes})
check_symbol_exists(luai_makeseed "lua.h" SLIC3R_LUA_HAS_FIXED_SEED)
cmake_pop_check_state()
if(NOT SLIC3R_LUA_HAS_FIXED_SEED)
    message(FATAL_ERROR
        "The Lua found in '${_slic3r_lua_includes}' does not define a fixed luai_makeseed. "
        "Build Lua from the dependency bundle (deps/+Lua) and point CMAKE_PREFIX_PATH to it.")
endif()

find_package(sol2 REQUIRED)
find_package(nlohmann_json 3.11 REQUIRED)
target_link_libraries(slic3r-biz-lua PUBLIC
    Lua::Lua
    sol2::sol2
    boost_headeronly
)
target_link_libraries(slic3r-biz-lua PRIVATE nlohmann_json::nlohmann_json)

if(SLIC3R_BUILD_TESTS)
    add_executable(slic3r-biz-lua-tests
        test/Slic3r/Biz/Lua/JsonBase64Tests.cpp
        test/Slic3r/Biz/Lua/LuaEngineTests.cpp
        test/Slic3r/Biz/Lua/PipelineSandboxTests.cpp
    )
    target_include_directories(slic3r-biz-lua-tests PRIVATE test)

    target_link_libraries(slic3r-biz-lua-tests PRIVATE slic3r-biz-lua Catch2::Catch2WithMain)

    add_test(NAME slic3r-biz-lua-tests
        COMMAND slic3r-biz-lua-tests ${CATCH_ALL_ARGS}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
endif()
