#include <cerrno>
#include <charconv>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <utility>
#include <vector>
#include <fcntl.h>
#include <poll.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
//-----------------------------------------------------------------------------
#include "parity/driver.h"
#include "parity/preprocessing.cpp"

namespace noc {

// Internal names: an engine linked into the same executable (Chuffed) may
// define the same global ones
namespace {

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
    std::string     model;                  // Empty: the backend's default
};

enum class ParseStatus { OK, HELP, ERROR };

void printUsage(const char* prog, const Backend& backend, std::ostream& out)
{
    const std::vector<std::string> models = backend.models();
    std::string modelList;
    for (size_t k = 0; k < models.size(); k++) {
        modelList += (k == 0 ? "" : " | ") + models[k];
        if (k == 0) modelList += " (default)";
    }
    out << "Usage: " << prog << " [options]\n"
        << "\nGame source (at most one; default: game.gm):\n"
        << "  --gm <file>               Game in PGSolver format (*.gm)\n"
        << "  --hoa <file>              Game in HOA format (*.hoa / *.ehoa)\n"
        << "  --dzn <file>              Game in MiniZinc data format (*.dzn)\n"
        << "\nSettings:\n"
        << "  --init <v>                Initial vertex (default: 0)\n"
        << "  --player <even|odd|both>  Player whose winning strategy is\n"
        << (backend.wholeGameSide() != nullptr
            ? "                            searched; 'both' solves the game\n"
              "                            once for both (default)\n"
            : "                            searched; 'both' races EVEN and ODD\n"
              "                            in parallel (default)\n")
        << "  --preprocess <on|off>     Single parity, self-loops, one-player\n"
        << "                            cycles, attractors and ranks before\n"
        << "                            the search (default: on)\n"
        << "  --model <name>            " << modelList << "\n"
        << "  -h, --help                Show this help and exit\n"
        << "\n" << backend.name() << " options:\n";
    backend.usage(out);
}

bool parseNonNegative(const std::string& s, int32_t& out) {
    const char* first = s.data();
    const char* last  = s.data() + s.size();
    auto [ptr, ec] = std::from_chars(first, last, out);
    return ec == std::errc() && ptr == last && out >= 0;
}

ParseStatus parseArguments(int argc, char* argv[], Options& opts,
    Backend& backend)
{
    static const std::pair<const char*, game_type> fileTypes[] = {
        {"--gm", GM}, {"--hoa", HOA}, {"--dzn", DZN},
    };
    const std::vector<std::string> models = backend.models();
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
        } else if (arg == "--model") {
            bool known = false;
            for (const std::string& m : models) known = known || m == value;
            if (!known) {
                std::cerr << "Error: --model expects";
                for (size_t k = 0; k < models.size(); k++) {
                    std::cerr << (k == 0 ? " '" : " or '") << models[k]
                              << "'";
                }
                std::cerr << ", got '" << value << "'.\n";
                return ParseStatus::ERROR;
            }
            opts.model = value;
        } else {
            // ----- Engine options
            switch (backend.parseOption(arg, value)) {
                case OptionStatus::OK:    break;
                case OptionStatus::ERROR: return ParseStatus::ERROR;
                case OptionStatus::UNKNOWN:
                    std::cerr << "Error: Unrecognized option '" << arg
                              << "'.\n";
                    return ParseStatus::ERROR;
            }
        }
    }
    if (opts.model.empty()) opts.model = models[0];

    if (!std::ifstream(opts.filename)) {
        std::cerr << "Error: Cannot open game file '" << opts.filename
                  << "'.\n";
        return ParseStatus::ERROR;
    }
    return ParseStatus::OK;
}

//=============================================================================
// Report
//=============================================================================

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

const char* searchName(parity_type playerSAT) {
    return playerSAT == EVEN ? "EVEN-search" : "ODD-search";
}

//=============================================================================
// Searches: one child process each
//=============================================================================
// Engines may keep their state in globals (Chuffed) or exit the process, so
// every search runs in a child process (stdout discarded) that sends its
// answer through a pipe. Racing both players kills the slower child.

struct Search {
    pid_t               pid = -1;
    int                 fd  = -1;       // Read end of the answer pipe
    parity_type         playerSAT;
    Clock::time_point   start;
};

struct Answer {
    int32_t sat;
    double  build;
    double  solve;
};

Search startSearch(Backend& backend, Game& game, parity_type playerSAT,
    const Vec<int8_t>* feasible, const Options& opts)
{
    Search s;
    s.playerSAT = playerSAT;
    int p[2];
    if (pipe(p) != 0) { std::perror("pipe"); std::exit(1); }
    std::cout.flush();                  // The child must not repeat output
    std::fflush(nullptr);
    s.start = Clock::now();
    pid_t parent = getpid();
    s.pid = fork();
    if (s.pid < 0) { std::perror("fork"); std::exit(1); }
    if (s.pid == 0) {
        // Dies with the parent (killed by a timeout or the scheduler)
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (getppid() != parent) _exit(1);
        close(p[0]);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) { dup2(devnull, STDOUT_FILENO); close(devnull); }
        Answer a;
        a.sat = backend.solve(game, playerSAT, feasible, opts.model,
            a.build, a.solve);
        ssize_t n = write(p[1], &a, sizeof a);
        _exit(n == static_cast<ssize_t>(sizeof a) ? 0 : 1);
    }
    close(p[1]);
    s.fd = p[0];
    return s;
}

