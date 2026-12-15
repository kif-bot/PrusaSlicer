# The ctest timeouts of the test suites, so that a hanging test fails its suite instead of
# stalling the whole test run.
#
# Each suite gets a timeout of about 4 times its slowest observed run in Release (ctest -j4), at
# least 300 s. Slower builds, e.g. Debug or with sanitizers, multiply them with
# SLIC3R_TEST_TIMEOUT_SCALE; 0 disables the timeouts.

set(SLIC3R_TEST_TIMEOUT_SCALE 1 CACHE STRING
    "Factor (a whole number) of the ctest timeouts of the test suites; 0 disables them")
if (NOT SLIC3R_TEST_TIMEOUT_SCALE MATCHES "^[0-9]+$")
    message(FATAL_ERROR
        "SLIC3R_TEST_TIMEOUT_SCALE must be a whole number, not '${SLIC3R_TEST_TIMEOUT_SCALE}'")
endif ()

# Sets the ctest timeout of the test @p test_name to @p seconds times SLIC3R_TEST_TIMEOUT_SCALE.
function(slic3r_set_test_timeout test_name seconds)
    if (SLIC3R_TEST_TIMEOUT_SCALE GREATER 0)
        math(EXPR timeout "${seconds} * ${SLIC3R_TEST_TIMEOUT_SCALE}")
        set_tests_properties(${test_name} PROPERTIES TIMEOUT ${timeout})
    endif ()
endfunction()
