#include <algorithm>
#include <cassert>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <initializer_list>
#include <iostream>
#include <utility>
#include <vector>
//-----------------------------------------------------------------------------
#include "cadical.hpp"
//-----------------------------------------------------------------------------
#include "arena/game.h"
#include "utils/tarjan.h"

namespace CadicalBool {

//=============================================================================
// Options of the model: cycle propagator and decision strategy
//=============================================================================
// The same model as SonarBool (noc_sonar_bool.cpp) over CaDiCaL's IPASIR-UP
// interface: the clauses go to the SAT solver and the cycle propagators run
// inside one ExternalPropagator (NOCPropagator), which keeps the assignment
// as notified by CaDiCaL (Trail). Deductions are handed over one literal at
// a time (cb_propagate) with lazy reasons, conflicts as external clauses.
//
// NOCProp (--noc-prop), over the fixed graph: from init, playerSAT's TRUE
// edges and all the opponent's edges, without FALSE vertices and sinks.
//   SCC           NOCPropSCC: SCCs of the fixed graph reachable from init;
//                 one whose best priority is the opponent's (a witness) is
//                 a conflict. Polynomial; deduces nothing.
//   SCC_PROP      SCC + forcing FALSE undecided edges closing a witness.
//   DFS           NOCPropEager: DFS over every path of the fixed graph; an
//                 edge (also an undecided one) closing a cycle won by the
//                 opponent is forbidden. Complete, but the number of paths
//                 can be exponential.
//   MEMO_*        NOCPropMemo (DFS skipping fully explored (BLACK)
//                 vertices, as nocq's --prop-memo, with NOCPropEager's
//                 reasons; polynomial, incomplete)
//                 before SCC, SCC_PROP or DFS, which keep it complete.
// NOCBranch (--brancher):
//   DEFAULT       CaDiCaL's own decisions (VSIDS / VMTF, saved phases).
//   REACH         NOCReachBrancher, CaDiCaL's decisions once it is done.

enum class NOCProp   { SCC, SCC_PROP, DFS, MEMO_SCC, MEMO_SCC_PROP, MEMO_DFS };
enum class NOCBranch { DEFAULT, REACH };

// CaDiCaL literal: +x is the variable x TRUE, -x is x FALSE
using Lit = int;

//=============================================================================
// Trail: the assignment of the observed variables, as CaDiCaL notifies it
//=============================================================================
// Every variable is observed. Besides the notified values, a propagation
// pass sees its own deductions (pending) before CaDiCaL assigns them, as
// Sonar and Chuffed set them at once. Their reasons are kept per variable:
// CaDiCaL asks for them lazily, at any time while they stay assigned.

class Trail {
private:
    Vec<int8_t>             val;        // 1 TRUE, -1 FALSE, 0 unassigned
    Vec<int8_t>             pend;       // Deduced, not handed over yet
    Vec<int32_t>            lvl;        // Level of an assigned variable
    Vec<Vec<int>>           levels;     // Variables assigned per level

public:
    Vec<Lit>                queue;      // Deductions to hand over
    uint32_t                qhead = 0;
    Vec<Vec<Lit>>           reasons;    // Per variable: reason clause
    Vec<Lit>                confl;      // Conflict clause (all FALSE)
    bool                    hasConfl = false;
    bool                    dirty = true;   // The propagators must run

    explicit Trail(int nvars) {
        val.growTo(nvars + 1, 0);
        pend.growTo(nvars + 1, 0);
        lvl.growTo(nvars + 1, 0);
        reasons.growTo(nvars + 1);
        levels.push();
    }

    int value(int x) const { return val[x] != 0 ? val[x] : pend[x]; }

    // Assigned at the root: left out of the SCC reasons
    bool isRoot(Lit l) const {
        int x = std::abs(l);
        return val[x] != 0 && lvl[x] == 0;
    }

    // CaDiCaL repeats assignments (out-of-order literals kept by a
    // backtrack, the whole trail after local search): known ones are
    // skipped. Only a TRUE variable makes a propagator act, as in Sonar.
    void assign(Lit l) {
        int x = std::abs(l);
        if (val[x] != 0) return;
        val[x] = l > 0 ? 1 : -1;
        lvl[x] = static_cast<int32_t>(levels.size()) - 1;
        levels.last().push(x);
        if (l > 0) dirty = true;
    }

    void newLevel() { levels.push(); }

    void backtrack(size_t level) {
        while (levels.size() > level + 1) {
            for (int x : levels.last()) val[x] = 0;
            levels.pop();
        }
        clearPending();
        hasConfl = false;
        confl.clear();
        dirty = true;
    }

    void clearPending() {
        for (Lit l : queue) pend[std::abs(l)] = 0;
        queue.clear();
        qhead = 0;
    }

    // Sets x FALSE with the reason lits (lits[0] is the deduced literal, the
    // rest are FALSE); false on a conflict: x is TRUE
    bool setFalse(int x, Vec<Lit>& lits) {
        int v = value(x);
        if (v < 0) return true;
        if (v > 0) return fail(lits);
        pend[x] = -1;
        lits.moveTo(reasons[x]);
        queue.push(-x);
        return true;
    }

    // Conflict whose clause is lits (all FALSE); none at all: a root
    // conflict, the empty clause (UNSAT)
    bool fail(Vec<Lit>& lits) {
        lits.moveTo(confl);
        hasConfl = true;
        return false;
    }
};

//=============================================================================
// BoolVar: a CaDiCaL variable read through the Trail
//=============================================================================

class BoolVar {
private:
    int             x = 0;
    const Trail*    t = nullptr;

public:
    BoolVar() = default;
    BoolVar(int x_, const Trail* t_) : x(x_), t(t_) {}

