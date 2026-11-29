#pragma once

#include <cstdint>

#include "arena/game.h"

// Zielonka's recursive algorithm for (single-priority) parity games.
// Player 0 (EVEN) wins plays whose best priority under g.objective is even.
// Assumes every vertex of the (sub)game has an active successor.
//
// Holds mutable scratch state: use one instance per thread.
class Zielonka {
private:
    const Game&     g;
    Vec<int32_t>    deg;        // attractor scratch, all 0 between calls
    Vec<int32_t>    touched;    // vertices whose deg[] is non-zero

    static int8_t parityOf(int64_t p) {
        return static_cast<int8_t>(((p % 2) + 2) % 2);
    }

    // Vertices not removed carrying the best priority (MIN or MAX objective)
    void getBestVertices(const Vec<bool>& removed, Vec<int32_t>& best);
    // Extend U to player's attractor in the subgame of non-removed vertices,
    // then mark every vertex of U removed
    void attractor(int8_t player, Vec<int32_t>& U, Vec<bool>& removed);
    // Winning regions W[0], W[1] of the subgame of non-removed vertices
    void search(const Vec<bool>& removed, Vec<int32_t> (&W)[2]);

public:
    Zielonka(const Game& g);

    // Winning regions of the whole arena, or of the subgame induced by the
    // active vertices of view when given. W[p] lists player p's vertices.
    void solve(Vec<int32_t> (&W)[2], const GameView* view = nullptr);
};
