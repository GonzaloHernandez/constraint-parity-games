#include <chrono>
//-----------------------------------------------------------------------------
#include "parity/chuffed_solver.h"
#include "parity/noc_chuffed_bool.cpp"

namespace ChuffedSolver {

using Clock = std::chrono::steady_clock;

// The model is intentionally leaked (the process exits after the search)
bool solve(Game& g, parity_type playerSAT, const Vec<int8_t>* feasible,
    int nocProp, int nocBranch, double& build, double& solve)
{
    so.nof_solutions = 1;
    so.print_sol     = false;
    so.verbosity     = 0;

    auto t0 = Clock::now();
    ChuffedBool::NOCModel* model = new ChuffedBool::NOCModel(
        g, playerSAT, feasible,
        static_cast<ChuffedBool::NOCProp>(nocProp),
        static_cast<ChuffedBool::NOCBranch>(nocBranch));
    auto t1 = Clock::now();
    engine.solve(model);
    auto t2 = Clock::now();
    build = std::chrono::duration<double>(t1 - t0).count();
    solve = std::chrono::duration<double>(t2 - t1).count();
    return engine.solutions > 0;
}

} // namespace ChuffedSolver
