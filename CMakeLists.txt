cmake_minimum_required(VERSION 3.16)
project(sonar-cp VERSION 1.0 LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Language standard
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# Default build type
# ---------------------------------------------------------------------------
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING
        "Build type (Debug | Release | RelWithDebInfo)" FORCE)
endif()

message(STATUS "Build type : ${CMAKE_BUILD_TYPE}")

# ---------------------------------------------------------------------------
# Compiler flags
# ---------------------------------------------------------------------------
set(WARN_FLAGS
    -Wall
    -Wextra
    -Wpedantic
    -Wshadow
    -Wno-unused-parameter
)

set(OPT_FLAGS_RELEASE  -O2)
set(OPT_FLAGS_DEBUG    -g -O0 -DDEBUG)
set(OPT_FLAGS_RELDBG   -O2 -g)

# ---------------------------------------------------------------------------
# Threads (required for std::thread in noc.cpp)
# ---------------------------------------------------------------------------
find_package(Threads REQUIRED)

# ---------------------------------------------------------------------------
# Source files
# ---------------------------------------------------------------------------
set(ENGINE_SOURCES
    sonar/brancher.cpp
    sonar/engine.cpp
    sonar/problem.cpp
    sonar/propagator.cpp
    sonar/sat-types.cpp
    sonar/vars.cpp
)

set(GAME_SOURCES
    arena/game.cpp
)

set(UTILS_SOURCES
    utils/tarjan.cpp
    utils/zielonka.cpp
)

# main.cpp includes preprocessing.cpp and noc_sonar_bool.cpp (unity build)
set(NOC_SOURCES
    parity/main.cpp
)

# ---------------------------------------------------------------------------
# library: sonar + game arena + utils, shared by all executables
# ---------------------------------------------------------------------------
add_library(sonar STATIC
    ${ENGINE_SOURCES}
    ${GAME_SOURCES}
    ${UTILS_SOURCES}
)

target_include_directories(sonar PUBLIC
    ${CMAKE_SOURCE_DIR}/sonar
    ${CMAKE_SOURCE_DIR}/arena
    ${CMAKE_SOURCE_DIR}
)

target_compile_options(sonar PUBLIC
    ${WARN_FLAGS}
    $<$<CONFIG:Release>:        ${OPT_FLAGS_RELEASE}>
    $<$<CONFIG:Debug>:          ${OPT_FLAGS_DEBUG}>
    $<$<CONFIG:RelWithDebInfo>: ${OPT_FLAGS_RELDBG}>
)

# PUBLIC: the flag changes class layouts in engine headers, so every
# translation unit linking against sonar must see the same value.

target_link_libraries(sonar PUBLIC Threads::Threads)

# ---------------------------------------------------------------------------
# Executables: noc (parity games)
# ---------------------------------------------------------------------------
add_executable(noc  ${NOC_SOURCES})

target_link_libraries(noc  PRIVATE sonar)

# ---------------------------------------------------------------------------
# Executable: zra (Zielonka reference solver, main() in utils/zielonka.cpp)
# ---------------------------------------------------------------------------
add_executable(zra utils/zielonka.cpp)
target_compile_definitions(zra PRIVATE ZIELONKA_MAIN)
target_link_libraries(zra PRIVATE sonar)

# ---------------------------------------------------------------------------
# Output directory: keep binaries in build/
# ---------------------------------------------------------------------------
set_target_properties(noc zra PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/build
)

# ---------------------------------------------------------------------------
# Print a summary
# ---------------------------------------------------------------------------
message(STATUS "Binary output : ${CMAKE_SOURCE_DIR}/build/noc")
message(STATUS "Compiler      : ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
