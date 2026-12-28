add_executable(TextSearchTest
  TextSearchTest.cpp
  ${REPO_ROOT}/lib/Epub/Epub/TextSearch.cpp
  ${REPO_ROOT}/lib/Epub/Epub/htmlEntities.cpp
  $<TARGET_OBJECTS:test_utf8>
)

target_include_directories(TextSearchTest PRIVATE
  ${REPO_ROOT}/test/koreader_xpath_resolver/stubs
  ${REPO_ROOT}/lib/Epub/Epub
  ${REPO_ROOT}/lib/Utf8
  ${REPO_ROOT}/lib/XmlParserUtils
)

target_link_libraries(TextSearchTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
  test_epub_expat
)

gtest_discover_tests(TextSearchTest)
