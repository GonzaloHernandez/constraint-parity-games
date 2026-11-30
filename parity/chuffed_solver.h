#pragma once

#include "arena/game.h"

//=============================================================================
// ChuffedSolver: the ChuffedBool model behind a Chuffed-free interface
//=============================================================================
// Chuffed and Sonar define the same global names (Lit, Clause, Propagator,
// Problem, Engine), so ChuffedBool lives in its own translation unit
// (chuffed_solver.cpp). Chuffed keeps its state in globals: one search per
// process.

namespace ChuffedSolver {

// Returns true when playerSAT has a winning strategy from the initial
// vertex; build and solve receive the model and search times. nocProp and
// nocBranch are NOCProp / NOCBranch values, whose order is the same in
// SonarBool and ChuffedBool.
bool solve(Game& g, parity_type playerSAT, const Vec<int8_t>* feasible,
    int nocProp, int nocBranch, double& build, double& solve);

} // namespace ChuffedSolver
