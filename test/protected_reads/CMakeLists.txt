add_executable(ProtectedReadsTest ProtectedReadsTest.cpp)
target_include_directories(ProtectedReadsTest PRIVATE
  ${REPO_ROOT}/lib/Epub/Epub
  ${REPO_ROOT}/freeink-sdk/libs/book/ContentProtection/include)
target_link_libraries(ProtectedReadsTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(ProtectedReadsTest)
