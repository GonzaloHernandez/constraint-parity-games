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
#include "propagator.h"
#include "problem.h"
#include "brancher.h"
#include "vec.h"
#include <atomic>

//=============================================================================
// State: Search and propagation state (assignments, trail, watches, reasons)
//=============================================================================

struct State {
    Vec<SATval>             assigns;
    Vec<Reason>             reasons;
    Vec<Vec<WatchElem>>     watches;
    Vec<int32_t>            trailpos;
    Vec<uint8_t>            seen;

    Vec<Vec<Lit>>           trail;
    Vec<uint32_t>           qhead;
    Vec<Vec<Clause*>>       rtrail;
    Vec<uint64_t>           levelId;
    uint64_t                levelCount;

    Clause*                 confl;
    Clause*                 short_confl;
    Clause*                 short_expl;

    State();
    ~State();

    void init(uint32_t size);
    int  decisionLevel() const;
    void newDecisionLevel();
    void btToLevel(int level);

    inline SATval value(Lit lit) const {
        int8_t a = static_cast<int8_t>(assigns[lit.var()]);
        return static_cast<SATval>(lit.sign() ? a : -a);
    };
    
    bool enqueue(Lit lit, Reason reason);
    void watch(Lit lit, Propagator* p);
    void setConfl(Lit p, Lit q);
    void setConfl(Clause* c);
    Clause* newReason(const Vec<Lit>& lits);
    Clause* newReason(uint32_t size);
    Clause* getExpl(Lit p);
};

//=============================================================================
// Engine: Core solver orchestrator (propagation, conflict analysis, search)
//=============================================================================

struct EngineStats {
    uint64_t    decisions       = 0;
    uint64_t    conflicts       = 0;   // From propagation
    uint64_t    finalChecks     = 0;   // Complete assignments checked
    uint64_t    finalConflicts  = 0;   // Rejected by a finalCheck()
    uint64_t    restarts        = 0;
    uint64_t    reductions      = 0;   // reduceDB() calls
    uint64_t    deleted         = 0;   // Learnt clauses deleted
};

// Search options. All off by default
// (no restarts, every learnt clause kept, root literals kept in learnt clauses).
struct EngineOptions {
    bool        restarts        = false;    // Luby restarts
    uint32_t    restartBase     = 100;      //   conflicts per Luby unit
    bool        reduceDB        = false;    // Delete learnt clauses (LBD)
    uint32_t    reduceFirst     = 2000;     //   conflicts before the first reduction
    uint32_t    reduceInc       = 300;      //   added to the interval after each one
    uint32_t    keepLBD         = 2;        //   LBD <= keepLBD: never deleted
    bool        dropRootLits    = false;    // Leave level-0 literals out of learnt clauses
    uint64_t    decisionLimit   = 0;        // > 0: search() stops before decision number
                                            //   decisionLimit + 1 (limitHit; search() resumes)
};

class Engine {
private:
    Problem*        problem;
    State           state;

    // Learnt clauses (size >= 3) are problem->newClauses; learntLBD is parallel to it
    Vec<uint32_t>   learntLBD;
    Vec<uint32_t>   levelStamp;     // computeLBD() scratch, indexed by decision level
    uint32_t        stamp = 0;

    uint32_t        computeLBD(const Vec<int32_t>& levels);
    bool            locked(Clause* c) const;   // c is the reason of an assigned literal
    void            reduceDB();
public:
    EngineStats     stats;
    EngineOptions   opts;
    bool            limitHit = false;

    Engine(Problem* problem);
    ~Engine();

    bool preanalysis();
    bool solve();
    bool search();
    bool propagate();
    bool finalCheck();
    bool analyze();

    const State& getState() const { return state; }
};
