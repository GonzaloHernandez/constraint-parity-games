#include <algorithm>
#include <cassert>
#include <climits>
#include <cstdint>
#include <deque>
#include <initializer_list>
#include <iostream>
#include <utility>
#include <vector>
//-----------------------------------------------------------------------------
#include "chuffed/core/engine.h"
#include "chuffed/core/propagator.h"
#include "chuffed/branching/branching.h"
#include "chuffed/vars/modelling.h"
//-----------------------------------------------------------------------------
#include "arena/game.h"
#include "utils/tarjan.h"

namespace ChuffedInt {

//=============================================================================
// The model: one integer variable per vertex
//=============================================================================
// V[v] = -1: v is not visited. Otherwise v is visited and
//   playerSAT vertex   V[v] = i in 0..|outs(v)|-1: the edge i is its choice
//   opponent vertex    V[v] = 0
// A vertex solved by the preprocessing has no edges: won by playerSAT it is
// a sink, V[v] in {-1, 0}; won by the opponent it is forbidden, V[v] = -1.
//
// The propagators are those of ChuffedBool (noc_chuffed_bool.cpp) over
// eager-literal integer variables (IntVarEL), whose literals stand for the
// bool model's: the edge E[v][i] is [V[v] = i] and the vertex V[v] is
// [V[v] != -1]. A deduction removes a value (an edge) or fixes V[v] = -1 (a
// vertex), both with a reason.
//
// NOCProp (--noc-prop), over the fixed graph: from init, playerSAT's TRUE
// edges and all the opponent's edges, without FALSE vertices and sinks.
//   SCC           NOCPropSCC: SCCs of the fixed graph reachable from init;
//                 one whose best priority is the opponent's (a witness) is
//                 a conflict. Polynomial; deduces nothing.
//   SCC_PROP      SCC + removing undecided edges closing a witness.
//   DFS           NOCPropEager: DFS over every path of the fixed graph; an
//                 edge (also an undecided one) closing a cycle won by the
//                 opponent is removed. Complete, but the number of paths can
//                 be exponential.
//   MEMO_*        NOCPropMemo (DFS skipping fully explored (BLACK)
//                 vertices, as nocq's --prop-memo, with NOCPropEager's
//                 reasons; polynomial, incomplete)
//                 before SCC, SCC_PROP or DFS, which keep it complete.
// NOCBranch (--brancher):
//   DEFAULT       Chuffed input order over V, smallest value (-1 first).
//   REACH         NOCReachBrancher.

enum class NOCProp   { SCC, SCC_PROP, DFS, MEMO_SCC, MEMO_SCC_PROP, MEMO_DFS };
enum class NOCBranch { DEFAULT, REACH };

// Chuffed runs lower queues first: the incomplete memo before the complete
// propagators
const int PRIO_MEMO     = 4;
const int PRIO_COMPLETE = 5;

// Conflict whose reason is lits (all FALSE); none at all: a root conflict
inline bool fail(vec<Lit>& lits) {
    if (lits.size() == 0) {
        lits.push(lit_False);
        lits.push(lit_False);
    }
    sat.confl = Reason_new(lits);
    return false;
}

//=============================================================================
// IntView: the vertices and edges of the game read through V
//=============================================================================

class IntView {
public:
    Game&               g;
    vec<IntVar*>&       V;

    IntView(Game& g_, vec<IntVar*>& V_) : g(g_), V(V_) {}

    // v is not visited / is visited
    bool vertexFalse(int32_t v) const { return V[v]->getMax() < 0; }
    bool visited(int32_t v) const { return V[v]->getMin() >= 0; }

    // Edge i of the playerSAT vertex v
    bool edgeTrue(int32_t v, int64_t i) const {
        return V[v]->isFixed() && V[v]->getVal() == i;
    }
    bool edgeFalse(int32_t v, int64_t i) const { return !V[v]->indomain(i); }
    bool edgeUndecided(int32_t v, int64_t i) const {
        return !V[v]->isFixed() && V[v]->indomain(i);
    }

