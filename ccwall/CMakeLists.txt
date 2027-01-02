cmake_minimum_required(VERSION 3.20)
project(CrawlWallpaper LANGUAGES CXX C RC)

# Both architectures must launch on clean PCs without a VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RC_FLAGS "${CMAKE_RC_FLAGS} /c65001")

set(CCWALL_VERSION_OVERRIDE "" CACHE STRING "Optional override for authoritative VERSION")

if(CCWALL_VERSION_OVERRIDE)
  set(CCWALL_VER_BASE "${CCWALL_VERSION_OVERRIDE}")
else()
  file(READ "${CMAKE_SOURCE_DIR}/VERSION" CCWALL_VER_BASE)
endif()
string(STRIP "${CCWALL_VER_BASE}" CCWALL_VER_BASE)
string(REGEX MATCH "^([0-9]+)\\.([0-9]+)\\.([0-9]+)" _ver_match "${CCWALL_VER_BASE}")
if(_ver_match)
  set(CCWALL_VER_MAJOR "${CMAKE_MATCH_1}")
  set(CCWALL_VER_MINOR "${CMAKE_MATCH_2}")
  set(CCWALL_VER_PATCH "${CMAKE_MATCH_3}")
else()
  set(CCWALL_VER_MAJOR 0)
  set(CCWALL_VER_MINOR 1)
  set(CCWALL_VER_PATCH 0)
  set(CCWALL_VER_BASE "0.1.0")
endif()
set(CCWALL_VER_FULL "${CCWALL_VER_BASE}")
option(PAPA_OFFICIAL_BUILD "Use the original distribution identity" OFF)
set(CCWALL_GIT_COMMIT "release-source")
set(PAPA_ICON community.ico)
set(PAPA_NOTES COMMUNITY_NOTES.json)
if(PAPA_OFFICIAL_BUILD)
  add_compile_definitions(PAPA_OFFICIAL_BUILD=1)
  set(PAPA_ICON app.ico)
  set(PAPA_NOTES RELEASE_NOTES.json)
endif()
set(PAPA_DEPS "${CMAKE_SOURCE_DIR}/../out/deps" CACHE PATH "Restored third-party files")
set(PAPA_WEB "${CMAKE_SOURCE_DIR}/../ui/dist" CACHE PATH "Vite build output")
foreach(f "${PAPA_DEPS}/webview2/WebView2.h" "${PAPA_DEPS}/mpv/include/mpv/client.h" "${PAPA_DEPS}/zlib/zlib.h" "${PAPA_WEB}/index.html")
  if(NOT EXISTS "${f}")
    message(FATAL_ERROR "Missing ${f}. Run build.ps1 from the project root first.")
  endif()
endforeach()
string(TIMESTAMP CCWALL_BUILD_TIME "%Y-%m-%d %H:%M")

file(READ "${CMAKE_SOURCE_DIR}/${PAPA_NOTES}" CCWALL_RELEASE_NOTES_RAW)
string(STRIP "${CCWALL_RELEASE_NOTES_RAW}" CCWALL_RELEASE_NOTES_RAW)
file(WRITE "${CMAKE_BINARY_DIR}/generated_release_info.hpp"
  "#pragma once\n"
  "inline const char* kCcwallGitCommit = \"${CCWALL_GIT_COMMIT}\";\n"
  "inline const char* kCcwallBuildTime = \"${CCWALL_BUILD_TIME}\";\n"
  "inline const char* kCcwallReleaseNotesJson = R\"CCRN(${CCWALL_RELEASE_NOTES_RAW})CCRN\";\n"
)

message(STATUS "CrawlWallpaper authoritative version: ${CCWALL_VER_FULL} (${CCWALL_VER_MAJOR}.${CCWALL_VER_MINOR}.${CCWALL_VER_PATCH}) commit=${CCWALL_GIT_COMMIT} built=${CCWALL_BUILD_TIME}")

set(CCWALL_SOURCES
  src/main.cpp
  src/app.cpp
  src/app.rc
  src/engine.cpp
  ${PAPA_DEPS}/zlib/adler32.c
  ${PAPA_DEPS}/zlib/crc32.c
  ${PAPA_DEPS}/zlib/inffast.c
  ${PAPA_DEPS}/zlib/inflate.c
  ${PAPA_DEPS}/zlib/inftrees.c
  ${PAPA_DEPS}/zlib/zutil.c
)


add_executable(ccwall WIN32 ${CCWALL_SOURCES})

option(PAPA_STORE "Use Microsoft Store installation, startup and updates" OFF)
if(PAPA_STORE)
  if(NOT PAPA_OFFICIAL_BUILD OR PAPA_PORTABLE)
    message(FATAL_ERROR "Store packaging requires an official non-portable build")
  endif()
  target_sources(ccwall PRIVATE src/store.cpp)
  target_compile_definitions(ccwall PRIVATE PAPA_STORE=1)
  target_link_libraries(ccwall PRIVATE windowsapp)
endif()

option(PAPA_PORTABLE "Package the application as a no-install ZIP" OFF)
if(PAPA_PORTABLE)
  target_compile_definitions(ccwall PRIVATE PAPA_PORTABLE=1)
endif()

target_include_directories(ccwall PRIVATE
  src
  "${CMAKE_BINARY_DIR}"
  ${PAPA_DEPS}/mpv/include
  ${PAPA_DEPS}/webview2
  ${PAPA_DEPS}/zlib
)

