#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>
//-----------------------------------------------------------------------------
#include <gecode/int.hh>
#include <gecode/minimodel.hh>
#include <gecode/search.hh>
//-----------------------------------------------------------------------------
#include "arena/game.h"
#include "utils/tarjan.h"

namespace GecodeInt {

//=============================================================================
// The model: one integer variable per vertex
//=============================================================================
// V[v] = -1: v is not visited. Otherwise v is visited and
//   playerSAT vertex   V[v] = i in 0..|outs(v)|-1: the edge i is its choice
//   opponent vertex    V[v] = 0
// so the edge i of a playerSAT vertex v is TRUE when V[v] is assigned i and
// FALSE when i is no longer in its domain. A vertex solved by the
// preprocessing has no edges: won by playerSAT it is a sink, V[v] in
// {-1, 0}; won by the opponent it is forbidden, V[v] = -1.
//
// The cycle propagators are those of ORToolsInt (noc_ortools_int.cpp): Gecode
// does not learn either, so they build no reasons; a deduction removes a
// value, a conflict fails. They run inside one Gecode propagator
// (NOCPropagator) and keep their scratch state outside the spaces (search is
// sequential), so cloning a space copies none of it.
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
//                 vertices; polynomial, incomplete)
//                 before SCC, SCC_PROP or DFS, which keep it complete.
// NOCBranch (--brancher):
//   DEFAULT       First unassigned variable, smallest value (-1 first).
//   REACH         NOCReachBrancher.

enum class NOCProp   { SCC, SCC_PROP, DFS, MEMO_SCC, MEMO_SCC_PROP, MEMO_DFS };
enum class NOCBranch { DEFAULT, REACH };

using GView = Gecode::Int::IntView;

//=============================================================================
// DomainView: the vertices and edges of the game read through V
//=============================================================================
// Bound by NOCPropagator to the space it propagates before every run.

class DomainView {
private:
    Gecode::Space*              home = nullptr;
    Gecode::ViewArray<GView>*   V    = nullptr;

public:
    Game&                       g;
    parity_type                 playerSAT;

    DomainView(Game& g_, parity_type playerSAT_)
    : g(g_), playerSAT(playerSAT_) {}

    void bind(Gecode::Space& home_, Gecode::ViewArray<GView>& V_) {
        home = &home_;
        V    = &V_;
    }

    bool assigned(int32_t v) const { return (*V)[v].assigned(); }

    // v is not visited
    bool vertexFalse(int32_t v) const { return (*V)[v].max() < 0; }

    // Edge i of the playerSAT vertex v
    bool edgeTrue(int32_t v, int64_t i) const {
        return (*V)[v].assigned() && (*V)[v].val() == i;
    }
    bool edgeFalse(int32_t v, int64_t i) const {
        return !(*V)[v].in(static_cast<int>(i));
    }
    bool edgeUndecided(int32_t v, int64_t i) const {
        return !(*V)[v].assigned() && (*V)[v].in(static_cast<int>(i));
    }

    // Removes the edge i of the playerSAT vertex v; false on a conflict
    bool removeEdge(int32_t v, int64_t i) {
        if (edgeFalse(v, i)) return true;
        return !Gecode::me_failed((*V)[v].nq(*home, static_cast<int>(i)));
    }

    // v is not visited; false on a conflict (v is visited)
    bool forbidVertex(int32_t v) {
        if (vertexFalse(v)) return true;
        return !Gecode::me_failed((*V)[v].eq(*home, -1));
    }
};

//=============================================================================
// CyclePropagator: a propagator run by NOCPropagator
//=============================================================================

class CyclePropagator {
public:
    virtual ~CyclePropagator() {}
    virtual bool propagate() = 0;       // false on a conflict
};

//=============================================================================
// NOCPropEager: propagator avoiding opponent cycles
//=============================================================================
// filter() on every call: a DFS over every path of the fixed graph from
// init.

class NOCPropEager : public CyclePropagator {
private:
    DomainView&                s;
    Game&                   g;
    parity_type             playerSAT;
    const Vec<int8_t>*      feasible;        // Preprocessing (nullptr: none)

    // filter(): DFS path from init
    Vec<int32_t>            posInPath;  // Position of a vertex in the path
    Vec<int32_t>            pathV;
    Vec<uint32_t>           nextE;

    const int   CF_STAY     = 1;
    const int   CF_CONFLICT = 2;