    int  var()     const { return x; }
    bool isTrue()  const { return t->value(x) > 0; }
    bool isFalse() const { return t->value(x) < 0; }
    bool isFixed() const { return t->value(x) != 0; }
    Lit  getLit(bool b) const { return b ? x : -x; }
};

//=============================================================================
// CyclePropagator: a propagator run by NOCPropagator
//=============================================================================
// propagate() deduces through Trail::setFalse() and reports conflicts
// through Trail::fail(); false on a conflict.

class CyclePropagator {
public:
    virtual ~CyclePropagator() {}
    virtual bool propagate() = 0;
};

//=============================================================================
// NOCPropEager: propagator avoiding opponent cycles
//=============================================================================
// filter() on every call: a DFS over every path of the fixed graph from
// init. It deduces on every call, so the complete assignment needs no final
// check.

class NOCPropEager : public CyclePropagator {
private:
    Trail&                  t;
    Game&                   g;
    Vec<BoolVar>&           V;
    Vec<Vec<BoolVar>>&      E;
    parity_type             playerSAT;
    const Vec<int8_t>*      feasible;        // Preprocessing (nullptr: none)

    // filter(): DFS path from init
    Vec<int32_t>            posInPath;  // Position of a vertex in the path
    Vec<int32_t>            pathV;
    Vec<int32_t>            pathE;
    Vec<uint32_t>           nextE;

    const int   CF_STAY     = 1;
    const int   CF_CONFLICT = 2;

    static int8_t parityOf(int64_t p) {
        return static_cast<int8_t>(((p % 2) + 2) % 2);
    }

public:
    NOCPropEager(Trail& t_, Game& g_, Vec<BoolVar>& V_,
        Vec<Vec<BoolVar>>& E_, parity_type playerSAT_,
        const Vec<int8_t>* feasible_ = nullptr)
    : t(t_), g(g_), V(V_), E(E_), playerSAT(playerSAT_), feasible(feasible_)
    {
        posInPath.growTo(g.nvertices, -1);
    }

    // Reason literal of the edge i of v: the TRUE edge for playerSAT, the
    // vertex otherwise
    Lit edgeLit(int32_t v, int32_t i) const {
        return g.owners[v] == playerSAT
            ? E[v][i].getLit(false)
            : V[v].getLit(false);
    }

    // The cycle closed at pathV[index] has playerSAT's best priority
    bool satisfiedConditions(int32_t index) {
        int64_t m = g.priors[pathV[index]];
        for (int32_t i = index + 1; i < static_cast<int32_t>(pathV.size());
            i++)
        {
            if (g.isBetter(g.priors[pathV[i]], m)) m = g.priors[pathV[i]];
        }
        return parityOf(m) == playerSAT;
    }

    // Forbids the edge (v, i) to w, already on the path, when it closes a
    // cycle won by the opponent. The reason is the path from init to v.
    int closeCycle(int32_t v, int32_t i, int32_t w) {
        if (satisfiedConditions(posInPath[w])) return CF_STAY;

        Vec<Lit> lits;
        lits.push(edgeLit(v, i));
        for (size_t k = 0; k + 1 < pathV.size(); k++) {
            lits.push(edgeLit(pathV[k], pathE[k]));
        }

        const BoolVar& x = g.owners[v] == playerSAT ? E[v][i] : V[v];
        return t.setFalse(x.var(), lits) ? CF_STAY : CF_CONFLICT;
    }

    // DFS from init along fixed edges, with an explicit stack: paths can be
    // as long as the game, too deep for recursion. pathE[k] is the edge
    // taken from pathV[k] to pathV[k+1]; nextE[k] is the next edge of
    // pathV[k] to try.
    int filter() {
        pathV.clear();
        pathE.clear();
        nextE.clear();

        posInPath[g.init] = 0;
        pathV.push(g.init);
        nextE.push(0);

        while (pathV.size() > 0) {
            int32_t  v = pathV.last();
            uint32_t i = nextE.last();

            if (i == g.outs[v].size()) {
                posInPath[v] = -1;
                pathV.pop();
                nextE.pop();
                if (pathE.size() > 0) pathE.pop();
                continue;
            }
            nextE.last()++;

            int32_t w = g.outs[v][i];
            if (V[w].isFalse()) continue;
            if (g.owners[v] == playerSAT && E[v][i].isFalse()) continue;
            if (feasible && (*feasible)[w] == playerSAT) continue;        // Sink

            if (posInPath[w] >= 0) {
                int32_t ii = static_cast<int32_t>(i);
                if (closeCycle(v, ii, w) == CF_CONFLICT) {
                    for (int32_t u : pathV) posInPath[u] = -1;
                    return CF_CONFLICT;
                }
                continue;
            }

            // Undecided edges of playerSAT are not followed
            if (g.owners[v] == playerSAT && !E[v][i].isTrue()) continue;
            posInPath[w] = static_cast<int32_t>(pathV.size());
            pathE.push(static_cast<int32_t>(i));
            pathV.push(w);
            nextE.push(0);
        }
        return CF_STAY;
    }

