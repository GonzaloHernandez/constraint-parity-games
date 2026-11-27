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

#include <cstdint>
#include <cassert>
#include <cstdlib>
#include <string>
#include "vec.h"

class Clause;
class Propagator;

//=============================================================================
// SATval: Ternary logic assignment values
//=============================================================================

enum class SATval : int8_t { 
    FALSE   = -1,
    UNDEF   =  0,
    TRUE    =  1 
};

//=============================================================================
// Lit: 32-bit literal (var in top 31 bits, sign in lowest 1 bit)
//=============================================================================

constexpr uint32_t varUndef = 0xFFFFFFFFu;

class Lit {
private:
    uint32_t x;  // satvar(31bits) + sign(1bit)
public:
    constexpr Lit()
        : x((varUndef << 1) | false) {}
    constexpr Lit(uint32_t var, bool sign = false)
        : x((var << 1) | sign) {}

    constexpr bool operator==(const Lit& p) const { return x == p.x; }
    constexpr bool operator!=(const Lit& p) const { return x != p.x; }
    constexpr Lit operator~() const { return Lit(var(), !sign()); }

    constexpr int toInt() const { return x; }
    constexpr uint32_t var() const { return x >> 1; }
    constexpr bool sign() const { return (x & 1) != 0; }

    static constexpr Lit fromInt(uint32_t v) {
        Lit l;
        l.x = v;
        return l;
    }

    std::string toString() const;
};

const Lit litUndef(varUndef, false);
const Lit litError(varUndef, true);
const Lit litFalse(0, false);
const Lit litTrue(0, true);

//=============================================================================
// WatchElem: 64-bit tagged watch list element
//=============================================================================

enum WatchType : uint8_t {
    WATCH_CLAUSE = 0, // Long Clause (size >= 3)
    WATCH_BINARY = 1, // Absorbed binary clause (stores other Lit)
    WATCH_PROP   = 2  // External CP Propagator
};

class WatchElem {
private:
    union {
        Clause*     _pt;
        uint64_t    _raw;
    };
public:
    WatchElem() : _raw(0) {}
    WatchElem(Clause* c) : _pt(c) {
        assert((reinterpret_cast<uint64_t>(c) & 3) == 0);
    }
    WatchElem(Lit p) {
        _raw = (static_cast<uint64_t>(p.toInt()) << 32) | static_cast<uint64_t>(WATCH_BINARY);
    }
    WatchElem(Propagator* prop) {
        _raw = reinterpret_cast<uint64_t>(prop) | static_cast<uint64_t>(WATCH_PROP);
    }

    WatchType type() const { return static_cast<WatchType>(_raw & 3); }

    Clause* clause() const {
        assert(type() == WATCH_CLAUSE);
        return _pt;
    }
    Lit lit() const {
        assert(type() == WATCH_BINARY);
        return Lit::fromInt(static_cast<uint32_t>(_raw >> 32));
    }
    Propagator* prop() const {
        assert(type() == WATCH_PROP);
        return reinterpret_cast<Propagator*>(_raw & ~3ULL);
    }

    bool operator==(const WatchElem& o) const { return _raw == o._raw; }
    bool operator!=(const WatchElem& o) const { return _raw != o._raw; }
};

//=============================================================================
// Reason: 64-bit tagged reason for inference
//=============================================================================

class Reason {
private:
    union {
        Clause*     _pt;
        uint64_t    _raw;
    };
public:
    Reason() : _raw(0) {}
    Reason(Clause* c) : _pt(c) {
        assert((reinterpret_cast<uint64_t>(c) & 3) == 0);
    }
    Reason(Lit p) {
        _raw = (static_cast<uint64_t>(p.toInt()) << 32) | 1ULL;
    }
    Reason(Propagator* prop) {
        _raw = reinterpret_cast<uint64_t>(prop) | 2ULL;
    }

    uint8_t type() const { return static_cast<uint8_t>(_raw & 3); }
    bool isClause() const { return type() == 0 && _pt != nullptr; }
    bool isBinary() const { return type() == 1; }
    bool isProp()   const { return type() == 2; }
    bool isNull()   const { return _raw == 0; }

    Clause* clause() const {
        assert(type() == 0);
        return _pt;
    }
    Lit lit() const {
        assert(type() == 1);
        return Lit::fromInt(static_cast<uint32_t>(_raw >> 32));
    }
    Propagator* prop() const {
        assert(type() == 2);
        return reinterpret_cast<Propagator*>(_raw & ~3ULL);
    }

    bool operator==(const Reason& o) const { return _raw == o._raw; }
    bool operator!=(const Reason& o) const { return _raw != o._raw; }
};

//=============================================================================
// Clause: Contiguous compact clause layout
//=============================================================================

class Clause {
public:
    uint32_t sz;
    Lit lits[1];

    static Clause* create(const Vec<Lit>& ps);
    static Clause* create(uint32_t size);
    static void free(Clause* c);

    uint32_t size() const { return sz; }
    Lit& operator[](uint32_t i) { return lits[i]; }
    const Lit& operator[](uint32_t i) const { return lits[i]; }

    std::string toString() const;
};
