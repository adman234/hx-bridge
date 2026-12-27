# HX Bridge for Windows: the bridge firmware's code (../firmware/bridge/src) built for a PC, with the
# Windows pieces in src/ and Arduino/FreeRTOS stand-ins in compat/.
#
#   cmake -S windows -B build/windows
#   cmake --build build/windows --config Release
#
# The result is one portable exe (static C runtime): build/windows/Release/hx-bridge.exe
cmake_minimum_required(VERSION 3.24)
project(hx-bridge LANGUAGES C CXX RC)

if(NOT WIN32)
  message(FATAL_ERROR "HX Bridge for Windows builds on Windows only (WinUSB).")
endif()

set(HX_VERSION "dev" CACHE STRING "Version shown in the log and the page")
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
# Pinned releases (Renovate moves them). SOURCE_SUBDIR points nowhere so only the sources are fetched;
# the files are compiled below with the options this build needs.
FetchContent_Declare(civetweb
  URL https://github.com/civetweb/civetweb/archive/refs/tags/v1.16.tar.gz
  URL_HASH SHA256=f0e471c1bf4e7804a6cfb41ea9d13e7d623b2bcc7bc1e2a4dd54951a24d60285
  SOURCE_SUBDIR none)
FetchContent_Declare(arduinojson
  URL https://github.com/bblanchon/ArduinoJson/archive/refs/tags/v7.4.2.tar.gz
  URL_HASH SHA256=681f703dd237f5b7f1dc1d7009a9cf246e88676b349572e73eae9154e8994a55
  SOURCE_SUBDIR none)
FetchContent_Declare(mpack
  URL https://github.com/ludocode/mpack/archive/refs/tags/v1.1.1.tar.gz
  URL_HASH SHA256=7e8dfc95266ac3e1a1a87383c01eb3bf66a61ae06374cf040b3383644bc8d2e6
  SOURCE_SUBDIR none)
FetchContent_MakeAvailable(civetweb arduinojson mpack)

set(FW ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/bridge/src)
set(GEN ${CMAKE_CURRENT_BINARY_DIR}/gen)

# The page: MSVC can't take string literals as long as index_html.h's, so it becomes a byte array.
add_custom_command(
  OUTPUT ${GEN}/index_html_win.h
  COMMAND ${CMAKE_COMMAND} -DIN=${FW}/index_html.h -DOUT=${GEN}/index_html_win.h -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_page.cmake
  DEPENDS ${FW}/index_html.h ${CMAKE_CURRENT_SOURCE_DIR}/embed_page.cmake
  COMMENT "Embedding the page")

# civetweb: HTTP and WebSocket only (no TLS, CGI, Lua or file serving).
add_library(civetweb STATIC ${civetweb_SOURCE_DIR}/src/civetweb.c)
target_include_directories(civetweb PUBLIC ${civetweb_SOURCE_DIR}/include)
target_compile_definitions(civetweb PRIVATE NO_SSL USE_WEBSOCKET NO_CGI NO_CACHING NO_FILES _CRT_SECURE_NO_WARNINGS)
target_link_libraries(civetweb PUBLIC ws2_32)

add_library(mpack STATIC
  ${mpack_SOURCE_DIR}/src/mpack/mpack-common.c
  ${mpack_SOURCE_DIR}/src/mpack/mpack-expect.c
  ${mpack_SOURCE_DIR}/src/mpack/mpack-node.c
  ${mpack_SOURCE_DIR}/src/mpack/mpack-platform.c
  ${mpack_SOURCE_DIR}/src/mpack/mpack-reader.c
  ${mpack_SOURCE_DIR}/src/mpack/mpack-writer.c)
target_include_directories(mpack PUBLIC ${mpack_SOURCE_DIR}/src)
target_compile_definitions(mpack PUBLIC MPACK_HAS_CONFIG=0 MPACK_EXTENSIONS=0)

# Icon and version for Explorer. The numeric version needs four numbers; dev builds get 0.0.0.0.
string(REGEX MATCH "^([0-9]+)\\.([0-9]+)\\.([0-9]+)" _ "${HX_VERSION}")
if(CMAKE_MATCH_COUNT EQUAL 3)
  set(HX_VERSION_NUM "${CMAKE_MATCH_1},${CMAKE_MATCH_2},${CMAKE_MATCH_3},0")
else()
  set(HX_VERSION_NUM "0,0,0,0")
endif()
configure_file(hx-bridge.rc.in ${GEN}/hx-bridge.rc @ONLY)

add_executable(hx-bridge WIN32
  # shared with the ESP32 firmware
  ${FW}/bridge.cpp
  ${FW}/hxproto.cpp
  ${FW}/log.cpp
  ${FW}/mcp.cpp
  ${FW}/models.cpp
  ${FW}/store.cpp
  ${FW}/web.cpp
  # Windows
  src/claude_setup.cpp
  src/crumb_win.cpp
  src/fs_win.cpp
  src/hxedit_import.cpp
  src/instance.cpp
  src/main_win.cpp
  src/platform_win.cpp
  src/rtos_win.cpp
  src/stdio.cpp
  src/update.cpp
  src/usb_winusb.cpp
  src/webserver.cpp
  hx-bridge.manifest
  ${GEN}/hx-bridge.rc
  ${GEN}/index_html_win.h)
target_include_directories(hx-bridge PRIVATE compat src ${FW} ${GEN} ${arduinojson_SOURCE_DIR}/src)
target_compile_definitions(hx-bridge PRIVATE
  HX_WINDOWS=1
  HX_VERSION="${HX_VERSION}"
  HX_UNDO_KEEP=500
  HX_PAGE_GENERATED="index_html_win.h"
  ARDUINOJSON_ENABLE_ARDUINO_STRING=1
  ARDUINOJSON_ENABLE_ARDUINO_STREAM=0
  ARDUINOJSON_ENABLE_ARDUINO_PRINT=0
  ARDUINOJSON_ENABLE_PROGMEM=0
  NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(hx-bridge PRIVATE /utf-8 /MP /W3 /wd4244 /wd4267 /wd4305)
target_link_libraries(hx-bridge PRIVATE civetweb mpack setupapi winusb winhttp ws2_32 iphlpapi bcrypt shell32 shlwapi ole32 oleaut32 uuid comctl32 user32 gdi32 advapi32)
