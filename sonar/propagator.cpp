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
#include "propagator.h"

//=============================================================================
// HC4 Implementation
//=============================================================================

HC4::HC4(Expression& expression_) : expression(expression_) {
}

PropResult HC4::propagate(State& state, Lit lt) {
    return PropResult::DONE;
}