    bool propagate() override {
        return filter() != CF_CONFLICT;
    }
};

//=============================================================================
// NOCPropMemo: NOCPropEager with WHITE/GRAY/BLACK colours
//=============================================================================

class NOCPropMemo : public CyclePropagator {
private:
    Trail&                  t;
    Game&                   g;
    Vec<BoolVar>&           V;
    Vec<Vec<BoolVar>>&      E;
    parity_type             playerSAT;
    const Vec<int8_t>*      feasible;        // Preprocessing (nullptr: none)

    enum DFSColor : int8_t { WHITE = 0, GRAY = 1, BLACK = 2 };

    // filter(): DFS path from init
    Vec<int8_t>             colour;     // DFSColor of each vertex
    Vec<int32_t>            posInPath;  // Position of a GRAY vertex
    Vec<int32_t>            pathV;
    Vec<int32_t>            pathE;
    Vec<uint32_t>           nextE;

    const int   CF_STAY     = 1;
    const int   CF_CONFLICT = 2;

    static int8_t parityOf(int64_t p) {
        return static_cast<int8_t>(((p % 2) + 2) % 2);
    }

public:
    NOCPropMemo(Trail& t_, Game& g_, Vec<BoolVar>& V_,
        Vec<Vec<BoolVar>>& E_, parity_type playerSAT_,
        const Vec<int8_t>* feasible_ = nullptr)
    : t(t_), g(g_), V(V_), E(E_), playerSAT(playerSAT_), feasible(feasible_)
    {
        colour.growTo(g.nvertices, WHITE);
        posInPath.growTo(g.nvertices, -1);
    }

    // Reason literal of the edge i of v: the TRUE edge for playerSAT, the
    // vertex otherwise
    Lit edgeLit(int32_t v, int32_t i) const {
        return g.owners[v] == playerSAT
            ? E[v][i].getLit(false)
            : V[v].getLit(false);
    }

    // The cycle closed at pathV[index] has playerSAT's best priority
    bool satisfiedConditions(int32_t index) {
        int64_t m = g.priors[pathV[index]];
        for (int32_t i = index + 1; i < static_cast<int32_t>(pathV.size());
            i++)
        {
            if (g.isBetter(g.priors[pathV[i]], m)) m = g.priors[pathV[i]];
        }
        return parityOf(m) == playerSAT;
    }

    // Forbids the edge (v, i) to the GRAY w when it closes a cycle won by the
    // opponent. The reason is the path from init to v, as in NOCPropEager
    // (nocq's V literals alone omit playerSAT's edges, and are unsound).
    int closeCycle(int32_t v, int32_t i, int32_t w) {
        if (satisfiedConditions(posInPath[w])) return CF_STAY;

        Vec<Lit> lits;
        lits.push(edgeLit(v, i));
        for (size_t k = 0; k + 1 < pathV.size(); k++) {
            lits.push(edgeLit(pathV[k], pathE[k]));
        }

        const BoolVar& x = g.owners[v] == playerSAT ? E[v][i] : V[v];
        return t.setFalse(x.var(), lits) ? CF_STAY : CF_CONFLICT;
    }

    // NOCPropEager's explicit-stack DFS, skipping BLACK vertices. A vertex
    // is GRAY while on the path and BLACK once all its edges are explored.
    int filter() {
        for (int32_t u = 0; u < g.nvertices; u++) colour[u] = WHITE;
        pathV.clear();
        pathE.clear();
        nextE.clear();

        colour[g.init]    = GRAY;
        posInPath[g.init] = 0;
        pathV.push(g.init);
        nextE.push(0);

        while (pathV.size() > 0) {
            int32_t  v = pathV.last();
            uint32_t i = nextE.last();

            if (i == g.outs[v].size()) {
                colour[v]    = BLACK;
                posInPath[v] = -1;
                pathV.pop();
                nextE.pop();
                if (pathE.size() > 0) pathE.pop();
                continue;
            }
            nextE.last()++;

            int32_t w = g.outs[v][i];
            if (V[w].isFalse()) continue;
            if (g.owners[v] == playerSAT && E[v][i].isFalse()) continue;
            if (feasible && (*feasible)[w] == playerSAT) continue;        // Sink
            if (colour[w] == BLACK) continue;

            if (colour[w] == GRAY) {
                int32_t ii = static_cast<int32_t>(i);
                if (closeCycle(v, ii, w) == CF_CONFLICT) {
                    for (int32_t u : pathV) posInPath[u] = -1;
                    return CF_CONFLICT;
                }
                continue;
            }

            // Undecided edges of playerSAT are not followed
            if (g.owners[v] == playerSAT && !E[v][i].isTrue()) continue;
            colour[w]    = GRAY;
            posInPath[w] = static_cast<int32_t>(pathV.size());
            pathE.push(static_cast<int32_t>(i));
            pathV.push(w);
            nextE.push(0);
        }
        return CF_STAY;
    }

    bool propagate() override {
        return filter() != CF_CONFLICT;
    }
};

//=============================================================================
// NOCPropSCC: the opponent must not reach a strongly connected set it wins
//=============================================================================

class NOCPropSCC : public CyclePropagator {
private:
    Trail&                  t;
    Game&                   g;
    Vec<BoolVar>&           V;
    Vec<Vec<BoolVar>>&      E;
    parity_type             playerSAT;
    parity_type             opp;

    TarjanSCC               tarjan;
    Vec<int8_t>             inR;        // Reachable from init
    Vec<int32_t>            dist;       // Fewest playerSAT choices (0/1 BFS)
    Vec<int32_t>            parentV;    // 0/1 BFS tree from init
    Vec<int32_t>            parentI;    //   edge index
    Vec<int32_t>            tdist;      // pushInternal(): 0/1 BFS in witness
    Vec<int32_t>            fdist;      //   forward distances from entry
    Vec<int32_t>            fwdV, fwdI, bwdV, bwdI;   // Fwd / bwd trees
    int32_t                 entry = -1; // Witness vertex the path enters by

