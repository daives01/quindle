# The Libby app's logic, with OpenSSL in place of wolfSSL.
if(APPLE AND NOT OPENSSL_ROOT_DIR)
  set(OPENSSL_ROOT_DIR /opt/homebrew/opt/openssl@3)
endif()
find_package(OpenSSL 3)
if(NOT OpenSSL_FOUND)
  message(WARNING "OpenSSL 3 not found: skipping LibbyTest")
  return()
endif()

FetchContent_Declare(arduinojson GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git GIT_TAG v7.4.2
                     SOURCE_SUBDIR no-build)
FetchContent_MakeAvailable(arduinojson)

add_library(libby_expat STATIC
  ${REPO_ROOT}/lib/expat/xmlparse.c
  ${REPO_ROOT}/lib/expat/xmlrole.c
  ${REPO_ROOT}/lib/expat/xmltok.c
)
target_include_directories(libby_expat PUBLIC ${REPO_ROOT}/lib/expat)
target_compile_definitions(libby_expat PUBLIC XML_GE=0 XML_CONTEXT_BYTES=1024)
target_compile_options(libby_expat PRIVATE -w)

add_executable(LibbyTest
  FormatTest.cpp
  LibbyClientTest.cpp
  AdeptTest.cpp
  ${REPO_ROOT}/src/libby/Xml.cpp
  ${REPO_ROOT}/src/libby/Codec.cpp
  ${REPO_ROOT}/src/libby/License.cpp
  ${REPO_ROOT}/src/libby/LibbyClient.cpp
  ${REPO_ROOT}/src/libby/AdeptAccount.cpp
  ${REPO_ROOT}/src/libby/AdeptClient.cpp
  ${REPO_ROOT}/src/libby/Shelf.cpp
  ${REPO_ROOT}/src/util/StringUtils.cpp
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp
)
target_include_directories(LibbyTest PRIVATE
  ${REPO_ROOT}/src
  ${REPO_ROOT}/lib/Memory
  ${REPO_ROOT}/lib/Utf8
  ${REPO_ROOT}/freeink-sdk/libs/book/ContentProtection/include
)
target_include_directories(LibbyTest SYSTEM PRIVATE ${arduinojson_SOURCE_DIR}/src)
target_link_libraries(LibbyTest PRIVATE crosspoint_test_common libby_expat OpenSSL::Crypto GTest::gtest_main)
gtest_discover_tests(LibbyTest)
