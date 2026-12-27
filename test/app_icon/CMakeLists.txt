add_executable(AppIconTest AppIconTest.cpp)
target_include_directories(AppIconTest PRIVATE ${REPO_ROOT}/src/activities/puzzles)
target_link_libraries(AppIconTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(AppIconTest)