    // [V[v] != i]: FALSE while the edge i of v is TRUE, and the literal that
    // removes it
    Lit edgeLit(int32_t v, int64_t i) const {
        return V[v]->getLit(i, LR_NE);
    }
    // [V[v] = -1]: FALSE while v is visited, and the literal that forbids it
    // (the one setVal(-1) enqueues, so it heads its reason)
    Lit visitLit(int32_t v) const { return V[v]->getLit(-1, LR_EQ); }

    // Removes the edge i of v with the reason lits (lits[0] is edgeLit(v,
    // i), the rest are FALSE); false on a conflict
    bool removeEdge(int32_t v, int64_t i, vec<Lit>& lits) {
        if (!V[v]->indomain(i)) return true;
        return V[v]->remVal(i, Reason_new(lits));
    }

    // Forbids v (V[v] = -1) with the reason lits (lits[0] is visitLit(v));
    // false on a conflict
    bool forbidVertex(int32_t v, vec<Lit>& lits) {
        if (V[v]->getMax() < 0) return true;
        return V[v]->setVal(-1, Reason_new(lits));
    }
};

//=============================================================================
// NOCPropEager: External LCG Propagator avoiding opponent cycles
//=============================================================================
// filter() on every call: a DFS over every path of the fixed graph from
// init. It deduces on every call, so the complete assignment needs no final
// check.

class NOCPropEager : public Propagator {
private:
    Game&                   g;
    IntView&                s;          // V as vertices and edges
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
    NOCPropEager(Game& g_, IntView& s_,
        parity_type playerSAT_, const Vec<int8_t>* feasible_ = nullptr)
    : g(g_), s(s_), playerSAT(playerSAT_), feasible(feasible_)
    {
        priority = PRIO_COMPLETE;
        posInPath.growTo(g.nvertices, -1);

        for (int32_t v = 0; v < g.nvertices; v++) {
            s.V[v]->attach(this, v, EVENT_F);
        }
    }

    // Reason literal of the edge i of v: the TRUE edge for playerSAT, the
    // visited vertex otherwise
    Lit edgeLit(int32_t v, int32_t i) const {
        return g.owners[v] == playerSAT
            ? s.edgeLit(v, i)
            : s.visitLit(v);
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

        vec<Lit> lits;
        lits.push(edgeLit(v, i));
        for (size_t k = 0; k + 1 < pathV.size(); k++) {
            lits.push(edgeLit(pathV[k], pathE[k]));
        }

        bool ok = g.owners[v] == playerSAT
            ? s.removeEdge(v, i, lits)
            : s.forbidVertex(v, lits);
        return ok ? CF_STAY : CF_CONFLICT;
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
            if (s.vertexFalse(w)) continue;
            if (g.owners[v] == playerSAT && s.edgeFalse(v, i)) continue;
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
            if (g.owners[v] == playerSAT && !s.edgeTrue(v, i)) continue;
            // An opponent vertex enters the reasons by its visitLit, so it
            // is followed once visited. Only a removal in this pass, which
            // fixes V[v] to another edge before the clauses propagate, can
            // leave one unvisited
            if (g.owners[w] != playerSAT && !s.visited(w)) continue;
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

    void wakeup(int, int) override { pushInQueue(); }

    void clearPropState() override { in_queue = false; }
};

//=============================================================================
// NOCPropMemo: NOCPropEager with WHITE/GRAY/BLACK colours
//=============================================================================

class NOCPropMemo : public Propagator {
private:
    Game&                   g;
    IntView&                s;          // V as vertices and edges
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
    NOCPropMemo(Game& g_, IntView& s_,
        parity_type playerSAT_, const Vec<int8_t>* feasible_ = nullptr)
    : g(g_), s(s_), playerSAT(playerSAT_), feasible(feasible_)
    {
        priority = PRIO_MEMO;
        colour.growTo(g.nvertices, WHITE);
        posInPath.growTo(g.nvertices, -1);

        for (int32_t v = 0; v < g.nvertices; v++) {
            s.V[v]->attach(this, v, EVENT_F);
        }
    }

