/*
 * Main authors:
 *    Gonzalo Hernandez 
 *    <gonzalohernandez@hotmail.com>
 *    <gonzalohernandez@udenar.edu.co>>
 *
 * This file is part of SONAR-CP (a A Higher-Order SAT Solver)
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License,
 * v. 2.0. If a copy of the MPL was not distributed with this file, You can get
 * one at https://mozilla.org/MPL/2.0/.
 * 
 *-----------------------------------------------------------------------------
 */
#include "engine.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <unordered_set>
#include <vector>

//=============================================================================
// State Implementation
//=============================================================================

State::State() : levelCount(0), confl(nullptr), short_confl(nullptr), 
    short_expl(nullptr) 
{
}

State::~State() {
    for (uint32_t l = 0; l < rtrail.size(); l++) {
        for (uint32_t i = 0; i < rtrail[l].size(); i++) {
            Clause::free(rtrail[l][i]);
        }
    }
    Clause::free(short_confl);
    Clause::free(short_expl);
}

void State::init(uint32_t size) {
    assigns .growTo(size, SATval::UNDEF);
    reasons .growTo(size, Reason());
    watches .growTo(size * 2);
    trailpos.growTo(size, -1);
    seen    .growTo(size, 0);
    trail   .growTo(1);
    qhead   .growTo(1);
    rtrail  .growTo(1);
    levelId .growTo(1, 0);
    confl   = nullptr;

    if (!short_confl) short_confl = Clause::create(2);
    if (!short_expl)  short_expl  = Clause::create(3);
}

int State::decisionLevel() const {
    return static_cast<int>(trail.size()) - 1;
}

void State::newDecisionLevel() {
    trail.push();
    qhead.push(0);
    rtrail.push();
    levelId.push(++levelCount);
}

void State::btToLevel(int level) {
    if (decisionLevel() <= level) return;
    for (int l = static_cast<int>(trail.size()) - 1; l > level; l--) {
        Vec<Lit>& t = trail[l];
        for (int i = static_cast<int>(t.size()) - 1; i >= 0; i--) {
            uint32_t x = t[i].var();
            assigns[x] = SATval::UNDEF;
            reasons[x] = Reason();
            trailpos[x] = -1;
        }
        for (uint32_t i = 0; i < rtrail[l].size(); i++) {
            Clause::free(rtrail[l][i]);
        }
    }
    trail.resize(level + 1);
    qhead.resize(level + 1);
    rtrail.resize(level + 1);
    levelId.resize(level + 1);
}

bool State::enqueue(Lit lt, Reason reason) {
    if (value(lt) == SATval::FALSE) {
        if (reason.isClause()) {
            setConfl(reason.clause());
        } else if (reason.isBinary()) {
            setConfl(lt, reason.lit());
        } else if (reason.isProp()) {
            Clause* expl = reason.prop()->explain(*this, lt);
            assert(expl != nullptr);
            setConfl(expl);
        } else {
            setConfl(~lt, lt);
        }
        return false;
    }
    if (value(lt) == SATval::TRUE) {
        return true;
    }
    uint32_t vr = lt.var();
    trail.last().push(lt);
    trailpos[vr] = trail.size() - 1;
    assigns[vr] = lt.sign() ? SATval::TRUE : SATval::FALSE;
    reasons[vr] = reason;
    return true;
}

void State::watch(Lit lit, Propagator* p) {
    watches[lit.toInt()].push(WatchElem(p));
}

void State::setConfl(Lit p, Lit q) {
    short_confl->sz = 2;
    short_confl->lits[0] = p;
    short_confl->lits[1] = q;
    confl = short_confl;
}

void State::setConfl(Clause* c) {
    confl = c;
    for (uint32_t i = 0; i < rtrail.last().size(); i++) {
        if (rtrail.last()[i] == c) return;
    }
    rtrail.last().push(c);
}

Clause* State::newReason(const Vec<Lit>& lits) {
    Clause* c = Clause::create(lits);
    rtrail.last().push(c);
    return c;
}

Clause* State::newReason(uint32_t size) {
    Clause* c = Clause::create(size);
    rtrail.last().push(c);
    return c;
}

