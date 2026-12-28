# These harnesses use assert even in Release.
function(host_test name)
  add_executable(${name} ${ARGN})
  target_compile_options(${name} PRIVATE -UNDEBUG)
  add_test(NAME ${name} COMMAND ${name})
endfunction()

set(reader ${REPO_ROOT}/src/activities/reader)
set(ui ${REPO_ROOT}/freeink-sdk/libs/ui/FreeInkUI)
function(generate_harness name script)
  cmake_parse_arguments(G "SHARED" "" "OUTPUTS;DEPENDS" ${ARGN})
  set(dir ${CMAKE_CURRENT_BINARY_DIR}/generated/${name})
  set(${name}_dir ${dir} PARENT_SCOPE)
  list(TRANSFORM G_OUTPUTS PREPEND "${dir}/")
  add_custom_command(OUTPUT ${G_OUTPUTS}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_${script}.py --generate ${dir}
    DEPENDS test_${script}.py host_sources.py ${G_DEPENDS}
    VERBATIM)
  if(G_SHARED)
    # Serialize generation when multiple executables share the same command.
    add_custom_target(${name}_source DEPENDS ${G_OUTPUTS})
  endif()
endfunction()

function(script_test name script)
  generate_harness(${name} ${script} OUTPUTS test.cpp ${ARGN})
  host_test(${name} ${${name}_dir}/test.cpp)
  target_include_directories(${name} PRIVATE ${${name}_dir})
endfunction()

script_test(VectorFontIdentity vector_font_identity DEPENDS ${REPO_ROOT}/src/SdCardFontSystem.cpp)
target_include_directories(VectorFontIdentity PRIVATE ${REPO_ROOT}/lib/EpdFont)
script_test(TrustedTimeTimezone trusted_time Arduino.h Preferences.h Logging.h esp_sntp.h)
target_include_directories(TrustedTimeTimezone PRIVATE ${REPO_ROOT}/lib/TrustedTime)
target_sources(TrustedTimeTimezone PRIVATE ${REPO_ROOT}/lib/TrustedTime/TrustedTime.cpp)
script_test(SideButtonOrientation side_button_orientation HalGPIO.h DEPENDS cpp_block.py
  ${REPO_ROOT}/src/MappedInputManager.cpp ${REPO_ROOT}/src/CrossPointSettings.cpp
  ${REPO_ROOT}/src/activities/util/FrontlightPanelActivity.cpp ${reader}/ReaderUtils.h)
target_include_directories(SideButtonOrientation PRIVATE ${REPO_ROOT}/src ${ui}/include)
script_test(BleLearning ble_learning DEPENDS ${REPO_ROOT}/src/activities/settings/BleSettingsActivity.cpp)
target_include_directories(BleLearning PRIVATE ${REPO_ROOT}/lib/BlePageTurner/include
  ${REPO_ROOT}/freeink-sdk/libs/network/BleKeyboardHost/include)
script_test(selection_buttons selection_buttons popup.cpp SHARED DEPENDS ${reader}/ClipSelectionActivity.cpp
  ${reader}/ClipSelectionActivity.h ${REPO_ROOT}/src/util/WordSelectionInput.h ${REPO_ROOT}/src/components/OptionPopup.h)
host_test(selection_popup ${CMAKE_CURRENT_BINARY_DIR}/generated/selection_buttons/popup.cpp)
add_dependencies(selection_buttons selection_buttons_source)
add_dependencies(selection_popup selection_buttons_source)
script_test(button_remap_release button_remap_release DEPENDS
  ${REPO_ROOT}/src/activities/settings/ButtonRemapActivity.cpp ${REPO_ROOT}/src/activities/settings/ButtonRemapActivity.h)
script_test(list_viewport list_viewport DEPENDS ${REPO_ROOT}/src/activities/UiListActivity.cpp
  ${REPO_ROOT}/src/components/UiAppHelpers.h)
target_include_directories(list_viewport PRIVATE ${ui}/include)
target_sources(list_viewport PRIVATE ${ui}/src/FreeInkUI.cpp)
set_target_properties(TrustedTimeTimezone button_remap_release list_viewport PROPERTIES CXX_STANDARD 17)
script_test(clipping_highlight_planes clipping_highlight_planes DEPENDS ${reader}/EpubReaderActivity.cpp)
script_test(clipping_selection_text clipping_selection_text DEPENDS cpp_block.py ${reader}/ClipSelectionActivity.cpp
  ${reader}/ClipSelectionActivity.h ${reader}/EpubReaderActivity.cpp)
