#include <string>
#include <vector>
//-----------------------------------------------------------------------------
#include "parity/driver.h"
#include "parity/models/noc_bool_options.h"
#include "parity/models/noc_sonar_bool.cpp"

//=============================================================================
// noc-sonar: the driver with the Sonar engine
//=============================================================================

namespace {

class SonarBackend : public noc::Backend {
private:
    NOCBoolOptions::Options boolOpts;

public:
    const char* name() const override { return "Sonar"; }

    std::vector<std::string> models() const override { return {"bool"}; }

    void usage(std::ostream& out) const override {
        NOCBoolOptions::usage(out, "first unassigned variable, TRUE");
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
        SonarBool::NOCModel* m = new SonarBool::NOCModel(
            g, playerSAT, feasible,
            static_cast<SonarBool::NOCProp>(boolOpts.prop),
            static_cast<SonarBool::NOCBranch>(boolOpts.branch));
        auto t1 = noc::Clock::now();
        Engine engine(m);
        bool sat = engine.solve();
        auto t2 = noc::Clock::now();
        buildTime = noc::seconds(t0, t1);
        solveTime = noc::seconds(t1, t2);
        return sat;
    }
};

} // namespace

int main(int argc, char* argv[]) {
    SonarBackend backend;
    return noc::runNoc(argc, argv, backend);
}