Clause* State::getExpl(Lit p) {
    const Reason& r = reasons[p.var()];
    if (r.isClause()) {
        return r.clause();
    } else if (r.isBinary()) {
        short_expl->sz = 2;
        short_expl->lits[0] = p;
        short_expl->lits[1] = r.lit();
        return short_expl;
    } else if (r.isProp()) {
        Clause* expl = r.prop()->explain(*this, p);
        assert(expl != nullptr);
        rtrail.last().push(expl);
        return expl;
    }
    return nullptr;
}

//=============================================================================
// Engine Implementation
//=============================================================================

Engine::Engine(Problem* problem_) : problem(problem_) {
}

Engine::~Engine() {
}

bool Engine::preanalysis() {
    // 1. Setup watches for clauses & catch empty clauses
    for (uint32_t i = 0; i < problem->clauses.size(); i++) {
        Clause* cl = problem->clauses[i];
        if (cl->size() == 0) {
            state.setConfl(litFalse, litFalse);
            return false;
        } else if (cl->size() == 2) {
            Lit lt0 = (*cl)[0];
            Lit lt1 = (*cl)[1];
            state.watches[(~lt0).toInt()].push(WatchElem(lt1));
            state.watches[(~lt1).toInt()].push(WatchElem(lt0));
        } else if (cl->size() > 2) {
            Lit lt0 = (*cl)[0];
            Lit lt1 = (*cl)[1];
            state.watches[(~lt0).toInt()].push(WatchElem(cl));
            state.watches[(~lt1).toInt()].push(WatchElem(cl));
        }
    }

    // 2. Attach external propagators before enqueuing facts
    for (uint32_t i = 0; i < problem->propagators.size(); i++) {
        problem->propagators[i]->attach(state);
    }

    // 3. Enqueue initial fixed variables
    for (uint32_t i = 0; i < problem->vars.size(); i++) {
        Var* vr = problem->vars[i];
        if (auto bv = dynamic_cast<BoolVar*>(vr)) {
            if (bv->val == SATval::TRUE) {
                state.enqueue(bv->getLit(true), Reason());
            } else if (bv->val == SATval::FALSE) {
                state.enqueue(bv->getLit(false), Reason());
            }
            if (state.confl != nullptr) {
                return false;
            }
        }
    }

    // 4. Enqueue unit clauses
    for (uint32_t i = 0; i < problem->clauses.size(); i++) {
        Clause* cl = problem->clauses[i];
        if (cl->size() == 1) {
            state.enqueue((*cl)[0], Reason());
            if (state.confl != nullptr) {
                return false;
            }
        }
    }

    // 5. Propagate all root consequences (SAT UP + external propagators)
    if (!propagate() || state.confl != nullptr) {
        return false;
    }

    return true;
}

bool Engine::solve() {
    state.init(problem->getPool());
    if (!problem->brancher) {
        problem->brancher = new Brancher(problem);
    }
    if (!preanalysis()) {
        return false;
    }
    return search();
}

// Luby sequence (as in MiniSat): y^k for the x-th term, x >= 0
static double luby(double y, int x) {
    int size, seq;
    for (size = 1, seq = 0; size < x + 1; seq++, size = 2 * size + 1) {}
    while (size - 1 != x) {
        size = (size - 1) >> 1;
        seq--;
        x = x % size;
    }
    return std::pow(y, seq);
}

