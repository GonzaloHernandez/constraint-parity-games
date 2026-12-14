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

        # MiniZinc interface: fzn-noc-chuffed, the solver of
        # minizinc/noc.msc (minizinc --solver minizinc/noc.msc ...)
        add_executable(fzn-noc-chuffed minizinc/fzn-noc-chuffed.cpp)
        target_include_directories(fzn-noc-chuffed SYSTEM PRIVATE
            ${CHUFFED_INCLUDE_DIR})
        target_link_libraries(fzn-noc-chuffed PRIVATE cpg_core
            "$<LINK_GROUP:RESCAN,${CHUFFED_LIB},${CHUFFED_FZN_LIB}>")
        list(APPEND NOC_TARGETS fzn-noc-chuffed)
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
# OR-Tools engine (CP solver): noc-ortools (optional)
# ---------------------------------------------------------------------------
option(ENABLE_ORTOOLS "Build noc-ortools" ON)

# ~/.local/ortools first: OR-Tools built from source with its own protobuf
# and abseil (BUILD_DEPS=ON), immune to system updates of those libraries
if(ENABLE_ORTOOLS)
    # On the prefix path, so its dependencies (absl, protobuf) come from there
    list(PREPEND CMAKE_PREFIX_PATH "$ENV{HOME}/.local/ortools")
    find_package(ortools CONFIG QUIET)

    if(TARGET ortools::ortools)
        message(STATUS "OR-Tools      : ${ortools_VERSION}")
        add_executable(noc-ortools parity/main_ortools.cpp)
        target_link_libraries(noc-ortools PRIVATE noc_driver ortools::ortools)
        list(APPEND NOC_TARGETS noc-ortools)
    else()
        message(WARNING "OR-Tools not found: building without noc-ortools")
    endif()
endif()

# ---------------------------------------------------------------------------
# Gecode engine: noc-gecode (optional)
# ---------------------------------------------------------------------------
option(ENABLE_GECODE "Build noc-gecode" ON)

if(ENABLE_GECODE)
    list(APPEND CMAKE_PREFIX_PATH "$ENV{HOME}/.local")
    find_path(GECODE_INCLUDE_DIR gecode/kernel.hh)
    set(GECODE_LIBS)
    foreach(lib minimodel int float set search kernel support)
        find_library(GECODE_${lib}_LIB gecode${lib})
        if(GECODE_${lib}_LIB)
            list(APPEND GECODE_LIBS ${GECODE_${lib}_LIB})
        endif()
    endforeach()

    list(LENGTH GECODE_LIBS GECODE_NLIBS)
    if(GECODE_INCLUDE_DIR AND GECODE_NLIBS EQUAL 7)
        message(STATUS "Gecode        : ${GECODE_kernel_LIB}")
        add_executable(noc-gecode parity/main_gecode.cpp)
        target_include_directories(noc-gecode SYSTEM PRIVATE
            ${GECODE_INCLUDE_DIR})
        # minimodel needs float and set (Gecode built with them)
        list(JOIN GECODE_LIBS "," GECODE_LIB_LIST)
        target_link_libraries(noc-gecode PRIVATE noc_driver
            "$<LINK_GROUP:RESCAN,${GECODE_LIB_LIST}>")
        list(APPEND NOC_TARGETS noc-gecode)
    else()
        message(WARNING "Gecode not found: building without noc-gecode")
    endif()
endif()

# ---------------------------------------------------------------------------
# Zielonka reference solver: zra (utils/main_zielonka.cpp: the driver with
# Zielonka from cpg_core; keeps its historical name, it is not a NOC model)
# ---------------------------------------------------------------------------
add_executable(zra utils/main_zielonka.cpp)
target_link_libraries(zra PRIVATE noc_driver)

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
