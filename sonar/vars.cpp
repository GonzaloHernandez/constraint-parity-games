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
#include "vars.h"
#include "problem.h"
#include <sstream>

//=============================================================================
// Operable & Expression Implementation
//=============================================================================

Operable::Operable(Problem& problem_) : problem(problem_) {
}

//=============================================================================

Expression Operable::operator==(const Operable& rhs) const {
    return Expression(problem, *this,operation::EQU,rhs);
}

Expression Operable::operator!=(const Operable& rhs) const {
    return Expression(problem, *this,operation::DIF,rhs);
}

Expression Operable::operator==(const int rhs) const {
    return Expression(problem, *this,operation::EQU,IntVar(problem,rhs,rhs));
}

Expression Operable::operator!=(const int rhs) const {
    return Expression(problem, *this,operation::DIF,IntVar(problem, rhs,rhs));
}

//=============================================================================

Expression::Expression(Problem& problem_, const Operable& lhs_, operation ope_, 
    const Operable& rhs_)
: Operable(problem_), lhs(lhs_), ope(ope_), rhs(rhs_), min(0), max(0)
{
}

//=============================================================================
// Var & BoolVar Implementation
//=============================================================================
Var::Var(Problem& problem_) : Operable(problem_) {
}

//=============================================================================

BoolVar::BoolVar(Problem& problem_) : Var(problem_) {
    satVar = problem_.reserveLits(1);
    val = SATval::UNDEF;
}

BoolVar::BoolVar(Problem& problem_, bool sign) : Var(problem_) {
    satVar = problem_.reserveLits(1);
    val = sign?SATval::FALSE:SATval::TRUE;
}

Lit BoolVar::getLit(bool sign) {
    return Lit(satVar,sign);
}

std::string BoolVar::toString() {
    std::stringstream ss;
    ss << "B";
    switch (val) {
        case SATval::UNDEF: return "?";
        case SATval::FALSE: return "+";
        case SATval::TRUE:  return "~";
    }
    return ss.str();
}

//=============================================================================
// IntVar Implementation (For future work)
//=============================================================================

IntVar::IntVar(Problem& problem_, int min_, int max_) 
: Var(problem_), min(min_), max(max_) {
    satVar = problem_.reserveLits(max_-min_+1);
}

IntVar::IntVar(Problem& problem_, int val_) 
: Var(problem_), min(val_), max(val_) {
    satVar = problem_.reserveLits(1);
    min = max = val_;
}

std::string IntVar::toString() {
    std::stringstream ss;
    ss << "I(" << min << "," << max << ")";
    return ss.str();
}