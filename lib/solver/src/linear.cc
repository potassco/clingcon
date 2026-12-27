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

#include "clingcon/constraints.hh"
#include "clingcon/view.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <tuple>

namespace Clingcon {

namespace {

//! Common functionality of the states of sum and minimize constraints.
//!
//! Both restrict sums of form `a_0*x_0 + ... + a_n * x_n` by an upper bound. The
//! coefficients and the bound of a minimize constraint with multiple levels are
//! vectors, which are compared lexicographically. Furthermore, the bound of a
//! minimize constraint depends on the best solution found so far.
//! Hence, clauses learned from the constraint are only valid during the current
//! solve step.
template <typename T> class LinearConstraintState : public AbstractConstraintState {
    static constexpr bool tagged = std::is_same_v<T, MinimizeConstraint>;

  public:
    explicit LinearConstraintState(T &constraint) : constraint_{constraint} {}

    // Note: Bounds of minimize constraints change between solve calls.
    [[nodiscard]] auto removable() const -> bool override { return !tagged; }

    auto constraint() -> T & override { return constraint_; }

    //! The constraint only has to be propagated if its lower bound changes.
    [[nodiscard]] auto update([[maybe_unused]] Solver &solver, val_t i, bool lower) -> bool override {
        return (i > 0) == lower;
    }

  protected:
    //! Add a clause that has been derived from the constraint.
    [[nodiscard]] static auto add_clause_(AbstractClauseCreator &cc, std::vector<lit_t> const &clause) -> bool {
        return cc.add_clause(clause, tagged ? Clingo::ClauseFlags::tag : Clingo::ClauseFlags::none);
    }

    //! Propagate the upper bounds of the given elements.
    //!
    //! The slack is the difference between the upper bound of the sum and the
    //! sum of the lower bounds of its elements and has to be non-negative. The
    //! order values are propagated in such a way that the slack stays
    //! non-negative. The trick here is that we can use the ordering of
    //! variables to restrict the number of propagations. For example, for
    //! positive coefficients, we just have to enforce the smallest order
    //! variable that would make the slack non-negative.
    //!
    //! The given function adds literals to reasons that are necessary to obtain
    //! the upper bound of the sum.
    template <class E, class S, class F>
    [[nodiscard]] auto propagate_(Solver &solver, AbstractClauseCreator &cc, E const &elements, S const &slack,
                                  F explain) -> bool {
        for (auto [co, var] : elements) {
            // Note: This is performance critical. The result is handled in the
            // lambda to dispatch over the views just once.
            if (!with_view(solver.var_state(var), co, [&, var = var](auto view, auto co) -> bool {
                    auto tightened = propagate_bound_(solver, cc, elements, slack, explain, var, view, co);
                    // Note: Minimize constraints are excluded because their bounds change.
                    if constexpr (!tagged) {
                        if (tightened.has_value() && *tightened) [[unlikely]] {
                            return check_cycle_(solver, cc, var, !view.negated);
                        }
                    }
                    return tightened.has_value();
                })) {
                return false;
            }
        }
        return true;
    }

    //! Add literals explaining why the lower bound of the sum over the given
    //! elements is too large.
    //!
    //! The slack has to be negative. The given variable is ignored.
    template <class E, class S>
    [[nodiscard]] static auto add_reason_(Solver &solver, AbstractClauseCreator &cc, E const &elements, S slack,
                                          std::vector<lit_t> &reason, var_t ignore = INVALID_VAR) -> bool {
        assert(is_negative(slack));
        if constexpr (std::is_same_v<S, sum_t>) {
            // Note: There is nothing to refine if the slack is -1.
            if (slack < -1 && solver.config().refine_reasons() && cc.assignment().decision_level() > 0) {
                return add_short_reason_(solver, cc, elements, slack, reason, ignore);
            }
        }
        for (auto [co, var] : elements) {
            if (var != ignore && !add_literal_(solver, cc, slack, var, co, reason)) {
                return false;
            }
        }
        return true;
    }

    T &constraint_; // NOLINT

  private:
    //! Add literals explaining why the lower bound of the sum over the given
    //! elements is too large without unnecessary literals.
    //!
    //! Each literal increases the lower bound of the sum by some cost. The
    //! slack is first used to drop literals. What remains is used to refine
    //! the other ones.
    //!
    //! Literals from later decision levels are dropped first and, among them,
    //! the ones with the smallest costs. Just considering costs drops more
    //! literals but turned out to be worse on some benchmarks.
    template <class E>
    [[nodiscard]] static auto add_short_reason_(Solver &solver, AbstractClauseCreator &cc, E const &elements,
                                                sum_t slack, std::vector<lit_t> &reason, var_t ignore) -> bool {
        auto ass = cc.assignment();
        auto &terms = solver.temp_terms();
        for (auto [co, var] : elements) {
            if (var == ignore) {
                continue;
            }
            with_view(solver.var_state(var), co, [&, co = co, var = var](auto view, sum_t view_co) -> void {
                if (view.lower() > view.min()) {
                    auto lit = view.get_literal(solver, cc, view.lower() - 1);
                    auto cost = view_co * (static_cast<sum_t>(view.lower()) - view.min());
                    terms.push_back({co, var, cost, ass.level(lit)});
                }
            });
        }
        std::ranges::sort(terms, [](auto const &a, auto const &b) -> bool {
            return std::tie(b.level, a.cost, a.var) < std::tie(a.level, b.cost, b.var);
        });
        for (auto &term : terms) {
            if (slack + term.cost < 0) {
                slack += term.cost;
                term.cost = 0;
                ++solver.statistics().refined_reason;
            }
        }
        return std::ranges::all_of(terms, [&](auto const &term) -> bool {
            return term.cost == 0 || add_literal_(solver, cc, slack, term.var, term.co, reason);
        });
    }

    //! Propagate the upper bound of the given element.
    //!
    //! Returns whether the bound has been tightened or nothing if propagation
    //! fails.
    template <class E, class S, class F, class C>
    [[nodiscard]] static auto propagate_bound_(Solver &solver, AbstractClauseCreator &cc, E const &elements,
                                               S const &slack, F &explain, var_t var, C co) -> std::optional<bool> {
        return with_view(solver.var_state(var), co, [&](auto view, auto co) -> std::optional<bool> {
            return propagate_bound_(solver, cc, elements, slack, explain, var, view, co);
        });
    }

    //! Propagate the upper bound of the given view.
    template <class E, class S, class F, class V, class C>
    [[nodiscard]] static auto propagate_bound_(Solver &solver, AbstractClauseCreator &cc, E const &elements,
                                               S const &slack, F &explain, var_t var, V view, C co)
        -> std::optional<bool> {
        auto ass = cc.assignment();

        // no value violates the constraint
        if (fits(co, static_cast<sum_t>(view.upper()) - view.lower(), slack)) {
            return false;
        }

        // calculate the first value that violates the constraint
        //
        // Note: The upper bound violates the constraint. Hence, the values
        // below are representable.
        auto bound = view.floor(static_cast<val_t>(view.lower() + max_multiple(co, slack)));
        auto delta = static_cast<sum_t>(view.next(bound)) - view.lower();
        assert(!fits(co, delta, slack) && fits(co, static_cast<sum_t>(bound) - view.lower(), slack));

        // the literal has already been propagated
        if (view.has_literal(bound) && ass.is_true(view.get_literal(solver, cc, bound))) {
            return false;
        }

        // build the reason
        auto &reason = solver.temp_reason();
        explain(reason);
        auto violated = slack;
        add_multiple(violated, co, -delta);
        if (!add_reason_(solver, cc, elements, std::move(violated), reason, var)) {
            return std::nullopt;
        }

        // append the consequence
        auto lit = view.update_literal(solver, cc, bound, reason.empty() && !tagged);
        reason.emplace_back(lit);

        // propagate the clause
        if (!add_clause_(cc, reason)) {
            return std::nullopt;
        }

        // Literals might not be propagated on level 0.
        assert(ass.is_true(lit) || ass.decision_level() == 0);
        if (!solver.update_bound(cc, lit)) {
            return std::nullopt;
        }
        return true;
    }

    //! Record that the constraint tightened the given bound and check if there
    //! is a cycle of constraints that keep tightening it.
    //!
    //! In this case, the sum of the constraints on the cycle is propagated.
    //! Returns false if propagation fails.
    [[nodiscard]] auto check_cycle_(Solver &solver, AbstractClauseCreator &cc, var_t var, bool upper) -> bool {
        auto ass = cc.assignment();
        auto limit = solver.config().cycle_limit();
        if (limit == 0 || !solver.cycle_detector().record(var, upper, constraint_, ass.decision_level(), limit)) {
            return true;
        }
        auto cycle = solver.cycle_detector().find(ass, var, upper);
        if (!cycle.has_value()) {
            return true;
        }
        auto explain = [&](std::vector<lit_t> &reason) -> void {
            for (auto const *constraint : cycle->constraints) {
                if (!ass.is_fixed(constraint->literal())) {
                    reason.emplace_back(-constraint->literal());
                }
            }
        };
        // Note: Using a constraint instead of its elements is important for
        // performance. There are no further instances of the functions below,
        // which would keep the compiler from inlining them where it matters.
        auto sum = SumConstraint::create(TRUE_LIT, cycle->rhs, cycle->elements, false);
        auto slack = sum->rhs() - calculate_bounds(solver, *sum).first;
        if (slack < 0) {
            ++solver.statistics().cycles;
            auto &reason = solver.temp_reason();
            explain(reason);
            // Note: During initialization, clauses are added later. Propagating
            // stops tightening bounds right away.
            return add_reason_(solver, cc, *sum, slack, reason) && add_clause_(cc, reason) && cc.propagate();
        }
        auto found = false;
        for (auto [co, var] : *sum) {
            auto tightened = propagate_bound_(solver, cc, *sum, slack, explain, var, co);
            if (!tightened.has_value()) {
                return false;
            }
            found = found || *tightened;
        }
        solver.statistics().cycles += found ? 1 : 0;
        return true;
    }

    //! Add the reason literal for the given variable unless it is fixed.
    template <class S, class C>
    [[nodiscard]] static auto add_literal_(Solver &solver, AbstractClauseCreator &cc, S &slack, var_t var, C co,
                                           std::vector<lit_t> &reason) -> bool {
        return with_view(solver.var_state(var), co, [&](auto view, auto co) -> bool {
            // Note: The initial bound always holds. Checking this first is
            // important because this is the case for a lot of variables.
            if (view.lower() <= view.min()) {
                return true;
            }
            auto [ret, lit] = calculate_reason_(solver, cc, slack, view, co);
            if (ret && !cc.assignment().is_fixed(lit)) {
                reason.emplace_back(lit);
            }
            return ret;
        });
    }

    //! Calculate a literal explaining the lower bound of the given view.
    //!
    //! If there is enough slack, literals for smaller bounds can be used. The
    //! slack is adjusted accordingly but always stays negative. The false
    //! literal is returned if no explanation is necessary.
    template <class S, class V, class C>
    [[nodiscard]] static auto calculate_reason_(Solver &solver, AbstractClauseCreator &cc, S &slack, V view, C co)
        -> std::pair<bool, lit_t> {
        auto ass = cc.assignment();
        sum_t current = view.lower();
        // the direct reason literal
        auto lit = view.get_literal(solver, cc, static_cast<val_t>(current - 1));
        assert(ass.is_false(lit));
        if (!solver.config().refine_reasons() || fits(co, -1, slack) || ass.decision_level() == 0) {
            return {true, lit};
        }

        // the smallest bound for which the slack stays negative
        auto value = std::max<sum_t>(current + max_multiple(co, slack) + 1, view.min());
        assert(value < current);
        value = view.next(static_cast<val_t>(value - 1));
        // The literal can be dropped if the initial bound is enough.
        //
        // Note: This is important for multiple levels because variables on
        // lower levels are often irrelevant. For sums over integers, such
        // literals have already been dropped.
        if (value == view.min()) {
            ++solver.statistics().refined_reason;
            add_multiple(slack, co, current - value);
            assert(is_negative(slack));
            return {true, -TRUE_LIT};
        }

        bool ret = true;
        uint64_t found = 0;
        // refine reason literal
        if (auto olit = view.order_lit_ge(static_cast<val_t>(value - 1));
            olit.has_value() && view.next(olit->second) < current) {
            found = 1;
            add_multiple(slack, co, current - view.next(olit->second));
            assert(is_negative(slack));
            current = view.next(olit->second);
            // Note: The literal might have been introduced and made true
            // during constraint propagation. Furthermore, it can be unassigned
            // if the bound has just been updated by another constraint.
            if (!ass.is_false(olit->first)) {
                ret = cc.add_clause(std::to_array({lit, -olit->first}));
            }
            lit = olit->first;
        }
        // introduce reason literal
        // Note: It is important to imply literals by the smallest available
        // literal to keep the state consistent. Furthermore, we only introduce
        // literals implied on the current decision level to avoid
        // backtracking.
        if (ret && solver.config().refine_introduce() && ass.level(lit) == ass.decision_level() && value < current) {
            ++solver.statistics().introduced_reason;
            found = 1;
            add_multiple(slack, co, current - value);
            assert(is_negative(slack));
            auto refined = view.get_literal(solver, cc, static_cast<val_t>(value - 1));
            assert(!ass.is_true(refined));
            ret = ass.is_false(refined) || cc.add_clause(std::to_array({lit, -refined}));
            lit = refined;
        }

        solver.statistics().refined_reason += found;
        assert(!ret || ass.is_false(lit));
        return {ret, lit};
    }
};

//! Capture the state of a sum constraint.
class SumConstraintState final : public LinearConstraintState<SumConstraint> {
  public:
    using LinearConstraintState::LinearConstraintState;

