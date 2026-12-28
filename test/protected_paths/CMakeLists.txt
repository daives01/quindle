add_executable(ProtectedPathsTest ProtectedPathsTest.cpp TransferFilesTest.cpp)

target_include_directories(ProtectedPathsTest PRIVATE
  ${REPO_ROOT}/src
  ../library_builder/stubs
)

target_link_libraries(ProtectedPathsTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ProtectedPathsTest)
