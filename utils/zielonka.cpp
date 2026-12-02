#include <cassert>

#include "utils/zielonka.h"

Zielonka::Zielonka(const Game& g_) : g(g_) {
    deg.growTo(g.nvertices, 0);
}

//-----------------------------------------------------------------------------

void Zielonka::getBestVertices(const Vec<bool>& removed, Vec<int32_t>& best) {
    best.clear();
    int64_t bestPrior = 0;
    for (int32_t v = 0; v < g.nvertices; v++) {
        if (removed[v]) continue;
        const int64_t p = g.priors[v];
        if (best.size() == 0 || p == bestPrior) {
            bestPrior = p;
            best.push(v);
        }
        else if ((g.objective == MIN && p < bestPrior) ||
                 (g.objective == MAX && p > bestPrior)) {
            bestPrior = p;
            best.clear();
            best.push(v);
        }
    }
}

//-----------------------------------------------------------------------------

// deg[v] == 0: v not seen yet; deg[v] == 1: v attracted (or an opponent
// vertex with one escape left, which is then attracted); deg[v] > 1: an
// opponent vertex with deg[v] successors not yet known to be attracted.
void Zielonka::attractor(int8_t player, Vec<int32_t>& U, Vec<bool>& removed) {
    assert(touched.size() == 0);
    for (size_t k = 0; k < U.size(); k++) {
        deg[U[k]] = 1;
        touched.push(U[k]);
    }

    for (size_t k = 0; k < U.size(); k++) {
        const int32_t w = U[k];
        for (size_t i = 0; i < g.ins[w].size(); i++) {
            const int32_t v = g.ins[w][i];
            if (removed[v]) continue;
            const bool ally = g.owners[v] == player;
            if (deg[v] == 0) {
                touched.push(v);
                if (ally) {
                    deg[v] = 1;
                    U.push(v);
                }
                else {
                    int32_t outbound = 0;
                    for (size_t j = 0; j < g.outs[v].size(); j++) {
                        if (!removed[g.outs[v][j]]) outbound++;
                    }
                    deg[v] = outbound;
                    if (outbound == 1) U.push(v);
                }
            }
            else if (!ally && deg[v] > 1) {
                if (--deg[v] == 1) U.push(v);
            }
        }
    }

    for (size_t k = 0; k < U.size(); k++) removed[U[k]] = true;
    for (size_t k = 0; k < touched.size(); k++) deg[touched[k]] = 0;
    touched.clear();
}

//-----------------------------------------------------------------------------

void Zielonka::search(const Vec<bool>& removed, Vec<int32_t> (&W)[2]) {
    W[0].clear();
    W[1].clear();

    Vec<int32_t> A;
    getBestVertices(removed, A);
    if (A.size() == 0) return;

    const int8_t player   = parityOf(g.priors[A[0]]);
    const int8_t opponent = 1 - player;

    Vec<bool> removed1;
    removed.copyTo(removed1);
    attractor(player, A, removed1);
    search(removed1, W);

    if (W[opponent].size() == 0) {
        // player wins the whole subgame
        for (size_t k = 0; k < A.size(); k++) W[player].push(A[k]);
        return;
    }

    // opponent wins its attractor to W[opponent]; recurse on the rest
    Vec<int32_t> B;
    W[opponent].copyTo(B);
    Vec<bool> removed2;
    removed.copyTo(removed2);
    attractor(opponent, B, removed2);
    search(removed2, W);
    for (size_t k = 0; k < B.size(); k++) W[opponent].push(B[k]);
}

//-----------------------------------------------------------------------------

void Zielonka::solve(Vec<int32_t> (&W)[2], const GameView* view) {
    Vec<bool> removed(g.nvertices, false);
    if (view != nullptr) {
        for (int32_t v = 0; v < g.nvertices; v++) removed[v] = !view->vs[v];
    }
    search(removed, W);
}
