/*
 * Main authors:
 *    Gonzalo Hernandez 
 *    <gonzalohernandez@hotmail.com>
 *    <gonzalohernandez@udenar.edu.co>
 * 
 * This file is part of SONAR-CP (a A Higher-Order SAT Solver)
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License,
 * v. 2.0. If a copy of the MPL was not distributed with this file, You can get
 * one at https://mozilla.org/MPL/2.0/.
 * 
 *-----------------------------------------------------------------------------
 */
#pragma once

#include <cassert>
#include <cstdint>
#include "vec.h"

template <class Comp>
class Heap {
private:
    Comp            lt;
    Vec<uint32_t>   heap;     // Heap of variable ids
    Vec<int32_t>    indices;  // Variable id -> position in heap (-1 if absent)

    static inline uint32_t left  (uint32_t i) { return 2 * i + 1; }
    static inline uint32_t right (uint32_t i) { return 2 * i + 2; }
    static inline uint32_t parent(uint32_t i) { return (i - 1) >> 1; }

    void percolateUp(uint32_t i) {
        const uint32_t x = heap[i];
        while (i != 0 && lt(x, heap[parent(i)])) {
            heap[i] = heap[parent(i)];
            indices[heap[i]] = static_cast<int32_t>(i);
            i = parent(i);
        }
        heap[i] = x;
        indices[x] = static_cast<int32_t>(i);
    }

    void percolateDown(uint32_t i) {
        const uint32_t x = heap[i];
        while (left(i) < heap.size()) {
            const uint32_t child =
                (right(i) < heap.size() && lt(heap[right(i)], heap[left(i)]))
                    ? right(i) : left(i);
            if (!lt(heap[child], x)) break;
            heap[i] = heap[child];
            indices[heap[i]] = static_cast<int32_t>(i);
            i = child;
        }
        heap[i] = x;
        indices[x] = static_cast<int32_t>(i);
    }

public:
    Heap(const Comp& c) : lt(c) {}

    uint32_t size () const { return heap.size(); }
    bool     empty() const { return heap.size() == 0; }
    bool     inHeap(uint32_t x) const { return x < indices.size() && indices[x] >= 0; }

    void insert(uint32_t x) {
        indices.growTo(x + 1, -1);
        assert(!inHeap(x));
        indices[x] = static_cast<int32_t>(heap.size());
        heap.push(x);
        percolateUp(static_cast<uint32_t>(indices[x]));
    }

    // Call after x's key improved (e.g. its activity was bumped)
    void decrease(uint32_t x) {
        assert(inHeap(x));
        percolateUp(static_cast<uint32_t>(indices[x]));
    }

    uint32_t removeMin() {
        const uint32_t x = heap[0];
        heap[0] = heap.last();
        indices[heap[0]] = 0;
        indices[x] = -1;
        heap.pop();
        if (heap.size() > 1) percolateDown(0);
        return x;
    }
};
