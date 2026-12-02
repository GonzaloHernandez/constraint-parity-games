#pragma once

#include <chrono>
#include <iostream>
#include <string>
#include <vector>
//-----------------------------------------------------------------------------
#include "arena/game.h"

namespace noc {

//=============================================================================
// Backend: an engine behind the driver (driver.h)
//=============================================================================
// The driver handles the game, the preprocessing, the searches and the
// report; a backend builds and solves the model of one search. Each engine
// has its own executable (main_<engine>.cpp), so engines never share a
// binary and their global names cannot clash.

enum class OptionStatus { OK, UNKNOWN, ERROR };

class Backend {
public:
    virtual ~Backend() {}

    // Engine name, shown by --help
    virtual const char* name() const = 0;

    // Models it can build (--model); the first is the default
    virtual std::vector<std::string> models() const = 0;

    // Help for its own options, in the driver's format
    virtual void usage(std::ostream& out) const {}

    // One of its own options with its value. UNKNOWN: not one of them;
    // ERROR: the backend has printed the message
    virtual OptionStatus parseOption(const std::string& arg,
        const std::string& value)
    {
        return OptionStatus::UNKNOWN;
    }

    // Non-null when one search solves the game for both players (Zielonka):
    // --player both then runs that single search instead of the race, and
    // reports this as its Side
    virtual const char* wholeGameSide() const { return nullptr; }

    // Returns true when playerSAT has a winning strategy from the initial
    // vertex; buildTime and solveTime receive the model and search times.
    // Each search runs in a child process of its own, so the backend may
    // keep global state and leak its model.
    virtual bool solve(Game& g, parity_type playerSAT,
        const Vec<int8_t>* feasible, const std::string& model,
        double& buildTime, double& solveTime) = 0;
};

using Clock = std::chrono::steady_clock;

inline double seconds(Clock::time_point t0, Clock::time_point t1) {
    return std::chrono::duration<double>(t1 - t0).count();
}

} // namespace noc
