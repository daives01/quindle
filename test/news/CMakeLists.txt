FetchContent_Declare(arduinojson GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git GIT_TAG v7.4.2
                     SOURCE_SUBDIR no-build)
FetchContent_MakeAvailable(arduinojson)

add_executable(NewsTest
  NewsTest.cpp
  NewsStoreTest.cpp
  NewsSyncTest.cpp
  ${REPO_ROOT}/src/news/NewsStore.cpp
  ${REPO_ROOT}/src/news/NewsSync.cpp
  ${REPO_ROOT}/src/news/ArticleEpub.cpp
  ${REPO_ROOT}/src/news/ArticleHtml.cpp
  ${REPO_ROOT}/src/news/FeedFinder.cpp
  ${REPO_ROOT}/src/news/FeedParser.cpp
  ${REPO_ROOT}/src/util/HtmlToPlainText.cpp
  ${REPO_ROOT}/lib/Epub/Epub/htmlEntities.cpp
  ${REPO_ROOT}/lib/expat/xmlparse.c
  ${REPO_ROOT}/lib/expat/xmlrole.c
  ${REPO_ROOT}/lib/expat/xmltok.c
)

target_include_directories(NewsTest PRIVATE
  ${REPO_ROOT}/test/sync_extensions/stubs
  ${REPO_ROOT}/lib/Memory
  ${REPO_ROOT}/test/library_builder/stubs
  ${REPO_ROOT}/lib/hal
  ${REPO_ROOT}/lib/Serialization
  ${REPO_ROOT}/src
  ${REPO_ROOT}/lib/Epub
  ${REPO_ROOT}/lib/XmlParserUtils
  ${REPO_ROOT}/lib/expat
)
target_include_directories(NewsTest SYSTEM PRIVATE ${arduinojson_SOURCE_DIR}/src)

target_compile_definitions(NewsTest PRIVATE
  XML_CONTEXT_BYTES=0
  XML_GE=0
)

target_link_libraries(NewsTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(NewsTest)