    const Vec<int8_t>*      feasible;        // Preprocessing (nullptr: none)

    // SCC_PROP: while testing an undecided edge, it is usable (extraV/I)
    bool                    prop;
    int32_t                 extraV = -1, extraI = -1;

    Vec<uint32_t>           bwdMark, fwdMark;   // == stamp: Bwd(v) / Fwd
    uint32_t                stamp = 0;
    Vec<uint32_t>           inX;        // inX[v] == mark: v in the witness
    uint32_t                mark = 0;
    Vec<Vec<int32_t>>       work;       // Candidates left to split
    Vec<int32_t>            sccs;       // TarjanSCC::components() output
    Vec<int32_t>            starts;

    static int8_t parityOf(int64_t p) {
        return static_cast<int8_t>(((p % 2) + 2) % 2);
    }

public:
    NOCPropSCC(Trail& t_, Game& g_, Vec<BoolVar>& V_,
        Vec<Vec<BoolVar>>& E_, parity_type playerSAT_,
        const Vec<int8_t>* feasible_ = nullptr, bool prop_ = false)
    : t(t_), g(g_), V(V_), E(E_), playerSAT(playerSAT_),
      opp(opponent(playerSAT_)),
      tarjan(g_), feasible(feasible_), prop(prop_)
    {
        const int32_t n = g.nvertices;
        bwdMark.growTo(n, 0);
        fwdMark.growTo(n, 0);
        inR.growTo(n, 0);
        dist.growTo(n, 0);
        parentV.growTo(n, -1);
        parentI.growTo(n, -1);
        tdist.growTo(n, 0);
        fdist.growTo(n, 0);
        fwdV.growTo(n, -1);
        fwdI.growTo(n, -1);
        bwdV.growTo(n, -1);
        bwdI.growTo(n, -1);
        inX.growTo(n, 0);
    }

    bool propagate() override { return check(); }

private:
    // From or into a vertex decided by the preprocessing
    bool decidedEdge(int32_t v, size_t i) const {
        return feasible && ((*feasible)[v] != -1 || (*feasible)[g.outs[v][i]] != -1);
    }

    // Edge i of v is in the graph: any opponent edge, a TRUE playerSAT edge
    bool usable(int32_t v, size_t i) const {
        if (decidedEdge(v, i)) return false;
        if (v == extraV && static_cast<int32_t>(i) == extraI) return true;
        return g.owners[v] != playerSAT || E[v][i].isTrue();
    }

    // Literals a usable edge adds to a reason: 1 for a TRUE playerSAT edge
    // not fixed at the root
    int32_t cost(int32_t v, size_t i) const {
        if (v == extraV && static_cast<int32_t>(i) == extraI) return 0;
        return g.owners[v] == playerSAT &&
            !t.isRoot(E[v][i].getLit(true)) ? 1 : 0;
    }

    bool check() {
        computeReachable();
        Vec<int32_t> R;
        for (int32_t v = 0; v < g.nvertices; v++) if (inR[v]) R.push(v);
        if (!findWitness(R)) {
            return prop ? forceEdges() : true;
        }
        return conflict();
    }

    // The witness marked in inX is a conflict; inR/dist/parents must be up
    // to date
    bool conflict() {
        auto in = [&](int32_t v) { return inX[v] == mark; };
        Vec<Lit> lits;
        pushPath(lits, in);
        pushInternal(lits, in);
        return t.fail(lits);          // Empty: witness at the root, UNSAT
    }

    // 0/1 BFS from init through usable edges (cost() = 1 for TRUE playerSAT
    // edges): marks R and records, for every v in R, a path with the fewest
    // playerSAT choices
    void computeReachable() {
        for (int32_t v = 0; v < g.nvertices; v++) {
            inR[v] = 0;
            dist[v] = INT32_MAX;
            parentV[v] = -1;
        }
        std::deque<int32_t> dq;
        dist[g.init] = 0;
        dq.push_back(g.init);
        while (!dq.empty()) {
            int32_t v = dq.front();
            dq.pop_front();
            if (inR[v]) continue;       // Settled with a smaller distance
            inR[v] = 1;
            for (size_t i = 0; i < g.outs[v].size(); i++) {
                int32_t w = g.outs[v][i];
                if (inR[w] || !usable(v, i)) continue;
                int32_t c = cost(v, i);
                if (dist[v] + c < dist[w]) {
                    dist[w]    = dist[v] + c;
                    parentV[w] = v;
                    parentI[w] = static_cast<int32_t>(i);
                    if (c == 0) dq.push_front(w); else dq.push_back(w);
                }
            }
        }
    }

