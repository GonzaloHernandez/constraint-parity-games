#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>
//-----------------------------------------------------------------------------
#include "arena/game.h"

//=============================================================================
// Preprocessing: a polynomial partial solution (no recursive game solving)
//=============================================================================
// feasible[v] = EVEN or ODD when that player is known to feasible from v, -1 otherwise:
//   1. Single parity: all priorities have one parity, its player wins
//      everywhere.
//   2. Self-loops: a loop whose priority has its owner's parity wins for the
//      owner; a vertex whose only edge is a losing loop is won by the
//      opponent.
//   3. One-player cycles: for each player pl, the SCCs of the subgraph of
//      pl's unsolved vertices. An SCC with a cycle whose best priority has
//      pl's parity is won by pl, who keeps the play in it without the
//      opponent ever moving; otherwise its best-priority vertices are
//      removed and the rest searched again (Tarjan only).
//   4. Attractors of both winning sets.
//   5. Ranks: for each player pl, pl's attractor (with ranks) to the
//      vertices of pl's parity or won by pl. From the unsolved vertices
//      outside it pl cannot force a single visit to its parity, so the
//      opponent wins there; if there is no such vertex and the rest is
//      Büchi for pl, pl wins all of it. Then attractors again. One round of
//      the Büchi algorithm, O(n + m).
// Every set found is closed (the loser cannot leave it and the winner can
// stay), so NOC can treat the player's own solved vertices as sinks and
// forbid the opponent's.

struct Preprocessing {
    Vec<int8_t>     feasible;
    Vec<int32_t>    rank[2];    // Step 5, per player: attractor rank, -1 out
};

inline int8_t parityOf(int64_t p) {
    return static_cast<int8_t>(((p % 2) + 2) % 2);
}

inline bool hasSelfLoop(const Game& g, int32_t v) {
    for (int32_t w : g.outs[v]) {
        if (w == v) return true;
    }
    return false;
}

// Attracts to the vertices won by `player`: a vertex of the player with an
// edge into the set, or of the opponent with all its edges into it, joins
// the set.
inline int64_t attract(const Game& g, Vec<int8_t>& feasible, int8_t player) {
    const int32_t n = g.nvertices;
    Vec<int32_t> count(n, 0);
    Vec<int32_t> queue;
    for (int32_t v = 0; v < n; v++) {
        count[v] = static_cast<int32_t>(g.outs[v].size());
        if (feasible[v] == player) queue.push(v);
    }
    int64_t added = 0;
    for (uint32_t h = 0; h < queue.size(); h++) {
        int32_t x = queue[h];
        for (int32_t u : g.ins[x]) {
            if (feasible[u] != -1) continue;
            if (g.owners[u] == player || --count[u] == 0) {
                feasible[u] = player;
                queue.push(u);
                added++;
            }
        }
    }
    return added;
}

// Step 5 for one player: attractor of pl to the vertices of pl's parity or
// won by pl, avoiding the opponent's solved vertices. rank[v] is the number
// of steps pl needs to force a visit to that target (0 on it, -1 outside the
// attractor). The unsolved vertices outside the attractor are won by the
// opponent: pl cannot leave them except into the opponent's region, and they
// only have priorities of the opponent's parity. If there are none and every
// unsolved priority of pl's parity beats every unsolved priority of the
// opponent's (Büchi for pl), pl wins all the unsolved vertices: going down
// the ranks, every play keeps visiting pl's parity. This needs the
// attractors of both solved sets to be closed (no unsolved vertex is forced
// into a solved one). Returns how many were solved.
inline int64_t rankAttract(Game& g, Vec<int8_t>& feasible, int8_t pl,
    Vec<int32_t>& rank)
{
    const int32_t n = g.nvertices;
    rank.clear();
    rank.growTo(n, -1);
    Vec<int32_t> count(n, 0);
    Vec<int32_t> queue;
    for (int32_t v = 0; v < n; v++) {
        count[v] = static_cast<int32_t>(g.outs[v].size());
        if (feasible[v] == pl || (feasible[v] == -1 && parityOf(g.priors[v]) == pl)) {
            rank[v] = 0;
            queue.push(v);
        }
    }
    for (uint32_t h = 0; h < queue.size(); h++) {
        int32_t x = queue[h];
        for (int32_t u : g.ins[x]) {
            if (rank[u] != -1 || feasible[u] != -1) continue;
            if (g.owners[u] == pl || --count[u] == 0) {
                rank[u] = rank[x] + 1;
                queue.push(u);
            }
        }
    }
    int64_t found = 0;
    for (int32_t v = 0; v < n; v++) {
        if (feasible[v] == -1 && rank[v] == -1) {
            feasible[v] = static_cast<int8_t>(1 - pl);
            found++;
        }
    }
    if (found > 0) return found;

    // Büchi for pl: the worst priority of pl's parity beats the best of the
    // opponent's
    bool    any = false, anyOpp = false;
    int64_t worst = 0, bestOpp = 0;
    for (int32_t v = 0; v < n; v++) {
        if (feasible[v] != -1) continue;
        int64_t p = g.priors[v];
        if (parityOf(p) == pl) {
            if (!any || g.isBetter(worst, p)) worst = p;
            any = true;
        } else {
            if (!anyOpp || g.isBetter(p, bestOpp)) bestOpp = p;
            anyOpp = true;
        }
    }
    if (!any || (anyOpp && !g.isBetter(worst, bestOpp))) return 0;
    for (int32_t v = 0; v < n; v++) {
        if (feasible[v] == -1) {
            feasible[v] = pl;
            found++;
        }
    }
    return found;
}

