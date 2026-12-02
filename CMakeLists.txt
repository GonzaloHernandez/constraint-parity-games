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
# Layout: one executable per engine, noc-<engine>, built from
# parity/main_<engine>.cpp (the engine's Backend, unity build with its
# models in parity/models/) + the shared driver (parity/driver.cpp: options,
# game, preprocessing, searches, report). Engines never share an
# executable, so their global names cannot clash.
# ---------------------------------------------------------------------------

# ---------------------------------------------------------------------------
# cpg_core: game arena + utils (no engine), shared by all executables.
# arena/game.h needs sonar/vec.h (header only).
# ---------------------------------------------------------------------------
add_library(cpg_core STATIC
    arena/game.cpp
    utils/tarjan.cpp
    utils/zielonka.cpp
)

target_include_directories(cpg_core PUBLIC
    ${CMAKE_SOURCE_DIR}/sonar
    ${CMAKE_SOURCE_DIR}/arena
    ${CMAKE_SOURCE_DIR}
)

target_compile_options(cpg_core PUBLIC
    ${WARN_FLAGS}
    $<$<CONFIG:Release>:        ${OPT_FLAGS_RELEASE}>
    $<$<CONFIG:Debug>:          ${OPT_FLAGS_DEBUG}>
    $<$<CONFIG:RelWithDebInfo>: ${OPT_FLAGS_RELDBG}>
)

# ---------------------------------------------------------------------------
# noc_driver: the engine-independent part of every noc-<engine>
# ---------------------------------------------------------------------------
add_library(noc_driver STATIC parity/driver.cpp)
target_link_libraries(noc_driver PUBLIC cpg_core)

# Executables built, for the summary
set(NOC_TARGETS)

# ---------------------------------------------------------------------------
# Sonar engine: noc-sonar
# ---------------------------------------------------------------------------
add_library(sonar_engine STATIC
    sonar/brancher.cpp
    sonar/engine.cpp
    sonar/problem.cpp
    sonar/propagator.cpp
    sonar/sat-types.cpp
    sonar/vars.cpp
)
target_link_libraries(sonar_engine PUBLIC cpg_core)    # Includes, flags

add_executable(noc-sonar parity/main_sonar.cpp)
target_link_libraries(noc-sonar PRIVATE noc_driver sonar_engine)
list(APPEND NOC_TARGETS noc-sonar)

# ---------------------------------------------------------------------------
# Chuffed engine: noc-chuffed (optional)
# ---------------------------------------------------------------------------
option(ENABLE_CHUFFED "Build noc-chuffed" ON)

if(ENABLE_CHUFFED)
    list(APPEND CMAKE_PREFIX_PATH "$ENV{HOME}/.local")
    find_path(CHUFFED_INCLUDE_DIR chuffed/core/engine.h)
    find_library(CHUFFED_LIB chuffed)
    find_library(CHUFFED_FZN_LIB chuffed_fzn)

    if(CHUFFED_INCLUDE_DIR AND CHUFFED_LIB AND CHUFFED_FZN_LIB)
        message(STATUS "Chuffed       : ${CHUFFED_LIB}")
        add_executable(noc-chuffed parity/main_chuffed.cpp)
        target_include_directories(noc-chuffed SYSTEM PRIVATE
            ${CHUFFED_INCLUDE_DIR})
        # libchuffed and libchuffed_fzn depend on each other
        target_link_libraries(noc-chuffed PRIVATE noc_driver
            "$<LINK_GROUP:RESCAN,${CHUFFED_LIB},${CHUFFED_FZN_LIB}>")
        list(APPEND NOC_TARGETS noc-chuffed)
    else()
        message(WARNING "Chuffed not found: building without noc-chuffed")
    endif()
endif()

# ---------------------------------------------------------------------------
# CaDiCaL engine: noc-cadical (optional)
# ---------------------------------------------------------------------------
option(ENABLE_CADICAL "Build noc-cadical" ON)

if(ENABLE_CADICAL)
    list(APPEND CMAKE_PREFIX_PATH "$ENV{HOME}/.local")
    find_path(CADICAL_INCLUDE_DIR cadical.hpp)
    find_library(CADICAL_LIB cadical)

    if(CADICAL_INCLUDE_DIR AND CADICAL_LIB)
        message(STATUS "CaDiCaL       : ${CADICAL_LIB}")
        add_executable(noc-cadical parity/main_cadical.cpp)
        target_include_directories(noc-cadical SYSTEM PRIVATE
            ${CADICAL_INCLUDE_DIR})
        target_link_libraries(noc-cadical PRIVATE noc_driver ${CADICAL_LIB})
        list(APPEND NOC_TARGETS noc-cadical)
    else()
        message(WARNING "CaDiCaL not found: building without noc-cadical")
    endif()
endif()

# ---------------------------------------------------------------------------
# Executable: zra (Zielonka reference solver, main() in utils/zielonka.cpp)
# ---------------------------------------------------------------------------
add_executable(zra utils/zielonka.cpp)
target_compile_definitions(zra PRIVATE ZIELONKA_MAIN)
target_link_libraries(zra PRIVATE cpg_core)

# ---------------------------------------------------------------------------
# Output directory: keep binaries in build/
# ---------------------------------------------------------------------------
set_target_properties(${NOC_TARGETS} zra PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/build
)

# ---------------------------------------------------------------------------
# Print a summary
# ---------------------------------------------------------------------------
list(JOIN NOC_TARGETS " " NOC_TARGET_LIST)
message(STATUS "Binary output : ${CMAKE_SOURCE_DIR}/build/{${NOC_TARGET_LIST} zra}")
message(STATUS "Compiler      : ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
