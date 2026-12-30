cmake_minimum_required(VERSION 3.16)
project(crosspoint_reader_tests C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)
option(TEST_SANITIZERS "Run host tests with ASan and UBSan" OFF)
if(TEST_SANITIZERS)
  add_compile_options(-g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined)
  add_link_options(-fsanitize=address,undefined)
endif()
# Most tests spend more time optimizing GoogleTest assertions than running them.
add_compile_options($<$<CONFIG:Release>:-O0>)

FetchContent_Declare(arduinojson GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git GIT_TAG v7.4.2
                     SOURCE_SUBDIR no-build)
FetchContent_MakeAvailable(arduinojson)

FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.17.0
)

set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

# lib/OtShaper, the Indic shaping engine, for tests that shape.
file(GLOB OT_SHAPER_SOURCES ${REPO_ROOT}/lib/OtShaper/*.cpp)
set(OT_SHAPER_INCLUDE_DIR ${REPO_ROOT}/lib/OtShaper)

add_library(crosspoint_test_common INTERFACE)
target_include_directories(crosspoint_test_common INTERFACE
  ${REPO_ROOT}
  ${REPO_ROOT}/lib
)
target_compile_options(crosspoint_test_common INTERFACE
  -Wall
  -Wextra
  -pedantic
)

add_library(test_epub_expat STATIC
  ${REPO_ROOT}/lib/expat/xmlparse.c
  ${REPO_ROOT}/lib/expat/xmlrole.c
  ${REPO_ROOT}/lib/expat/xmltok.c
)
target_include_directories(test_epub_expat PUBLIC ${REPO_ROOT}/lib/expat)
target_compile_definitions(test_epub_expat PUBLIC XML_GE=0 XML_CONTEXT_BYTES=0)

add_library(test_utf8 OBJECT ${REPO_ROOT}/lib/Utf8/Utf8.cpp)
target_include_directories(test_utf8 PUBLIC ${REPO_ROOT}/lib/Utf8)
add_library(test_shaper OBJECT ${OT_SHAPER_SOURCES})
foreach(target IN ITEMS test_utf8 test_shaper)
  target_link_libraries(${target} PRIVATE crosspoint_test_common)
  target_compile_options(${target} PRIVATE -O2)
endforeach()

enable_testing()
include(GoogleTest)

add_subdirectory(app_icon)
add_subdirectory(streaming_json_parser)
add_subdirectory(release_json_parser)
add_subdirectory(differential_rounding)
add_subdirectory(scaled_glyph)
add_subdirectory(font_decompressor)
add_subdirectory(hyphenation_eval)
add_subdirectory(utf8_compose)
add_subdirectory(indic_text)
add_subdirectory(ot_shaper)
add_subdirectory(complex_shaper)
add_subdirectory(flash_blob_cache)
add_subdirectory(text_block_display)
add_subdirectory(opds_filename)
add_subdirectory(url_utils)
add_subdirectory(news)
add_subdirectory(reading_stats)
add_subdirectory(opds_feed_error)
add_subdirectory(html_to_plain_text)
add_subdirectory(library_text)
add_subdirectory(library_format)
add_subdirectory(library_index_file)
add_subdirectory(library_builder)
add_subdirectory(minibidi_arabic)
add_subdirectory(combining_marks)
add_subdirectory(credential_integrity)
add_subdirectory(xml_parser_utils)
add_subdirectory(token_boundary)
add_subdirectory(koreader_xpath_resolver)
add_subdirectory(text_search)
add_subdirectory(progress_comparison)
add_subdirectory(font_cache_manager)
add_subdirectory(css_parser)
add_subdirectory(chapter_html_slim_parser)
add_subdirectory(korean_line_breaking)
add_subdirectory(em_dash_line_breaking)
add_subdirectory(ligature_guard)
add_subdirectory(page_link)
add_subdirectory(content_opf_parser)
add_subdirectory(chapter_position)
add_subdirectory(book_metadata_cache)
add_subdirectory(home_button)
add_subdirectory(button_press_navigation)

add_subdirectory(inflate_stream)
add_subdirectory(inflate_reader)
add_subdirectory(zip_file)
add_subdirectory(xtc_parser)
add_subdirectory(fs_helpers)
add_subdirectory(http_header)
add_subdirectory(txt_to_html)

add_subdirectory(absolute_grayscale)

add_subdirectory(gif_support)
add_subdirectory(image_cache_replay)

add_subdirectory(bmp_to_bmp)
add_subdirectory(png_to_bmp)
add_subdirectory(jpeg_to_bmp)

add_subdirectory(sd_card_font)
add_subdirectory(sd_font_registry)
add_subdirectory(clipping_preview)
add_subdirectory(glyph_bitmap)
add_subdirectory(bmp_stream_writer)

add_subdirectory(clipping_store)
add_subdirectory(reader_session)
add_subdirectory(plugin_catalog_paging)
add_subdirectory(plugin_event_budget)
add_subdirectory(font_manifest_reader)
add_subdirectory(plugin_manifest_classification)
add_subdirectory(plugin_picker_layout)
add_subdirectory(protected_paths)
add_subdirectory(protected_reads)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
include(host.cmake)
add_test(NAME ImageOpsConfig COMMAND ${CMAKE_COMMAND} -E env "CXX=${CMAKE_CXX_COMPILER}"
  "CXX_COMPILER_ARG1=${CMAKE_CXX_COMPILER_ARG1}"
  ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/image_ops/run_image_ops.py --config-only)
add_test(NAME translation_spacing COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_translation_spacing.py)
add_test(NAME confirmation_translations COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_confirmation_translations.py)
add_subdirectory(ble_link_note_title)
add_subdirectory(ble_chapter_build_gate)
add_subdirectory(ble_remote_turn_gate)
add_subdirectory(queued_turns)
add_subdirectory(finger_tracker)
add_subdirectory(return_stack)

add_subdirectory(${REPO_ROOT}/lib/BlePageTurner/test BlePageTurnerTests)

add_subdirectory(libby)

# Share GoogleTest across test files without force-including it in firmware sources.
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.18 AND NOT CMAKE_DISABLE_PRECOMPILE_HEADERS)
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/pch.cpp" CONTENT "")
  add_library(test_pch OBJECT "${CMAKE_CURRENT_BINARY_DIR}/pch.cpp")
  target_link_libraries(test_pch PRIVATE crosspoint_test_common GTest::gtest)
  target_precompile_headers(test_pch PRIVATE <gtest/gtest.h>)

  get_property(dirs DIRECTORY PROPERTY SUBDIRECTORIES)
  foreach(dir IN LISTS dirs)
    get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
      get_target_property(libs ${target} LINK_LIBRARIES)
      get_target_property(options ${target} COMPILE_OPTIONS)
      if("GTest::gtest_main" IN_LIST libs AND NOT "-fno-exceptions" IN_LIST options)
        get_target_property(sources ${target} SOURCES)
        list(FILTER sources EXCLUDE REGEX "Test[.]cpp$|^[$]<")
        if(sources)
          list(TRANSFORM sources PREPEND "${dir}/" REGEX "^[^/]")
          set_source_files_properties(${sources} TARGET_DIRECTORY ${target} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
        endif()
        target_precompile_headers(${target} REUSE_FROM test_pch)
      endif()
    endforeach()
  endforeach()
endif()