    static int8_t parityOf(int64_t p) {
        return static_cast<int8_t>(((p % 2) + 2) % 2);
    }

public:
    NOCPropEager(DomainView& s_, const Vec<int8_t>* feasible_ = nullptr)
    : s(s_), g(s_.g), playerSAT(s_.playerSAT), feasible(feasible_)
    {
        posInPath.growTo(g.nvertices, -1);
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
    // cycle won by the opponent: the edge for playerSAT, v otherwise
    int closeCycle(int32_t v, int32_t i, int32_t w) {
        if (satisfiedConditions(posInPath[w])) return CF_STAY;
        bool ok = g.owners[v] == playerSAT
            ? s.removeEdge(v, i)
            : s.forbidVertex(v);
        return ok ? CF_STAY : CF_CONFLICT;
    }

    // DFS from init along fixed edges, with an explicit stack: paths can be
    // as long as the game, too deep for recursion. nextE[k] is the next
    // edge of pathV[k] to try.
    int filter() {
        pathV.clear();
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
            posInPath[w] = static_cast<int32_t>(pathV.size());
            pathV.push(w);
            nextE.push(0);
        }
        return CF_STAY;
    }

    bool propagate() override { return filter() != CF_CONFLICT; }
};

//=============================================================================
// NOCPropMemo: NOCPropEager with WHITE/GRAY/BLACK colours
//=============================================================================

class NOCPropMemo : public CyclePropagator {
private:
    DomainView&                s;
    Game&                   g;
    parity_type             playerSAT;
    const Vec<int8_t>*      feasible;        // Preprocessing (nullptr: none)

    enum DFSColor : int8_t { WHITE = 0, GRAY = 1, BLACK = 2 };

    // filter(): DFS path from init
    Vec<int8_t>             colour;     // DFSColor of each vertex
    Vec<int32_t>            posInPath;  // Position of a GRAY vertex
    Vec<int32_t>            pathV;
    Vec<uint32_t>           nextE;

    const int   CF_STAY     = 1;
    const int   CF_CONFLICT = 2;

    static int8_t parityOf(int64_t p) {
        return static_cast<int8_t>(((p % 2) + 2) % 2);
    }

public:
    NOCPropMemo(DomainView& s_, const Vec<int8_t>* feasible_ = nullptr)
    : s(s_), g(s_.g), playerSAT(s_.playerSAT), feasible(feasible_)
    {
        colour.growTo(g.nvertices, WHITE);
        posInPath.growTo(g.nvertices, -1);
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
    // opponent, as in NOCPropEager
    int closeCycle(int32_t v, int32_t i, int32_t w) {
        if (satisfiedConditions(posInPath[w])) return CF_STAY;
        bool ok = g.owners[v] == playerSAT
            ? s.removeEdge(v, i)
            : s.forbidVertex(v);
        return ok ? CF_STAY : CF_CONFLICT;
    }

    // NOCPropEager's explicit-stack DFS, skipping BLACK vertices. A vertex
    // is GRAY while on the path and BLACK once all its edges are explored.
    int filter() {
        for (int32_t u = 0; u < g.nvertices; u++) colour[u] = WHITE;
        pathV.clear();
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
            colour[w]    = GRAY;
            posInPath[w] = static_cast<int32_t>(pathV.size());
            pathV.push(w);
            nextE.push(0);
        }
        return CF_STAY;
    }

    bool propagate() override { return filter() != CF_CONFLICT; }
};

//=============================================================================
// NOCPropSCC: the opponent must not reach a strongly connected set it wins
//=============================================================================

class NOCPropSCC : public CyclePropagator {
private:
    DomainView&                s;
    Game&                   g;
    parity_type             playerSAT;
    parity_type             opp;

    TarjanSCC               tarjan;
    Vec<int8_t>             inR;        // Reachable from init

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
    NOCPropSCC(DomainView& s_, const Vec<int8_t>* feasible_ = nullptr,
        bool prop_ = false)
    : s(s_), g(s_.g), playerSAT(s_.playerSAT), opp(opponent(s_.playerSAT)),
      tarjan(s_.g), feasible(feasible_), prop(prop_)
    {
        const int32_t n = g.nvertices;
        bwdMark.growTo(n, 0);
        fwdMark.growTo(n, 0);
        inR.growTo(n, 0);
        inX.growTo(n, 0);
    }

    bool propagate() override {
        computeReachable();
        Vec<int32_t> R;
        for (int32_t v = 0; v < g.nvertices; v++) if (inR[v]) R.push(v);
        if (findWitness(R)) return false;
        return prop ? forceEdges() : true;
    }

private:
    // From or into a vertex decided by the preprocessing
    bool decidedEdge(int32_t v, size_t i) const {
        return feasible && ((*feasible)[v] != -1 || (*feasible)[g.outs[v][i]] != -1);
    }

