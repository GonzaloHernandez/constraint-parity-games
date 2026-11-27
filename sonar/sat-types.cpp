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
#include "sat-types.h"
#include <sstream>
#include <new>

std::string Lit::toString() const {
    std::stringstream ss;
    ss << "L" << (sign() ? "" : "~") << var();
    return ss.str();
}

//=============================================================================
// Clause Implementation
//=============================================================================

Clause* Clause::create(const Vec<Lit>& ps) {
    assert(ps.size() >= 1);
    void* mem = malloc(sizeof(Clause) + (ps.size() > 1 ? ps.size() - 1 : 0) * sizeof(Lit));
    Clause* c = new (mem) Clause();
    c->sz = ps.size();
    for (uint32_t i = 0; i < ps.size(); i++) {
        c->lits[i] = ps[i];
    }
    return c;
}

Clause* Clause::create(uint32_t size) {
    assert(size >= 1);
    void* mem = malloc(sizeof(Clause) + (size > 1 ? size - 1 : 0) * sizeof(Lit));
    Clause* c = new (mem) Clause();
    c->sz = size;
    return c;
}

void Clause::free(Clause* c) {
    if (c) {
        std::free(c);
    }
}

std::string Clause::toString() const {
    std::stringstream ss;
    ss << "C(";
    for (uint32_t i = 0; i < sz; i++) {
        ss << (i ? "," : "");
        ss << lits[i].toString();
    }
    ss << ")";
    return ss.str();
}
