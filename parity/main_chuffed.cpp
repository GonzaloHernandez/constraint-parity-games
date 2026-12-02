#include <string>
#include <vector>
//-----------------------------------------------------------------------------
#include "parity/driver.h"
#include "parity/models/noc_options.h"
#include "parity/models/noc_chuffed_bool.cpp"
#include "parity/models/noc_chuffed_int.cpp"

//=============================================================================
// noc-chuffed: the driver with the Chuffed engine
//=============================================================================
// Chuffed keeps its state in globals (one search per process, which the
// driver's child processes give) and exits the process on a top-level
// failure, which the driver reads as UNSAT.

namespace {

class ChuffedBackend : public noc::Backend {
private:
    NOCOptions::Options nocOpts;

public:
    const char* name() const override { return "Chuffed"; }

    std::vector<std::string> models() const override {
        return {"bool", "int"};
    }

    void usage(std::ostream& out) const override {
        NOCOptions::usage(out, "input order, TRUE / smallest value first");
    }

    noc::OptionStatus parseOption(const std::string& arg,
        const std::string& value) override
    {
        return NOCOptions::parse(arg, value, nocOpts);
    }

    // The model is intentionally leaked (the child exits after the search)
    bool solve(Game& g, parity_type playerSAT, const Vec<int8_t>* feasible,
        const std::string& model, double& buildTime,
        double& solveTime) override
    {
        so.nof_solutions = 1;
        so.print_sol     = false;
        so.verbosity     = 0;

        auto t0 = noc::Clock::now();
        Problem* m = nullptr;
        if (model == "int") {
            m = new ChuffedInt::NOCModel(g, playerSAT, feasible,
                static_cast<ChuffedInt::NOCProp>(nocOpts.prop),
                static_cast<ChuffedInt::NOCBranch>(nocOpts.branch));
        } else {
            m = new ChuffedBool::NOCModel(g, playerSAT, feasible,
                static_cast<ChuffedBool::NOCProp>(nocOpts.prop),
                static_cast<ChuffedBool::NOCBranch>(nocOpts.branch));
        }
        auto t1 = noc::Clock::now();
        engine.solve(m);
        auto t2 = noc::Clock::now();
        buildTime = noc::seconds(t0, t1);
        solveTime = noc::seconds(t1, t2);
        return engine.solutions > 0;
    }
};

} // namespace

int main(int argc, char* argv[]) {
    ChuffedBackend backend;
    return noc::runNoc(argc, argv, backend);
}
