cmake_minimum_required(VERSION 3.22)
project(draftscope LANGUAGES C CXX) # C needed to compile sqlite3

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11) 

if(MSVC)
  message(STATUS "Using MSVC compiler")
  set_property(GLOBAL PROPERTY USE_FOLDERS ON)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /MP /GS")
  if(debug)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /RTC1")
  endif()
endif()

include(FetchContent)

FetchContent_Declare(
  sqlite3
  URL https://www.sqlite.org/2024/sqlite-amalgamation-3450300.zip
)
FetchContent_MakeAvailable(sqlite3)

FetchContent_Declare(
  utils_log
  GIT_REPOSITORY https://github.com/nesall/utils-log.git
  GIT_TAG main
)
FetchContent_MakeAvailable(utils_log)

add_library(sqlite3_lib ${sqlite3_SOURCE_DIR}/sqlite3.c)
target_include_directories(sqlite3_lib PUBLIC ${sqlite3_SOURCE_DIR})
target_compile_definitions(sqlite3_lib PRIVATE SQLITE_ENABLE_FTS5 SQLITE_THREADSAFE=1)

add_library(utils_log INTERFACE)
target_include_directories(utils_log INTERFACE ${utils_log_SOURCE_DIR})


# Create executable
add_executable(${PROJECT_NAME} 
  README.md
  include/3rdparty/nlohmann/nlohmann_json.natvis
  src/main.cpp
 )

# Link libraries
target_link_libraries(${PROJECT_NAME} PRIVATE 
  sqlite3_lib
  utils_log
)

# Include directories
target_include_directories(${PROJECT_NAME} 
  PRIVATE 
  include/
)

include(version.cmake)

target_compile_definitions(${PROJECT_NAME} PRIVATE
  FMT_HEADER_ONLY
  FMT_USE_LOCALE=0
  FMT_UNICODE=0
  EMBEDDER_VERSION="${EMBEDDER_VERSION}"
)

find_package(Threads REQUIRED)
target_link_libraries(${PROJECT_NAME} PRIVATE Threads::Threads )


# Platform-specific settings
if(WIN32)
  target_link_libraries(${PROJECT_NAME} PRIVATE ws2_32 wsock32 bcrypt advapi32 shell32 ole32)
endif()

if(APPLE)
    find_library(COCOA Cocoa)
    find_library(WEBKIT WebKit)
    find_library(COREFOUNDATION CoreFoundation REQUIRED)
    target_link_libraries(${PROJECT_NAME} PRIVATE ${COCOA} ${WEBKIT} ${COREFOUNDATION})
endif()

if(UNIX AND NOT APPLE)
  target_link_libraries(${PROJECT_NAME} PRIVATE dl)
endif()

