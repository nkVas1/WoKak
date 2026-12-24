add_executable(wkak_tests test_core.cpp)
target_link_libraries(wkak_tests PRIVATE wkak_core)
add_test(NAME core_unit_tests COMMAND wkak_tests)