    // Witness inside the vertex set start; on success it is marked by
    // inX[v] == mark
    bool findWitness(const Vec<int32_t>& start) {
        auto allowed = [&](int32_t v, uint32_t i) {
            return usable(v, i);
        };

        work.clear();
        work.push();
        for (int32_t v : start) work.last().push(v);

        while (work.size() > 0) {
            Vec<int32_t> C;
            work.last().moveTo(C);
            work.pop();

            tarjan.components(C, allowed, sccs, starts);
            for (size_t j = 0; j + 1 < starts.size(); j++) {
                int32_t first = starts[j], last = starts[j + 1];
                if (!nonTrivial(first, last)) continue;

                int64_t best = g.priors[sccs[first]];
                for (int32_t h = first + 1; h < last; h++) {
                    int64_t p = g.priors[sccs[h]];
                    if (g.isBetter(p, best)) best = p;
                }
                if (parityOf(best) == opp) {
                    newMark();
                    for (int32_t h = first; h < last; h++) {
                        inX[sccs[h]] = mark;
                    }
                    return true;
                }

                // A witness inside it avoids its best (playerSAT) priority
                work.push();
                for (int32_t h = first; h < last; h++) {
                    int32_t v = sccs[h];
                    if (g.priors[v] != best) work.last().push(v);
                }
                if (work.last().size() == 0) work.pop();
            }
        }
        return false;
    }

    // SCC_PROP. No witness exists now (inR/dist/parents are up to date).
    // For every undecided edge e = v -> w of a reachable playerSAT vertex v
    // without a TRUE edge, look for a witness of G + e (any one is new):
    //  - w in R: the witness must contain e (one inside R without e would be
    //    a witness of G), so w must reach v and it lies in the SCC of v in
    //    G + e, Bwd(v) cut Fwd(v or w);
    //  - w not in R: e may also lead to a witness that does not contain it,
    //    so the search covers everything G + e reaches, R union Fwd(w).
    // If one is found, e is forced FALSE; its reason is the conflict reason
    // without e (path to the witness, computed in G + e, + internal edges)
    bool forceEdges() {
        bool ok = true;
        for (int32_t v = 0; v < g.nvertices && ok; v++) {
            if (!inR[v] || g.owners[v] != playerSAT) continue;
            if (feasible && (*feasible)[v] != -1) continue;   // A sink: no edges
            bool frontier = true;
            for (unsigned i = 0; i < E[v].size() && frontier; i++) {
                frontier = !E[v][i].isTrue();
            }
            if (!frontier) continue;

            // Bwd(v) is the same in G and G + e, and forcing an undecided
            // edge FALSE does not change G, so it is computed once per vertex
            uint32_t bstamp = 0;
            for (size_t i = 0; i < g.outs[v].size(); i++) {
                if (E[v][i].isFixed()) continue;
                int32_t w = g.outs[v][i];
                if (V[w].isFalse()) continue;
                if (feasible && (*feasible)[w] != -1) continue;   // On no witness
                if (bstamp == 0) bstamp = markBwd(v);
                bool cycle = w == v || bwdMark[w] == bstamp;
                // e neither closes a cycle nor reaches anything new
                if (inR[w] && !cycle) continue;

                extraV = v; extraI = static_cast<int32_t>(i);
                markFwd(v, w);
                Vec<int32_t> S;
                for (int32_t u = 0; u < g.nvertices; u++) {
                    bool keep = inR[w]
                        ? (bwdMark[u] == bstamp && fwdMark[u] == stamp)
                        : (inR[u] || fwdMark[u] == stamp);
                    if (keep) S.push(u);
                }
                if (findWitness(S)) {
                    auto in = [&](int32_t u) { return inX[u] == mark; };
                    Vec<Lit> lits;
                    lits.push(E[v][i].getLit(false));
                    computeReachable();         // In G + e: path may use e
                    pushPath(lits, in);
                    pushInternal(lits, in);
                    extraV = extraI = -1;
                    computeReachable();         // Back to G
                    if (!t.setFalse(E[v][i].var(), lits)) {
                        ok = false;
                        break;
                    }
                    continue;
                }
                extraV = extraI = -1;
            }
        }
        extraV = extraI = -1;
        return ok;
    }

    uint32_t nextStamp() {
        if (++stamp == 0) {
            for (int32_t u = 0; u < g.nvertices; u++) {
                bwdMark[u] = fwdMark[u] = 0;
            }
            stamp = 1;
        }
        return stamp;
    }

    // bwdMark[u] == (returned stamp): u reaches v through usable edges
    uint32_t markBwd(int32_t v) {
        nextStamp();
        Vec<int32_t> st;
        bwdMark[v] = stamp;
        st.push(v);
        while (st.size() > 0) {
            int32_t x = st.last(); st.pop();
            for (size_t j = 0; j < g.ins[x].size(); j++) {
                int32_t u = g.ins[x][j];
                if (bwdMark[u] == stamp) continue;
                bool edge = false;
                for (size_t i = 0; i < g.outs[u].size() && !edge; i++) {
                    edge = g.outs[u][i] == x && usable(u, i);
                }
                if (!edge) continue;
                bwdMark[u] = stamp;
                st.push(u);
            }
        }
        return stamp;
    }

    // fwdMark[u] == stamp (a new stamp): u is reachable from v or from w
    void markFwd(int32_t v, int32_t w) {
        nextStamp();
        Vec<int32_t> st;
        fwdMark[v] = stamp; st.push(v);
        if (fwdMark[w] != stamp) { fwdMark[w] = stamp; st.push(w); }
        while (st.size() > 0) {
            int32_t x = st.last(); st.pop();
            for (size_t i = 0; i < g.outs[x].size(); i++) {
                int32_t y = g.outs[x][i];
                if (fwdMark[y] == stamp || !usable(x, i)) continue;
                fwdMark[y] = stamp;
                st.push(y);
            }
        }
    }

    void newMark() {
        if (++mark == 0) {     // Wrapped: clear stale marks once
            for (int32_t v = 0; v < g.nvertices; v++) inX[v] = 0;
            mark = 1;
        }
    }

