#pragma once

#include <iostream>
#include <fstream>
#include <regex>
#include <sstream>
#include <cassert>
#include <algorithm>
#include <random>
#include <chrono> 
#include <climits>

#include "vec.h"

enum parity_type    {EVEN,ODD};                             // 0,1
enum objective_type {MIN,MAX};                              // 0,1
enum game_type      {DEF,JURD,RAND,MLADDER,SPRAND,SQNC,     // Game structure
                    DZN,GM,GMW,CHPKA,DIM,HOA};              // Game file format
enum parity_comp    {BET,EQU,BEQ};

//-----------------------------------------------------------------------------

parity_type opponent(parity_type PARITY);

//=============================================================================

class Game {
public:
    friend class SATEncoder;
    friend class CPModel;
    friend int main(int, char*[]);
public:
    Vec<int8_t>         owners;
    Vec<int64_t>        priors;
    Vec<Vec<int64_t>>   extraPriors;

    Vec<Vec<int32_t>>   outs;
    Vec<Vec<int32_t>>   ins;
    int32_t             nvertices;
    int32_t             init;
    objective_type      objective;

public:
    
    Game(   Vec<int8_t>&    owners,
            Vec<int64_t>&   priors,
            Vec<Vec<int32_t>>& outs,
            Vec<Vec<int32_t>>& ins,
            int32_t         init = 0, 
            objective_type  obj = MAX);

    Game(   game_type       type, 
            std::string     filename,
            int32_t         init = 0, 
            objective_type  obj = MAX);

    Game(   game_type       type,
            Vec<int32_t>&   vals,
            int32_t         init = 0,
            objective_type  obj = MAX);

    int32_t numEdges        () const;
    int32_t numPriorities   () const { return 1 + static_cast<int32_t>(extraPriors.size()); }
    int64_t prior           (int32_t d, int32_t v) const {
        return d == 0 ? priors[v] : extraPriors[d-1][v];
    }
    // Priority function of dimension d (stays valid while extraPriors is not resized)
    const Vec<int64_t>& priorities(int32_t d) const {
        return d == 0 ? priors : extraPriors[d-1];
    }
    void setInit            (int32_t v);
    void setObjectiveType   (objective_type obj);
    bool isBetter           (int64_t p1, int64_t p2);
    void exportFile         (game_type type, std::string filename);
    void printGame();
    void flipGame();
};

// ============================================================================

class GameView {
private:
    Game& g;
public:
    Vec<bool> vs;
    GameView(Game& g_);

    //-------------------------------------------------------------------------

    // Return active elements
    void getVertices(Vec<int32_t>& vs);
    // getOuts returns the subset of active target neighbours of v
    void getOuts    (Vec<int32_t>& neighbours, int32_t v);
    // getIns returns the subset of active source neighbours of w
    void getIns     (Vec<int32_t>& neighbours, int32_t w);
    std::string viewCurrent();

    void activeAll();
    void deactiveAll();
};