    // Reason literal of the edge i of v: the TRUE edge for playerSAT, the
    // visited vertex otherwise
    Lit edgeLit(int32_t v, int32_t i) const {
        return g.owners[v] == playerSAT
            ? s.edgeLit(v, i)
            : s.visitLit(v);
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

        vec<Lit> lits;
        lits.push(edgeLit(v, i));
        for (size_t k = 0; k + 1 < pathV.size(); k++) {
            lits.push(edgeLit(pathV[k], pathE[k]));
        }

        bool ok = g.owners[v] == playerSAT
            ? s.removeEdge(v, i, lits)
            : s.forbidVertex(v, lits);
        return ok ? CF_STAY : CF_CONFLICT;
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
            if (s.vertexFalse(w)) continue;
            if (g.owners[v] == playerSAT && s.edgeFalse(v, i)) continue;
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
            if (g.owners[v] == playerSAT && !s.edgeTrue(v, i)) continue;
            // An opponent vertex enters the reasons by its visitLit, so it
            // is followed once visited. Only a removal in this pass, which
            // fixes V[v] to another edge before the clauses propagate, can
            // leave one unvisited
            if (g.owners[w] != playerSAT && !s.visited(w)) continue;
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

    void wakeup(int, int) override { pushInQueue(); }

    void clearPropState() override { in_queue = false; }
};

//=============================================================================
// NOCPropSCC: the opponent must not reach a strongly connected set it wins
//=============================================================================

class NOCPropSCC : public Propagator {
private:
    Game&                   g;
    IntView&                s;          // V as vertices and edges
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
    NOCPropSCC(Game& g_, IntView& s_,
        parity_type playerSAT_, const Vec<int8_t>* feasible_ = nullptr,
        bool prop_ = false)
    : g(g_), s(s_), playerSAT(playerSAT_), opp(opponent(playerSAT_)),
      tarjan(g_), feasible(feasible_), prop(prop_)
    {
        priority = PRIO_COMPLETE;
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

        // A witness can only appear when a playerSAT edge becomes TRUE (a
        // variable is fixed). Every fixing wakes the propagator, so the
        // complete assignment needs no final check.
        for (int32_t v = 0; v < n; v++) {
            s.V[v]->attach(this, v, EVENT_F);
        }
    }

    bool propagate() override { return check(); }

    void wakeup(int, int) override { pushInQueue(); }

    void clearPropState() override { in_queue = false; }

private:
    // From or into a vertex decided by the preprocessing
    bool decidedEdge(int32_t v, size_t i) const {
        return feasible && ((*feasible)[v] != -1 || (*feasible)[g.outs[v][i]] != -1);
    }

    // Edge i of v is in the graph: any opponent edge, a TRUE playerSAT edge
    bool usable(int32_t v, size_t i) const {
        if (decidedEdge(v, i)) return false;
        if (v == extraV && static_cast<int32_t>(i) == extraI) return true;
        return g.owners[v] != playerSAT || s.edgeTrue(v, i);
    }