target_include_directories(clipping_selection_text PRIVATE ${REPO_ROOT}/lib/Epub)

generate_harness(remote remote_button_input SHARED OUTPUTS remote_input.cpp HalGPIO.h DEPENDS
  ${REPO_ROOT}/src/MappedInputManager.cpp ${REPO_ROOT}/src/CrossPointSettings.h
  ${REPO_ROOT}/src/activities/ActivityManager.cpp ${reader}/EpubReaderFootnoteSelectActivity.cpp ${REPO_ROOT}/src/main.cpp)
foreach(touch IN ITEMS 0 1)
  foreach(hooks IN ITEMS 0 1)
    set(target RemoteButtonInputIntegration_${touch}_${hooks})
    host_test(${target} ${remote_dir}/remote_input.cpp)
    add_dependencies(${target} remote_source)
    target_include_directories(${target} PRIVATE ${remote_dir} ${REPO_ROOT}/src)
    target_compile_definitions(${target} PRIVATE FREEINK_CAP_TOUCH=${touch})
    if(hooks)
      target_compile_definitions(${target} PRIVATE CROSSPOINT_SERIAL_TEST_HOOKS)
    endif()
  endforeach()
endforeach()

generate_harness(dict recursive_dictionary SHARED OUTPUTS navigation.cpp lookup.cpp DEPENDS cpp_block.py
  ${reader}/DictionaryDefinitionActivity.cpp ${reader}/DictionaryDefinitionActivity.h
  ${reader}/ClipSelectionActivity.h ${reader}/DictionaryWordSelectActivity.cpp ${reader}/EpubReaderActivity.cpp
  ${reader}/ReaderUtils.h ${REPO_ROOT}/src/util/Dictionary.h ${REPO_ROOT}/src/util/Dictionary.cpp)
host_test(recursive_dictionary_navigation ${dict_dir}/navigation.cpp)
add_library(host_bidi OBJECT ${REPO_ROOT}/lib/MiniBidi/minibidi.c ${REPO_ROOT}/lib/MiniBidi/BidiUtils.cpp)
target_include_directories(host_bidi PUBLIC ${REPO_ROOT}/src ${REPO_ROOT}/lib/Memory
  ${REPO_ROOT}/lib/MiniBidi minibidi_arabic/stubs)
target_link_libraries(host_bidi PUBLIC test_utf8)
foreach(target IN ITEMS clipping_selection_text recursive_dictionary_navigation)
  target_link_libraries(${target} PRIVATE host_bidi test_utf8)
endforeach()
host_test(recursive_dictionary_lookup ${dict_dir}/lookup.cpp
  ${REPO_ROOT}/lib/Epub/Epub/CjkBreaks.cpp ${REPO_ROOT}/lib/Epub/Epub/hyphenation/HyphenationCommon.cpp)
target_include_directories(recursive_dictionary_lookup PRIVATE ${REPO_ROOT}/lib/Epub/Epub)
target_link_libraries(recursive_dictionary_lookup PRIVATE test_utf8)
add_dependencies(recursive_dictionary_navigation dict_source)
add_dependencies(recursive_dictionary_lookup dict_source)
foreach(target IN ITEMS VectorFontIdentity TrustedTimeTimezone SideButtonOrientation selection_popup
    button_remap_release clipping_highlight_planes clipping_selection_text host_bidi
    recursive_dictionary_navigation recursive_dictionary_lookup)
  target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Werror>")
endforeach()

