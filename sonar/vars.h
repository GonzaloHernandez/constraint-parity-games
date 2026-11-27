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

#include <string>
#include "sat-types.h"
#include "vec.h"

//=============================================================================
// operation: Relational operators for expressions
//=============================================================================

enum class operation { 
    EQU, 
    DIF 
};

class Expression;
class Problem;

//=============================================================================
// Operable & Expression: Constraint modeling abstractions
//=============================================================================

class Operable {
    Problem& problem;
public:
    Operable(Problem& problem);
    Expression operator==(const Operable& rhs) const;
    Expression operator==(const int rhs) const;
    Expression operator!=(const Operable& rhs) const;
    Expression operator!=(const int rhs) const;
};

class Expression : public Operable {
protected:
    const Operable& lhs;
    const operation ope;
    const Operable& rhs;
    int             min, max;
public:
    Expression(Problem& problem, const Operable& lhs, operation ope,
               const Operable& rhs);
};

//=============================================================================
// Var & BoolVar: Variable hierarchies
//=============================================================================

class Var : public Operable {
protected:
    uint32_t satVar;
public:
    Var(Problem& problem);
    virtual ~Var() = default;
    using Operable::operator==;
    using Operable::operator!=;
    virtual std::string toString() = 0;
    uint32_t getSatVar() const { return satVar; }

    friend class Problem;
    friend class Engine;
    friend class Brancher;
};

class BoolVar : public Var {
private:
    SATval val; // UNDEF(-1), FALSE(0), TRUE(1)
public:
    BoolVar(Problem& problem);
    BoolVar(Problem& problem, bool sign);
    Lit getLit(bool sign);
    std::string toString() override;

    bool makeTrue();
    bool makeFalse();

    friend class Problem;
    friend class Engine;
};

//=============================================================================
// IntVar: For future implementation
//=============================================================================

class IntVar : public Var {
private:
    int32_t min, max;
public:
    IntVar(Problem& problem, int min, int max);
    IntVar(Problem& problem, int val);
    std::string toString() override;

    bool makeEqual(int32_t val);
    bool makeNotEqual(int32_t val);
    bool makeGreaterOrEqual(int32_t val);
    bool makeLessOrEqual(int32_t val);
    bool makeGreaterThan(int32_t val);
    bool makeLessThan(int32_t val);

    friend class Problem;
    friend class Engine;
};
