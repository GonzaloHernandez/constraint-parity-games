#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>
#include <utility>
//-----------------------------------------------------------------------------
#include "preprocessing.cpp"
#include "noc_sonar_bool.cpp"

//=============================================================================
// Command-line options
//=============================================================================

enum class PlayerMode { EVEN, ODD, BOTH };

struct Options {
    game_type       gtype       = GM;
    std::string     filename    = "game.gm";
    int32_t         init        = 0;
    PlayerMode      player      = PlayerMode::BOTH;
    bool            preprocess  = true;
    SonarBool::NOCProp   nocProp  = SonarBool::NOCProp::SCC;
    SonarBool::NOCBranch brancher = SonarBool::NOCBranch::REACH;
};

enum class ParseStatus { OK, HELP, ERROR };

void printUsage(const char* prog, std::ostream& out) {
    out << "Usage: " << prog << " [options]\n"
        << "\nGame source (at most one; default: game.gm):\n"
        << "  --gm <file>               Game in PGSolver format (*.gm)\n"
        << "  --hoa <file>              Game in HOA format (*.hoa / *.ehoa)\n"
        << "  --dzn <file>              Game in MiniZinc data format (*.dzn)\n"
        << "\nSettings:\n"
        << "  --init <v>                Initial vertex (default: 0)\n"
        << "  --player <even|odd|both>  Player whose winning strategy is\n"
        << "                            searched; 'both' races EVEN and ODD\n"
        << "                            in parallel (default)\n"
        << "  --preprocess <on|off>     Single parity, self-loops, one-player\n"
        << "                            cycles, attractors and ranks before\n"
        << "                            the search (default: on)\n"
        << "  --noc-prop <mode>         Cycle propagator: scc (default: SCCs\n"
        << "                            won by the opponent, conflicts only)\n"
        << "                            | scc-prop (scc + forces edges FALSE)\n"
        << "                            | dfs (every path, deduces edges;\n"
        << "                            exponential)\n"
        << "                            | memo+scc | memo+scc-prop | memo+dfs\n"
        << "                            (dfs skipping explored vertices,\n"
        << "                            incomplete, before a complete one)\n"
        << "  --brancher <name>         default (first unassigned variable)\n"
        << "                            | reach (default: first undecided\n"
        << "                            edge of a reached player vertex)\n"
        << "  -h, --help                Show this help and exit\n";
}

bool parseNonNegative(const std::string& s, int32_t& out) {
    const char* first = s.data();
    const char* last  = s.data() + s.size();
    auto [ptr, ec] = std::from_chars(first, last, out);
    return ec == std::errc() && ptr == last && out >= 0;
}

ParseStatus parseArguments(int argc, char* argv[], Options& opts) {
    static const std::pair<const char*, game_type> fileTypes[] = {
        {"--gm", GM}, {"--hoa", HOA}, {"--dzn", DZN},
    };
    bool sourceGiven = false;

    for (int i = 1; i < argc; i++) {
        const std::string arg = argv[i];

        if (arg == "-h" || arg == "--help") {
            return ParseStatus::HELP;
        }
        // Every remaining option takes one value
        if (i + 1 >= argc) {
            std::cerr << "Error: " << arg << " requires a value.\n";
            return ParseStatus::ERROR;
        }
        const std::string value = argv[++i];

        // ----- Game source
        bool handled = false;
        for (const auto& [name, type] : fileTypes) {
            if (arg != name) continue;
            if (sourceGiven) {
                std::cerr << "Error: Only one game source may be given.\n";
                return ParseStatus::ERROR;
            }
            sourceGiven   = true;
            opts.gtype    = type;
            opts.filename = value;
            handled       = true;
        }
        if (handled) continue;

        // ----- Settings
        if (arg == "--init") {
            if (!parseNonNegative(value, opts.init)) {
                std::cerr << "Error: --init expects a non-negative integer, "
                          << "got '" << value << "'.\n";
                return ParseStatus::ERROR;
            }
        } else if (arg == "--player") {
            if      (value == "even") opts.player = PlayerMode::EVEN;
            else if (value == "odd")  opts.player = PlayerMode::ODD;
            else if (value == "both") opts.player = PlayerMode::BOTH;
            else {
                std::cerr << "Error: --player expects 'even', 'odd' or "
                          << "'both', got '" << value << "'.\n";
                return ParseStatus::ERROR;
            }
        } else if (arg == "--preprocess") {
            if      (value == "on")  opts.preprocess = true;
            else if (value == "off") opts.preprocess = false;
            else {
                std::cerr << "Error: --preprocess expects 'on' or 'off', "
                          << "got '" << value << "'.\n";
                return ParseStatus::ERROR;
            }
        } else if (arg == "--noc-prop") {
            using SonarBool::NOCProp;
            if      (value == "scc")      opts.nocProp = NOCProp::SCC;
            else if (value == "scc-prop") opts.nocProp = NOCProp::SCC_PROP;
            else if (value == "dfs")      opts.nocProp = NOCProp::DFS;
            else if (value == "memo+scc") opts.nocProp = NOCProp::MEMO_SCC;
            else if (value == "memo+scc-prop")
                opts.nocProp = NOCProp::MEMO_SCC_PROP;
            else if (value == "memo+dfs") opts.nocProp = NOCProp::MEMO_DFS;
            else {
                std::cerr << "Error: --noc-prop expects 'scc', 'scc-prop', "
                          << "'dfs', 'memo+scc', 'memo+scc-prop' or "
                          << "'memo+dfs', got '" << value << "'.\n";
                return ParseStatus::ERROR;
            }
        } else if (arg == "--brancher") {
            using SonarBool::NOCBranch;
            if      (value == "default") opts.brancher = NOCBranch::DEFAULT;
            else if (value == "reach")   opts.brancher = NOCBranch::REACH;
            else {
                std::cerr << "Error: --brancher expects 'default' or "
                          << "'reach', got '" << value << "'.\n";
                return ParseStatus::ERROR;
            }
        } else {
            std::cerr << "Error: Unrecognized option '" << arg << "'.\n";
            return ParseStatus::ERROR;
        }
    }

    if (!std::ifstream(opts.filename)) {
        std::cerr << "Error: Cannot open game file '" << opts.filename
                  << "'.\n";
        return ParseStatus::ERROR;
    }
    return ParseStatus::OK;
}

