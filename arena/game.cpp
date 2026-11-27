#include <iostream>
#include <vector>
#include <fstream>
#include <regex>
#include <sstream>
#include <cassert>
#include <algorithm>
#include <random>
#include <chrono> 

#include "game.h"
#include "gameparser.h"

//-----------------------------------------------------------------------------

parity_type opponent(parity_type PARITY) {
    if (PARITY==EVEN) return ODD; 
    return EVEN;
}

//-----------------------------------------------------------------------------

#include <cstdio>  
#include <cstring> 
#include <string>
#include <vector>
#include <algorithm>
#include <cctype>

//-----------------------------------------------------------------------------
// Default game: constructed directly from adjacency lists

Game::Game( Vec<int8_t>&        owners_,
            Vec<int64_t>&       priors_,
            Vec<Vec<int32_t>>&  outs_,
            Vec<Vec<int32_t>>&  ins_,
            int32_t             init_,
            objective_type      obj)
:   owners(owners_), priors(priors_), outs(outs_), ins(ins_),
    init(init_), objective(obj)
{
    nvertices = owners.size();
    setInit(init_);
}

//-----------------------------------------------------------------------------
// Imported game from DZN or GM

Game::Game( game_type       type, 
            std::string     filename,
            int32_t         init_, 
            objective_type  obj)
:   nvertices(0), init(init_), objective(obj) 
{
    std::ios_base::sync_with_stdio(false);
    std::cin.tie(nullptr);

    if (!filename.empty() && filename.back() == '.') {
        switch (type) {
            case DZN:   filename.append("dzn"); break;
            case GM:    filename.append("gm");  break;
            case HOA:   filename.append("hoa"); break;
            default:
                throw std::invalid_argument("Unsupported game file format");
        }
    }
    std::ifstream file(filename);
    if (!file) {
        std::cerr << "Error: Could not open file!" << std::endl;
        exit(0);
    }

    std::string line;

    try {
        switch (type) {
            case DZN:
                parseDZN(*this,file);
                setInit(init_);
                break;
            case GM:
                parseGM(*this,file);
                setInit(init_);
                break;
            case HOA:
                parseHOA(*this,file);
                setInit(init_);
                break;
            default:
                throw std::invalid_argument("Unsupported game file format");
        }
    }
    catch(const std::exception& e) {
        std::string error =  "Error: Could not parse '" + filename + "'.";
        throw std::invalid_argument(error);
    }
}

//-----------------------------------------------------------------------------
// Jurdzinski/Random/Mladder game/SPRAND-Randx

// Helper: add directed edge u->w to adjacency lists.
static inline void addEdge(Game& g, int32_t u, int32_t w) {
    g.outs[u].push(w);
    g.ins [w].push(u);
}

Game::Game( game_type       type,
            Vec<int32_t>&   vals,
            int32_t         init_,
            objective_type  obj)
