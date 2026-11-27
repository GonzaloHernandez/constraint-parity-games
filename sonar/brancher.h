/*
 * Main authors:
 *    Gonzalo Hernandez 
 *    <gonzalohernandez@hotmail.com>
 *    <gonzalohernandez@udenar.edu.co>
 *
 * This file is part of SONAR-CP (a A Higher-Order SAT Solver)
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License,
 * v. 2.0. If a copy of the MPL was not distributed with this file, You can get
 * one at https://mozilla.org/MPL/2.0/.
 * 
 *-----------------------------------------------------------------------------
 */
#pragma once

#include "sat-types.h"

class Problem;
struct State;

//=============================================================================
// Brancher: Base decision heuristic interface
//=============================================================================

class Brancher {
protected:
    Problem* problem;
public:
    Brancher(Problem* problem);
    virtual ~Brancher() = default;
    virtual Lit branch(const State& state);
    // Asked before each decision: true makes the engine restart (backtrack to
    // level 0) first, e.g. when a brancher changes its strategy
    virtual bool wantsRestart(const State& state) { return false; }
};
