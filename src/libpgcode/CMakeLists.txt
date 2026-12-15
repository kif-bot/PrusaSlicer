cmake_minimum_required(VERSION 3.13)
project(libpgcode)

add_library(libpgcode
    include/Slic3r/Biz/libpgcode/ContextMarker.hpp
    include/Slic3r/Biz/libpgcode/LineContext.hpp
    include/Slic3r/Biz/libpgcode/LineContextCollector.hpp
    include/Slic3r/Biz/libpgcode/LineView.hpp
    include/Slic3r/Biz/libpgcode/ModalState.hpp
    include/Slic3r/Biz/libpgcode/PostProcessorConfig.hpp
    include/Slic3r/Biz/libpgcode/Processor.hpp
    include/Slic3r/Biz/libpgcode/ProcessorConfig.hpp
    include/Slic3r/Biz/libpgcode/ProcessorResult.hpp
    include/Slic3r/Biz/libpgcode/Sections.hpp
    include/Slic3r/Biz/libpgcode/ToolSelection.hpp
    include/Slic3r/Biz/libpgcode/Types.hpp
    include/Slic3r/Biz/libpgcode/Utils.hpp

    src/Slic3r/Biz/libpgcode/ContextMarker.cpp
    src/Slic3r/Biz/libpgcode/LineContext.cpp
    src/Slic3r/Biz/libpgcode/LineContextCollector.cpp
    src/Slic3r/Biz/libpgcode/LineView.cpp
    src/Slic3r/Biz/libpgcode/ModalState.cpp
    src/Slic3r/Biz/libpgcode/OptionsZCorrector.hpp
    src/Slic3r/Biz/libpgcode/OptionsZCorrector.cpp
    src/Slic3r/Biz/libpgcode/PostProcessorConfig.cpp
    src/Slic3r/Biz/libpgcode/Processor.cpp
    src/Slic3r/Biz/libpgcode/ProcessorConfig.cpp
    src/Slic3r/Biz/libpgcode/ProcessorImpl.hpp
    src/Slic3r/Biz/libpgcode/ProcessorImpl.cpp
    src/Slic3r/Biz/libpgcode/ProcessorResult.cpp
    src/Slic3r/Biz/libpgcode/Sections.cpp
    src/Slic3r/Biz/libpgcode/TimeBlock.hpp
    src/Slic3r/Biz/libpgcode/TimeBlock.cpp
    src/Slic3r/Biz/libpgcode/TimeMachine.hpp
    src/Slic3r/Biz/libpgcode/TimeMachine.cpp
    src/Slic3r/Biz/libpgcode/TimeProcessor.hpp
    src/Slic3r/Biz/libpgcode/TimeProcessor.cpp
    src/Slic3r/Biz/libpgcode/ToolSelection.cpp
    src/Slic3r/Biz/libpgcode/Types.cpp
    src/Slic3r/Biz/libpgcode/UsedFilaments.hpp
    src/Slic3r/Biz/libpgcode/UsedFilaments.cpp
    src/Slic3r/Biz/libpgcode/Utils.cpp
)

set_target_properties(libpgcode PROPERTIES PREFIX "")

target_include_directories(libpgcode PUBLIC include)
target_include_directories(libpgcode PRIVATE src)

if (NOT EMSCRIPTEN)
    target_link_libraries(libpgcode PUBLIC boost_headeronly)
endif ()
target_link_libraries(libpgcode PUBLIC slic3r-domain slic3r-gcode-reader slic3r-base)
target_link_libraries(libpgcode PRIVATE localesutils fastfloat)

if(SLIC3R_BUILD_TESTS)
    add_executable(libpgcode-tests
        test/Slic3r/Biz/libpgcode/ContextMarkerTests.cpp
        test/Slic3r/Biz/libpgcode/LineContextCollectorTests.cpp
        test/Slic3r/Biz/libpgcode/LineViewContextTests.cpp
        test/Slic3r/Biz/libpgcode/ModalStateTests.cpp
        test/Slic3r/Biz/libpgcode/SectionsTests.cpp
    )
    target_include_directories(libpgcode-tests PRIVATE test)

    target_link_libraries(libpgcode-tests PRIVATE libpgcode localesutils Catch2::Catch2WithMain)

    add_test(NAME libpgcode-tests
        COMMAND libpgcode-tests ${CATCH_ALL_ARGS}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
    slic3r_set_test_timeout(libpgcode-tests 300)
endif()

