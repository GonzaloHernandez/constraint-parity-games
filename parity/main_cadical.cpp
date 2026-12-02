#include <string>
#include <vector>
//-----------------------------------------------------------------------------
#include "parity/driver.h"
#include "parity/models/noc_bool_options.h"
#include "parity/models/noc_cadical_bool.cpp"

//=============================================================================
// noc-cadical: the driver with the CaDiCaL engine
//=============================================================================

namespace {

class CadicalBackend : public noc::Backend {
private:
    NOCBoolOptions::Options boolOpts;

public:
    const char* name() const override { return "CaDiCaL"; }

    std::vector<std::string> models() const override { return {"bool"}; }

    void usage(std::ostream& out) const override {
        NOCBoolOptions::usage(out, "CaDiCaL's own decisions");
    }

    noc::OptionStatus parseOption(const std::string& arg,
        const std::string& value) override
    {
        return NOCBoolOptions::parse(arg, value, boolOpts);
    }

    // The model is intentionally leaked (the child exits after the search)
    bool solve(Game& g, parity_type playerSAT, const Vec<int8_t>* feasible,
        const std::string& model, double& buildTime,
        double& solveTime) override
    {
        auto t0 = noc::Clock::now();
        CadicalBool::NOCModel* m = new CadicalBool::NOCModel(
            g, playerSAT, feasible,
            static_cast<CadicalBool::NOCProp>(boolOpts.prop),
            static_cast<CadicalBool::NOCBranch>(boolOpts.branch));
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
    CadicalBackend backend;
    return noc::runNoc(argc, argv, backend);
}