    // The SCC sccs[first..last) has a cycle
    bool nonTrivial(int32_t first, int32_t last) const {
        if (last - first > 1) return true;
        int32_t v = sccs[first];
        for (size_t i = 0; i < g.outs[v].size(); i++) {
            if (g.outs[v][i] == v && usable(v, i)) return true;
        }
        return false;
    }

    // Pushes the TRUE playerSAT edge i of v, unless it is fixed at the root
    void pushEdge(Vec<Lit>& lits, int32_t v, int32_t i) const {
        if (v == extraV && i == extraI) return;     // The deduced literal
        assert(E[v][i].isTrue());
        Lit lit = E[v][i].getLit(false);
        if (!t.isRoot(lit)) lits.push(lit);
    }

    // playerSAT edges of the cheapest path from init into the witness. It
    // enters by the witness vertex with the fewest playerSAT choices (kept
    // in entry for pushInternal)
    template <class In>
    void pushPath(Vec<Lit>& lits, In in) {
        int32_t s = -1;
        for (int32_t v = 0; v < g.nvertices; v++) {
            if (in(v) && inR[v] && (s < 0 || dist[v] < dist[s])) s = v;
        }
        // An earlier witness vertex on the same path
        for (int32_t w = s; w >= 0; w = parentV[w]) {
            if (in(w)) s = w;
        }
        entry = s;
        for (int32_t w = s; parentV[w] >= 0; w = parentV[w]) {
            if (g.owners[parentV[w]] == playerSAT) {
                pushEdge(lits, parentV[w], parentI[w]);
            }
        }
    }

    // A smaller witness inside X: a vertex b with X's best priority (the
    // opponent's), and Y = the cycle entry -> b -> entry along a forward
    // tree from entry and a backward tree to entry (0/1 BFS, preferring
    // opponent edges). Y is strongly connected, Y is a subset of X and holds
    // b, so its best priority is the opponent's: only the TRUE playerSAT
    // edges of those paths go into the reason
    template <class In>
    void pushInternal(Vec<Lit>& lits, In in) {
        std::deque<int32_t> dq;
        Vec<int32_t> X;
        for (int32_t v = 0; v < g.nvertices; v++) if (in(v)) X.push(v);

        // Forward: entry reaches every v
        for (int32_t v : X) { tdist[v] = INT32_MAX; fwdV[v] = -1; }
        tdist[entry] = 0;
        dq.push_back(entry);
        while (!dq.empty()) {
            int32_t v = dq.front(); dq.pop_front();
            for (size_t i = 0; i < g.outs[v].size(); i++) {
                int32_t w = g.outs[v][i];
                if (!in(w) || !usable(v, i)) continue;
                if (w == entry) continue;
                int32_t c = cost(v, i);
                if (tdist[v] + c < tdist[w]) {
                    tdist[w] = tdist[v] + c;
                    fwdV[w]  = v;
                    fwdI[w]  = static_cast<int32_t>(i);
                    if (c == 0) dq.push_front(w); else dq.push_back(w);
                }
            }
        }
        for (int32_t v : X) fdist[v] = tdist[v];
        // Backward: every u reaches entry (u -> v through edge i of u)
        for (int32_t v : X) { tdist[v] = INT32_MAX; bwdV[v] = -1; }
        tdist[entry] = 0;
        dq.push_back(entry);
        while (!dq.empty()) {
            int32_t v = dq.front(); dq.pop_front();
            for (size_t j = 0; j < g.ins[v].size(); j++) {
                int32_t u = g.ins[v][j];
                if (!in(u)) continue;
                for (size_t i = 0; i < g.outs[u].size(); i++) {
                    if (g.outs[u][i] != v || !usable(u, i)) continue;
                    int32_t c = cost(u, i);
                    if (tdist[v] + c < tdist[u]) {
                        tdist[u] = tdist[v] + c;
                        bwdV[u]  = v;
                        bwdI[u]  = static_cast<int32_t>(i);
                        if (c == 0) dq.push_front(u); else dq.push_back(u);
                    }
                }
            }
        }
        // Target: the cheapest vertex with X's best priority
        int64_t best = g.priors[X[0]];
        for (int32_t v : X) {
            if (g.isBetter(g.priors[v], best)) best = g.priors[v];
        }
        int32_t b = -1;
        for (int32_t v : X) {
            if (g.priors[v] == best &&
                (b < 0 || fdist[v] + tdist[v] < fdist[b] + tdist[b])) b = v;
        }
        std::vector<int32_t> targets;
        targets.push_back(b);

        // Y must hold a cycle: if the target is entry, close one through the
        // cheapest usable edge entry -> w (w == entry: a self-loop)
        std::vector<std::pair<int32_t, int32_t>> edges;
        if (b == entry) {
            int32_t bi = -1, bw = -1;
            for (size_t i = 0; i < g.outs[entry].size(); i++) {
                int32_t w = g.outs[entry][i];
                if (!in(w) || !usable(entry, i)) continue;
                if (bi < 0 ||
                    cost(entry, i) + (w == entry ? 0 : tdist[w]) <
                    cost(entry, bi) + (bw == entry ? 0 : tdist[bw]))
                {
                    bi = static_cast<int32_t>(i);
                    bw = w;
                }
            }
            assert(bi >= 0);
            if (g.owners[entry] == playerSAT) edges.push_back({entry, bi});
            // Its backward path closes the cycle
            if (bw != entry) targets.push_back(bw);
        }
        for (int32_t tg : targets) {
            for (int32_t w = tg; fwdV[w] >= 0; w = fwdV[w]) { // entry -> tg
                if (g.owners[fwdV[w]] == playerSAT) {
                    edges.push_back({fwdV[w], fwdI[w]});
                }
            }
            for (int32_t u = tg; u != entry && bwdV[u] >= 0; u = bwdV[u]) {
                if (g.owners[u] == playerSAT) {         // tg -> entry
                    edges.push_back({u, bwdI[u]});
                }
            }
        }
        std::sort(edges.begin(), edges.end());
        edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
        for (auto [v, i] : edges) pushEdge(lits, v, i);
    }
};

//=============================================================================
// NOCReachBrancher: Decision heuristic branching on reached player edges
//=============================================================================
// The first undecided edge, set TRUE, of a TRUE playerSAT vertex without a
// TRUE edge. 0 when there is none: playerSAT's strategy is complete on the
// vertices reached so far, and CaDiCaL decides the rest.

class NOCReachBrancher {
private:
    Game&               g;
    Vec<BoolVar>&       V;
    Vec<Vec<BoolVar>>&  E;
    parity_type         playerSAT;