    [[nodiscard]] auto propagation_size() const -> size_t override { return constraint_.size(); }

    void attach(Solver &solver) override {
        for (auto [co, var] : constraint_) {
            solver.add_var_watch(var, co, *this);
        }
    }

    //! This function propagates a constraint that became active because its
    //! associated literal became true or because the bound of one of its
    //! variables changed.
    //!
    //! The function returns false if propagation fails, true otherwise.
    [[nodiscard]] auto propagate(Solver &solver, AbstractClauseCreator &cc) -> bool override {
        auto ass = cc.assignment();
        auto clit = constraint_.literal();
        assert(!ass.is_false(clit));

        // skip constraints that cannot become false
        auto [lower, upper] = calculate_bounds(solver, constraint_);
        if (upper <= constraint_.rhs()) {
            solver.mark_inactive(*this);
            return true;
        }
        auto slack = constraint_.rhs() - lower;

        // this is necessary to correctly handle empty constraints (and do
        // propagation of false constraints)
        if (slack < 0) {
            auto &reason = solver.temp_reason();
            if (!add_reason_(solver, cc, constraint_, slack, reason)) {
                return false;
            }
            reason.emplace_back(-clit);
            solver.mark_inactive(*this);
            return add_clause_(cc, reason);
        }

        return !ass.is_true(clit) ||
               propagate_(solver, cc, constraint_, slack, [&](std::vector<lit_t> &reason) -> void {
                   if (!ass.is_fixed(-clit)) {
                       reason.emplace_back(-clit);
                   }
               });
    }