:   nvertices(0), init(init_), objective(obj) 
{
    if (type == JURD) {
        int32_t levels  = vals[0];
        int32_t blocks  = vals[1];
        nvertices   = ((blocks*3)+1)*(levels-1) + ((blocks*2)+1);

        outs.growTo(nvertices);
        ins .growTo(nvertices);

        int32_t es = 0;
        int32_t os = 0;
        
        for (int32_t l=1; l<levels; l++) {
            os = ((blocks*3)+1)*(levels-1);
            for (int32_t b=0; b<blocks; b++) {
                owners.push(1);
                owners.push(0);
                owners.push(0);
                priors.push((levels-l)*2);
                priors.push((levels-l)*2+1);
                priors.push((levels-l)*2);

                addEdge(*this, es,   es+1);
                addEdge(*this, es,   es+2);
                addEdge(*this, es+1, es+2);
                addEdge(*this, es+2, es);

                addEdge(*this, es+2, es+3);
                addEdge(*this, es+3, es+2);

                addEdge(*this, es+2, os+1);
                addEdge(*this, os+1, es+2);

                es += 3;
                os += 2;
            }
            owners.push(1);
            priors.push((levels-l)*2);
            es += 1;
        }
        int32_t l = levels;
        for (int32_t b=0; b<blocks; b++) {
            owners.push(0);
            owners.push(1);

            priors.push((levels-l)*2);
            priors.push((levels-l)*2+1);

            addEdge(*this, es,   es+1);
            addEdge(*this, es+1, es);
            addEdge(*this, es+1, es+2);
            addEdge(*this, es+2, es+1);

            es += 2;
        }
        owners.push(0);
        priors.push((levels-l)*2);
    }
    else if (type == RAND) {
        nvertices   = vals[0];
    
        std::random_device rd;
        std::mt19937 g(rd());
    
        owners.growTo(nvertices/2,0);
        owners.growTo(nvertices,1);
        std::uniform_int_distribution<> rndPositons(0, nvertices-1);
        for (int32_t i=0; i<nvertices/10; i++) {
            int32_t o1 = rndPositons(g);
            int32_t o2 = rndPositons(g);
            int8_t temp = owners[o1];
            owners[o1] = owners[o2];
            owners[o2] = temp;
        }

        std::uniform_int_distribution<> rndPriors(0, vals[1]);

        for (int32_t i=0; i<nvertices; i++) {
            priors.push(rndPriors(g));
        }
    
        outs.growTo(nvertices);
        ins .growTo(nvertices);
        for (int32_t v=0; v<nvertices; v++) {
            std::vector<int> ws;
            for (int32_t i=0; i < nvertices; i++) { ws.push_back(i); }
            std::shuffle(ws.begin(), ws.end(), g);
            auto [lb, ub] = std::minmax(vals[2], vals[3]);
            std::uniform_int_distribution<> rndNedges(lb, ub);

            int32_t es = rndNedges(g);
            for (int32_t i=0; i<es; i++) {
                addEdge(*this, v, ws[i]);
            }
        }
    }
    else if (type == MLADDER) {
        int32_t bl  = vals[0];
        nvertices   = bl*3+1;

        std::random_device rd;
        std::mt19937 g(rd());

        owners.growTo(nvertices/2,0);
        owners.growTo(nvertices,1);
        std::uniform_int_distribution<> rndPositons(0, nvertices-1);
        for (int32_t i=0; i<nvertices/10; i++) {
            int32_t o1 = rndPositons(g);
            int32_t o2 = rndPositons(g);
            int8_t temp = owners[o1];
            owners[o1] = owners[o2];
            owners[o2] = temp;
        }

        priors  .growTo(nvertices);
        outs    .growTo(nvertices);
        ins     .growTo(nvertices);

        int64_t consecutive = bl*2;
        priors[0] = consecutive--;
        for (int32_t i=0; i<bl; i++) {
            priors[i*3+1] = 0;
            priors[i*3+2] = consecutive--;
            priors[i*3+3] = consecutive--;
        }

        for (int32_t i=0; i<bl; i++) {
            addEdge(*this, i*3+0, i*3+1);
            addEdge(*this, i*3+1, i*3+2);
            addEdge(*this, i*3+1, i*3+3);
            addEdge(*this, i*3+2, i*3+3);
        }
        addEdge(*this, bl*3, 0);
    }
    else if (type == SPRAND) {
        nvertices       = vals[0];
        int32_t density = vals[1];
    
        std::random_device rd;
        std::mt19937 g(rd());
    
        owners.growTo(nvertices/2,0);
        owners.growTo(nvertices,1);
        std::uniform_int_distribution<> rndPositons(0, nvertices-1);
        for (int32_t i=0; i<nvertices/10; i++) {
            int32_t o1 = rndPositons(g);
            int32_t o2 = rndPositons(g);
            int8_t temp = owners[o1];
            owners[o1] = owners[o2];
            owners[o2] = temp;
        }

        std::uniform_int_distribution<> rndPriors(0, nvertices-1);
        std::uniform_int_distribution<> rndNode(0, nvertices-1);

        for (int32_t i=0; i<nvertices; i++) {
            priors.push(rndPriors(g));
        }
    
        outs.growTo(nvertices);
        ins .growTo(nvertices);

        // Hamilton path
        std::vector<int32_t> cycle(nvertices);
        std::iota(cycle.begin(), cycle.end(), 0); 
        std::shuffle(cycle.begin(), cycle.end(), g);
        for (int32_t i = 0; i < nvertices; i++) {
            int32_t u      = cycle[i];
            int32_t v_cycle = cycle[(i + 1) % nvertices];
            addEdge(*this, u, v_cycle);

            // Creating the remaining density-1 edges
            int32_t edgesAdded = 1;
            while (edgesAdded < density) {
                int32_t v_rand = rndNode(g);

                // Duplicate check: scan outs[u] for v_rand
                bool isDuplicate = (v_rand == v_cycle);
                for (size_t j=0; j<outs[u].size(); j++) {
                    if (outs[u][j] == v_rand) {
                        isDuplicate = true;
                        break;
                    }
                }

                if (u != v_rand && !isDuplicate) {
                    addEdge(*this, u, v_rand);
                    edgesAdded++;
                }
            }
        }
    }
    else if (type == SQNC) {
        int32_t size    = vals[0];
        nvertices       = size*size;    // sqrt(desired_size)
        int32_t sqtype  = vals[1];
    
        std::random_device rd;
        std::mt19937 g(rd());
    
        owners.growTo(nvertices/2,0);
        owners.growTo(nvertices,1);
        std::uniform_int_distribution<> rndPositons(0, nvertices-1);
        for (int32_t i=0; i<nvertices/10; i++) {
            int32_t o1 = rndPositons(g);
            int32_t o2 = rndPositons(g);
            int8_t temp = owners[o1];
            owners[o1] = owners[o2];
            owners[o2] = temp;
        }

        std::uniform_int_distribution<> rndPriors(0, nvertices-1);

        for (int32_t i=0; i<nvertices; i++) {
            priors.push(rndPriors(g));
        }
    
        outs.growTo(nvertices);
        ins .growTo(nvertices);

        for (int32_t r=0; r<size; r++) {
            // Horizontal edges
            for (int32_t c=0; c<size; c++) {
                int32_t v = r*size+c;
                int32_t w = c<size-1 ? r*size+c+1 : r*size;
                addEdge(*this, v, w);
            }
            // Vertical edges
            for (int32_t c=0; c<size; c++) {
                int32_t v = r * size + c;
                int32_t w = (r < size - 1) ? (r + 1) * size + c : c;
                addEdge(*this, v, w);
            }            
        }

        // Helper: check if edge u->w already exists
        auto hasEdge = [&](int32_t u, int32_t w) -> bool {
            for (size_t j = 0; j < outs[u].size(); j++) {
                if (outs[u][j] == w) return true;
            }
            return false;
        };

        std::uniform_int_distribution<> rndCycle(0, nvertices-1);

        auto addRandomCycles = [&](int32_t nCycles, int32_t cycleLen) {
            for (int32_t c=0; c<nCycles; c++) {
                int32_t v = rndCycle(g);
                int32_t f = v;
                int32_t added = 1;
                while (added < cycleLen) {
                    int32_t w = rndCycle(g);
                    
                    if (hasEdge(v, w)) continue;
                    if (added == cycleLen-1 && hasEdge(w, f)) continue;

                    addEdge(*this, v, w);
                    v = w;
                    added++;
                }
                addEdge(*this, v, f);
            }
        };

        if      (sqtype == 2) addRandomCycles(1,        3);
        else if (sqtype == 3) addRandomCycles(size,     3);
        else if (sqtype == 4) addRandomCycles(size/2,   size);
        else if (sqtype == 5) addRandomCycles(1,        nvertices);
    }

    setInit(init);
}

