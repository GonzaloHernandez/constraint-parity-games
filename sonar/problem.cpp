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
#include "problem.h"
#include "engine.h"

//=============================================================================
// Problem Implementation
//=============================================================================

Problem::Problem() : pool(1), brancher(nullptr) {
}

Problem::~Problem() {
    for (uint32_t i = 0; i < vars.size(); i++) {
        delete vars[i];
    }
    for (uint32_t i = 0; i < clauses.size(); i++) {
        Clause::free(clauses[i]);
    }
    for (uint32_t i = 0; i < newClauses.size(); i++) {
        Clause::free(newClauses[i]);
    }
    for (uint32_t i = 0; i < propagators.size(); i++) {
        delete propagators[i];
    }
    delete brancher;
}

void Problem::setBrancher(Brancher* b) {
    delete brancher;
    brancher = b;
}

Brancher* Problem::getBrancher() const {
    return brancher;
}

uint32_t Problem::getPool() const {
    return pool;
}

void Problem::addVar(Var* var) {
    this->vars.push(var);
}

void Problem::addVars(Vec<Var*> vars_) {
    for (uint32_t i = 0; i < vars_.size(); i++) {
        this->vars.push(vars_[i]);
    }
}

void Problem::addClause(const Vec<Lit>& ps) {
    this->clauses.push(Clause::create(ps));
}

void Problem::addClause(Clause* clause) {
    this->clauses.push(clause);
}

void Problem::addPropagator(Propagator* propagator) {
    this->propagators.push(propagator);
}

uint32_t Problem::reserveLits(uint32_t numLits) {
    pool += numLits;
    return pool - numLits;
}
