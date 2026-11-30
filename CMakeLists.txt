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

# main.cpp includes preprocessing.cpp, noc_sonar_bool.cpp and, with CaDiCaL,
# noc_cadical_bool.cpp (unity build);
# the Chuffed engine adds parity/chuffed_solver.cpp (bundled) below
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
# Chuffed engine (--engine chuffed), optional. parity/chuffed_solver.cpp is
# its own translation unit: Chuffed and Sonar share global names.
# ---------------------------------------------------------------------------
option(ENABLE_CHUFFED "Build the Chuffed engine (--engine chuffed)" ON)

if(ENABLE_CHUFFED)
    list(APPEND CMAKE_PREFIX_PATH "$ENV{HOME}/.local")
    find_path(CHUFFED_INCLUDE_DIR chuffed/core/engine.h)
    find_library(CHUFFED_LIB chuffed)
    find_library(CHUFFED_FZN_LIB chuffed_fzn)

    if(CHUFFED_INCLUDE_DIR AND CHUFFED_LIB AND CHUFFED_FZN_LIB)
        message(STATUS "Chuffed       : ${CHUFFED_LIB}")

        add_library(chuffed_solver OBJECT parity/chuffed_solver.cpp)
        target_link_libraries(chuffed_solver PRIVATE sonar)   # Includes, flags
        target_include_directories(chuffed_solver SYSTEM PRIVATE
            ${CHUFFED_INCLUDE_DIR})

        # Chuffed with every symbol renamed but ChuffedSolver::solve (see
        # cmake/bundle-chuffed.sh): Sonar defines the same global names
        set(CHUFFED_BUNDLE ${CMAKE_CURRENT_BINARY_DIR}/chuffed_bundle.o)
        add_custom_command(
            OUTPUT  ${CHUFFED_BUNDLE}
            COMMAND sh ${CMAKE_SOURCE_DIR}/cmake/bundle-chuffed.sh
                    ${CMAKE_LINKER} ${CMAKE_NM} ${CMAKE_OBJCOPY}
                    ${CHUFFED_BUNDLE} $<TARGET_OBJECTS:chuffed_solver>
                    -- ${CHUFFED_LIB} ${CHUFFED_FZN_LIB}
            DEPENDS chuffed_solver $<TARGET_OBJECTS:chuffed_solver>
                    ${CMAKE_SOURCE_DIR}/cmake/bundle-chuffed.sh
                    ${CHUFFED_LIB} ${CHUFFED_FZN_LIB}
            COMMAND_EXPAND_LISTS
            COMMENT "Bundling Chuffed into chuffed_bundle.o"
        )
        set_source_files_properties(${CHUFFED_BUNDLE} PROPERTIES
            EXTERNAL_OBJECT TRUE GENERATED TRUE)
        target_sources(noc PRIVATE ${CHUFFED_BUNDLE})
        target_compile_definitions(noc PRIVATE HAS_CHUFFED)
    else()
        message(WARNING "Chuffed not found: building without --engine chuffed")
    endif()
endif()

# ---------------------------------------------------------------------------
# CaDiCaL engine (--engine cadical), optional. CaDiCaL lives in its own
# namespace, so parity/noc_cadical_bool.cpp joins main.cpp's unity build.
# ---------------------------------------------------------------------------
option(ENABLE_CADICAL "Build the CaDiCaL engine (--engine cadical)" ON)

if(ENABLE_CADICAL)
    list(APPEND CMAKE_PREFIX_PATH "$ENV{HOME}/.local")
    find_path(CADICAL_INCLUDE_DIR cadical.hpp)
    find_library(CADICAL_LIB cadical)

    if(CADICAL_INCLUDE_DIR AND CADICAL_LIB)
        message(STATUS "CaDiCaL       : ${CADICAL_LIB}")
        target_include_directories(noc SYSTEM PRIVATE ${CADICAL_INCLUDE_DIR})
        target_link_libraries(noc PRIVATE ${CADICAL_LIB})
        target_compile_definitions(noc PRIVATE HAS_CADICAL)
    else()
        message(WARNING "CaDiCaL not found: building without --engine cadical")
    endif()
endif()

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
