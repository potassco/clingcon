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

#include "clingcon/parsing.hh"

#include <algorithm>
#include <array>
#include <cassert>
#include <clingo/core.hh>
#include <functional>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>

namespace Clingcon {

namespace {

template <typename T = void> auto throw_syntax_error(char const *message = "Invalid Syntax") -> T {
    throw std::runtime_error(message);
}

void check_syntax(bool condition, char const *message = "Invalid Syntax") {
    if (!condition) {
        throw_syntax_error(message);
    }
}

[[nodiscard]] auto evaluate(Clingo::Library const &lib, Clingo::TheoryTerm const &term) -> Clingo::Symbol;

template <class F>
[[nodiscard]] auto evaluate(Clingo::Library const &lib, Clingo::TheoryTerm const &a, Clingo::TheoryTerm const &b, F f)
    -> Clingo::Symbol {
    auto const *message = "Invalid Syntax: arithmetic operations need integers";
    auto ea = evaluate(lib, a);
    check_syntax(ea.type() == Clingo::SymbolType::number, message);
    auto eb = evaluate(lib, b);
    check_syntax(eb.type() == Clingo::SymbolType::number, message);
    return Clingo::Number(f(ea.number(), eb.number()));
}

auto evaluate(Clingo::Library const &lib, Clingo::TheoryTerm const &term) -> Clingo::Symbol {
    check_syntax(!match(term, "@", 2), "Invalid Syntax: unexpected operator @");
    if (term.type() == Clingo::TheoryTermType::symbol) {
        auto name = term.name();
        if (name.starts_with('"') || name.starts_with('#')) {
            return Clingo::parse_term(lib, name); // strings, #inf, and #sup
        }
        return Clingo::Function(lib, name, {});
    }

    if (term.type() == Clingo::TheoryTermType::number) {
        return Clingo::Number(term.number());
    }

    if (match(term, "+", 2)) {
        return evaluate(lib, term.arguments().front(), term.arguments().back(), safe_add<val_t>);
    }
    if (match(term, "-", 2)) {
        return evaluate(lib, term.arguments().front(), term.arguments().back(), safe_sub<val_t>);
    }
    if (match(term, "*", 2)) {
        return evaluate(lib, term.arguments().front(), term.arguments().back(), safe_mul<val_t>);
    }
    if (match(term, "/", 2)) {
        return evaluate(lib, term.arguments().front(), term.arguments().back(), safe_div<val_t>);
    }
    if (match(term, "\\", 2)) {
        return evaluate(lib, term.arguments().front(), term.arguments().back(), safe_mod<val_t>);
    }
    if (match(term, "**", 2)) {
        return evaluate(lib, term.arguments().front(), term.arguments().back(), safe_pow<val_t>);
    }

    if (match(term, "-", 1)) {
        auto ea = evaluate(lib, term.arguments().front());
        if (ea.type() == Clingo::SymbolType::number) {
            return Clingo::Number(safe_inv(ea.number()));
        }
        if (ea.type() == Clingo::SymbolType::function && !ea.name().empty()) {
            return Clingo::Function(lib, ea.name(), ea.arguments(), !ea.is_positive());
        }
        return throw_syntax_error<Clingo::Symbol>("Invalid Syntax: invalid argument for unary minus");
    }

    check_syntax(!match(term, "..", 2), "Invalid Syntax: unexpected operator ..");

    if (term.type() == Clingo::TheoryTermType::tuple || term.type() == Clingo::TheoryTermType::function) {
        std::vector<Clingo::Symbol> args;
        args.reserve(term.arguments().size());
        for (auto const &arg : term.arguments()) {
            args.emplace_back(evaluate(lib, arg));
        }
        return term.type() == Clingo::TheoryTermType::tuple ? Clingo::Tuple(lib, args)
                                                            : Clingo::Function(lib, term.name(), args);
    }

    return throw_syntax_error<Clingo::Symbol>("Invalid Syntax: unexpected term");
}

//! Check if the given symbol can be the name of a variable.
auto is_name(Clingo::Symbol const &sym) -> bool {
    using enum Clingo::SymbolType;
    return sym.type() == function || sym.type() == string || sym.type() == tuple;
}

//! Evaluate a term that has to be the name of a variable.
auto evaluate_name(Clingo::Library const &lib, Clingo::TheoryTerm const &term) -> Clingo::Symbol {
    auto sym = evaluate(lib, term);
    check_syntax(is_name(sym), "Invalid Syntax: name of a variable expected");
    return sym;
}

using VarVec = std::vector<var_t>;
using NonlinearTerm = std::pair<val_t, VarVec>;
using NonlinearTermVec = std::vector<NonlinearTerm>;

void push_co(val_t co, CoVarVec &res) {
    res.emplace_back(co, INVALID_VAR);
}

void push_co(val_t co, NonlinearTermVec &res) {
    res.emplace_back(co, VarVec{});
}

void push_co_var(val_t co, var_t var, CoVarVec &res) {
    res.emplace_back(co, var);
}

void push_co_var(val_t co, var_t var, NonlinearTermVec &res) {
    res.emplace_back(co, VarVec{var});
}

void push_co_vars(val_t co, var_t l_var, var_t r_var, CoVarVec &res) {
    if (!is_valid_var(l_var)) {
        res.emplace_back(co, r_var);
    } else if (!is_valid_var(r_var)) {
        res.emplace_back(co, l_var);
    } else {
        throw_syntax_error("Invalid Syntax: only linear sum constraints are supported");
    }
}

void push_co_vars(val_t co, VarVec const &l_vars, VarVec const &r_vars, NonlinearTermVec &res) {
    auto vars = l_vars;
    vars.insert(vars.end(), r_vars.begin(), r_vars.end());
    std::ranges::sort(vars);
    res.emplace_back(co, std::move(vars));
}

// NOTE: no need for a good hash function
struct VectorHash {
    template <class T> [[maybe_unused]] auto operator()(std::vector<T> const &vec) const -> std::size_t {
        std::size_t ret = 0;
        for (auto &i : vec) {
            ret += std::hash<T>()(i);
        }
        return ret;
    }
};

auto is_constant(var_t var) -> bool {
    return !is_valid_var(var);
}

auto is_constant(VarVec const &vars) -> bool {
    return vars.empty();
}

//! Combine the coefficients of equal terms and move constants to the
//! right-hand side.
template <class Hash, class Term>
auto combine_terms(std::vector<std::pair<val_t, Term>> &vec, bool drop_zero) -> val_t {
    static thread_local std::unordered_map<Term, typename std::vector<std::pair<val_t, Term>>::iterator, Hash> seen;
    val_t rhs = 0;

    seen.clear();

    auto jt = vec.begin();
    for (auto it = jt, ie = vec.end(); it != ie; ++it) {
        auto &[co, term] = *it;
        if (drop_zero && co == 0) {
            continue;
        }
        if (is_constant(term)) {
            rhs = safe_sub(rhs, co);
        } else if (auto [kt, ins] = seen.try_emplace(term, jt); !ins) {
            kt->second->first = safe_add(kt->second->first, co);
        } else {
            if (it != jt) {
                *jt = *it;
            }
            ++jt;
        }
    }

    if (drop_zero) {
        jt = std::remove_if(vec.begin(), jt, [](auto &co_term) -> bool { return co_term.first == 0; });
    }

    vec.erase(jt, vec.end());

    return check_valid_value(rhs);
}

using Clingcon::simplify;

auto simplify(NonlinearTermVec &vec, bool drop_zero) -> val_t {
    auto rhs = combine_terms<VectorHash>(vec, drop_zero);
    for (auto const &[co, vars] : vec) {
        // Note: Constraints have at most one linear term. The coefficient of
        // the nonlinear term is handled specially during propagation to prevent
        // overflows.
        check_valid_value(co);
    }
    return rhs;
}

[[nodiscard]] auto add_constraint(AbstractConstraintBuilder &builder, lit_t literal, CoVarVec const &elements,
                                  val_t rhs, bool strict) -> bool {
    return builder.add_constraint(literal, elements, rhs, strict);
}

[[nodiscard]] auto add_constraint(AbstractConstraintBuilder &builder, lit_t literal, NonlinearTermVec const &elements,
                                  val_t rhs, bool strict) -> bool {
    var_t var_a{INVALID_VAR};
    var_t var_b{INVALID_VAR};
    val_t co_ab{0};
    var_t var_c{INVALID_VAR};
    val_t co_c{0};
    for (auto const &[co, vars] : elements) {
        check_syntax(vars.size() <= 2, "Invalid Syntax: nonlinear terms with more than 2 variables are not supported");
        if (vars.size() == 1) {
            check_syntax(co_c == 0, "Invalid Syntax: nonlinear sums can have at most one linear term");
            co_c = co;
            var_c = vars.front();
        }
        if (vars.size() == 2) {
            check_syntax(co_ab == 0, "Invalid Syntax: nonlinear sums can have at most one nonlinear term");
            co_ab = co;
            var_a = vars.front();
            var_b = vars.back();
        }
    }
    return builder.add_nonlinear(literal, co_ab, var_a, var_b, co_c, var_c, rhs, strict);
}

template <class TermVec, bool is_sum = true>
void parse_constraint_elem(Clingo::Library const &lib, AbstractConstraintBuilder &builder,
                           Clingo::TheoryTerm const &term, TermVec &res) {
    if constexpr (!is_sum) {
        if (match(term, "-", 2)) {
            auto args = term.arguments();

            auto a = evaluate(lib, args.front());
            if (a.type() == Clingo::SymbolType::number) {
                push_co(a.number(), res);
            } else {
                check_syntax(is_name(a), "Invalid Syntax: invalid difference constraint");
                push_co_var(1, builder.add_variable(a), res);
            }

            auto b = evaluate(lib, args.back());
            if (b.type() == Clingo::SymbolType::number) {
                push_co(safe_inv(b.number()), res);
            } else {
                check_syntax(is_name(b), "Invalid Syntax: invalid difference constraint");
                push_co_var(-1, builder.add_variable(b), res);
            }
        } else {
            throw_syntax_error("Invalid Syntax: invalid difference constraint");
        }
    } else if (term.type() == Clingo::TheoryTermType::number) {
        push_co(term.number(), res);
    } else if (match(term, "+", 2)) {
        auto args = term.arguments();
        parse_constraint_elem<TermVec>(lib, builder, args.front(), res);
        parse_constraint_elem<TermVec>(lib, builder, args.back(), res);
    } else if (match(term, "-", 2)) {
        auto args = term.arguments();
        parse_constraint_elem<TermVec>(lib, builder, args.front(), res);
        auto pos = res.size();
        parse_constraint_elem<TermVec>(lib, builder, args.back(), res);
        for (auto it = res.begin() + pos, ie = res.end(); it != ie; ++it) {
            it->first = safe_inv(it->first);
        }
    } else if (match(term, "-", 1)) {
        auto pos = res.size();
        parse_constraint_elem<TermVec>(lib, builder, term.arguments().front(), res);
        for (auto it = res.begin() + pos, ie = res.end(); it != ie; ++it) {
            it->first = safe_inv(it->first);
        }
    } else if (match(term, "*", 2)) {
        auto args = term.arguments();
        TermVec lhs, rhs; // NOLINT
        parse_constraint_elem<TermVec>(lib, builder, args.front(), lhs);
        parse_constraint_elem<TermVec>(lib, builder, args.back(), rhs);
        for (auto &[l_co, l_vars] : lhs) {
            for (auto &[r_co, r_vars] : rhs) {
                push_co_vars(safe_mul(l_co, r_co), l_vars, r_vars, res);
            }
        }
    } else if (match(term, "**", 2) || match(term, "/", 2) || match(term, "\\", 2)) {
        auto sym = evaluate(lib, term);
        assert(sym.type() == Clingo::SymbolType::number);
        push_co(sym.number(), res);
    } else if (term.type() == Clingo::TheoryTermType::symbol || term.type() == Clingo::TheoryTermType::function ||
               term.type() == Clingo::TheoryTermType::tuple) {
        push_co_var(1, builder.add_variable(evaluate_name(lib, term)), res);
    } else {
        throw_syntax_error("Invalid Syntax: invalid sum constraint");
    }
}

// Parses the given term of a theory element adding terms to the given vector.
//
// If the element has a condition, then variables are replaced by auxiliary
// ones that are zero if the condition is false.
[[nodiscard]] auto parse_conditional_elem(Clingo::Library const &lib, AbstractConstraintBuilder &builder,
                                          Clingo::TheoryElement const &element, Clingo::TheoryTerm const &term,
                                          CoVarVec &res) -> bool {
    auto cond_id = element.condition_id();
    auto cond_lit = builder.solver_literal(cond_id);
    auto truth = builder.value(cond_lit);
    if (truth == false) {
        return true;
    }
    auto n = res.size();
    parse_constraint_elem<CoVarVec>(lib, builder, term, res);
    if (truth == true) {
        return true;
    }
    assert(cond_id.has_value());
    for (auto &[co, var] : std::span(res).subspan(n)) {
        auto [aux, is_new] = builder.add_cond_var(var, cond_lit);
        if (is_new) {
            if (var == INVALID_VAR) {
                // cond_lit -> aux = 1
                if (!builder.add_constraint(cond_lit, {{1, aux}}, 1, false)) {
                    return false;
                }
                if (!builder.add_constraint(cond_lit, {{-1, aux}}, -1, false)) {
                    return false;
                }
            } else {
                // cond_lit -> aux = var
                if (!builder.add_constraint(cond_lit, {{1, aux}, {-1, var}}, 0, false)) {
                    return false;
                }
                if (!builder.add_constraint(cond_lit, {{-1, aux}, {1, var}}, 0, false)) {
                    return false;
                }
            }
            // -cond_lit -> aux = 0
            if (!builder.add_constraint(-cond_lit, {{1, aux}}, 0, false)) {
                return false;
            }
            if (!builder.add_constraint(-cond_lit, {{-1, aux}}, 0, false)) {
                return false;
            }
        }
        var = aux;
    }
    return true;
}

template <class TermVec, bool is_sum = true>
[[nodiscard]] auto parse_constraint_elems(Clingo::Library const &lib, AbstractConstraintBuilder &builder,
                                          std::span<Clingo::TheoryElement const> elements,
                                          Clingo::TheoryTerm const *rhs, TermVec &res) -> bool {
    check_syntax(is_sum || elements.size() == 1, "Invalid Syntax: invalid difference constraint");
    if constexpr (std::is_same_v<TermVec, CoVarVec> && is_sum) {
        for (auto const &element : elements) {
            auto tuple = element.tuple();
            check_syntax(!tuple.empty(), "Invalid Syntax: invalid sum constraint");
            if (!parse_conditional_elem(lib, builder, element, tuple.front(), res)) {
                return false;
            }
        }
    } else {
        for (auto const &element : elements) {
            auto tuple = element.tuple();
            check_syntax(!tuple.empty(), "Invalid Syntax: invalid constraint");
            check_syntax(element.condition().empty(), "Invalid Syntax: invalid constraint");
            parse_constraint_elem<TermVec, is_sum>(lib, builder, tuple.front(), res);
        }
    }

    if (rhs != nullptr) {
        if constexpr (is_sum) {
            auto pos = res.size();
            parse_constraint_elem<TermVec, is_sum>(lib, builder, *rhs, res);
            for (auto it = res.begin() + pos, ie = res.end(); it != ie; ++it) {
                it->first = safe_inv(it->first);
            }
        } else {
            auto term = evaluate(lib, *rhs);
            check_syntax(term.type() == Clingo::SymbolType::number, "Invalid Syntax: invalid difference constraint");
            push_co(safe_inv(term.number()), res);
        }
    }
    return true;
}

template <class TermVec>
[[nodiscard]] auto normalize_constraint(AbstractConstraintBuilder &builder, lit_t literal, TermVec const &elements,
                                        std::string_view op, val_t rhs, bool strict) -> bool {
    TermVec copy;
    TermVec const *elems = &elements;

    // rewrite '>', '<', and '>=' into '<='
    if (op == ">") {
        op = ">=";
        rhs = safe_add(rhs, 1);
    } else if (op == "<") {
        op = "<=";
        rhs = safe_sub(rhs, 1);
    }
    if (op == ">=") {
        op = "<=";
        rhs = safe_inv(rhs);
        copy.reserve(elements.size());
        for (auto const &[co, var] : elements) {
            copy.emplace_back(safe_inv(co), var);
        }
        elems = &copy;
    }

    if constexpr (std::is_same_v<TermVec, CoVarVec>) {
        // equalities that are facts can be used to restrict domains
        if (op == "=" && builder.is_true(literal) && elems->size() > 1) {
            builder.add_equality(*elems, rhs);
        }
        // a value that is excluded by a fact is removed from the domain
        auto excluded = (op == "!=" && builder.is_true(literal)) || (op == "=" && strict && builder.is_true(-literal));
        auto defined = op == "=" && strict && !builder.is_true(literal);
        if ((excluded || defined) && elems->size() == 1) {
            auto [co, var] = elems->front();
            assert(rhs % co == 0);
            auto value = rhs / co;
            if (defined && !excluded) {
                return builder.add_value(literal, var, value);
            }
            IntervalSet<val_t> domain;
            domain.add(MIN_VAL, value);
            domain.add(value + 1, MAX_VAL + 1);
            return builder.add_dom(TRUE_LIT, var, domain);
        }
    }

    // handle remaining '<=', '=', and '!='
    if (op == "<=") {
        if (strict && elems->size() == 1) {
            return add_constraint(builder, literal, *elems, rhs, true);
        }
        if (!builder.is_true(-literal) && !add_constraint(builder, literal, *elems, rhs, false)) {
            return false;
        }
    } else if (op == "=") {
        lit_t a, b; // NOLINT
        if (strict) {
            if (builder.is_true(literal)) {
                a = b = TRUE_LIT;
            } else {
                a = builder.add_literal();
                b = builder.add_literal();
            }

            // Note: this cannot fail because constraint normalization does not propagate
            if (!builder.add_clause(std::to_array({-literal, a}))) {
                return false;
            }
            if (!builder.add_clause(std::to_array({-literal, b}))) {
                return false;
            }
            if (!builder.add_clause(std::to_array({-a, -b, literal}))) {
                return false;
            }
            // Note: At least one of the inequalities holds. Without the clause,
            // this is only detected by propagating both of their negations,
            // which can enumerate the domains of the variables.
            if (!elems->empty() && !builder.add_clause(std::to_array({a, b}))) {
                return false;
            }
        } else {
            a = b = literal;
        }

        if (!normalize_constraint(builder, a, *elems, "<=", rhs, strict)) {
            return false;
        }
        if (!normalize_constraint(builder, b, *elems, ">=", rhs, strict)) {
            return false;
        }

        if (strict) {
            return true;
        }
    } else if (op == "!=") {
        if (strict) {
            return normalize_constraint(builder, -literal, *elems, "=", rhs, true);
        }

        auto a = builder.add_literal();
        auto b = builder.add_literal();

        if (!builder.add_clause(std::to_array({a, b, -literal}))) {
            return false;
        }
        if (!builder.add_clause(std::to_array({-a, -b}))) {
            return false;
        }

        if (!builder.add_clause(std::to_array({literal, -a}))) {
            return false;
        }
        if (!builder.add_clause(std::to_array({literal, -b}))) {
            return false;
        }

        if (!normalize_constraint(builder, a, *elems, "<", rhs, false)) {
            return false;
        }
        if (!normalize_constraint(builder, b, *elems, ">", rhs, false)) {
            return false;
        }
    }

    if (strict) {
        assert(op == "<=");
        return normalize_constraint(builder, -literal, *elems, ">", rhs, false);
    }

    return true;
}

// Check if equality can hold given the greatest common divisor of the
// coefficients.
template <class TermVec> [[nodiscard]] auto is_divisible(TermVec const &elements, val_t rhs) -> bool {
    auto divisor = gcd_coefficients(elements);
    return divisor == 0 || rhs % divisor == 0;
}

// Adds constraints from the given theory atom to the builder.
//
// If `is_sum` is true parses a sum constraint. Otherwise, it parses a
// difference constraint as supported by clingo-dl.
//
// Constraints are represented as a triple of a literal, its elements, and an
// upper bound.
template <class TermVec, bool is_sum = true>
[[nodiscard]] auto parse_constraint(Clingo::Library const &lib, AbstractConstraintBuilder &builder,
                                    Clingo::TheoryAtom const &atom, bool strict) -> bool {
    auto guard = atom.guard();
    check_syntax(guard.has_value(), "Invalid Syntax: relation expected");

    TermVec elements;
    val_t rhs{0};
    auto literal = builder.solver_literal(atom.literal());

    // combine coefficients
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
    if (!parse_constraint_elems<TermVec, is_sum>(lib, builder, atom.elements(), &guard->second, elements)) {
        return false;
    }
    rhs = simplify(elements, true);

    // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
    auto op = std::string_view{guard->first};
    if (op == "=" && !is_divisible(elements, rhs)) {
        return builder.add_clause(std::to_array({-literal}));
    }
    if (op == "!=" && !is_divisible(elements, rhs)) {
        return !strict || builder.add_clause(std::to_array({literal}));
    }

    return normalize_constraint(builder, literal, elements, op, rhs, strict);
}

// Splits a term of form `term@level` where the default level is zero.
[[nodiscard]] auto parse_level(Clingo::Library const &lib, Clingo::TheoryTerm const &term, char const *message)
    -> std::pair<Clingo::TheoryTerm, int> {
    if (!match(term, "@", 2)) {
        return {term, 0};
    }
    auto args = term.arguments();
    auto level = evaluate(lib, args.back());
    check_syntax(level.type() == Clingo::SymbolType::number, message);
    return {args.front(), level.number()};
}

// Parses minimize and maximize directives.
//
// Elements can have the form `term@priority`. The default priority is zero.
[[nodiscard]] auto parse_objective(Clingo::Library const &lib, AbstractConstraintBuilder &builder,
                                   Clingo::TheoryAtom const &atom, int factor) -> bool {
    CoVarVec elems;
    for (auto const &element : atom.elements()) {
        auto tuple = element.tuple();
        check_syntax(!tuple.empty(), "Invalid Syntax: invalid objective");
        auto [term, priority] =
            parse_level(lib, tuple.front(), "Invalid Syntax: priorities in objectives must be integers");
        elems.clear();
        if (!parse_conditional_elem(lib, builder, element, term, elems)) {
            return false;
        }
        // Note: There has to be a cost even if the conditions of all elements
        // are false. Otherwise, the same solutions could be enumerated over and
        // over again because the enumeration relies on improving costs.
        if (elems.empty()) {
            builder.add_minimize(0, INVALID_VAR, priority);
        }
        for (auto &[co, var] : elems) {
            builder.add_minimize(safe_mul(factor, co), var, priority);
        }
    }
    return true;
}

// Parses a key to order variables in a heuristic directive.
[[nodiscard]] auto parse_directive_key(Clingo::Library const &lib, Clingo::TheoryTerm const &term) -> DirectiveKey {
    auto sym = evaluate(lib, term);
    if (sym.type() == Clingo::SymbolType::number) {
        return {DirectiveKey::Type::Number, sym.number()};
    }
    if (sym.type() == Clingo::SymbolType::function && sym.arguments().empty()) {
        auto factor = sym.is_positive() ? 1 : -1;
        if (sym.name() == "size") {
            return {DirectiveKey::Type::Size, factor};
        }
        if (sym.name() == "min") {
            return {DirectiveKey::Type::Min, factor};
        }
        if (sym.name() == "max") {
            return {DirectiveKey::Type::Max, factor};
        }
    }
    return throw_syntax_error<DirectiveKey>(
        "Invalid Syntax: keys in heuristic directives must be integers, size, min, or max");
}

// Parses the values to try first in a heuristic directive.
[[nodiscard]] auto parse_directive_target(Clingo::Library const &lib, Clingo::TheoryAtom const &atom)
    -> std::pair<DirectiveTarget, val_t> {
    auto guard = atom.guard();
    if (!guard.has_value()) {
        return {DirectiveTarget::None, 0};
    }
    auto op = std::string_view{guard->first};
    auto sym = evaluate(lib, guard->second);
    if (op == "=" && sym.type() == Clingo::SymbolType::number) {
        return {DirectiveTarget::Value, check_valid_value(sym.number())};
    }
    if (sym.type() == Clingo::SymbolType::function && sym.arguments().empty() && sym.is_positive()) {
        if (op == "=" && sym.name() == "min") {
            return {DirectiveTarget::Min, 0};
        }
        if (op == "=" && sym.name() == "max") {
            return {DirectiveTarget::Max, 0};
        }
        if (op == "<=" && sym.name() == "mid") {
            return {DirectiveTarget::LowerHalf, 0};
        }
        if (op == ">=" && sym.name() == "mid") {
            return {DirectiveTarget::UpperHalf, 0};
        }
    }
    return throw_syntax_error<std::pair<DirectiveTarget, val_t>>(
        "Invalid Syntax: guards of heuristic directives must be = min, = max, = <integer>, <= mid, or >= mid");
}

// Parses heuristic directives.
//
// Elements have the form `variable@level, key, ..., key : condition`. The
// default level is zero. Since the elements are not rewritten, equal ones are
// just considered once.
void parse_heuristic(Clingo::Library const &lib, AbstractConstraintBuilder &builder, Clingo::TheoryAtom const &atom) {
    auto [target, value] = parse_directive_target(lib, atom);
    for (auto const &element : atom.elements()) {
        auto tuple = element.tuple();
        check_syntax(!tuple.empty(), "Invalid Syntax: invalid heuristic directive");
        auto [term, level] = parse_level(lib, tuple.front(), "Invalid Syntax: levels must be integers");
        auto name = evaluate_name(lib, term);
        std::vector<DirectiveKey> keys;
        for (auto const &key : tuple | std::views::drop(1)) {
            keys.emplace_back(parse_directive_key(lib, key));
        }
        std::vector<lit_t> condition;
        auto possible = true;
        for (auto lit : {builder.solver_literal(atom.literal()), builder.solver_literal(element.condition_id())}) {
            auto truth = builder.value(lit);
            possible = possible && truth != false;
            if (!truth.has_value()) {
                condition.emplace_back(lit);
            }
        }
        if (possible) {
            builder.add_directive({.level = level,
                                   .name = name,
                                   .keys = std::move(keys),
                                   .target = target,
                                   .value = value,
                                   .condition = std::move(condition)});
        }
    }
}

void parse_show_elem(Clingo::Library const &lib, AbstractConstraintBuilder &builder, Clingo::TheoryTerm const &term) {
    if (match(term, "/", 2)) {
        auto args = term.arguments();

        auto a = evaluate(lib, args.front());
        check_syntax(a.type() == Clingo::SymbolType::function && a.arguments().empty() && a.is_positive(),
                     "Invalid Syntax: invalid show statement");

        auto b = evaluate(lib, args.back());
        check_syntax(b.type() == Clingo::SymbolType::number && b.number() >= 0,
                     "Invalid Syntax: invalid show statement");

        builder.show_signature(a.name(), b.number());
    } else {
        builder.show_variable(evaluate_name(lib, term));
    }
}
void parse_show(Clingo::Library const &lib, AbstractConstraintBuilder &builder, Clingo::TheoryAtom const &atom) {
    builder.add_show();

    for (auto elem : atom.elements()) {
        check_syntax(elem.tuple().size() == 1 && elem.condition().empty(), "Invalid Syntax: invalid show statement");
        parse_show_elem(lib, builder, elem.tuple().front());
    }
}

[[nodiscard]] auto parse_dom_elem(Clingo::Library const &lib, Clingo::TheoryTerm const &term)
    -> std::pair<val_t, val_t> {
    if (match(term, "..", 2)) {
        auto args = term.arguments();

        auto a = evaluate(lib, args.front());
        check_syntax(a.type() == Clingo::SymbolType::number, "Invalid Syntax: invalid dom statement");

        auto b = evaluate(lib, args.back());
        check_syntax(b.type() == Clingo::SymbolType::number, "Invalid Syntax: invalid dom statement");

        return {a.number(), safe_add(b.number(), 1)};
    }

    auto a = evaluate(lib, term);
    check_syntax(a.type() == Clingo::SymbolType::number, "Invalid Syntax: invalid dom statement");

    return {a.number(), safe_add(a.number(), 1)};
}

[[nodiscard]] auto parse_dom(Clingo::Library const &lib, AbstractConstraintBuilder &builder,
                             Clingo::TheoryAtom const &atom) -> bool {
    IntervalSet<val_t> elements;
    for (auto elem : atom.elements()) {
        auto tuple = elem.tuple();
        check_syntax(tuple.size() == 1 && elem.condition().empty(), "Invalid Syntax: invalid dom statement");
        auto [l, r] = parse_dom_elem(lib, tuple.front());
        if (l < r) {
            check_valid_value(l);
            check_valid_value(safe_sub(r, 1));
            elements.add(l, r);
        }
    }

    auto guard = atom.guard();
    check_syntax(guard.has_value(), "Invalid Syntax: invalid dom statement");
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
    auto var = evaluate_name(lib, guard->second);

    return builder.add_dom(builder.solver_literal(atom.literal()), builder.add_variable(var), elements);
}

// Currently only distinct constraints in the head are supported. Supporting
// them in the body would also be possible where they should be strict.
[[nodiscard]] auto parse_distinct(Clingo::Library const &lib, AbstractConstraintBuilder &builder,
                                  Clingo::TheoryAtom const &atom) -> bool {
    std::vector<std::pair<CoVarVec, val_t>> elements;

    for (auto elem : atom.elements()) {
        auto tuple = elem.tuple();
        check_syntax(!tuple.empty() && elem.condition().empty(), "Invalid Syntax: invalid distinct statement");
        elements.emplace_back();
        auto &term = elements.back();
        parse_constraint_elem<CoVarVec>(lib, builder, tuple.front(), term.first);
        term.second = safe_inv(simplify(term.first));
    }

    return builder.add_distinct(builder.solver_literal(atom.literal()), elements);
}

//! Get a string representation of an atom for error messages.
//!
//! This removes the tags and terms added when rewriting the atom.
auto to_string(Clingo::TheoryAtom const &atom) -> std::string {
    auto name = atom.name().to_string();
    if (name.starts_with("__")) {
        name = name.substr(2, name.size() - 4);
    }
    auto res = "&" + name + " {";
    auto const *sep = " ";
    for (auto const &elem : atom.elements()) {
        auto str = elem.to_string();
        // Note: Only elements of heuristic directives have more than one term.
        if (auto tuple = elem.tuple(); tuple.size() > 1 && name != "heuristic") {
            auto pos = tuple.front().to_string().size();
            size_t size = 0;
            for (auto const &term : tuple | std::views::drop(1)) {
                size += 1 + term.to_string().size();
            }
            str.erase(pos, size);
        }
        res += sep + str;
        sep = "; ";
    }
    res += " }";
    if (auto guard = atom.guard(); guard.has_value()) {
        res += " " + std::string{guard->first} + " " + guard->second.to_string();
    }
    return res;
}

[[nodiscard]] auto parse_disjoint(Clingo::Library const &lib, AbstractConstraintBuilder &builder,
                                  Clingo::TheoryAtom const &atom) -> bool {
    DisjointElementVec elements;
    CoVarVec start;

    for (auto elem : atom.elements()) {
        auto tuple = elem.tuple();
        check_syntax(!tuple.empty() && elem.condition().empty(), "Invalid Syntax: invalid disjoint statement");
        check_syntax(match(tuple.front(), "@", 2), "Invalid Syntax: invalid disjoint statement");
        auto args = tuple.front().arguments();
        auto val = evaluate(lib, args.back());
        check_syntax(val.type() == Clingo::SymbolType::number, "Invalid Syntax: invalid disjoint statement");
        if (val.number() > 0) {
            start.clear();
            parse_constraint_elem<CoVarVec>(lib, builder, args.front(), start);
            auto offset = check_valid_value(safe_inv(simplify(start, true)));
            check_syntax(start.empty() || (start.size() == 1 && start.front().first == 1),
                         "Invalid Syntax: start of an interval must have form x, x+c, or c");
            elements.push_back({.weight = check_valid_value(val.number()),
                                .var = start.empty() ? INVALID_VAR : start.front().second,
                                .offset = offset});
        }
    }

    return builder.add_disjoint(builder.solver_literal(atom.literal()), elements);
}

//! Add the constraint or directive represented by the given atom.
[[nodiscard]] auto parse_atom(Clingo::Library const &lib, AbstractConstraintBuilder &builder,
                              Clingo::TheoryAtom const &atom) -> bool {
    auto name = atom.name();
    if (match(name, "__sum_h", 0) || match(name, "__sum_b", 0)) {
        return parse_constraint<CoVarVec>(lib, builder, atom, match(name, "__sum_b", 0));
    }
    if (match(name, "__diff_h", 0) || match(name, "__diff_b", 0)) {
        return parse_constraint<CoVarVec, false>(lib, builder, atom, match(name, "__diff_b", 0));
    }
    if (match(name, "__nsum_h", 0) || match(name, "__nsum_b", 0)) {
        return parse_constraint<NonlinearTermVec>(lib, builder, atom, match(name, "__nsum_b", 0));
    }
    if (match(name, "distinct", 0)) {
        return parse_distinct(lib, builder, atom);
    }
    if (match(name, "disjoint", 0)) {
        return parse_disjoint(lib, builder, atom);
    }
    if (match(name, "dom", 0)) {
        return parse_dom(lib, builder, atom);
    }
    if (match(name, "minimize", 0)) {
        return parse_objective(lib, builder, atom, 1);
    }
    if (match(name, "maximize", 0)) {
        return parse_objective(lib, builder, atom, -1);
    }
    if (match(name, "heuristic", 0)) {
        parse_heuristic(lib, builder, atom);
    } else if (match(name, "show", 0)) {
        parse_show(lib, builder, atom);
    }
    return true;
}

} // namespace

auto simplify(CoVarVec &vec, bool drop_zero) -> val_t {
    auto rhs = combine_terms<std::hash<var_t>>(vec, drop_zero);
    // Note: There has to be room to subtract the sum from any valid bound.
    sum_t min = MIN_VAL;
    sum_t max = MAX_VAL;
    for (auto co_var : vec) {
        check_valid_value(co_var.first);
        min = safe_add<sum_t>(min, safe_mul<sum_t>(co_var.first, co_var.first > 0 ? MIN_VAL : MAX_VAL));
        max = safe_add<sum_t>(max, safe_mul<sum_t>(co_var.first, co_var.first > 0 ? MAX_VAL : MIN_VAL));
    }

    return rhs;
}

auto parse(Clingo::Library const &lib, AbstractConstraintBuilder &builder, Clingo::TheoryBase theory_atoms) -> bool {
    return std::ranges::all_of(theory_atoms, [&](auto const &atom) -> bool {
        try {
            return parse_atom(lib, builder, atom);
        } catch (std::runtime_error const &e) {
            throw std::runtime_error(std::string{e.what()} + "\n  in " + to_string(atom));
        }
    });
}

[[nodiscard]] auto match(Clingo::TheoryTerm const &term, std::string_view name, size_t arity) -> bool {
    return (term.type() == Clingo::TheoryTermType::symbol && term.name() == name && arity == 0) ||
           (term.type() == Clingo::TheoryTermType::function && term.name() == name && term.arguments().size() == arity);
}

} // namespace Clingcon
