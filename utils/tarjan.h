#pragma once

#include <algorithm>
#include <cstdint>

#include "arena/game.h"

// Tarjan's strongly connected components. Each SCC is returned as a newly
// allocated Vec owned by the caller; SCCs come out in reverse topological
// order (an SCC is emitted before any SCC that can reach it).
//
// Holds mutable search state: use one instance per thread.
class TarjanSCC {
private:
    const Game&     g;
    GameView*       view;
    Vec<int32_t>    indices;
    Vec<int32_t>    lowlink;
    Vec<bool>       onstack;
    Vec<int32_t>    stack;
    int32_t         index = 0;

    // ----- isStronglyConnected() state, valid only where stamp == epoch
    struct Frame {
        int32_t     v;
        uint32_t    i;  // next edge index into g.outs[v]
    };
    Vec<uint32_t>   inSet;      // inSet[v]   == epoch: v belongs to the set
    Vec<uint32_t>   visited;    // visited[v] == epoch: indices/lowlink[v] valid
    Vec<Frame>      frames;
    uint32_t        epoch = 0;

    void nextEpoch();

public:
    // view is only needed by solve()/search()
    TarjanSCC(const Game& g, GameView* view = nullptr);

    // SCCs of the whole arena (ignores the view)
    void solveRAW(Vec<Vec<int32_t>*>& out_sccs);
    void searchRAW(int32_t v, Vec<Vec<int32_t>*>& out_sccs);

    // SCCs of the subgame induced by the active vertices of the view
    void solve(Vec<Vec<int32_t>*>& out_sccs);
    void search(int32_t v, Vec<Vec<int32_t>*>& out_sccs);

    // True when the graph on the vertex set S (no duplicates, non-empty),
    // using the edges g.outs[v][i] with both ends in S and allowed(v, i),
    // is strongly connected. A single vertex counts as strongly connected
    // with or without a self-loop.
    //
    // Cost O(|S| + edges leaving S's vertices): no allocation after warm-up,
    // no O(n) reset (epoch stamps), no recursion (explicit frames).
    // It stops at the first SCC Tarjan completes: that SCC is a sink, so the
    // graph is strongly connected iff that SCC is all of S. Until then no
    // vertex has left the Tarjan stack, so "visited" means "on the stack"
    // and the stack itself is just the visit order (indices[v]).
    template <class Allowed>
    bool isStronglyConnected(const Vec<int32_t>& S, Allowed allowed) {
        nextEpoch();
        for (size_t k = 0; k < S.size(); k++) inSet[S[k]] = epoch;

        int32_t counter = 0;
        auto visit = [&](int32_t v) {
            visited[v] = epoch;
            indices[v] = lowlink[v] = counter++;
            frames.push({v, 0});
        };

        frames.clear();
        visit(S[0]);
        while (frames.size() > 0) {
            Frame& f = frames.last();
            const int32_t v = f.v;
            if (f.i < g.outs[v].size()) {
                const uint32_t i = f.i++;
                const int32_t  w = g.outs[v][i];
                if (inSet[w] != epoch || !allowed(v, i)) continue;
                if (visited[w] != epoch) {
                    visit(w);   // invalidates f
                } else {
                    lowlink[v] = std::min(lowlink[v], indices[w]);
                }
                continue;
            }
            // v is finished
            if (lowlink[v] == indices[v]) {
                // First completed SCC: the vertices visited from v onwards
                return static_cast<size_t>(counter - indices[v]) == S.size();
            }
            frames.pop();
            const int32_t u = frames.last().v;
            lowlink[u] = std::min(lowlink[u], lowlink[v]);
        }
        return false;   // unreachable: the root always completes an SCC
    }

    // SCCs of the graph on the vertex set S (no duplicates), using the edges
    // g.outs[v][i] with both ends in S and allowed(v, i). SCC j is
    // sccs[starts[j] .. starts[j+1]); SCCs come out in reverse topological
    // order. Same cost and allocation properties as isStronglyConnected().
    template <class Allowed>
    void components(const Vec<int32_t>& S, Allowed allowed,
        Vec<int32_t>& sccs, Vec<int32_t>& starts)
    {
        nextEpoch();
        for (size_t k = 0; k < S.size(); k++) inSet[S[k]] = epoch;
        sccs.clear();
        starts.clear();
        stack.clear();
        frames.clear();

        int32_t counter = 0;
        auto visit = [&](int32_t v) {
            visited[v] = epoch;
            indices[v] = lowlink[v] = counter++;
            onstack[v] = true;
            stack.push(v);
            frames.push({v, 0});
        };

        for (size_t r = 0; r < S.size(); r++) {
            if (visited[S[r]] == epoch) continue;
            visit(S[r]);
            while (frames.size() > 0) {
                Frame& f = frames.last();
                const int32_t v = f.v;
                if (f.i < g.outs[v].size()) {
                    const uint32_t i = f.i++;
                    const int32_t  w = g.outs[v][i];
                    if (inSet[w] != epoch || !allowed(v, i)) continue;
                    if (visited[w] != epoch) {
                        visit(w);   // invalidates f
                    } else if (onstack[w]) {
                        lowlink[v] = std::min(lowlink[v], indices[w]);
                    }
                    continue;
                }
                // v is finished
                if (lowlink[v] == indices[v]) {
                    starts.push(static_cast<int32_t>(sccs.size()));
                    int32_t w;
                    do {
                        w = stack.last();
                        stack.pop();
                        onstack[w] = false;
                        sccs.push(w);
                    } while (w != v);
                }
                frames.pop();
                if (frames.size() > 0) {
                    const int32_t u = frames.last().v;
                    lowlink[u] = std::min(lowlink[u], lowlink[v]);
                }
            }
        }
        starts.push(static_cast<int32_t>(sccs.size()));
    }
};
