#include <cassert>

#include "utils/zielonka.h"

Zielonka::Zielonka(const Game& g_) : g(g_) {
    deg.growTo(g.nvertices, 0);
}

//-----------------------------------------------------------------------------

void Zielonka::getBestVertices(const Vec<bool>& removed, Vec<int32_t>& best) {
    best.clear();
    int64_t bestPrior = 0;
    for (int32_t v = 0; v < g.nvertices; v++) {
        if (removed[v]) continue;
        const int64_t p = g.priors[v];
        if (best.size() == 0 || p == bestPrior) {
            bestPrior = p;
            best.push(v);
        }
        else if ((g.objective == MIN && p < bestPrior) ||
                 (g.objective == MAX && p > bestPrior)) {
            bestPrior = p;
            best.clear();
            best.push(v);
        }
    }
}

//-----------------------------------------------------------------------------

// deg[v] == 0: v not seen yet; deg[v] == 1: v attracted (or an opponent
// vertex with one escape left, which is then attracted); deg[v] > 1: an
// opponent vertex with deg[v] successors not yet known to be attracted.
void Zielonka::attractor(int8_t player, Vec<int32_t>& U, Vec<bool>& removed) {
    assert(touched.size() == 0);
    for (size_t k = 0; k < U.size(); k++) {
        deg[U[k]] = 1;
        touched.push(U[k]);
    }

    for (size_t k = 0; k < U.size(); k++) {
        const int32_t w = U[k];
        for (size_t i = 0; i < g.ins[w].size(); i++) {
            const int32_t v = g.ins[w][i];
            if (removed[v]) continue;
            const bool ally = g.owners[v] == player;
            if (deg[v] == 0) {
                touched.push(v);
                if (ally) {
                    deg[v] = 1;
                    U.push(v);
                }
                else {
                    int32_t outbound = 0;
                    for (size_t j = 0; j < g.outs[v].size(); j++) {
                        if (!removed[g.outs[v][j]]) outbound++;
                    }
                    deg[v] = outbound;
                    if (outbound == 1) U.push(v);
                }
            }
            else if (!ally && deg[v] > 1) {
                if (--deg[v] == 1) U.push(v);
            }
        }
    }

    for (size_t k = 0; k < U.size(); k++) removed[U[k]] = true;
    for (size_t k = 0; k < touched.size(); k++) deg[touched[k]] = 0;
    touched.clear();
}

//-----------------------------------------------------------------------------

void Zielonka::search(const Vec<bool>& removed, Vec<int32_t> (&W)[2]) {
    W[0].clear();
    W[1].clear();

    Vec<int32_t> A;
    getBestVertices(removed, A);
    if (A.size() == 0) return;

    const int8_t player   = parityOf(g.priors[A[0]]);
    const int8_t opponent = 1 - player;

    Vec<bool> removed1;
    removed.copyTo(removed1);
    attractor(player, A, removed1);
    search(removed1, W);

    if (W[opponent].size() == 0) {
        // player wins the whole subgame
        for (size_t k = 0; k < A.size(); k++) W[player].push(A[k]);
        return;
    }

    // opponent wins its attractor to W[opponent]; recurse on the rest
    Vec<int32_t> B;
    W[opponent].copyTo(B);
    Vec<bool> removed2;
    removed.copyTo(removed2);
    attractor(opponent, B, removed2);
    search(removed2, W);
    for (size_t k = 0; k < B.size(); k++) W[opponent].push(B[k]);
}

//-----------------------------------------------------------------------------

void Zielonka::solve(Vec<int32_t> (&W)[2], const GameView* view) {
    Vec<bool> removed(g.nvertices, false);
    if (view != nullptr) {
        for (int32_t v = 0; v < g.nvertices; v++) removed[v] = !view->vs[v];
    }
    search(removed, W);
}

//=============================================================================
// Standalone solver (built as the zra executable with -DZIELONKA_MAIN)
//=============================================================================
#ifdef ZIELONKA_MAIN

#include <charconv>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <utility>
//-----------------------------------------------------------------------------
#include "parity/preprocessing.cpp"

struct Options {
    game_type       gtype       = GM;
    std::string     filename    = "game.gm";
    int32_t         init        = 0;
    bool            preprocess  = true;
};

enum class ParseStatus { OK, HELP, ERROR };

static void printUsage(const char* prog, std::ostream& out) {
    out << "Usage: " << prog << " [options]\n"
        << "\nGame source (at most one; default: game.gm):\n"
        << "  --gm <file>               Game in PGSolver format (*.gm)\n"
        << "  --hoa <file>              Game in HOA format (*.hoa / *.ehoa)\n"
        << "  --dzn <file>              Game in MiniZinc data format (*.dzn)\n"
        << "\nSettings:\n"
        << "  --init <v>                Initial vertex (default: 0)\n"
        << "  --preprocess <on|off>     Single parity, self-loops, one-player\n"
        << "                            cycles, attractors and ranks before\n"
        << "                            Zielonka, which then solves only the\n"
        << "                            unsolved vertices (default: on)\n"
        << "  -h, --help                Show this help and exit\n";
}

static bool parseNonNegative(const std::string& s, int32_t& out) {
    const char* first = s.data();
    const char* last  = s.data() + s.size();
    auto [ptr, ec] = std::from_chars(first, last, out);
    return ec == std::errc() && ptr == last && out >= 0;
}

static ParseStatus parseArguments(int argc, char* argv[], Options& opts) {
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
        } else if (arg == "--preprocess") {
            if      (value == "on")  opts.preprocess = true;
            else if (value == "off") opts.preprocess = false;
            else {
                std::cerr << "Error: --preprocess expects 'on' or 'off', "
                          << "got '" << value << "'.\n";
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

using Clock = std::chrono::steady_clock;

static double seconds(Clock::time_point t0, Clock::time_point t1) {
    return std::chrono::duration<double>(t1 - t0).count();
}

// Same "Key : value" layout as parity/main.cpp, so the same regex parses it.
// Side is "preprocessing" when it decided init, "zielonka" otherwise.
static void report(parity_type winner, const char* side, double read,
    double prep, double solve)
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

    // ----- Preprocessing: its solved sets are closed attractors of both
    // players, so the unsolved vertices form a subgame (each keeps an
    // unsolved successor) and Zielonka only needs to solve that part
    GameView view(*game);
    double prep = 0.0;
    if (opts.preprocess) {
        auto t1 = Clock::now();
        Preprocessing pre;
        preprocess(*game, pre);
        prep = seconds(t1, Clock::now());
        if (pre.feasible[opts.init] != -1) {
            report(static_cast<parity_type>(pre.feasible[opts.init]),
                "preprocessing", read, prep, 0.0);
            std::quick_exit(0);
        }
        for (int32_t v = 0; v < game->nvertices; v++) {
            view.vs[v] = pre.feasible[v] == -1;
        }
    }

    // ----- Solving: the winner of init is the region that contains it
    auto t2 = Clock::now();
    Zielonka zielonka(*game);
    Vec<int32_t> W[2];
    zielonka.solve(W, &view);
    double solve = seconds(t2, Clock::now());

    parity_type winner = ODD;
    for (size_t k = 0; k < W[EVEN].size(); k++) {
        if (W[EVEN][k] == opts.init) { winner = EVEN; break; }
    }
    report(winner, "zielonka", read, prep, solve);

    std::quick_exit(0);  // game intentionally leaked
}

#endif // ZIELONKA_MAIN
