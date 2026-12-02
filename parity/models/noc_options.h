#pragma once

#include <iostream>
#include <string>
//-----------------------------------------------------------------------------
#include "parity/backend.h"

//=============================================================================
// Options of the bool models: --noc-prop and --brancher
//=============================================================================
// Shared by SonarBool, ChuffedBool and CadicalBool, whose NOCProp and
// NOCBranch enums list the values in this order (backends static_cast).

namespace NOCBoolOptions {

enum Prop   { SCC, SCC_PROP, DFS, MEMO_SCC, MEMO_SCC_PROP, MEMO_DFS };
enum Branch { DEFAULT, REACH };

struct Options {
    Prop    prop   = SCC;
    Branch  branch = REACH;
};

// defaultBranch: what '--brancher default' is for the engine
inline void usage(std::ostream& out, const char* defaultBranch) {
    out << "  --noc-prop <mode>         Cycle propagator: scc (default: SCCs\n"
        << "                            won by the opponent, conflicts only)\n"
        << "                            | scc-prop (scc + forces edges FALSE)\n"
        << "                            | dfs (every path, deduces edges;\n"
        << "                            exponential)\n"
        << "                            | memo+scc | memo+scc-prop | memo+dfs\n"
        << "                            (dfs skipping explored vertices,\n"
        << "                            incomplete, before a complete one)\n"
        << "  --brancher <name>         default (" << defaultBranch << ")\n"
        << "                            | reach (default: first undecided\n"
        << "                            edge of a reached player vertex)\n";
}

inline noc::OptionStatus parse(const std::string& arg,
    const std::string& value, Options& opts)
{
    using noc::OptionStatus;
    if (arg == "--noc-prop") {
        if      (value == "scc")           opts.prop = SCC;
        else if (value == "scc-prop")      opts.prop = SCC_PROP;
        else if (value == "dfs")           opts.prop = DFS;
        else if (value == "memo+scc")      opts.prop = MEMO_SCC;
        else if (value == "memo+scc-prop") opts.prop = MEMO_SCC_PROP;
        else if (value == "memo+dfs")      opts.prop = MEMO_DFS;
        else {
            std::cerr << "Error: --noc-prop expects 'scc', 'scc-prop', "
                      << "'dfs', 'memo+scc', 'memo+scc-prop' or "
                      << "'memo+dfs', got '" << value << "'.\n";
            return OptionStatus::ERROR;
        }
        return OptionStatus::OK;
    }
    if (arg == "--brancher") {
        if      (value == "default") opts.branch = DEFAULT;
        else if (value == "reach")   opts.branch = REACH;
        else {
            std::cerr << "Error: --brancher expects 'default' or "
                      << "'reach', got '" << value << "'.\n";
            return OptionStatus::ERROR;
        }
        return OptionStatus::OK;
    }
    return OptionStatus::UNKNOWN;
}

} // namespace NOCBoolOptions