//=============================================================================
// Solver
//=============================================================================

using Clock = std::chrono::steady_clock;

inline double seconds(Clock::time_point t0, Clock::time_point t1) {
    return std::chrono::duration<double>(t1 - t0).count();
}

// One "Key : value" line per field, keys padded to a fixed width and times
// in seconds, so a single regex parses the output:
//   Winner (from the initial vertex), Side (the search that answered, or
//   preprocessing), Read time (game file), Prep time (preprocessing +
//   model) and Solving time.
void report(parity_type winner, const char* side, double read, double prep,
    double solve)
{
    auto key = [](const char* k) -> std::ostream& {
        return std::cout << std::left << std::setw(19) << k << ": ";
    };
    std::cout << std::fixed << std::setprecision(4);
    key("Winner")       << (winner == EVEN ? "EVEN" : "ODD") << "\n";
    key("Side")         << side  << "\n";
    key("Read time")    << read  << "\n";
    key("Prep time")    << prep  << "\n";
    key("Solving time") << solve << std::endl;
}

inline const char* searchName(parity_type playerSAT) {
    return playerSAT == EVEN ? "EVEN-search" : "ODD-search";
}

// Returns true when playerSAT has a winning strategy from the initial
// vertex; build and solve receive the model and search times. Models are
// intentionally leaked (the process quick_exits).
bool solveFor(Game& game, parity_type playerSAT, const Vec<int8_t>* feasible,
    const Options& opts, double& build, double& solve)
{
    auto t0 = Clock::now();
    SonarBool::NOCModel* model = new SonarBool::NOCModel(
        game, playerSAT, feasible, opts.nocProp, opts.brancher);
    auto t1 = Clock::now();
    Engine engine(model);
    bool sat = engine.solve();
    auto t2 = Clock::now();
    build = seconds(t0, t1);
    solve = seconds(t1, t2);
    return sat;
}

int main(int argc, char* argv[]) {
    Options opts;
    switch (parseArguments(argc, argv, opts)) {
        case ParseStatus::HELP:  printUsage(argv[0], std::cout); return 0;
        case ParseStatus::ERROR: printUsage(argv[0], std::cerr); return 1;
        case ParseStatus::OK:    break;
    }

    // ----- Reading the game file
    auto t0 = Clock::now();
    Game* game = nullptr;
    try {
        game = new Game(opts.gtype, opts.filename, 0, MAX);
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
    double read = seconds(t0, Clock::now());
    if (opts.init >= game->nvertices) {
        std::cerr << "Error: --init " << opts.init << " is out of range "
                  << "(game has " << game->nvertices << " vertices).\n";
        return 1;
    }
    game->setInit(opts.init);

    // ----- Preprocessing (shared by both players)
    Preprocessing pre;
    const Vec<int8_t>* feasible = nullptr;
    double prepShared = 0.0;    // Each player adds its model build
    if (opts.preprocess) {
        auto t1 = Clock::now();
        preprocess(*game, pre);
        prepShared = seconds(t1, Clock::now());
        feasible = &pre.feasible;
    }

    // ----- Single player: winner follows from SAT/UNSAT
    if (opts.player != PlayerMode::BOTH) {
        parity_type target = (opts.player == PlayerMode::EVEN) ? EVEN : ODD;
        double build, solve;
        bool sat = solveFor(*game, target, feasible, opts, build, solve);
        report(sat ? target : opponent(target), searchName(target),
            read, prepShared + build, solve);
        std::quick_exit(0);
    }

    // ----- Both players: race EVEN and ODD, first answer wins
    std::atomic<bool> cancel_flag{false};

    auto race = [&](parity_type playerSAT) {
        double build, solve;
        bool sat = solveFor(*game, playerSAT, feasible, opts, build,
            solve);
        if (!cancel_flag.exchange(true)) {
            report(sat ? playerSAT : opponent(playerSAT),
                searchName(playerSAT), read, prepShared + build, solve);
            std::quick_exit(0);
        }
    };
    std::thread t_even(race, EVEN);
    std::thread t_odd(race, ODD);

    t_even.join();
    t_odd.join();

    std::quick_exit(0);
}
