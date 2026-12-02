#include <string>
#include <vector>
//-----------------------------------------------------------------------------
#include "parity/driver.h"
#include "parity/models/noc_options.h"
#include "parity/models/noc_ortools_int.cpp"

//=============================================================================
// noc-ortools: the driver with OR-Tools' CP solver
//=============================================================================

namespace {

class ORToolsBackend : public noc::Backend {
private:
    NOCOptions::Options nocOpts;

public:
    const char* name() const override { return "OR-Tools"; }

    std::vector<std::string> models() const override { return {"int"}; }

    void usage(std::ostream& out) const override {
        NOCOptions::usage(out, "first unbound variable, smallest value");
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
        auto t0 = noc::Clock::now();
        ORToolsInt::NOCModel* m = new ORToolsInt::NOCModel(
            g, playerSAT, feasible,
            static_cast<ORToolsInt::NOCProp>(nocOpts.prop),
            static_cast<ORToolsInt::NOCBranch>(nocOpts.branch));
        auto t1 = noc::Clock::now();
        bool sat = m->solve();
        auto t2 = noc::Clock::now();
        buildTime = noc::seconds(t0, t1);
        solveTime = noc::seconds(t1, t2);
        return sat;
    }
};

} // namespace

int main(int argc, char* argv[]) {
    ORToolsBackend backend;
    return noc::runNoc(argc, argv, backend);
}