set(image ${REPO_ROOT}/lib/ImageOps)
foreach(mode IN ITEMS c3-enabled s3-model)
  set(target ImageOps-${mode})
  host_test(${target} ${image}/src/BayerDither.cpp ${image}/src/TilePlanes.cpp
    ${image}/src/Rgb24.cpp ${image}/src/Indexed.cpp image_ops/test_image_ops.cpp
    image_ops/test_tile_planes.cpp image_ops/test_rgb24.cpp image_ops/test_indexed.cpp)
  set_property(TARGET ${target} PROPERTY CXX_STANDARD 17)
  target_include_directories(${target} PRIVATE ${image}/include)
  target_compile_options(${target} PRIVATE -Os -Wall -Wextra -Werror -pedantic)
  if(mode STREQUAL "s3-model")
    target_compile_definitions(${target} PRIVATE CONFIG_IDF_TARGET_ESP32S3=1)
    target_sources(${target} PRIVATE image_ops/image_ops_model.cpp image_ops/tile_planes_model.cpp
      image_ops/rgb24_model.cpp image_ops/indexed_model.cpp)
  else()
    target_compile_definitions(${target} PRIVATE CONFIG_IDF_TARGET_ESP32C3=1 CONFIG_IDF_TARGET_ESP32S3=0
      CROSSPOINT_ACCELERATED_IMAGES=1)
  endif()
endforeach()

# The SDK includes its bus by relative path. Stage a copy with the recording bus.
set(sdk ${REPO_ROOT}/freeink-sdk/libs/display/FreeInkDisplay)
set(panel ${CMAKE_CURRENT_BINARY_DIR}/panel)
file(GLOB_RECURSE inputs RELATIVE ${sdk} ${sdk}/src/* ${sdk}/include/*)
list(FILTER inputs EXCLUDE REGEX "^src/bus/")
foreach(file IN LISTS inputs)
  configure_file(${sdk}/${file} ${panel}/${file} COPYONLY)
endforeach()
foreach(file IN ITEMS Arduino.h SPI.h sdkconfig.h)
  configure_file(${sdk}/test/host/pro_stubs/${file} ${panel}/${file} COPYONLY)
endforeach()
foreach(file IN ITEMS TypingRefresh.h TypingRefresh.cpp HalDisplay.h HalDisplay.cpp)
  configure_file(${REPO_ROOT}/lib/hal/${file} ${panel}/${file} COPYONLY)
endforeach()
configure_file(typing_refresh/stubs/EpdBus.h ${panel}/src/bus/EpdBus.h COPYONLY)
configure_file(typing_refresh/stubs/esp_heap_caps.h ${panel}/esp_heap_caps.h COPYONLY)
configure_file(page_refresh/stubs/HalGPIO.h ${panel}/HalGPIO.h COPYONLY)
configure_file(${sdk}/test/host/pro_stubs/BoardConfig.h ${panel}/BoardConfigStub.h COPYONLY)
file(GENERATE OUTPUT ${panel}/bus/EpdBus.h CONTENT "#pragma once\n#include \"../src/bus/EpdBus.h\"\n")
file(GENERATE OUTPUT ${panel}/BoardConfig.h CONTENT
  "#pragma once\n#include \"BoardConfigStub.h\"\nnamespace BoardConfig { inline bool isEegoA4() { return false; } inline bool isPicco() { return false; } }\n")

set(drivers ${panel}/TypingRefresh.cpp page_refresh/vcom.cpp
  ${panel}/src/driver/Uc8179Driver.cpp ${panel}/src/driver/Uc8279X4Driver.cpp)
add_executable(PageRefresh page_refresh/test_page_refresh.cpp ${drivers} ${panel}/HalDisplay.cpp
  ${panel}/src/FreeInkDisplay.cpp ${panel}/src/driver/Ssd1677Driver.cpp)
target_compile_definitions(PageRefresh PRIVATE ARDUINO=1 EINK_DISPLAY_SINGLE_BUFFER_MODE=1
  FREEINK_DRIVER_SSD1677=1 FREEINK_DRIVER_UC8179=1 FREEINK_DRIVER_UC8279_X4=1)
host_test(TypingRefresh typing_refresh/test_typing_refresh.cpp ${drivers})
foreach(target IN ITEMS PageRefresh TypingRefresh)
  target_include_directories(${target} PRIVATE ${panel} ${panel}/include)
  target_compile_definitions(${target} PRIVATE BOARD_HAS_PSRAM=1 FREEINK_DEVICE_X4PRO=1)
  target_compile_options(${target} PRIVATE -UNDEBUG -O2)
endforeach()
foreach(first RANGE 1 40 5)
  add_test(NAME PageRefresh.${first} COMMAND PageRefresh 5 ${first})
  set_tests_properties(PageRefresh.${first} PROPERTIES COST 5)
endforeach()