// Step 3 for one player: SCCs of the player's unsolved vertices (iterative
// Tarjan on a vertex subset), splitting SCCs whose best priority is bad.
inline int64_t oneplayerCycles(Game& g, Vec<int8_t>& feasible, int8_t pl) {
    const int32_t n = g.nvertices;
    Vec<int32_t>    stamp(n, -1), index(n, -1), low(n, 0);
    Vec<int8_t>     onstack(n, 0);
    Vec<int32_t>    stack, callV, scc;
    Vec<uint32_t>   callE;
    std::vector<std::vector<int32_t>> work(1);
    for (int32_t v = 0; v < n; v++) {
        if (g.owners[v] == pl && feasible[v] == -1) work[0].push_back(v);
    }
    int32_t setId = 0;
    int64_t found = 0;

    while (!work.empty()) {
        std::vector<int32_t> set = std::move(work.back());
        work.pop_back();
        int32_t id = setId++;
        for (int32_t v : set) { stamp[v] = id; index[v] = -1; }
        int32_t counter = 0;

        for (int32_t s : set) {
            if (index[s] != -1) continue;
            index[s] = low[s] = counter++;
            stack.push(s); onstack[s] = 1;
            callV.push(s); callE.push(0);
            while (callV.size() > 0) {
                int32_t  v = callV.last();
                uint32_t i = callE.last();
                if (i < g.outs[v].size()) {
                    callE.last()++;
                    int32_t w = g.outs[v][i];
                    if (stamp[w] != id) continue;
                    if (index[w] == -1) {
                        index[w] = low[w] = counter++;
                        stack.push(w); onstack[w] = 1;
                        callV.push(w); callE.push(0);
                    } else if (onstack[w]) {
                        low[v] = std::min(low[v], index[w]);
                    }
                    continue;
                }
                callV.pop(); callE.pop();
                if (callV.size() > 0) {
                    low[callV.last()] = std::min(low[callV.last()], low[v]);
                }
                if (low[v] != index[v]) continue;

                // v is the root of an SCC
                scc.clear();
                int32_t w;
                do {
                    w = stack.last(); stack.pop(); onstack[w] = 0;
                    scc.push(w);
                } while (w != v);
                if (scc.size() == 1 && !hasSelfLoop(g, v)) continue;

                int64_t top = g.priors[scc[0]];
                for (int32_t u : scc) {
                    if (g.isBetter(g.priors[u], top)) top = g.priors[u];
                }
                if (parityOf(top) == pl) {
                    for (int32_t u : scc) feasible[u] = pl;
                    found += scc.size();
                } else {
                    std::vector<int32_t> rest;
                    for (int32_t u : scc) {
                        if (g.priors[u] != top) rest.push_back(u);
                    }
                    if (!rest.empty()) work.push_back(std::move(rest));
                }
            }
        }
        for (int32_t v : set) stamp[v] = -1;
    }
    return found;
}

inline void preprocess(Game& g, Preprocessing& pre) {
    const int32_t n = g.nvertices;
    pre.feasible.clear();
    pre.feasible.growTo(n, -1);

    // 1. Single parity
    int8_t parity = parityOf(g.priors[0]);
    bool single = true;
    for (int32_t v = 1; v < n && single; v++) {
        single = (parityOf(g.priors[v]) == parity);
    }
    if (single) {
        for (int32_t v = 0; v < n; v++) pre.feasible[v] = parity;
        return;
    }

    // 2. Self-loops
    for (int32_t v = 0; v < n; v++) {
        if (!hasSelfLoop(g, v)) continue;
        int8_t owner = g.owners[v];
        if (parityOf(g.priors[v]) == owner) {
            pre.feasible[v] = owner;
        } else if (g.outs[v].size() == 1) {
            pre.feasible[v] = 1 - owner;
        }
    }
    attract(g, pre.feasible, EVEN);
    attract(g, pre.feasible, ODD);

    // 3. One-player cycles, then 4. attractors
    oneplayerCycles(g, pre.feasible, EVEN);
    oneplayerCycles(g, pre.feasible, ODD);
    attract(g, pre.feasible, EVEN);
    attract(g, pre.feasible, ODD);

    // 5. Ranks, each followed by attractors (rankAttract needs them closed)
    for (int8_t pl : {EVEN, ODD}) {
        rankAttract(g, pre.feasible, pl, pre.rank[pl]);
        attract(g, pre.feasible, EVEN);
        attract(g, pre.feasible, ODD);
    }
}
