cmake_minimum_required(VERSION 3.22)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

project(draftscope LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(DRAFTSCOPE_BUILD_UI    "Build the webview + Svelte desktop app" ON)
option(DRAFTSCOPE_BUILD_CLI   "Build the headless CLI executable"      ON)
option(DRAFTSCOPE_BUILD_TESTS "Build unit and golden-output tests"     ON)

if(MSVC)
  set_property(GLOBAL PROPERTY USE_FOLDERS ON)
endif()

include(FetchContent)
include(version.cmake)

# --- Shared Core Dependencies ---
FetchContent_Declare(
  sqlite3
  URL https://www.sqlite.org/2024/sqlite-amalgamation-3450300.zip
)
FetchContent_Declare(
  utils_log
  GIT_REPOSITORY https://github.com/nesall/utils-log.git
  GIT_TAG main
)
FetchContent_Declare(
  miniz
  URL https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip
)
FetchContent_Declare(
  pugixml
  GIT_REPOSITORY https://github.com/zeux/pugixml.git
  GIT_TAG v1.14
)
set(PUGIXML_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PUGIXML_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(sqlite3 utils_log miniz pugixml)

add_library(sqlite3_lib STATIC ${sqlite3_SOURCE_DIR}/sqlite3.c)
target_include_directories(sqlite3_lib PUBLIC ${sqlite3_SOURCE_DIR})
target_compile_definitions(sqlite3_lib PRIVATE SQLITE_ENABLE_FTS5 SQLITE_THREADSAFE=1)

add_library(miniz_lib STATIC ${miniz_SOURCE_DIR}/miniz.c)
target_include_directories(miniz_lib PUBLIC ${miniz_SOURCE_DIR})

add_library(utils_log INTERFACE)
target_include_directories(utils_log INTERFACE ${utils_log_SOURCE_DIR})

find_package(Threads REQUIRED)

# --- 1. Headless Core Engine ---
add_library(draftscope_core STATIC
  include/3rdparty/nlohmann/nlohmann_json.natvis
  include/core/types.h
  include/core/document.h
  include/core/analysis.h
  include/core/engine.h
  src/core/internal.h
  src/core/stopwords.h
  src/core/utf8_utils.h
  src/core/utf8_utils.cpp
  src/core/ingest.cpp
  src/core/docx_ingest.cpp
  src/core/structure.cpp
  src/core/stats.cpp
  src/core/analyzers/repetition.cpp
  src/core/analyzers/dialogue.cpp
  src/core/analyzers/readability.cpp
  src/core/engine.cpp
)

target_include_directories(draftscope_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(draftscope_core PUBLIC
  sqlite3_lib
  utils_log
  Threads::Threads
)

target_link_libraries(draftscope_core PRIVATE
  miniz_lib
  pugixml
)

target_compile_definitions(draftscope_core PUBLIC
  FMT_HEADER_ONLY
  FMT_USE_LOCALE=0
  FMT_UNICODE=0
  DRAFTSCOPE_VERSION="${DRAFTSCOPE_VERSION}"
)

# Determinism + MSVC multi-config flags
if(MSVC)
  target_compile_options(draftscope_core PUBLIC /utf-8)
  target_compile_options(draftscope_core PRIVATE
    /W4 /MP /GS /fp:precise
    $<$<CONFIG:Debug>:/RTC1>
  )
else()
  target_compile_options(draftscope_core PRIVATE
    -Wall -Wextra -fno-fast-math
  )
  if(UNIX AND NOT APPLE)
    target_link_libraries(draftscope_core PUBLIC dl)
  endif()
endif()

# --- 2. Headless CLI ---
if(DRAFTSCOPE_BUILD_CLI)
  add_executable(draftscope_cli
    src/cli/main.cpp
  )
  target_link_libraries(draftscope_cli PRIVATE draftscope_core)
endif()

# --- 3. Desktop App (webview + Svelte) ---
if(DRAFTSCOPE_BUILD_UI)
  set(WEBVIEW_BUILD_AMALGAMATION OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_ENABLE_PACKAGING OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_PACKAGE_AMALGAMATION OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_PACKAGE_DOCS OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_PACKAGE_HEADERS OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_PACKAGE_LIB OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(WEBVIEW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

  if(UNIX AND NOT APPLE)
    set(WEBVIEW_WEBKITGTK_API "4.1" CACHE STRING "Force WebKit 4.1 (Soup 3)" FORCE)
    set(WEBVIEW_WEBKITGTK_MODULE_NAME "webkit2gtk-4.1" CACHE STRING "Force WebKit 4.1 module name" FORCE)
  endif()

  FetchContent_Declare(
    webview
    GIT_REPOSITORY https://github.com/webview/webview
    GIT_TAG 0.12.0
  )
  FetchContent_MakeAvailable(webview)

  if(WIN32)
    FetchContent_Declare(
      win_dark
      GIT_REPOSITORY https://github.com/nesall/WinDarkTitlebarImpl.git
      GIT_TAG main
    )
    FetchContent_MakeAvailable(win_dark)
    add_library(win_dark INTERFACE)
    target_include_directories(win_dark INTERFACE ${win_dark_SOURCE_DIR})
  endif()

  add_executable(draftscope_app
    README.md
    src/app/main.cpp
    src/app/bridge.h
    src/app/bridge.cpp
    src/app/file_dialog.h
    src/app/file_dialog.cpp
  )

  target_link_libraries(draftscope_app PRIVATE
    draftscope_core
    webview::core
  )

  if(WIN32)
    target_link_libraries(draftscope_app PRIVATE ole32 Comctl32 win_dark)
    if(MSVC)
      target_link_options(draftscope_app PRIVATE
        $<$<CONFIG:Release>:/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup>
      )
    endif()
  elseif(APPLE)
    find_library(COCOA Cocoa REQUIRED)
    find_library(WEBKIT WebKit REQUIRED)
    find_library(COREFOUNDATION CoreFoundation REQUIRED)
    target_link_libraries(draftscope_app PRIVATE ${COCOA} ${WEBKIT} ${COREFOUNDATION})
  endif()

  # Copy single-file Svelte bundle next to binary if built
  set(UI_DIST_HTML "${CMAKE_CURRENT_SOURCE_DIR}/frontend/dist/index.html")
  if(EXISTS "${UI_DIST_HTML}")
    add_custom_command(TARGET draftscope_app POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:draftscope_app>/ui"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${UI_DIST_HTML}"
        "$<TARGET_FILE_DIR:draftscope_app>/ui/index.html"
      COMMENT "Copying single-file Svelte UI bundle"
    )
  else()
    message(WARNING "UI bundle not found at ${UI_DIST_HTML} - run 'npm run build' in frontend/ or launch with --dev")
  endif()
endif()

# --- 4. Unit & Golden-Output Tests ---
if(DRAFTSCOPE_BUILD_TESTS)
  enable_testing()

  add_executable(draftscope_unit_tests
    tests/unit_tests.cpp
  )
  target_link_libraries(draftscope_unit_tests PRIVATE draftscope_core miniz_lib)
  if(MSVC)
    target_compile_options(draftscope_unit_tests PRIVATE /W4 /MP /GS /fp:precise)
  else()
    target_compile_options(draftscope_unit_tests PRIVATE -Wall -Wextra -fno-fast-math)
  endif()
  add_test(NAME draftscope_unit_tests COMMAND draftscope_unit_tests)

  add_executable(draftscope_golden_tests
    tests/golden_test.cpp
  )
  target_link_libraries(draftscope_golden_tests PRIVATE draftscope_core)
  if(MSVC)
    target_compile_options(draftscope_golden_tests PRIVATE /W4 /MP /GS /fp:precise)
  else()
    target_compile_options(draftscope_golden_tests PRIVATE -Wall -Wextra -fno-fast-math)
  endif()
  add_test(
    NAME draftscope_golden_tests
    COMMAND draftscope_golden_tests
      $<TARGET_FILE:draftscope_cli>
      "${CMAKE_CURRENT_SOURCE_DIR}/tests"
  )
endif()