// Collects the child's answer; false if it failed. Exiting with status 0
// and no answer is a top-level failure (Chuffed exits on one): UNSAT.
bool finishSearch(const Backend& backend, Search& s, bool& sat,
    double& build, double& solve)
{
    Answer a;
    ssize_t n;
    do { n = read(s.fd, &a, sizeof a); } while (n < 0 && errno == EINTR);
    close(s.fd);
    s.fd = -1;
    int status = 0;
    waitpid(s.pid, &status, 0);
    s.pid = -1;
    if (n == static_cast<ssize_t>(sizeof a)) {
        sat   = a.sat != 0;
        build = a.build;
        solve = a.solve;
        return true;
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
        sat   = false;
        build = seconds(s.start, Clock::now());
        solve = 0.0;
        return true;
    }
    std::cerr << "Error: " << backend.name() << " "
              << searchName(s.playerSAT) << " failed.\n";
    return false;
}

void killSearch(Search& s) {
    if (s.pid < 0) return;
    kill(s.pid, SIGKILL);
    waitpid(s.pid, nullptr, 0);
    close(s.fd);
    s.pid = s.fd = -1;
}

// Races the EVEN and ODD searches; the first answer is reported
int race(Backend& backend, Game& game, const Vec<int8_t>* feasible,
    const Options& opts, double read, double prepShared)
{
    Search ss[2] = {
        startSearch(backend, game, EVEN, feasible, opts),
        startSearch(backend, game, ODD,  feasible, opts),
    };
    pollfd fds[2] = { {ss[0].fd, POLLIN, 0}, {ss[1].fd, POLLIN, 0} };
    int left = 2;
    while (left > 0) {
        if (poll(fds, 2, -1) < 0) {
            if (errno == EINTR) continue;
            std::perror("poll");
            break;
        }
        for (int k = 0; k < 2; k++) {
            if (fds[k].fd < 0 || fds[k].revents == 0) continue;
            fds[k].fd = -1;             // Ignored by poll from now on
            left--;
            bool sat;
            double build, solve;
            if (!finishSearch(backend, ss[k], sat, build, solve)) continue;
            killSearch(ss[1 - k]);
            parity_type pl = ss[k].playerSAT;
            report(sat ? pl : opponent(pl), searchName(pl), read,
                prepShared + build, solve);
            return 0;
        }
    }
    killSearch(ss[0]);
    killSearch(ss[1]);
    return 1;
}

} // namespace

//=============================================================================
// runNoc
//=============================================================================

int runNoc(int argc, char* argv[], Backend& backend) {
    Options opts;
    switch (parseArguments(argc, argv, opts, backend)) {
        case ParseStatus::HELP:
            printUsage(argv[0], backend, std::cout);
            return 0;
        case ParseStatus::ERROR:
            printUsage(argv[0], backend, std::cerr);
            return 1;
        case ParseStatus::OK:
            break;
    }

    // ----- Reading the game file (intentionally leaked)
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
    double prepShared = 0.0;    // Each search adds its model build
    if (opts.preprocess) {
        auto t1 = Clock::now();
        preprocess(*game, pre);
        prepShared = seconds(t1, Clock::now());
        feasible = &pre.feasible;
        if (pre.feasible[game->init] != -1) {
            report(parity_type(pre.feasible[game->init]), "preprocessing",
                read, prepShared, 0.0);
            return 0;
        }
    }

    // ----- Single player: winner follows from SAT/UNSAT
    if (opts.player != PlayerMode::BOTH) {
        parity_type target = (opts.player == PlayerMode::EVEN) ? EVEN : ODD;
        Search s = startSearch(backend, *game, target, feasible, opts);
        bool sat;
        double build, solve;
        if (!finishSearch(backend, s, sat, build, solve)) return 1;
        report(sat ? target : opponent(target), searchName(target),
            read, prepShared + build, solve);
        return 0;
    }

    // ----- Both players, whole-game backend: one search answers for both
    if (const char* side = backend.wholeGameSide()) {
        Search s = startSearch(backend, *game, EVEN, feasible, opts);
        bool sat;
        double build, solve;
        if (!finishSearch(backend, s, sat, build, solve)) return 1;
        report(sat ? EVEN : ODD, side, read, prepShared + build, solve);
        return 0;
    }

    // ----- Both players: race EVEN and ODD, first answer wins
    return race(backend, *game, feasible, opts, read, prepShared);
}

} // namespace noc