    // Edge i of v is in the graph: any opponent edge, a TRUE playerSAT edge
    bool usable(int32_t v, size_t i) const {
        if (decidedEdge(v, i)) return false;
        if (v == extraV && static_cast<int32_t>(i) == extraI) return true;
        return g.owners[v] != playerSAT ||
            s.edgeTrue(v, static_cast<int64_t>(i));
    }

    // inR: the vertices reachable from init through usable edges
    void computeReachable() {
        for (int32_t v = 0; v < g.nvertices; v++) inR[v] = 0;
        Vec<int32_t> st;
        inR[g.init] = 1;
        st.push(g.init);
        while (st.size() > 0) {
            int32_t v = st.last(); st.pop();
            for (size_t i = 0; i < g.outs[v].size(); i++) {
                int32_t w = g.outs[v][i];
                if (inR[w] || !usable(v, i)) continue;
                inR[w] = 1;
                st.push(w);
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

    // SCC_PROP. No witness exists now (inR is up to date). For every
    // undecided edge e = v -> w of a reachable playerSAT vertex v without a
    // TRUE edge, look for a witness of G + e (any one is new):
    //  - w in R: the witness must contain e (one inside R without e would be
    //    a witness of G), so w must reach v and it lies in the SCC of v in
    //    G + e, Bwd(v) cut Fwd(v or w);
    //  - w not in R: e may also lead to a witness that does not contain it,
    //    so the search covers everything G + e reaches, R union Fwd(w).
    // If one is found, e is removed. Removing a value may bind V[v] to
    // another edge, which only adds edges to G: a witness of the stale G + e
    // is still one of the current G + e.
    bool forceEdges() {
        for (int32_t v = 0; v < g.nvertices; v++) {
            if (!inR[v] || g.owners[v] != playerSAT) continue;
            if (feasible && (*feasible)[v] != -1) continue;   // A sink: no edges
            if (s.assigned(v)) continue;      // A TRUE edge, or none left

            // Bwd(v) is the same in G and G + e, and removing an undecided
            // edge does not change G, so it is computed once per vertex
            uint32_t bstamp = 0;
            for (size_t i = 0; i < g.outs[v].size(); i++) {
                int64_t ii = static_cast<int64_t>(i);
                if (!s.edgeUndecided(v, ii)) continue;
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
                bool witness = findWitness(S);
                extraV = extraI = -1;
                if (witness && !s.removeEdge(v, ii)) return false;
            }
        }
        return true;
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
};

//=============================================================================
// Shared: what the spaces share, outside them
//=============================================================================

struct Shared {
    DomainView                  view;
    Vec<CyclePropagator*>       props;      // In order: memo first

    Shared(Game& g, parity_type playerSAT) : view(g, playerSAT) {}
};

//=============================================================================
// NOCPropagator: the cycle propagators as one Gecode propagator
//=============================================================================
// Runs when a variable is assigned, the only change that adds a fixed edge
// or a visited opponent vertex; its high cost lets the visit constraints
// reach their fixpoint first. The propagators run in order, the incomplete
// memo before the complete one; a complete assignment runs it too, so it
// needs no final check. ES_NOFIX: its own removals reschedule it.

class NOCPropagator : public Gecode::Propagator {
private:
    Gecode::ViewArray<GView>    V;
    Shared*                     sh;

public:
    NOCPropagator(Gecode::Home home, Gecode::ViewArray<GView>& V_,
        Shared* sh_)
    : Gecode::Propagator(home), V(V_), sh(sh_)
    {
        V.subscribe(home, *this, Gecode::Int::PC_INT_VAL);
    }

    NOCPropagator(Gecode::Space& home, NOCPropagator& p)
    : Gecode::Propagator(home, p), sh(p.sh)
    {
        V.update(home, p.V);
    }

    static Gecode::ExecStatus post(Gecode::Home home,
        Gecode::ViewArray<GView>& V, Shared* sh)
    {
        (void) new (home) NOCPropagator(home, V, sh);
        return Gecode::ES_OK;
    }

    Gecode::Propagator* copy(Gecode::Space& home) override {
        return new (home) NOCPropagator(home, *this);
    }

    Gecode::PropCost cost(const Gecode::Space&,
        const Gecode::ModEventDelta&) const override
    {
        return Gecode::PropCost::linear(Gecode::PropCost::HI, V.size());
    }

    void reschedule(Gecode::Space& home) override {
        V.reschedule(home, *this, Gecode::Int::PC_INT_VAL);
    }

    size_t dispose(Gecode::Space& home) override {
        V.cancel(home, *this, Gecode::Int::PC_INT_VAL);
        (void) Gecode::Propagator::dispose(home);
        return sizeof(*this);
    }

    Gecode::ExecStatus propagate(Gecode::Space& home,
        const Gecode::ModEventDelta&) override
    {
        sh->view.bind(home, V);
        for (CyclePropagator* p : sh->props) {
            if (!p->propagate()) return Gecode::ES_FAILED;
        }
        return Gecode::ES_NOFIX;
    }
};

//=============================================================================
// NOCReachBrancher: Decision heuristic branching on reached player edges
//=============================================================================
// V[v] = min, the first remaining edge, of a visited playerSAT vertex
// without a TRUE edge (else V[v] != min). Done when there is none:
// playerSAT's strategy is complete on the vertices reached so far, and the
// unassigned rest can be left unvisited, so the space is a solution. Gecode's
// filtered view brancher cannot do it: it skips for good the vertices
// filtered out, and an unvisited vertex can become visited later.

class NOCReachBrancher : public Gecode::Brancher {
private:
    Gecode::ViewArray<GView>    V;
    Game&                       g;
    parity_type                 playerSAT;

    class PosVal : public Gecode::Choice {
    public:
        int pos, val;
        PosVal(const Gecode::Brancher& b, int pos_, int val_)
        : Gecode::Choice(b, 2), pos(pos_), val(val_) {}
        void archive(Gecode::Archive& e) const override {
            Gecode::Choice::archive(e);
            e << pos << val;
        }
    };

    // A visited playerSAT vertex without a TRUE edge, or -1
    int frontier() const {
        for (int32_t v = 0; v < g.nvertices; v++) {
            if (g.owners[v] != playerSAT) continue;
            if (!V[v].assigned() && V[v].min() >= 0) return v;
        }
        return -1;
    }

public:
    NOCReachBrancher(Gecode::Home home, Gecode::ViewArray<GView>& V_,
        Game& g_, parity_type playerSAT_)
    : Gecode::Brancher(home), V(V_), g(g_), playerSAT(playerSAT_) {}

    NOCReachBrancher(Gecode::Space& home, NOCReachBrancher& b)
    : Gecode::Brancher(home, b), g(b.g), playerSAT(b.playerSAT)
    {
        V.update(home, b.V);
    }

    static void post(Gecode::Home home, Gecode::ViewArray<GView>& V, Game& g,
        parity_type playerSAT)
    {
        (void) new (home) NOCReachBrancher(home, V, g, playerSAT);
    }

    Gecode::Brancher* copy(Gecode::Space& home) override {
        return new (home) NOCReachBrancher(home, *this);
    }

    bool status(const Gecode::Space&) const override {
        return frontier() >= 0;
    }

    const Gecode::Choice* choice(Gecode::Space&) override {
        int v = frontier();
        return new PosVal(*this, v, V[v].min());
    }

    const Gecode::Choice* choice(const Gecode::Space&,
        Gecode::Archive& e) override
    {
        int pos, val;
        e >> pos >> val;
        return new PosVal(*this, pos, val);
    }

    Gecode::ExecStatus commit(Gecode::Space& home, const Gecode::Choice& c,
        unsigned int a) override
    {
        const PosVal& pv = static_cast<const PosVal&>(c);
        Gecode::ModEvent me = a == 0
            ? V[pv.pos].eq(home, pv.val)
            : V[pv.pos].nq(home, pv.val);
        return Gecode::me_failed(me) ? Gecode::ES_FAILED : Gecode::ES_OK;
    }

    void print(const Gecode::Space&, const Gecode::Choice& c, unsigned int a,
        std::ostream& out) const override
    {
        const PosVal& pv = static_cast<const PosVal&>(c);
        out << "V[" << pv.pos << "] " << (a == 0 ? "=" : "!=") << " "
            << pv.val;
    }

    size_t dispose(Gecode::Space& home) override {
        (void) Gecode::Brancher::dispose(home);
        return sizeof(*this);
    }
};

//=============================================================================
// NOCModel: Problem formulation for Parity Games under NOC
//=============================================================================

class NOCModel : public Gecode::Space {
private:
    Game&                       g;
    parity_type                 playerSAT;
    const Vec<int8_t>*          feasible;        // Preprocessing (nullptr: none)
    Gecode::IntVarArray         V;
    Shared*                     sh;     // Shared by the clones, leaked
    std::vector<int>            solution;   // Min of each V after solve()

    bool solved(int32_t v) const { return feasible && (*feasible)[v] != -1; }

public:
    NOCModel(Game& g_, parity_type playerSAT_ = EVEN,
        const Vec<int8_t>* feasible_ = nullptr,
        NOCProp nocProp = NOCProp::SCC,
        NOCBranch nocBranch = NOCBranch::REACH)
    : g(g_), playerSAT(playerSAT_), feasible(feasible_),
      V(*this, g_.nvertices), sh(new Shared(g_, playerSAT_))
    {
        for (int32_t v = 0; v < g.nvertices; v++) {
            int max = 0;                // Opponent vertex, or a sink
            if (solved(v)) {
                if ((*feasible)[v] != playerSAT) max = -1;
            } else if (g.owners[v] == playerSAT) {
                max = static_cast<int>(g.outs[v].size()) - 1;
            }
            V[v] = Gecode::IntVar(*this, -1, max);
        }
        setupConstraints(nocProp, nocBranch);
    }

    NOCModel(NOCModel& m)
    : Gecode::Space(m), g(m.g), playerSAT(m.playerSAT), feasible(m.feasible),
      sh(m.sh)
    {
        V.update(*this, m.V);
    }

    Gecode::Space* copy() override { return new NOCModel(*this); }

    void setupConstraints(NOCProp nocProp, NOCBranch nocBranch) {
        // Initial vertex must be visited
        Gecode::rel(*this, V[g.init], Gecode::IRT_GQ, 0);

        // visited[w] <=> V[w] >= 0, one per vertex
        Gecode::BoolVarArgs visited(g.nvertices);
        for (int32_t w = 0; w < g.nvertices; w++) {
            visited[w] = Gecode::BoolVar(*this, 0, 1);
            Gecode::rel(*this, V[w], Gecode::IRT_GQ, 0, visited[w]);
        }

        // The chosen edge of a playerSAT vertex, and every edge of a visited
        // opponent vertex, lead to visited vertices
        for (int32_t v = 0; v < g.nvertices; v++) {
            if (solved(v)) continue;
            for (size_t i = 0; i < g.outs[v].size(); i++) {
                int32_t w = g.outs[v][i];
                if (g.owners[v] == playerSAT) {
                    // V[v] = i -> visited[w]
                    Gecode::rel(*this, V[v], Gecode::IRT_EQ,
                        static_cast<int>(i),
                        Gecode::Reify(visited[w], Gecode::RM_PMI));
                } else {
                    Gecode::rel(*this, visited[v], Gecode::BOT_IMP,
                        visited[w], 1);
                }
            }
        }

        // Memo is incomplete: it always runs before a complete propagator
        bool memo = nocProp == NOCProp::MEMO_SCC ||
                    nocProp == NOCProp::MEMO_SCC_PROP ||
                    nocProp == NOCProp::MEMO_DFS;
        if (memo) sh->props.push(new NOCPropMemo(sh->view, feasible));
        if (nocProp == NOCProp::DFS || nocProp == NOCProp::MEMO_DFS) {
            sh->props.push(new NOCPropEager(sh->view, feasible));
        } else {
            sh->props.push(new NOCPropSCC(sh->view, feasible,
                nocProp == NOCProp::SCC_PROP ||
                nocProp == NOCProp::MEMO_SCC_PROP));
        }
        if (failed()) return;
        Gecode::ViewArray<GView> x(*this, Gecode::IntVarArgs(V));
        if (NOCPropagator::post(*this, x, sh) != Gecode::ES_OK) fail();

        // Decision strategy
        if (nocBranch == NOCBranch::REACH) {
            NOCReachBrancher::post(*this, x, g, playerSAT);
        } else {
            Gecode::branch(*this, V, Gecode::INT_VAR_NONE(),
                Gecode::INT_VAL_MIN());
        }
    }

    // true when playerSAT has a winning strategy from the initial vertex.
    // The engine searches clones: this space stays the root
    bool solve() {
        Gecode::DFS<NOCModel> engine(this);
        NOCModel* sol = engine.next();
        bool found = sol != nullptr;
        if (found) {
            solution.resize(g.nvertices);
            for (int32_t v = 0; v < g.nvertices; v++) {
                solution[v] = sol->V[v].min();
            }
        }
        delete sol;
        return found;
    }

    // After a successful solve(): the visited vertices
    void print(std::ostream& out = std::cout) const {
        out << "V=[";
        bool first = true;
        for (size_t v = 0; v < solution.size(); v++) {
            if (solution[v] < 0) continue;
            if (!first) out << ",";
            first = false;
            out << v;
        }
        out << "]" << std::endl;
    }
};

} // namespace GecodeInt
