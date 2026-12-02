#include <string>
#include <vector>
//-----------------------------------------------------------------------------
#include "parity/driver.h"
#include "utils/zielonka.h"

//=============================================================================
// zra: the driver with Zielonka's recursive algorithm
//=============================================================================
// Zielonka solves the whole (sub)game at once, so --player both runs a
// single search (wholeGameSide) instead of racing two identical ones.

namespace {

class ZielonkaBackend : public noc::Backend {
public:
    const char* name() const override { return "Zielonka"; }

    std::vector<std::string> models() const override { return {"recursive"}; }

    void usage(std::ostream& out) const override {
        out << "  (none)\n";
    }

    const char* wholeGameSide() const override { return "zielonka"; }

    // Preprocessing's solved sets are closed attractors of both players, so
    // the unsolved vertices form a subgame (each keeps an unsolved
    // successor) and Zielonka only needs to solve that part
    bool solve(Game& g, parity_type playerSAT, const Vec<int8_t>* feasible,
        const std::string& model, double& buildTime,
        double& solveTime) override
    {
        auto t0 = noc::Clock::now();
        GameView view(g);
        if (feasible != nullptr) {
            for (int32_t v = 0; v < g.nvertices; v++) {
                view.vs[v] = (*feasible)[v] == -1;
            }
        }
        Zielonka zielonka(g);
        auto t1 = noc::Clock::now();
        Vec<int32_t> W[2];
        zielonka.solve(W, &view);
        bool sat = false;
        for (size_t k = 0; k < W[playerSAT].size(); k++) {
            if (W[playerSAT][k] == g.init) { sat = true; break; }
        }
        auto t2 = noc::Clock::now();
        buildTime = noc::seconds(t0, t1);
        solveTime = noc::seconds(t1, t2);
        return sat;
    }
};

} // namespace

int main(int argc, char* argv[]) {
    ZielonkaBackend backend;
    return noc::runNoc(argc, argv, backend);
}