    // Literals a usable edge adds to a reason: 1 for a TRUE playerSAT edge
    // not fixed at the root
    int32_t cost(int32_t v, size_t i) const {
        if (v == extraV && static_cast<int32_t>(i) == extraI) return 0;
        return g.owners[v] == playerSAT &&
            !sat.isRootLevel(var(s.edgeLit(v, i))) ? 1 : 0;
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
        vec<Lit> lits;
        pushPath(lits, in);
        pushInternal(lits, in);
        return fail(lits);          // Empty: witness at the root, UNSAT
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
    // If one is found, e is removed; its reason is the conflict reason
    // without e (path to the witness, computed in G + e, + internal edges)
    bool forceEdges() {
        bool ok = true;
        for (int32_t v = 0; v < g.nvertices && ok; v++) {
            if (!inR[v] || g.owners[v] != playerSAT) continue;
            if (feasible && (*feasible)[v] != -1) continue;   // A sink: no edges
            if (s.V[v]->isFixed()) continue;    // A TRUE edge, or none left

            // Bwd(v) is the same in G and G + e, and removing an undecided
            // edge does not shrink G, so it is computed once per vertex. A
            // removal may fix V[v] to another edge, which only adds edges to
            // G; reasons are always built from the current G.
            uint32_t bstamp = 0;
            for (size_t i = 0; i < g.outs[v].size(); i++) {
                if (!s.edgeUndecided(v, i)) continue;
                int32_t w = g.outs[v][i];
                if (s.vertexFalse(w)) continue;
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
                    vec<Lit> lits;
                    lits.push(s.edgeLit(v, i));
                    computeReachable();         // In G + e: path may use e
                    pushPath(lits, in);
                    pushInternal(lits, in);
                    extraV = extraI = -1;
                    computeReachable();         // Back to G
                    if (!s.removeEdge(v, i, lits)) {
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
    void pushEdge(vec<Lit>& lits, int32_t v, int32_t i) const {
        if (v == extraV && i == extraI) return;     // The deduced literal
        assert(s.edgeTrue(v, i));
        Lit lit = s.edgeLit(v, i);
        if (!sat.isRootLevel(var(lit))) lits.push(lit);
    }

    // playerSAT edges of the cheapest path from init into the witness. It
    // enters by the witness vertex with the fewest playerSAT choices (kept
    // in entry for pushInternal)
    template <class In>
    void pushPath(vec<Lit>& lits, In in) {
        int32_t e = -1;
        for (int32_t v = 0; v < g.nvertices; v++) {
            if (in(v) && inR[v] && (e < 0 || dist[v] < dist[e])) e = v;
        }
        // An earlier witness vertex on the same path
        for (int32_t w = e; w >= 0; w = parentV[w]) {
            if (in(w)) e = w;
        }
        entry = e;
        for (int32_t w = e; parentV[w] >= 0; w = parentV[w]) {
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
    void pushInternal(vec<Lit>& lits, In in) {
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
        for (int32_t t : targets) {
            for (int32_t w = t; fwdV[w] >= 0; w = fwdV[w]) {  // entry -> t
                if (g.owners[fwdV[w]] == playerSAT) {
                    edges.push_back({fwdV[w], fwdI[w]});
                }
            }
            for (int32_t u = t; u != entry && bwdV[u] >= 0; u = bwdV[u]) {
                if (g.owners[u] == playerSAT) {         // t -> entry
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
// [V[v] = min], the first remaining edge, of a visited playerSAT vertex
// without a TRUE edge. finished() when there is none: playerSAT's strategy
// is complete on the vertices reached so far.

class NOCReachBrancher : public Branching {
private:
    Game&               g;
    vec<IntVar*>&       V;
    parity_type         playerSAT;

    // A visited playerSAT vertex without a TRUE edge, or -1
    int32_t frontier() const {
        for (int32_t v = 0; v < g.nvertices; v++) {
            if (g.owners[v] != playerSAT) continue;
            if (!V[v]->isFixed() && V[v]->getMin() >= 0) return v;
        }
        return -1;
    }

public:
    NOCReachBrancher(Game& g_, vec<IntVar*>& V_, parity_type playerSAT_)
    : g(g_), V(V_), playerSAT(playerSAT_) {}

    bool finished() override { return frontier() < 0; }

    double getScore(VarBranch) override { return 0; }

    DecInfo* branch() override {
        int32_t v = frontier();
        if (v < 0) return nullptr;
        return new DecInfo(nullptr,
            toInt(V[v]->getLit(V[v]->getMin(), LR_EQ)));
    }
};

//=============================================================================
// NOCModel: Problem formulation for Parity Games under NOC
//=============================================================================

class NOCModel : public Problem {
private:
    Game&                   g;
    vec<IntVar*>            V;
    parity_type             playerSAT;
    const Vec<int8_t>*      feasible;        // Preprocessing (nullptr: none)
    NOCProp                 nocProp;
    NOCBranch               nocBranch;
    IntView*                view = nullptr;

    bool solved(int32_t v) const { return feasible && (*feasible)[v] != -1; }

    void addClause(std::initializer_list<Lit> ls) {
        vec<Lit> clause;
        for (Lit l : ls) clause.push(l);
        sat.addClause(clause);
    }

public:
    NOCModel(Game& g_, parity_type playerSAT_ = EVEN,
        const Vec<int8_t>* feasible_ = nullptr,
        NOCProp nocProp_ = NOCProp::SCC,
        NOCBranch nocBranch_ = NOCBranch::REACH)
    : g(g_), playerSAT(playerSAT_), feasible(feasible_),
      nocProp(nocProp_), nocBranch(nocBranch_)
    {
        V.growTo(g.nvertices);
        for (int32_t v = 0; v < g.nvertices; v++) {
            int max = 0;                // Opponent vertex, or a sink
            if (solved(v)) {
                if ((*feasible)[v] != playerSAT) max = -1;
            } else if (g.owners[v] == playerSAT) {
                max = static_cast<int>(g.outs[v].size()) - 1;
            }
            createVar(V[v], -1, max, true);     // Eager literals
        }
        view = new IntView(g, V);
        setupConstraints();
    }

    void setupConstraints() {
        // Initial vertex must be visited
        addClause({V[g.init]->getLit(0, LR_GE)});

        // The chosen edge of a playerSAT vertex, and every edge of a visited
        // opponent vertex, lead to visited vertices
        for (int32_t v = 0; v < g.nvertices; v++) {
            if (solved(v)) continue;
            for (size_t i = 0; i < g.outs[v].size(); i++) {
                int32_t w = g.outs[v][i];
                Lit notSel = g.owners[v] == playerSAT
                    ? V[v]->getLit(static_cast<int64_t>(i), LR_NE)
                    : V[v]->getLit(-1, LR_EQ);
                addClause({notSel, V[w]->getLit(0, LR_GE)});
            }
        }

        // Memo is incomplete: it always runs before a complete propagator
        bool memo = nocProp == NOCProp::MEMO_SCC ||
                    nocProp == NOCProp::MEMO_SCC_PROP ||
                    nocProp == NOCProp::MEMO_DFS;
        if (memo) {
            new NOCPropMemo(g, *view, playerSAT, feasible);
        }
        if (nocProp == NOCProp::DFS || nocProp == NOCProp::MEMO_DFS) {
            new NOCPropEager(g, *view, playerSAT, feasible);
        } else {
            new NOCPropSCC(g, *view, playerSAT, feasible,
                nocProp == NOCProp::SCC_PROP ||
                nocProp == NOCProp::MEMO_SCC_PROP);
        }

        // Decision strategy: V in input order, smallest value first
        vec<Branching*> vars;
        for (int32_t v = 0; v < g.nvertices; v++) vars.push(V[v]);
        if (nocBranch == NOCBranch::REACH) {
            engine.branching->add(new NOCReachBrancher(g, V, playerSAT));
        } else {
            branch(vars, VAR_INORDER, VAL_MIN);
        }
        output_vars(V);
    }

    // The visited vertices
    void print(std::ostream& out) override {
        out << "V=[";
        bool first = true;
        for (int32_t v = 0; v < g.nvertices; v++) {
            if (V[v]->getMin() < 0) continue;
            if (!first) out << ",";
            first = false;
            out << v;
        }
        out << "]" << std::endl;
    }
};

} // namespace ChuffedInt