    [[nodiscard]] auto check_solution(Solver const &solver) const -> bool override {
        sum_t lhs = 0;
        for (auto [co, var] : constraint_) {
            lhs += static_cast<sum_t>(co) * solver.get_value(var);
        }
        return lhs <= constraint_.rhs();
    }

    [[nodiscard]] auto copy() const -> UniqueConstraintState override {
        return UniqueConstraintState{new SumConstraintState(*this)};
    }

    //! Translate a constraint to clauses or weight constraints.
    [[nodiscard]] auto translate(Config const &config, Solver &solver, InitClauseCreator &cc,
                                 [[maybe_unused]] Additions &added) -> Translation override {
        auto ass = cc.assignment();

        sum_t rhs = constraint_.rhs();
        auto [lower_bound, upper_bound] = calculate_bounds(solver, constraint_);
        if (ass.is_false(constraint_.literal()) || upper_bound <= rhs) {
            return Translation::remove;
        }

        auto lower = rhs - lower_bound;
        auto upper = rhs - upper_bound;

        // Note: otherwise propagation is broken
        assert(lower >= 0);

        auto fits_clauses = [&](uint64_t limit) -> bool {
            return cc.statistics().translate_clauses < config.clause_limit_total() &&
                   clause_estimate_(solver, lower, upper, limit);
        };

        // Note: Splitting is most effective if all constraints over the same
        // variables are split. Hence, it takes precedence over weight
        // constraints.
        if (is_long_(config, constraint_.size()) && !fits_clauses(config.clause_limit()) &&
            split_(config, solver, added)) {
            return Translation::remove;
        }

        // translation to weight constraints
        // Note: A few clauses usually propagate faster than a weight constraint.
        auto prefer_limit = std::min<uint64_t>(config.prefer_clause_limit(), config.clause_limit());
        if (literal_variable_ratio_(solver, lower) <= config.weight_constraint_ratio() && weights_fit_(solver, lower) &&
            (config.literals_only || !fits_clauses(prefer_limit))) {
            return weight_translate_(solver, cc, lower) ? Translation::remove : Translation::conflict;
        }

        // translation to clauses
        if (fits_clauses(config.clause_limit())) {
            if (!clause_translate_(solver, cc, lower, upper, config.literals_only)) {
                return Translation::conflict;
            }
            return config.literals_only ? Translation::keep : Translation::remove;
        }

        return Translation::keep;
    }