//-----------------------------------------------------------------------------

void Game::setInit(int32_t v) {
    if (v < 0) {
        v = 0;
        std::cerr << "Warning: Initial vertex set to 0." << std::endl;
    }
    else if (v >= nvertices) {
        v = nvertices - 1;
        std::cerr   << "Warning: Initial vertex set to " << v << "." 
                    << std::endl;
    }
    init = v;
}

//-----------------------------------------------------------------------------

void Game::setObjectiveType(objective_type obj) {
    objective = obj;
}

//-----------------------------------------------------------------------------

bool Game::isBetter(int64_t p1,int64_t p2) {
    if (objective==MIN && p1 < p2) return true; 
    if (objective==MAX && p1 > p2) return true;
    return false;
}

//-----------------------------------------------------------------------------

void Game::exportFile(game_type type, std::string filename) {
    std::ofstream file(filename);
    if (!file) {
        std::cerr << "Error: Could not open file!" << std::endl;
        exit(0);
    }

    switch (type) {
    case GM: case GMW:
        file << "parity " << (nvertices-1) << ";" << std::endl;
        for (int32_t v=0; v<nvertices; v++) {
            file << v << " ";
            for (int32_t d=0; d<numPriorities(); d++) {
                file << (d?",":"") << prior(d, v);
            }
            file << " " << (int)owners[v] << " ";
            for (size_t i=0; i<outs[v].size(); i++) {
                file << (i?",":"") << outs[v][i];
            }
            file << ";" << std::endl;
        }
        break;

    case CHPKA: {
        // channelling
        Vec<int32_t> nocq2chpka(nvertices), chpka2nocq(nvertices);
        
        size_t index = 0;
        for (int32_t i = 0; i < nvertices; i++) {
            if (owners[i] == 0) {
                nocq2chpka[i] = index;
                chpka2nocq[index] = i;
                index++;
            }
        }

        size_t partition = index;

        for (int32_t i = 0; i < nvertices; i++) {
            if (owners[i] == 1) {
                nocq2chpka[i] = index;
                chpka2nocq[index] = i;
                index++;
            }
        }

        file << nvertices << " " << numEdges() << " " << partition << std::endl;

        for (int32_t i = 0; i < nvertices; i++) {
            int32_t u = chpka2nocq[i];
            for (size_t j=0; j<outs[u].size(); j++) {
                int32_t w = outs[u][j];
                int32_t k = nocq2chpka[w];
                file << i << " " << k << " \"" << u << "\""
                    << std::endl;
            }
        }
        break;
    }

    default:
        std::cerr << "exportFile: unsupported format." << std::endl;
        break;
    }
}

