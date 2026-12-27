add_executable(FingerTrackerTest FingerTrackerTest.cpp)

target_include_directories(FingerTrackerTest PRIVATE ../../src)

target_link_libraries(FingerTrackerTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(FingerTrackerTest)