  private:
    //! Check if constraints with the given number of variables should be split.
    static auto is_long_(Config const &config, size_t size) -> bool {
        // Note: Splitting has to result in shorter constraints.
        constexpr uint32_t min_limit = 3;
        return config.split_limit() > 0 && size > std::max(config.split_limit(), min_limit);
    }

    //! Split long constraints introducing variables for partial sums.
    //!
    //! A sum over n variables is split into about sqrt(n) partial sums. The
    //! variables are determined by the partial sums. Hence, the solutions stay
    //! the same. Both the resulting constraint and the ones for the partial sums
    //! are translated afterward and can be split again.
    //!
    //! Partial sums are normalized so that they can be shared. In particular,
    //! constraints and their negations use the same variables.
    //!
    //! The function returns false if the constraint is short enough or there are
    //! partial sums that are not representable.
    auto split_(Config const &config, Solver &solver, Additions &added) const -> bool {
        CoVarVec elems;
        sum_t rhs = constraint_.rhs();
        for (auto [co, var] : constraint_) {
            if (auto const &vs = solver.var_state(var); vs.is_assigned()) {
                rhs -= static_cast<sum_t>(co) * vs.lower_bound();
            } else {
                elems.emplace_back(co, var);
            }
        }
        if (!is_long_(config, elems.size()) || rhs < MIN_VAL || rhs > MAX_VAL) {
            return false;
        }

        // Note: This way, constraints over the same variables are split alike.
        std::ranges::sort(elems, {}, &co_var_t::second);

        auto size = static_cast<size_t>(std::ceil(std::sqrt(elems.size())));
        auto num_parts = (elems.size() + size - 1) / size;
        std::vector<std::pair<val_t, CoVarVec>> parts;
        for (size_t i = 0; i != num_parts; ++i) {
            auto offset = [&](size_t i) -> auto {
                return elems.begin() + static_cast<ptrdiff_t>(i * elems.size() / num_parts);
            };
            auto &[co, part] = parts.emplace_back(0, CoVarVec{offset(i), offset(i + 1)});
            co = divide_by_gcd(part);
            if (part.front().first < 0) {
                co = -co;
                for (auto &co_var : part) {
                    co_var.first = -co_var.first;
                }
            }
            auto [lower, upper] = calculate_bounds(solver, part);
            if (lower < MIN_VAL || upper > MAX_VAL) {
                return false;
            }
        }

        CoVarVec sums;
        for (auto const &[co, part] : parts) {
            auto [it, inserted] = added.sums.try_emplace(part, INVALID_VAR);
            if (inserted) {
                it->second =
                    add_sum_variable(config, solver, part, 0, values_(config, solver, part), added.constraints);
            }
            sums.emplace_back(co, it->second);
        }
        added.constraints.emplace_back(
            SumConstraint::create(constraint_.literal(), static_cast<val_t>(rhs), sums, config.sort_constraints));
        return true;
    }