    // Index of the edge to branch on, or -1
    int firstUndecided(int32_t v) const {
        int first_undef = -1;
        // Empty for solved vertices
        for (uint32_t j = 0; j < E[v].size(); j++) {
            if (E[v][j].isTrue()) return -1;    // v already has an active edge
            if (!E[v][j].isFixed() && first_undef < 0) {
                first_undef = static_cast<int>(j);
            }
        }
        return first_undef;
    }

public:
    NOCReachBrancher(Game& g_, Vec<BoolVar>& V_, Vec<Vec<BoolVar>>& E_,
        parity_type playerSAT_)
    : g(g_), V(V_), E(E_), playerSAT(playerSAT_) {}

    Lit branch() const {
        for (int32_t v = 0; v < g.nvertices; v++) {
            if (g.owners[v] != playerSAT || !V[v].isTrue()) continue;
            int j = firstUndecided(v);
            if (j >= 0) return E[v][j].getLit(true);
        }
        return 0;
    }
};

//=============================================================================
// NOCPropagator: the cycle propagators behind CaDiCaL's IPASIR-UP interface
//=============================================================================
// CaDiCaL connects a single external propagator: this one runs the cycle
// propagators in order, the incomplete memo before the complete one (as
// Chuffed's priorities). A pass stops at the first propagator that deduces
// or fails; its deductions are handed over one per cb_propagate() call and
// the pass is repeated once CaDiCaL has propagated them all, until none
// deduces anything (the fixpoint). Conflicts become external clauses.

class NOCPropagator : public CaDiCaL::ExternalPropagator {
private:
    Trail&                  t;
    Vec<CyclePropagator*>   props;
    NOCReachBrancher*       brancher;   // nullptr: CaDiCaL's decisions

    Lit                     reasonLit = 0;  // Reason being handed over
    uint32_t                reasonPos = 0;
    uint32_t                conflPos  = 0;  // Conflict being handed over

    // false on a conflict
    bool run() {
        for (CyclePropagator* p : props) {
            if (!p->propagate()) return false;
            if (t.queue.size() > 0) return true;
        }
        return true;
    }

public:
    NOCPropagator(Trail& t_, Vec<CyclePropagator*>& props_,
        NOCReachBrancher* brancher_)
    : t(t_), brancher(brancher_)
    {
        props_.moveTo(props);
        // The propagators explain their deductions again when needed
        are_reasons_forgettable = true;
    }

    void notify_assignment(const std::vector<int>& lits) override {
        for (int l : lits) t.assign(l);
    }

    void notify_new_decision_level() override { t.newLevel(); }

    void notify_backtrack(size_t new_level) override {
        t.backtrack(new_level);
    }

    int cb_propagate() override {
        if (t.hasConfl) return 0;
        if (t.qhead == t.queue.size()) {
            t.clearPending();
            if (!t.dirty) return 0;
            t.dirty = false;
            if (!run()) {
                t.clearPending();       // The conflict goes first
                return 0;
            }
            if (t.queue.size() == 0) return 0;      // Fixpoint
            t.dirty = true;     // Run again after these deductions
        }
        return t.queue[t.qhead++];
    }

    int cb_add_reason_clause_lit(int propagated_lit) override {
        if (propagated_lit != reasonLit) {
            reasonLit = propagated_lit;
            reasonPos = 0;
        }
        const Vec<Lit>& r = t.reasons[std::abs(propagated_lit)];
        if (reasonPos < r.size()) return r[reasonPos++];
        reasonLit = 0;
        return 0;
    }

    bool cb_has_external_clause(bool& is_forgettable) override {
        if (!t.hasConfl) return false;
        is_forgettable = true;      // The propagators find it again
        conflPos = 0;
        return true;
    }

    int cb_add_external_clause_lit() override {
        if (conflPos < t.confl.size()) return t.confl[conflPos++];
        t.hasConfl = false;
        t.confl.clear();
        return 0;
    }

    // Every propagator on the complete assignment (already notified: the
    // model only fills what was not): nothing can be deduced, so a
    // propagator either fails or accepts it
    bool cb_check_found_model(const std::vector<int>& model) override {
        for (int l : model) t.assign(l);
        bool ok = true;
        for (CyclePropagator* p : props) {
            if (!(ok = p->propagate())) break;
        }
        t.clearPending();
        return ok;
    }

