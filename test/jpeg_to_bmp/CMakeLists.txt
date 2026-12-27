# image_cache_replay builds the pinned JPEG decoder.
add_executable(JpegToBmpTest JpegToBmpTest.cpp
  ${REPO_ROOT}/lib/JpegToBmpConverter/JpegToBmpConverter.cpp
  ${REPO_ROOT}/lib/GfxRenderer/BitmapHelpers.cpp
  ${REPO_ROOT}/lib/GfxRenderer/BmpStreamWriter.cpp)
target_include_directories(JpegToBmpTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/stubs
  ${REPO_ROOT}/test/png_to_bmp/stubs
  ${REPO_ROOT}/test/chapter_html_slim_parser/stubs
  ${REPO_ROOT}/lib/JpegToBmpConverter
  ${REPO_ROOT}/lib/GfxRenderer
  ${REPO_ROOT}/lib/Memory)
target_link_libraries(JpegToBmpTest PRIVATE crosspoint_test_common GTest::gtest_main image_decoders_host)
gtest_discover_tests(JpegToBmpTest)