bool Engine::search() {
    limitHit = false;
    uint64_t conflictsSinceRestart = 0;
    uint64_t restartLimit   = static_cast<uint64_t>(luby(2, 0) * 
                                                    opts.restartBase);
    uint64_t reduceInterval = opts.reduceFirst;
    uint64_t nextReduce     = opts.reduceFirst;

    while (true) {
        if (!propagate()) {
            stats.conflicts++;
            conflictsSinceRestart++;
            if (state.decisionLevel() == 0) {
                return false; // Conflict at root level => UNSAT
            }
            if (!analyze()) {
                return false;
            }
        } else {
            if (opts.restarts && conflictsSinceRestart >= restartLimit && 
                state.decisionLevel() > 0) 
            {
                state.btToLevel(0);
                stats.restarts++;
                conflictsSinceRestart = 0;
                restartLimit =  static_cast<uint64_t>(luby(2, 
                                    static_cast<int>(stats.restarts)) * 
                                    opts.restartBase
                                );
                continue;
            }
            if (opts.reduceDB && 
                stats.conflicts + stats.finalConflicts >= nextReduce) 
            {
                reduceDB();
                reduceInterval += opts.reduceInc;
                nextReduce = stats.conflicts + stats.finalConflicts + reduceInterval;
            }
            if (problem->brancher && problem->brancher->wantsRestart(state) && 
                state.decisionLevel() > 0) 
            {
                state.btToLevel(0);
                stats.restarts++;
                conflictsSinceRestart = 0;
                continue;
            }
            if (opts.decisionLimit && stats.decisions >= opts.decisionLimit) {
                limitHit = true;
                return false;
            }
            Lit dec =   (problem->brancher) ? 
                            problem->brancher->branch(state) : litUndef;
            if (dec == litUndef) {
                stats.finalChecks++;
                if (finalCheck()) {
                    return true; // All variables assigned => SAT
                }
                stats.finalConflicts++;
                conflictsSinceRestart++;
                // A propagator rejected the solution: learn from it and go on
                if (state.decisionLevel() == 0 || !analyze()) {
                    return false;
                }
                continue;
            }
            stats.decisions++;
            state.newDecisionLevel();
            state.enqueue(dec, Reason());
        }
    }
    return true;
}

bool Engine::finalCheck() {
    for (uint32_t i = 0; i < problem->propagators.size(); i++) {
        PropResult res = problem->propagators[i]->finalCheck(state);
        if (res == PropResult::CONFLICT || state.confl != nullptr) {
            assert(state.confl != nullptr);
            return false;
        }
    }
    return true;
}

bool Engine::propagate() {
    uint32_t& qhead = state.qhead.last();
    Vec<Lit>& trail = state.trail.last();
    Vec<Propagator*> prop_queue;

    while (true) {
        // 1. Run SAT Unit Propagation (2WL clauses & binary clauses) to fixed point
        while (qhead < trail.size()) {
            const Lit p = trail[qhead++]; // Fact enqueued as TRUE
            Vec<WatchElem>& ws = state.watches[p.toInt()];

            if (ws.size() == 0) {
                continue;
            }

            uint32_t i = 0;
            uint32_t j = 0;
            const uint32_t end = ws.size();

            while (i < end) {
                const WatchElem we = ws[i];

                // 1. FAST PATH: Absorbed Binary Clause
                if (we.type() == WATCH_BINARY) {
                    ws[j++] = ws[i++];
                    const Lit q = we.lit();
                    SATval val = state.value(q);
                    if (val == SATval::UNDEF) {
                        state.enqueue(q, Reason(~p));
                    } else if (val == SATval::FALSE) {
                        state.setConfl(q, ~p);
                        qhead = trail.size();
                        while (i < end) {
                            ws[j++] = ws[i++];
                        }
                        ws.shrink(i - j);
                        for (uint32_t k = 0; k < prop_queue.size(); k++) {
                            prop_queue[k]->clearPropState();
                        }
                        return false;
                    }
                    continue;
                }

                // 2. External Propagator: queue for batch after SAT UP
                if (we.type() == WATCH_PROP) {
                    ws[j++] = ws[i++];
                    Propagator* pr = we.prop();
                    if (!pr->in_queue) {
                        pr->in_queue = true;
                        prop_queue.push(pr);
                    }
                    continue;
                }

                // 3. Long Clause (size >= 3)
                Clause& c = *we.clause();
                i++;

                // Check if already satisfied
                if (state.value(c[0]) == SATval::TRUE || 
                    state.value(c[1]) == SATval::TRUE) 
                {
                    ws[j++] = &c;
                    continue;
                }

                const Lit false_lit = ~p;

                // Ensure the falsified literal is in c[1]
                if (c[0] == false_lit) {
                    c[0] = c[1];
                    c[1] = false_lit;
                }

                assert(c[1] == false_lit);

                // Look for a new watch among c[2 ... sz-1]
                bool found = false;
                for (uint32_t k = 2; k < c.sz; k++) {
                    if (state.value(c[k]) != SATval::FALSE) {
                        c[1] = c[k];
                        c[k] = false_lit;
                        state.watches[(~c[1]).toInt()].push(&c);
                        found = true;
                        break;
                    }
                }

                if (found) {
                    continue;
                }

                // Clause is unit or conflicting: keep in current watch list
                ws[j++] = &c;

                if (state.value(c[0]) == SATval::FALSE) {
                    // Conflict
                    state.confl = &c;
                    qhead = trail.size();
                    while (i < end) {
                        ws[j++] = ws[i++];
                    }
                    ws.shrink(i - j);
                    for (uint32_t k = 0; k < prop_queue.size(); k++) {
                        prop_queue[k]->clearPropState();
                    }
                    return false;
                } else {
                    // Unit propagation
                    state.enqueue(c[0], &c);
                }
            }
            ws.shrink(i - j);
        }

        // 2. SAT UP reached fixed point. Process queued external propagators
        if (prop_queue.size() > 0) {
            Propagator* pr = prop_queue.last();
            prop_queue.pop();
            pr->clearPropState();

            PropResult res = pr->propagate(state, litUndef);
            if (res == PropResult::CONFLICT || state.confl != nullptr) {
                for (uint32_t k = 0; k < prop_queue.size(); k++) {
                    prop_queue[k]->clearPropState();
                }
                return false;
            }
            // If pr->propagate enqueued new facts, qhead < trail.size(), 
            // outer loop runs SAT UP again
            continue;
        }

        // Both SAT UP and all external propagators have reached fixed point
        break;
    }

    return true;
}

