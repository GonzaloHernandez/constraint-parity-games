#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <sstream>
#include <string>
//-----------------------------------------------------------------------------
#include "chuffed/core/engine.h"
#include "chuffed/core/options.h"
#include "chuffed/flatzinc/flatzinc.h"
#include "chuffed/globals/globals.h"
#include "chuffed/primitives/primitives.h"
//-----------------------------------------------------------------------------
#include "parity/models/noc_chuffed_bool.cpp"

//=============================================================================
// fzn-noc-chuffed: Chuffed's FlatZinc front end with parity_game
//=============================================================================
// fzn-chuffed (chuffed/flatzinc/fzn-chuffed.cpp) with one more builtin,
// parity_game (minizinc/mznlib/parity_game.mzn): the Boolean model of
// noc_chuffed_bool.cpp over the variables of the MiniZinc model, with the
// NOC-SCC propagator and the NOC-Reach brancher.

namespace {

using namespace ChuffedBool;
using FlatZinc::AST::Node;

// (Vec and vec copy shallowly: arrays are filled in place)
void intArray(Vec<int32_t>& out, Node* arg) {
    for (Node* x : arg->getArray()->a) out.push(x->getInt());
}

void boolArray(vec<BoolView>& out, Node* arg) {
    for (Node* x : arg->getArray()->a) {
        if (x->isBoolVar()) out.push(FlatZinc::s->bv[x->getBoolVar()]);
        else                out.push(x->getBool() ? bv_true : bv_false);
    }
}

// x -> y
void implies(BoolView x, BoolView y) {
    vec<BoolView> pos, neg;
    pos.push(y);
    neg.push(x);
    bool_clause(pos, neg);
}

// parity_game(owners, priors, sources, targets, V, E, init, player), with
// vertices numbered from 1
void p_parity_game(const FlatZinc::ConExpr& ce, Node*) {
    // The propagators keep references to the game and the variables: they
    // live as long as the process
    auto* owners = new Vec<int8_t>();
    auto* priors = new Vec<int64_t>();
    auto* outs   = new Vec<Vec<int32_t>>();
    auto* ins    = new Vec<Vec<int32_t>>();
    auto* V      = new vec<BoolView>();
    auto* E      = new vec<vec<BoolView>>();     // Player's edges per vertex

    Vec<int32_t>  own, prio, src, tgt;
    vec<BoolView> edges;
    intArray(own,  ce[0]);
    intArray(prio, ce[1]);
    intArray(src,  ce[2]);
    intArray(tgt,  ce[3]);
    boolArray(*V,    ce[4]);
    boolArray(edges, ce[5]);
    const int32_t init  = ce[6]->getInt() - 1;
    const auto player   = static_cast<parity_type>(ce[7]->getInt());

    const int32_t n = static_cast<int32_t>(own.size());
    for (int32_t v = 0; v < n; v++) {
        owners->push(static_cast<int8_t>(own[v]));
        priors->push(prio[v]);
    }
    outs->growTo(n);
    ins->growTo(n);
    E->growTo(n);

    for (unsigned e = 0; e < src.size(); e++) {
        const int32_t v = src[e] - 1, w = tgt[e] - 1;
        (*outs)[v].push(w);
        (*ins)[w].push(v);
        implies(edges[e], (*V)[w]);                         // C_E
        if (own[v] == player) (*E)[v].push(edges[e]);
        else                  implies((*V)[v], edges[e]);   // C_opponent
    }
    auto* g = new Game(*owners, *priors, *outs, *ins, init, MAX);

    // C_v0
    vec<BoolView> root;
    root.push((*V)[init]);
    bool_clause(root);

    // C_player: a reached vertex selects exactly one edge
    for (int32_t v = 0; v < n; v++) {
        if (own[v] != player) continue;
        vec<BoolView> pos, neg;
        for (unsigned i = 0; i < (*E)[v].size(); i++) pos.push((*E)[v][i]);
        neg.push((*V)[v]);
        bool_clause(pos, neg);
        bool_linear((*E)[v], IRT_LE, getConstant(1));
    }

    // C_NOC. Constraints are posted before the solve item is read, so
    // NOC-Reach branches before the solver's own search
    new NOCPropSCC(*g, *V, *E, player);
    engine.branching->add(new NOCReachBrancher(*g, *V, *E, player));
}

} // namespace

//=============================================================================
// main: as in fzn-chuffed
//=============================================================================

std::stringstream output_buffer;

void SIGINT_handler(int /*signum*/) {
    fprintf(stderr, "*** INTERRUPTED ***\n");
    if ((engine.opt_var != nullptr) && so.nof_solutions != 0) {
        std::cout << output_buffer.str();
    }
    if (so.verbosity >= 1) engine.printStats();
    signal(SIGINT, SIG_DFL);
    raise(SIGINT);
}

int main(int argc, char** argv) {
    try {
        std::string commandLine;
        for (int i = 0; i < argc; i++) {
            if (i > 0) commandLine += " ";
            commandLine += argv[i];
        }

        std::string filename;
        parseOptions(argc, argv, &filename, "fzn");
        if (argc != 1) {
            std::cerr << argv[0] << ": unrecognized option " << argv[1] << "\n"
                      << argv[0] << ": use --help for more information.\n";
            std::exit(EXIT_FAILURE);
        }

        FlatZinc::registry().add("parity_game", &p_parity_game);

        if (filename.empty()) FlatZinc::solve(std::cin, std::cerr);
        else                  FlatZinc::solve(filename);

        std::signal(SIGINT, SIGINT_handler);  // NOLINT(bugprone-signal-handler)

        engine.set_assumptions(FlatZinc::s->assumptions);
        if (engine.opt_var != nullptr && so.nof_solutions != 0) {
            engine.setOutputStream(output_buffer);
            engine.solve(FlatZinc::s, commandLine);
            std::cout << output_buffer.str();
        } else {
            engine.solve(FlatZinc::s, commandLine);
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        std::exit(EXIT_FAILURE);
    } catch (const FlatZinc::Error& e) {
        std::cerr << e.toString() << '\n';
        std::exit(EXIT_FAILURE);
    }
    return 0;
}
