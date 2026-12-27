// {{{ MIT License
//
// Copyright 2020 Roland Kaminski
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to
// deal in the Software without restriction, including without limitation the
// rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
// sell copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
// FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
// IN THE SOFTWARE.
//
// }}}

#ifndef CLINGCON_PARSING_H
#define CLINGCON_PARSING_H

#include <clingcon/directives.hh>
#include <clingcon/interval_set.hh>
#include <clingcon/types.hh>

#include <clingo/ast.hh>

#include <functional>
#include <optional>
#include <string>
#include <string_view>

//! @file clingcon/parsing.hh
//! This module contains functions for parsing and normalizing constraints.
//!
//! @author Roland Kaminski

namespace Clingcon {

//! This theory has to be loaded to use CSP constraints.
constexpr char const *THEORY = R"(
#theory cp {
    sum_term {
    ** : 3, binary, right;
    -  : 2, unary;
    *  : 1, binary, left;
    /  : 1, binary, left;
    \  : 1, binary, left;
    +  : 0, binary, left;
    -  : 0, binary, left
    };
    dom_term {
    ** : 4, binary, right;
    -  : 3, unary;
    *  : 2, binary, left;
    /  : 2, binary, left;
    \  : 2, binary, left;
    +  : 1, binary, left;
    -  : 1, binary, left;
    .. : 0, binary, left
    };
    at_term {
    ** : 4, binary, right;
    -  : 3, unary;
    *  : 2, binary, left;
    /  : 2, binary, left;
    \  : 2, binary, left;
    +  : 1, binary, left;
    -  : 1, binary, left;
    @  : 0, binary, left
    };
    &__diff_h/0 : sum_term, {<=,=,!=,<,>,>=}, sum_term, any;
    &__diff_b/0 : sum_term, {<=,=,!=,<,>,>=}, sum_term, any;
    &__sum_h/0 : sum_term, {<=,=,!=,<,>,>=}, sum_term, any;
    &__sum_b/0 : sum_term, {<=,=,!=,<,>,>=}, sum_term, any;
    &__nsum_h/0 : sum_term, {<=,=,!=,<,>,>=}, sum_term, any;
    &__nsum_b/0 : sum_term, {<=,=,!=,<,>,>=}, sum_term, any;
    &minimize/0 : at_term, directive;
    &maximize/0 : at_term, directive;
    &heuristic/0 : at_term, {=,<=,>=}, at_term, head;
    &show/0 : sum_term, directive;
    &distinct/0 : sum_term, head;
    &disjoint/0 : at_term, head;
    &dom/0 : dom_term, {=}, sum_term, head
}.
)";

//! CSP builder to use with the Clingcon::parse_theory function.
class AbstractConstraintBuilder {
  public:
    AbstractConstraintBuilder() = default;
    AbstractConstraintBuilder(AbstractConstraintBuilder &&) = delete;
    virtual ~AbstractConstraintBuilder() = default;

    //! Map a program to a solver literal.
    [[nodiscard]] virtual auto solver_literal(std::optional<lit_t> literal) -> lit_t = 0;
    //! Add a new solver literal.
    [[nodiscard]] virtual auto add_literal() -> lit_t = 0;
    //! Check whether the given solver literal is true.
    [[nodiscard]] virtual auto is_true(lit_t literal) -> bool = 0;
    //! Get the truth value of a literal.
    [[nodiscard]] virtual auto value(lit_t literal) -> std::optional<bool> = 0;
    //! Add a clause over solver literals.
    [[nodiscard]] virtual auto add_clause(Clingo::SolverLiteralSpan clause) -> bool = 0;
    //! Inform the builder that there is a show statement.
    virtual void add_show() = 0;
    //! Show variables with the given signature.
    virtual void show_signature(std::string_view name, size_t arity) = 0;
    //! Show the variable with the given name.
    //!
    //! This does not add the variable.
    virtual void show_variable(Clingo::Symbol name) = 0;
    //! Get the integer representing a variable.
    [[nodiscard]] virtual auto add_variable(Clingo::Symbol var) -> var_t = 0;
    //! Add a constraint.
    [[nodiscard]] virtual auto add_constraint(lit_t lit, CoVarVec const &elems, val_t rhs, bool strict) -> bool = 0;
    //! Make the literal true if and only if the variable has the given value.
    [[nodiscard]] virtual auto add_value(lit_t lit, var_t var, val_t value) -> bool = 0;
    //! Inform the builder that the sum is always equal to the given value.
    //!
    //! This just provides additional information. The constraints are still
    //! added.
    virtual void add_equality(CoVarVec const &elems, val_t rhs) = 0;
    //! Add a non-linear sum constraint.
    [[nodiscard]] virtual auto add_nonlinear(lit_t lit, val_t co_ab, var_t var_a, var_t var_b, val_t co_c, var_t var_c,
                                             val_t rhs, bool strict) -> bool = 0;
    //! Extend the level of the minimize constraint with the given priority.
    virtual void add_minimize(val_t co, var_t var, int priority) = 0;
    //! Add a directive to select variables and values to decide on.
    virtual void add_directive(Directive directive) = 0;
    //! Add a distinct constraint.
    [[nodiscard]] virtual auto add_distinct(lit_t lit, std::vector<std::pair<CoVarVec, val_t>> const &elems)
        -> bool = 0;
    //! Add a disjoint constraint.
    [[nodiscard]] virtual auto add_disjoint(lit_t lit, CoVarVec const &elems) -> bool = 0;
    //! Add a domain for the given variable.
    [[nodiscard]] virtual auto add_dom(lit_t lit, var_t var, IntervalSet<val_t> const &elems) -> bool = 0;
    //! Get an auxiliary variable for the given (variable, literal) pair.
    [[nodiscard]] virtual auto add_cond_var(var_t var, lit_t lit) -> std::pair<var_t, bool> = 0;
};

//! Combine coefficients of terms with the same variable and optionally drop
//! zero weights and sum up terms without a variable.
//!
//! This functions throws if there is a (potential) overflow.
[[nodiscard]] auto simplify(CoVarVec &vec, bool drop_zero = true) -> val_t;

using NodeCallback = std::function<void(Clingo::AST::Node ast)>;

//! State kept between calls to transform().
struct RewriteState {
    //! The number of objective directives rewritten so far.
    size_t directives = 0;
    //! The parameters of the current program part.
    std::vector<std::string> params;
};

//! Transform the given statement with csp constraints and pass it on to the
//! given callback.
//!
//! Optionally shifts constraints from rule bodies into heads of integrity
//! constraints if possible. The elements of theory atoms are rewritten to
//! obtain multiset semantics. The state has to be kept between calls for the
//! statements of a program to keep identical objective directives apart.
void transform(Clingo::Library const &lib, Clingo::AST::Node const &ast, RewriteState &state, NodeCallback const &cb,
               bool shift);

//! Parse the given theory passing the result to the given builder.
//!
//! This functions throws if there is a (potential) overflow.
[[nodiscard]] auto parse(Clingo::Library const &lib, AbstractConstraintBuilder &builder,
                         Clingo::TheoryBase theory_atoms) -> bool;

//! Check if the theory term has the given signature.
[[nodiscard]] auto match(Clingo::TheoryTerm const &term, std::string_view name, size_t arity) -> bool;

} // namespace Clingcon

#endif // CLINGCON_PARSING_H