    //! Get the values of the given partial sum.
    //!
    //! If there are too many gaps, just the bounds are considered.
    static auto values_(Config const &config, Solver &solver, CoVarVec const &elems) -> IntervalSet<sum_t> {
        IntervalSet<sum_t> values;
        values.add(0, 1);
        uint64_t budget = config.domain_limit();
        auto exact = std::ranges::all_of(elems, [&](auto const &co_var) -> bool {
            return add_term(values, {co_var.first, solver.var_state(co_var.second).values()}, budget);
        });
        if (!exact) {
            auto [lower, upper] = calculate_bounds(solver, elems);
            values = {};
            values.add(lower, upper + 1);
        }
        return values;
    }

    //! Call the given function with the views, coefficients, and value ranges
    //! relevant for the translation to a weight constraint.
    //!
    //! For values in the half-open range starting with the lower bound of the
    //! view, order literals are necessary. Exceeding the last value violates
    //! the constraint given the lower bounds of the other views.
    template <class F> void visit_ranges_(Solver &solver, sum_t slack, F f) const {
        for (auto [co, var] : constraint_) {
            with_view(solver.var_state(var), co, [&](auto view, sum_t co) -> void {
                f(view, co, std::min<sum_t>(view.lower() + floordiv<sum_t>(slack, co) + 1, view.upper()));
            });
        }
    }

    //! Estimate the size of the translation in terms of the number of literals
    //! necessary for the weight constraint.
    auto literal_variable_ratio_(Solver &solver, sum_t slack) const -> double {
        sum_t n = 0;
        sum_t estimate = 0;
        visit_ranges_(solver, slack, [&](auto view, sum_t, sum_t end) -> void {
            if (view.lower() != view.upper()) {
                n += 1;
            }
            estimate += view.count(view.lower(), static_cast<val_t>(end));
        });
        return n > 0 ? static_cast<double>(estimate) / static_cast<double>(n) : 0;
    }

    //! Call the given function with the values and weights of the literals in
    //! the weight constraint.
    //!
    //! If the value of a view exceeds the passed one, it is at least the next
    //! value in the domain, which gives the weight. Weights exceeding the slack
    //! violate the constraint alone and can be reduced.
    template <class V, class F> static void visit_weights_(V view, sum_t co, sum_t end, sum_t slack, F f) {
        for (auto value = view.lower(); value < end;) {
            auto next = view.next(value);
            f(value, std::min(co * (static_cast<sum_t>(next) - value), slack + 1));
            value = next;
        }
    }

    //! Check if the sum of weights is in the range supported by clasp.
    //!
    //! Note: If all weights are equal, clasp divides the sum by the weight
    //! rounding up. The intermediate result can overflow. Hence, there has to
    //! be room for one more weight.
    auto weights_fit_(Solver &solver, sum_t slack) const -> bool {
        constexpr sum_t max = std::numeric_limits<val_t>::max();
        sum_t sum = 0;
        sum_t largest = 0;
        visit_ranges_(solver, slack, [&](auto view, sum_t co, sum_t end) -> void {
            visit_weights_(view, co, end, slack, [&](val_t, sum_t weight) -> void {
                sum = std::min(max, sum + weight);
                largest = std::max(largest, weight);
            });
        });
        return slack < max && sum + largest < max;
    }

    //! Translate the constraint to a weight constraint.
    auto weight_translate_(Solver &solver, InitClauseCreator &cc, sum_t slack) const -> bool {
        std::vector<Clingo::WeightedLiteral> wlits;
        visit_ranges_(solver, slack, [&](auto view, sum_t co, sum_t end) -> void {
            visit_weights_(view, co, end, slack, [&](val_t value, sum_t weight) -> void {
                wlits.emplace_back(-view.get_literal(solver, cc, value), static_cast<val_t>(weight));
            });
        });
        // Note: For strict constraints, we can actually use the equivalence
        // here and only add one weight constraint instead of two. In the
        // current system design, this requires storing the weight constraints
        // and detect complementary constraints. It might be a good idea in
        // general to add translation constraints later because we can run into
        // the problem of successively adding variables and constraints here.
        return cc.add_weight_constraint(constraint_.literal(), wlits, static_cast<val_t>(slack),
                                        Clingo::WeightConstraintType::implication_right);
    }