bool Engine::analyze() {
    if (state.decisionLevel() == 0 || state.confl == nullptr) {
        return false;
    }

    // Find the actual conflict level (max level among literals in confl)
    int clevel = 0;
    for (uint32_t i = 0; i < state.confl->size(); i++) {
        uint32_t x = (*state.confl)[i].var();
        int lvl = state.trailpos[x];
        if (lvl > clevel) {
            clevel = lvl;
        }
    }

    if (clevel == 0) {
        state.btToLevel(0);
        return false; // Conflict at root level => UNSAT
    }

    // If conflict level is lower than current decision level, 
    // backtrack to clevel first
    if (clevel < state.decisionLevel()) {
        Clause* c = state.confl;
        Clause* copy = Clause::create(c->size());
        for (uint32_t i = 0; i < c->size(); i++) {
            copy->lits[i] = c->lits[i];
        }
        state.btToLevel(clevel);
        state.setConfl(copy);
    }

    Lit             p = litUndef;
    uint32_t        pathC = 0;
    uint32_t        level = clevel;
    Vec<Lit>&       ctrail = state.trail[clevel];
    Clause*         expl = state.confl;

    uint32_t        index = ctrail.size();
    Vec<Lit>        out_learnt;
    Vec<int32_t>    out_learnt_level;

    out_learnt.push();  // Leave room for asserting literal
    out_learnt_level.push();

    while (true) {
        assert(expl != nullptr);
        Clause& c = *expl;
        for (uint32_t j = (p == litUndef) ? 0 : 1; j < c.size(); j++) {
            const Lit       q = c[j];
            const uint32_t  x = q.var();
            if (opts.dropRootLits && state.trailpos[x] == 0) continue; 
            if (state.seen[x] == 0) {
                state.seen[x] = 1;
                
                if (state.trailpos[x] == static_cast<int32_t>(level)) {
                    pathC++;
                } else {
                    out_learnt.push(q);
                    out_learnt_level.push(state.trailpos[x]);
                }
            }
        }
        assert(pathC > 0);

        // Select next literal to resolve:
        while (state.seen[ctrail[--index].var()] == 0) {
            ;
        }

        p = ctrail[index];
        state.seen[p.var()] = 0;
        pathC--;

        if (pathC == 0) {
            break;
        }

        expl = state.getExpl(p);
    }
    out_learnt[0] = ~p;
    out_learnt_level[0] = level;

    // Clear seen marks for remaining literals in out_learnt
    for (uint32_t i = 1; i < out_learnt.size(); i++) {
        state.seen[out_learnt[i].var()] = 0;
    }

    // Find backtrack level and swap highest level non-asserting literal 
    // into out_learnt[1]
    int btlevel = 0;
    if (out_learnt.size() >= 2) {
        uint32_t max_i = 1;
        for (uint32_t i = 2; i < out_learnt.size(); i++) {
            if (out_learnt_level[i] > out_learnt_level[max_i]) {
                max_i = i;
            }
        }
        Lit p_sec = out_learnt[max_i];
        int32_t p_sec_lvl = out_learnt_level[max_i];
        out_learnt[max_i] = out_learnt[1];
        out_learnt_level[max_i] = out_learnt_level[1];
        out_learnt[1] = p_sec;
        out_learnt_level[1] = p_sec_lvl;
        btlevel = p_sec_lvl;
    }

    // Backtrack to asserting level
    state.btToLevel(btlevel);
    state.confl = nullptr;

    // Learn clause and enqueue asserting literal
    if (out_learnt.size() == 1) {
        state.enqueue(out_learnt[0], Reason());
    } else if (out_learnt.size() == 2) {
        Lit l0 = out_learnt[0];
        Lit l1 = out_learnt[1];
        state.watches[(~l0).toInt()].push(WatchElem(l1));
        state.watches[(~l1).toInt()].push(WatchElem(l0));
        state.enqueue(l0, Reason(l1));
    } else {
        Clause* c = Clause::create(out_learnt);
        problem->newClauses.push(c);
        learntLBD.push(opts.reduceDB ? computeLBD(out_learnt_level) : 0);
        state.watches[(~c->lits[0]).toInt()].push(WatchElem(c));
        state.watches[(~c->lits[1]).toInt()].push(WatchElem(c));
        state.enqueue(c->lits[0], Reason(c));
    }

    return true;
}

