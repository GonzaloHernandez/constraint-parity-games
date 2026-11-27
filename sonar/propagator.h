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

class State;
class Expression;

//=============================================================================
// PropResult: Return status of CP propagators
//=============================================================================

enum class PropResult : int8_t {
    CONFLICT    = 0,
    DONE        = 1,
    DONE_REMOVE = 2,
};

//=============================================================================
// Propagator: Base interface for external CP Propagators
//=============================================================================

class Propagator {
public:
    bool in_queue = false;
    virtual ~Propagator() = default;
    virtual void attach(State& state) {}
    virtual PropResult propagate(State& state, Lit lt) = 0;
    virtual PropResult finalCheck(State& state) { return PropResult::DONE; }
    virtual Clause* explain(State& state, Lit lt) {
        assert(false && "Propagator does not implement explain()");
        return nullptr;
    }
    virtual void clearPropState() { in_queue = false; }
};

//=============================================================================
// HC4: Constraint propagator for expressions
//=============================================================================

class HC4 : public Propagator {
private:
    Expression& expression;
public:
    HC4(Expression& expression);
    PropResult propagate(State& state, Lit lt) override;
};