    //! Traverse the clauses representing the constraint.
    //!
    //! Each clause stands for a minimal set of upper bounds of which one has to
    //! hold. The function selects bounds in the order of the variables in the
    //! constraint until the lower bound of the sum exceeds the
    //! right-hand-side if all of them are violated.
    //!
    //! Parameters lower and upper are the differences between the
    //! right-hand-side and the lower and upper bound of the sum, respectively.
    //!
    //! The function uses the following callbacks, where the traversal stops if
    //! one of the ones returning a Boolean returns false:
    //! - `expand(n) -> bool`: there are n bounds to select from for the next
    //!   variable,
    //! - `select(i, value) -> void`: the i-th view has to be less than or equal
    //!   to the value, and
    //! - `clause(n) -> bool`: the bounds selected for the first n variables
    //!   form a clause.
    template <class Expand, class Select, class Clause>
    [[nodiscard]] auto traverse_clauses_(Solver &solver, sum_t lower, sum_t upper, Expand expand, Select select,
                                         Clause clause) const -> bool {
        struct Node {
            size_t index; //!< index of the variable
            sum_t first;  //!< smallest bound to select
            sum_t last;   //!< largest (and next) bound to select
            sum_t lower;  //!< value of parameter lower before selecting a bound
            sum_t upper;  //!< value of parameter upper before selecting a bound
        };
        std::vector<Node> todo;

        auto push = [&](size_t index, sum_t lower, sum_t upper) -> bool {
            assert(lower >= 0 && upper < 0 && index < constraint_.size());
            auto [co, var] = constraint_[index];
            return with_view(solver.var_state(var), co, [&](auto view, sum_t co) -> bool {
                auto first = view.floor(
                    static_cast<val_t>(std::max<sum_t>(view.lower() - 1, view.upper() + floordiv<sum_t>(upper, co))));
                auto last = view.floor(
                    static_cast<val_t>(std::min<sum_t>(view.upper() - 1, view.lower() + floordiv<sum_t>(lower, co))));
                assert(view.lower() <= view.next(last) && first <= view.upper());
                todo.emplace_back(Node{index, first, last, lower, upper});
                return expand(first <= last ? view.count(first, last + 1) : 0);
            });
        };

        if (!push(0, lower, upper)) {
            return false;
        }
        while (!todo.empty()) {
            auto &node = todo.back();
            if (node.first > node.last) {
                todo.pop_back();
                continue;
            }

            // select the next bound and advance the node
            auto [index, first, last, lower, upper] = node;
            auto [co, var] = constraint_[index];
            with_view(solver.var_state(var), co, [&](auto view, sum_t co) -> void {
                // Note: If the bound is violated, the view is at least the next
                // value in the domain.
                sum_t next = view.next(static_cast<val_t>(last));
                lower -= co * (next - view.lower());
                upper += co * (view.upper() - next);
                node.last = view.floor(static_cast<val_t>(last - 1));
            });

            select(index, last);
            if (!(lower < 0 ? clause(index + 1) : push(index + 1, lower, upper))) {
                return false;
            }
        }

        return true;
    }

    //! Check if the translation to clauses is smaller than the given maximum.
    //!
    //! The estimate is the largest number of clauses plus pending bounds
    //! encountered during the traversal.
    auto clause_estimate_(Solver &solver, sum_t lower, sum_t upper, sum_t maximum) const -> bool {
        sum_t estimate{0};
        return traverse_clauses_(
            solver, lower, upper,
            [&](sum_t n) -> bool {
                estimate += n;
                return estimate < maximum;
            },
            [&](size_t, sum_t) -> void { --estimate; }, [&](size_t) -> bool { return ++estimate < maximum; });
    }

    //! Translate the constraint to clauses.
    //!
    //! If parameter literals_only is true, then only the necessary order
    //! literals are introduced.
    auto clause_translate_(Solver &solver, AbstractClauseCreator &cc, sum_t lower, sum_t upper,
                           bool literals_only) const -> bool {
        auto clit = cc.assignment().is_false(-constraint_.literal()) ? -TRUE_LIT : -constraint_.literal();
        std::vector<lit_t> selected(constraint_.size(), 0);
        std::vector<lit_t> clause;
        clause.reserve(constraint_.size() + 1);

        return traverse_clauses_(
            solver, lower, upper, [](sum_t) -> bool { return true; },
            [&](size_t i, sum_t value) -> void {
                auto [co, var] = constraint_[i];
                selected[i] = with_view(solver.var_state(var), co, [&](auto view, sum_t) -> lit_t {
                    return view.get_literal(solver, cc, static_cast<val_t>(value));
                });
            },
            [&](size_t n) -> bool {
                if (literals_only) {
                    return true;
                }
                clause.assign({clit});
                clause.insert(clause.end(), selected.begin(), selected.begin() + static_cast<ptrdiff_t>(n));
                std::erase(clause, -TRUE_LIT);
                return cc.add_clause(clause);
            });
    }
};

//! Capture the state of a minimize constraint.
class MinimizeConstraintState final : public LinearConstraintState<MinimizeConstraint> {
  public:
    using LinearConstraintState::LinearConstraintState;