//-----------------------------------------------------------------------------
// Learnt clause database

// Number of distinct decision levels among the literals of a learnt clause
uint32_t Engine::computeLBD(const Vec<int32_t>& levels) {
    if (++stamp == 0) {         // wrapped: clear stale stamps once
        for (uint32_t i = 0; i < levelStamp.size(); i++) levelStamp[i] = 0;
        stamp = 1;
    }
    uint32_t lbd = 0;
    for (uint32_t i = 0; i < levels.size(); i++) {
        uint32_t l = static_cast<uint32_t>(levels[i]);
        if (l >= levelStamp.size()) levelStamp.growTo(l + 1, 0);
        if (levelStamp[l] != stamp) {
            levelStamp[l] = stamp;
            lbd++;
        }
    }
    return lbd;
}

// The literal a clause propagates is always lits[0] (unit propagation and
// analyze() both enqueue lits[0] with the clause as reason)
bool Engine::locked(Clause* c) const {
    Lit l = c->lits[0];
    return state.value(l) == SATval::TRUE && state.reasons[l.var()] == Reason(c);
}

// Deletes the worse half (highest LBD, then longest) of the learnt clauses
// with LBD > keepLBD that are not the reason of an assigned literal
void Engine::reduceDB() {
    Vec<Clause*>& learnts = problem->newClauses;
    assert(learnts.size() == learntLBD.size());
    std::vector<uint32_t> cand;
    for (uint32_t i = 0; i < learnts.size(); i++) {
        if (learntLBD[i] > opts.keepLBD && !locked(learnts[i])) cand.push_back(i);
    }
    std::sort(cand.begin(), cand.end(), [&](uint32_t a, uint32_t b) {
        if (learntLBD[a] != learntLBD[b]) return learntLBD[a] > learntLBD[b];
        return learnts[a]->sz > learnts[b]->sz;
    });
    std::unordered_set<Clause*> gone;
    for (size_t k = 0; k < cand.size() / 2; k++) gone.insert(learnts[cand[k]]);
    stats.reductions++;
    if (gone.empty()) return;

    // Drop their watches (two per clause), then the clauses
    for (uint32_t w = 0; w < state.watches.size(); w++) {
        Vec<WatchElem>& ws = state.watches[w];
        uint32_t j = 0;
        for (uint32_t i = 0; i < ws.size(); i++) {
            if (ws[i].type() == WATCH_CLAUSE && gone.count(ws[i].clause())) continue;
            ws[j++] = ws[i];
        }
        ws.shrink(ws.size() - j);
    }
    uint32_t j = 0;
    for (uint32_t i = 0; i < learnts.size(); i++) {
        if (gone.count(learnts[i])) {
            Clause::free(learnts[i]);
        } else {
            learnts[j] = learnts[i];
            learntLBD[j] = learntLBD[i];
            j++;
        }
    }
    stats.deleted += learnts.size() - j;
    learnts.shrink(learnts.size() - j);
    learntLBD.shrink(learntLBD.size() - j);
}