set(PAPA_UPDATE_HOST "bz.yuwenjian.cc" CACHE STRING "Exact official update host without scheme or path")
if(NOT PAPA_UPDATE_HOST MATCHES "^[a-z0-9.-]+[.][a-z][a-z]+$")
  message(FATAL_ERROR "PAPA_UPDATE_HOST must be a lowercase DNS name")
endif()
target_compile_definitions(ccwall PRIVATE PAPA_UPDATE_HOST="${PAPA_UPDATE_HOST}")
set(PAPA_UPDATE_CHANNEL "off" CACHE STRING "Official update channel: off, stable, beta or dev")
set_property(CACHE PAPA_UPDATE_CHANNEL PROPERTY STRINGS off stable beta dev)
if(PAPA_UPDATE_CHANNEL STREQUAL "stable")
  target_compile_definitions(ccwall PRIVATE PAPA_STABLE_UPDATES=1)
elseif(PAPA_UPDATE_CHANNEL STREQUAL "beta")
  target_compile_definitions(ccwall PRIVATE PAPA_BETA_UPDATES=1)
elseif(PAPA_UPDATE_CHANNEL STREQUAL "dev")
  target_compile_definitions(ccwall PRIVATE PAPA_DEV_UPDATES=1)
elseif(NOT PAPA_UPDATE_CHANNEL STREQUAL "off")
  message(FATAL_ERROR "Unknown PAPA_UPDATE_CHANNEL")
endif()

if(NOT PAPA_OFFICIAL_BUILD AND NOT PAPA_UPDATE_CHANNEL STREQUAL "off")
  message(FATAL_ERROR "Community builds must disable official updates")
endif()

target_compile_options(ccwall PRIVATE /utf-8 /EHsc /MP2 /permissive- /W3)
target_compile_definitions(ccwall PRIVATE
  UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS
  CCWALL_VER_MAJOR=${CCWALL_VER_MAJOR}
  CCWALL_VER_MINOR=${CCWALL_VER_MINOR}
  CCWALL_VER_PATCH=${CCWALL_VER_PATCH}
  CCWALL_VER_BASE="${CCWALL_VER_BASE}"
  CCWALL_VER_FULL="${CCWALL_VER_FULL}"
)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PAPA_NOTES}" "VERSION")
set_property(SOURCE src/app.cpp APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_BINARY_DIR}/generated_release_info.hpp")
target_link_libraries(ccwall PRIVATE
  winhttp bcrypt crypt32 gdiplus dwmapi shell32 ole32 oleaut32 uuid user32 gdi32
  comctl32 shlwapi psapi advapi32 windowscodecs ws2_32 wtsapi32 mmdevapi pdh
)

add_executable(papa_setup WIN32
  installer/setup_main.cpp
  installer/setup.rc
  ${PAPA_DEPS}/zlib/adler32.c
  ${PAPA_DEPS}/zlib/crc32.c
  ${PAPA_DEPS}/zlib/inffast.c
  ${PAPA_DEPS}/zlib/inflate.c
  ${PAPA_DEPS}/zlib/inftrees.c
  ${PAPA_DEPS}/zlib/zutil.c
)
if(PAPA_UPDATE_CHANNEL STREQUAL "beta")
  target_compile_definitions(papa_setup PRIVATE PAPA_BETA_UPDATES=1)
elseif(PAPA_UPDATE_CHANNEL STREQUAL "dev")
  target_compile_definitions(papa_setup PRIVATE PAPA_DEV_UPDATES=1)
endif()
target_include_directories(papa_setup PRIVATE src ${PAPA_DEPS}/webview2 ${PAPA_DEPS}/zlib)
target_compile_options(papa_setup PRIVATE /utf-8 /EHsc /MP2 /permissive- /W3)
target_compile_definitions(papa_setup PRIVATE
  UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS
  CCWALL_VER_MAJOR=${CCWALL_VER_MAJOR}
  CCWALL_VER_MINOR=${CCWALL_VER_MINOR}
  CCWALL_VER_PATCH=${CCWALL_VER_PATCH}
  CCWALL_VER_BASE="${CCWALL_VER_BASE}"
  CCWALL_VER_FULL="${CCWALL_VER_FULL}"
)
target_link_libraries(papa_setup PRIVATE
  gdiplus dwmapi shell32 ole32 oleaut32 uuid user32 gdi32 comctl32 shlwapi advapi32
)
target_link_options(papa_setup PRIVATE "/MANIFESTUAC:level='asInvoker' uiAccess='false'")

add_custom_target(stage ALL
  DEPENDS ccwall papa_setup
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${PAPA_DEPS}/mpv/libmpv-2.dll" "$<TARGET_FILE_DIR:ccwall>/libmpv-2.dll"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${PAPA_DEPS}/webview2/WebView2Loader.dll" "$<TARGET_FILE_DIR:ccwall>/WebView2Loader.dll"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${PAPA_WEB}" "$<TARGET_FILE_DIR:ccwall>/web"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${CMAKE_SOURCE_DIR}/scenes" "$<TARGET_FILE_DIR:ccwall>/scenes"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_SOURCE_DIR}/assets/${PAPA_ICON}" "$<TARGET_FILE_DIR:ccwall>/app.ico"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${PAPA_DEPS}/licenses" "$<TARGET_FILE_DIR:ccwall>/licenses"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${CMAKE_SOURCE_DIR}/../notices" "$<TARGET_FILE_DIR:ccwall>/licenses"
  COMMENT "Copy runtime dependencies and web UI next to ccwall.exe"
)
