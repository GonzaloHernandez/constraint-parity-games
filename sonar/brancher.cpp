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
#include "brancher.h"
#include "problem.h"
#include "vars.h"
#include "engine.h"

//=============================================================================
// Brancher Implementation
//=============================================================================

Brancher::Brancher(Problem* problem_) : problem(problem_) {
}

Lit Brancher::branch(const State& state) {
    for (uint32_t i = 0; i < problem->vars.size(); i++) {
        Var* vr = problem->vars[i];
        if (auto bv = dynamic_cast<BoolVar*>(vr)) {
            if (state.assigns[bv->getSatVar()] == SATval::UNDEF) {
                return bv->getLit(true); // Try positive assignment first
            }
        }
    }
    return litUndef; // All variables assigned!
}
