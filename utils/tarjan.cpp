#include <algorithm>
#include <cassert>

#include "utils/tarjan.h"

TarjanSCC::TarjanSCC(const Game& g_, GameView* view_)
:   g(g_), view(view_)
{
    indices.growTo(g.nvertices, -1);
    lowlink.growTo(g.nvertices, -1);
    onstack.growTo(g.nvertices, false);
    inSet  .growTo(g.nvertices, 0);
    visited.growTo(g.nvertices, 0);
}

//-----------------------------------------------------------------------------

void TarjanSCC::nextEpoch() {
    if (++epoch == 0) {     // wrapped: clear stale stamps once
        for (int32_t v = 0; v < g.nvertices; v++) {
            inSet[v]   = 0;
            visited[v] = 0;
        }
        epoch = 1;
    }
}

//-----------------------------------------------------------------------------

void TarjanSCC::solveRAW(Vec<Vec<int32_t>*>& out_sccs) {
    out_sccs.clear();
    index = 0;
    stack.clear();
    for (int32_t v = 0; v < g.nvertices; v++) {
        indices[v] = -1;
        lowlink[v] = -1;
        onstack[v] = false;
    }

    for (int32_t v = 0; v < g.nvertices; v++) {
        if (indices[v] == -1) {
            searchRAW(v, out_sccs);
        }
    }
}

//-----------------------------------------------------------------------------

void TarjanSCC::searchRAW(int32_t v, Vec<Vec<int32_t>*>& out_sccs) {
    indices[v] = lowlink[v] = index;
    index++;
    stack.push(v);
    onstack[v] = true;

    for (size_t i = 0; i < g.outs[v].size(); i++) {
        int32_t w = g.outs[v][i];
        if (indices[w] == -1) {
            searchRAW(w, out_sccs);
            lowlink[v] = std::min(lowlink[v], lowlink[w]);
        }
        else if (onstack[w]) {
            lowlink[v] = std::min(lowlink[v], indices[w]);
        }
    }

    if (lowlink[v] == indices[v]) {
        Vec<int32_t>* scc = new Vec<int32_t>();
        while (true) {
            int32_t w = stack.last();
            stack.pop();
            onstack[w] = false;
            scc->push(w);
            if (w == v) break;
        }
        out_sccs.push(scc);
    }
}

//-----------------------------------------------------------------------------

void TarjanSCC::solve(Vec<Vec<int32_t>*>& out_sccs) {
    assert(view != nullptr);
    out_sccs.clear();
    index = 0;
    stack.clear();
    for (int32_t v = 0; v < g.nvertices; v++) {
        indices[v] = -1;
        lowlink[v] = -1;
        onstack[v] = false;
    }

    Vec<int32_t> vs;
    view->getVertices(vs);
    for (size_t i = 0; i < vs.size(); i++) {
        int32_t v = vs[i];
        if (indices[v] == -1) {
            search(v, out_sccs);
        }
    }
}

//-----------------------------------------------------------------------------

void TarjanSCC::search(int32_t v, Vec<Vec<int32_t>*>& out_sccs) {
    indices[v] = lowlink[v] = index;
    index++;
    stack.push(v);
    onstack[v] = true;

    Vec<int32_t> ws;
    view->getOuts(ws, v);
    for (size_t i = 0; i < ws.size(); i++) {
        int32_t w = ws[i];
        if (indices[w] == -1) {
            search(w, out_sccs);
            lowlink[v] = std::min(lowlink[v], lowlink[w]);
        }
        else if (onstack[w]) {
            lowlink[v] = std::min(lowlink[v], indices[w]);
        }
    }

    if (lowlink[v] == indices[v]) {
        Vec<int32_t>* scc = new Vec<int32_t>();
        while (true) {
            int32_t w = stack.last();
            stack.pop();
            onstack[w] = false;
            scc->push(w);
            if (w == v) break;
        }
        out_sccs.push(scc);
    }
}