    void attach(Solver &solver) override {
        // Note: If there are guards, levels are also propagated on their own.
        if (single_level_() || !constraint_.guards().empty()) {
            for (auto const &level : constraint_.levels()) {
                for (auto [co, var] : level.co_vars) {
                    solver.add_var_watch(var, co, *this);
                }
            }
        } else {
            for (auto [co, var] : constraint_.lex_co_vars()) {
                solver.add_var_watch(var, co.positive() ? 1 : -1, *this);
            }
        }
    }

    //! Ensure that the cost is lexicographically smaller than or equal to the
    //! current bound (if there is any).
    //!
    //! If levels are optimized one after the other, just the cost on the
    //! current level is restricted.
    [[nodiscard]] auto propagate(Solver &solver, AbstractClauseCreator &cc) -> bool override {
        auto const &state = solver.minimize_state();
        auto const &bound = state.bound;
        auto const &progress = state.progress;
        if (bound.empty()) {
            return true;
        }
        auto const &levels = constraint_.levels();
        assert(bound.size() == levels.size());
        // the best solution is optimal
        if (progress.level == levels.size()) {
            return add_clause_(cc, solver.temp_reason());
        }
        // Note: The guards refuted so far are not part of the reasons because
        // their refutations hold in the current solve step.
        for (size_t i = 0; i != progress.level; ++i) {
            if (!propagate_bound_(solver, cc, levels[i].co_vars, bound[i])) {
                return false;
            }
        }
        auto const &co_vars = levels[progress.level].co_vars;
        if (progress.upper) {
            return propagate_bound_(solver, cc, co_vars, *progress.upper, -constraint_.guards().literal(progress));
        }
        return progress.level + 1 == levels.size() ? propagate_bound_(solver, cc, co_vars, bound.back())
                                                   : propagate_bound_(solver, cc, constraint_.lex_co_vars(), bound);
    }

    //! Objectives do not restrict the solutions.
    //!
    //! Note: There can be assignments exceeding the current bound because it only
    //! applies if the step literal is true, which might not yet be assigned on
    //! the top level.
    [[nodiscard]] auto check_solution([[maybe_unused]] Solver const &solver) const -> bool override { return true; }

    [[nodiscard]] auto copy() const -> UniqueConstraintState override {
        return UniqueConstraintState{new MinimizeConstraintState(*this)};
    }

    //! Translate the minimize constraint into clasp's minimize constraint.
    //!
    //! Either all levels are translated or none.
    [[nodiscard]] auto translate(Config const &config, Solver &solver, InitClauseCreator &cc,
                                 [[maybe_unused]] Additions &added) -> Translation override {

        // Note: Clasp optimizes all levels at once.
        if (config.guard_levels() && !solver.translate_minimize()) {
            return Translation::keep;
        }

        // Note: Once enabled, the objective always has to be translated.
        bool translate = config.translate_minimize() == std::numeric_limits<uint32_t>::max() ||
                         required_literals_(solver) < config.translate_minimize();
        bool fits = weights_fit_(solver);
        if (!solver.translate_minimize() && (!translate || !fits)) {
            return Translation::keep;
        }
        if (!fits) {
            throw std::overflow_error("values too large to extend translated objective");
        }

        solver.enable_translate_minimize();
        for (auto const &[priority, adjust, co_vars] : constraint_.levels()) {
            cc.add_minimize(TRUE_LIT, -adjust, priority);
            for (auto [co, var] : co_vars) {
                auto &vs = solver.var_state(var);
                cc.add_minimize(TRUE_LIT, co * vs.min_bound(), priority);
                for (auto value = vs.min_bound(); value < vs.max_bound();) {
                    auto next = vs.domain().next(value);
                    cc.add_minimize(-solver.get_literal(cc, vs, value), co * (next - value), priority);
                    value = next;
                }
            }
        }

        return Translation::remove;
    }

  private:
    //! Check if the cost is an integer.
    [[nodiscard]] auto single_level_() const -> bool { return constraint_.levels().size() == 1; }

    //! Propagate the given upper bound of the sum over the given elements.
    //!
    //! If there is a literal, it is added to all clauses.
    template <class E, class S>
    [[nodiscard]] auto propagate_bound_(Solver &solver, AbstractClauseCreator &cc, E const &elements, S slack,
                                        std::optional<lit_t> lit = std::nullopt) -> bool {
        for (auto [co, var] : elements) {
            with_view(solver.var_state(var), co,
                      [&slack](auto view, auto co) -> void { add_multiple(slack, co, -view.lower()); });
        }
        if (is_negative(slack)) {
            auto &reason = solver.temp_reason();
            if (lit) {
                reason.emplace_back(*lit);
            }
            return add_reason_(solver, cc, elements, std::move(slack), reason) && add_clause_(cc, reason);
        }
        return propagate_(solver, cc, elements, slack, [lit](std::vector<lit_t> &reason) -> void {
            if (lit) {
                reason.emplace_back(*lit);
            }
        });
    }

