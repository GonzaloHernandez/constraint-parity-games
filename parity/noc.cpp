#include "vars.h"
#include "propagator.h"
#include "brancher.h"
#include "problem.h"
#include "engine.h"
//-----------------------------------------------------------------------------
#include "arena/game.h"

//=============================================================================
// NOCModel: Problem formulation for Parity Games under NOC
//=============================================================================

class NOCModel : public Problem {
private:
    Game&                   g;
    Vec<BoolVar*>           V;
    Vec<Vec<BoolVar*>>      E;
public:
    NOCModel(Game& g_) : Problem(), g(g_)
    {
        V.growTo(g.nvertices);
        E.growTo(g.nvertices);

        setupConstraints(); 
    }

    void setupConstraints() {

    }

    void print(const State& state, std::ostream& out = std::cout) {
        out << "V=[";
        out << "]" << std::endl;
    }
};

//=============================================================================

int main(int argc, char* argv[]) {
    Game game(GM,"game.gm");
    NOCModel* model = new NOCModel(game);
    delete model;
    return 0;
}