    int cb_decide() override { return brancher ? brancher->branch() : 0; }
};

//=============================================================================
// NOCModel: Problem formulation for Parity Games under NOC
//=============================================================================

class NOCModel {
private:
    Game&                   g;
    Vec<BoolVar>            V;
    Vec<Vec<BoolVar>>       E;
    parity_type             playerSAT;
    const Vec<int8_t>*      feasible;        // Preprocessing (nullptr: none)
    NOCProp                 nocProp;
    NOCBranch               nocBranch;

    CaDiCaL::Solver         solver;
    Trail*                  trail = nullptr;
    NOCPropagator*          noc   = nullptr;
    int                     nvars = 0;

    bool solved(int32_t v) const { return feasible && (*feasible)[v] != -1; }

    void addClause(const Vec<Lit>& lits) {
        for (Lit l : lits) solver.add(l);
        solver.add(0);
    }

public:
    // With feasible, the vertices won by playerSAT are sinks (no edges, no
    // clauses) and those won by the opponent are forbidden (V[v] false).
    NOCModel(Game& g_, parity_type playerSAT_ = EVEN,
        const Vec<int8_t>* feasible_ = nullptr,
        NOCProp nocProp_ = NOCProp::SCC,
        NOCBranch nocBranch_ = NOCBranch::REACH)
    : g(g_), playerSAT(playerSAT_), feasible(feasible_),
      nocProp(nocProp_), nocBranch(nocBranch_)
    {
        int n = g.nvertices;
        for (int32_t v = 0; v < g.nvertices; v++) {
            if (g.owners[v] == playerSAT && !solved(v)) n += g.outs[v].size();
        }
        trail = new Trail(n);

        V.growTo(g.nvertices);
        E.growTo(g.nvertices);

        for (int32_t v = 0; v < g.nvertices; v++) {
            V[v] = BoolVar(++nvars, trail);
            if (g.owners[v] == playerSAT && !solved(v)) {
                E[v].growTo(g.outs[v].size());
                for (size_t i = 0; i < g.outs[v].size(); i++) {
                    E[v][i] = BoolVar(++nvars, trail);
                }
            }
        }
        setupConstraints();
    }

    void setupConstraints() {
        // Memo is incomplete: it always runs before a complete propagator
        Vec<CyclePropagator*> props;
        bool memo = nocProp == NOCProp::MEMO_SCC ||
                    nocProp == NOCProp::MEMO_SCC_PROP ||
                    nocProp == NOCProp::MEMO_DFS;
        if (memo) {
            props.push(new NOCPropMemo(*trail, g, V, E, playerSAT, feasible));
        }
        if (nocProp == NOCProp::DFS || nocProp == NOCProp::MEMO_DFS) {
            props.push(new NOCPropEager(*trail, g, V, E, playerSAT,
                feasible));
        } else {
            props.push(new NOCPropSCC(*trail, g, V, E, playerSAT, feasible,
                nocProp == NOCProp::SCC_PROP ||
                nocProp == NOCProp::MEMO_SCC_PROP));
        }

        // Decision strategy (DEFAULT keeps CaDiCaL's decisions)
        NOCReachBrancher* brancher = nullptr;
        if (nocBranch == NOCBranch::REACH) {
            brancher = new NOCReachBrancher(g, V, E, playerSAT);
        }

        // Every variable is observed before any clause: units are then
        // notified as they are assigned
        noc = new NOCPropagator(*trail, props, brancher);
        solver.connect_external_propagator(noc);
        for (int x = 1; x <= nvars; x++) solver.add_observed_var(x);

        // Initial vertex must be visited
        fixVertices({g.init}, {});

        for (int32_t v = 0; v < g.nvertices; v++) {
            if (solved(v)) {
                if ((*feasible)[v] != playerSAT) fixVertices({}, {v});
                continue;
            }
            if (g.owners[v] == playerSAT) {
                Vec<Lit> vertex_clause;
                vertex_clause.push(V[v].getLit(false));

                for (size_t i = 0; i < g.outs[v].size(); i++) {
                    vertex_clause.push(E[v][i].getLit(true));

                    int32_t w = g.outs[v][i];

                    Vec<Lit> edge_clause;
                    edge_clause.push(E[v][i].getLit(false));
                    edge_clause.push(V[w].getLit(true));
                    addClause(edge_clause);
                }

                addClause(vertex_clause);
            }
            else if (g.owners[v] == opponent(playerSAT)) {
                Lit v_lit_false = V[v].getLit(false);

                for (size_t i = 0; i < g.outs[v].size(); i++) {
                    int32_t w = g.outs[v][i];

                    Vec<Lit> clause;
                    clause.push(v_lit_false);
                    clause.push(V[w].getLit(true));
                    addClause(clause);
                }
            }
        }
    }

    void fixVertices(std::initializer_list<int32_t> vs,
        std::initializer_list<int32_t> nvs = {})
    {
        for (int32_t v : vs)  solver.clause(V[v].getLit(true));
        for (int32_t v : nvs) solver.clause(V[v].getLit(false));
    }

    // true when playerSAT has a winning strategy from the initial vertex
    bool solve() { return solver.solve() == 10; }

    // After a SAT solve()
    void print(std::ostream& out = std::cout) {
        out << "V=[";
        bool first = true;
        for (uint32_t i = 0; i < V.size(); i++) {
            if (solver.val(V[i].var()) > 0) {
                if (!first) out << ",";
                first = false;
                out << i;
            }
        }
        out << "]" << std::endl;
    }
};

} // namespace CadicalBool