    //! Get the number of literals required to translate the minimize constraint.
    [[nodiscard]] auto required_literals_(Solver &solver) const -> int64_t {
        int64_t size = 0;
        for (auto const &level : constraint_.levels()) {
            for (auto [co, var] : level.co_vars) {
                size += solver.var_state(var).size();
            }
        }
        return size;
    }

    //! Check if the constant weights are in the range supported by clasp.
    auto weights_fit_(Solver &solver) const -> bool {
        return std::ranges::all_of(constraint_.levels(), [&solver](auto const &level) -> bool {
            return std::ranges::all_of(level.co_vars, [&solver](auto co_var) -> bool {
                auto const &vs = solver.var_state(co_var.second);
                auto co = static_cast<sum_t>(co_var.first);
                // Note: Weights are multiplied by the distance between values.
                auto step = vs.domain().has_gaps() ? static_cast<sum_t>(vs.max_bound()) - vs.min_bound() : 1;
                return std::in_range<val_t>(co * vs.min_bound()) && std::in_range<val_t>(co * step);
            });
        });
    }
};

} // namespace

auto divide_by_gcd(CoVarVec &elems) -> val_t {
    auto divisor = gcd_coefficients(elems);
    if (divisor <= 1) {
        return 1;
    }
    for (auto &[co, var] : elems) {
        co /= divisor;
    }
    return divisor;
}

auto add_sum_variable(Config const &config, Solver &solver, std::span<co_var_t const> elems, val_t fixed,
                      IntervalSet<sum_t> const &values, ConstraintVec &added) -> var_t {
    assert(!values.empty() && MIN_VAL <= values.begin()->first && values.rbegin()->second - 1 <= MAX_VAL);
    IntervalSet<val_t> domain;
    for (auto [begin, end] : values) {
        domain.add(static_cast<val_t>(begin), static_cast<val_t>(end));
    }
    auto var = solver.add_variable(domain.begin()->first, domain.rbegin()->second - 1);
    solver.var_state(var).set_domain(Domain{domain});

    CoVarVec sum_elems;
    sum_elems.emplace_back(-1, var);
    sum_elems.insert(sum_elems.end(), elems.begin(), elems.end());
    added.emplace_back(SumConstraint::create(TRUE_LIT, -fixed, sum_elems, config.sort_constraints));
    for (auto &co_var : sum_elems) {
        co_var.first = -co_var.first;
    }
    added.emplace_back(SumConstraint::create(TRUE_LIT, fixed, sum_elems, config.sort_constraints));
    return var;
}

auto SumConstraint::create_state() -> UniqueConstraintState {
    return UniqueConstraintState{new SumConstraintState{*this}};
}

MinimizeConstraint::MinimizeConstraint(Levels levels, bool sort, LevelGuards guards)
    : levels_{std::move(levels)}, guards_{std::move(guards)} {
    assert(std::ranges::is_sorted(levels_, std::greater{}, &Level::priority));
    if (sort) {
        for (auto &level : levels_) {
            std::ranges::sort(level.co_vars, std::greater{},
                              [](auto const &co_var) -> auto { return std::abs(co_var.first); });
        }
    }
    if (levels_.size() > 1) {
        combine_levels_(sort);
    }
}

void MinimizeConstraint::combine_levels_(bool sort) {
    std::map<var_t, std::vector<LexCoefficient::Term>> terms;
    size_t size = 0;
    for (size_t i = 0; i != levels_.size(); ++i) {
        for (auto [co, var] : levels_[i].co_vars) {
            terms[var].push_back({static_cast<uint32_t>(i), co});
            ++size;
        }
    }
    // Note: The coefficients refer to the terms, which must not be moved.
    lex_terms_.reserve(size);
    lex_co_vars_.reserve(terms.size());
    for (auto const &[var, var_terms] : terms) {
        auto offset = lex_terms_.size();
        lex_terms_.insert(lex_terms_.end(), var_terms.begin(), var_terms.end());
        lex_co_vars_.emplace_back(std::span{lex_terms_}.subspan(offset), var);
    }
    if (sort) {
        std::ranges::stable_sort(lex_co_vars_, [](auto const &a, auto const &b) -> bool {
            // compare the first values because they determine the slack
            auto key = [](LexCoefficient co) -> auto { return std::pair{co.level(0), -std::abs(co.value(0))}; };
            return key(a.first) < key(b.first);
        });
    }
}

auto MinimizeConstraint::create_state() -> UniqueConstraintState {
    return UniqueConstraintState{new MinimizeConstraintState{*this}};
}

} // namespace Clingcon
