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
#include "vars.h"
#include "propagator.h"
#include "vec.h"
#include "brancher.h"

//=============================================================================
// Problem: Model container for variables, clauses, and external propagators
//=============================================================================

class Problem {
protected:
    uint32_t            pool;
    Vec<Var*>           vars;
    Vec<Clause*>        clauses;
    Vec<Propagator*>    propagators;
    Vec<Clause*>        newClauses;
    Brancher*           brancher;

public:
    Problem();
    virtual ~Problem();

    void addVar(Var* var);
    void addVars(Vec<Var*> vars);
    void addClause(const Vec<Lit>& ps);
    void addClause(Clause* clause);
    void addPropagator(Propagator* propagator);
    void setBrancher(Brancher* b);
    Brancher* getBrancher() const;

    uint32_t getPool() const;
    uint32_t reserveLits(uint32_t numLits);
    
    friend class Engine;
    friend class Brancher;
};