//-----------------------------------------------------------------------------

int32_t Game::numEdges() const {
    int32_t count = 0;
    for (int32_t v = 0; v < nvertices; v++) {
        count += outs[v].size();
    }
    return count;
}

//-----------------------------------------------------------------------------

void Game::printGame() {
    std::cout << "nvertices: " << nvertices << std::endl;
    std::cout << "nedges:    " << numEdges() << std::endl;
    std::cout << "owners:    {";
    for (int32_t v=0; v<nvertices; v++) {
        std::cout << (v?",":"") << (int)owners[v];
    }
    std::cout << "}" << std::endl;
    std::cout << "priors:    {";
    for (int32_t v=0; v<nvertices; v++) {
        std::cout << (v?",":"") << priors[v];
    }
    std::cout << "}" << std::endl;
    for (size_t d=0; d<extraPriors.size(); d++) {
        std::cout << "priors" << d+1 << ":   {";
        for (int32_t v=0; v<nvertices; v++) {
            std::cout << (v?",":"") << extraPriors[d][v];
        }
        std::cout << "}" << std::endl;
    }
    std::cout << "outs:      {";
    for (int32_t v=0; v<nvertices; v++) {
        std::cout << (v?",":"") << v << ":[";
        for (size_t i=0; i<outs[v].size(); i++) {
            std::cout << (i?",":"") << outs[v][i];
        }
        std::cout << "]";
    }
    std::cout << "}" << std::endl;
}

//-----------------------------------------------------------------------------

void Game::flipGame() {
    for (int32_t v=0; v<nvertices; v++) {
        owners[v] = 1-owners[v];
        priors[v]++;
        for (size_t d=0; d<extraPriors.size(); d++) extraPriors[d][v]++;
    }
}

//=============================================================================

GameView::GameView(Game& g_) : g(g_) {
    vs.growTo(g.nvertices,true);
}

//-----------------------------------------------------------------------------

void GameView::getVertices(Vec<int32_t>& vertices) {
    vertices.clear();
    for (int32_t v=0; v<g.nvertices; v++) {
        if (vs[v]) vertices.push(v);
    }
}

//-----------------------------------------------------------------------------

void GameView::activeAll() {
    for (int32_t v=0; v<g.nvertices; v++) vs[v] = true;
}

//-----------------------------------------------------------------------------

void GameView::deactiveAll() {
    for (int32_t v=0; v<g.nvertices; v++) vs[v] = false;
}

//-----------------------------------------------------------------------------

void GameView::getOuts(Vec<int32_t>& neighbours, int32_t v) {
    neighbours.clear();
    if (!vs[v]) return;
    for (size_t i=0; i<g.outs[v].size(); i++) {
        int32_t w = g.outs[v][i];
        if (vs[w]) neighbours.push(w);
    }
}

//-----------------------------------------------------------------------------

void GameView::getIns(Vec<int32_t>& neighbours, int32_t w) {
    neighbours.clear();
    if (!vs[w]) return;
    for (size_t i=0; i<g.ins[w].size(); i++) {
        int32_t u = g.ins[w][i];
        if (vs[u]) neighbours.push(u);
    }
}

//----------------------------------------------------------------------------

std::string GameView::viewCurrent() {
    std::stringstream ss;
    ss << "{";
    bool first = true;
    for (int32_t i=0; i<g.nvertices; i++) if (vs[i]) {
        if (!first) ss << ",";
        ss << i;
        first = false;
    }
    ss << "}";
    return ss.str();
}
