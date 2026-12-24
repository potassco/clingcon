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
#include <optional>
#include <stdexcept>

namespace Clingcon {

namespace {

//! Common functionality of the states of sum and minimize constraints.
//!
//! Both constraints have the form `sum <= rhs`. The difference is that the
//! right-hand-side of a minimize constraint depends on the best bound found so
//! far. Hence, there might be no right-hand-side yet and clauses learned from
//! the constraint are only valid during the current solve step.
template <typename T> class LinearConstraintState : public AbstractConstraintState {
    static constexpr bool tagged = std::is_same_v<T, MinimizeConstraint>;

  public:
    explicit LinearConstraintState(T &constraint) : constraint_{constraint} {}

    // Note: Bounds of minimize constraints change between solve calls.
    [[nodiscard]] auto removable() const -> bool override { return !tagged; }

    auto constraint() -> T & override { return constraint_; }

    void attach(Solver &solver) override {
        for (auto [co, var] : constraint_) {
            solver.add_var_watch(var, co, *this);
        }
        std::tie(lower_bound_, upper_bound_) = calculate_bounds(solver, constraint_);
    }

    void undo(val_t i, val_t diff) override {
        sum_t x = static_cast<sum_t>(i) * diff;
        if (x > 0) {
            lower_bound_ -= x;
        } else {
            upper_bound_ -= x;
        }
    }

    [[nodiscard]] auto update(val_t i, val_t diff) -> bool override {
        sum_t x = static_cast<sum_t>(i) * diff;
        assert(x != 0);
        if (x < 0) {
            upper_bound_ += x;
            return false;
        }
        lower_bound_ += x;
        return true;
    }

    //! This function propagates a constraint that became active because its
    //! associated literal became true or because the bound of one of its
    //! variables changed.
    //!
    //! The function calculates the slack of the constraint w.r.t. to the
    //! lower/upper bounds of its values. The order values are then propagated
    //! in such a way that the slack is non-negative. The trick here is that we
    //! can use the ordering of variables to restrict the number of
    //! propagations. For example, for positive coefficients, we just have to
    //! enforce the smallest order variable that would make the slack
    //! non-negative.
    //!
    //! The function returns False if propagation fails, True otherwise.
    [[nodiscard]] auto propagate(Solver &solver, AbstractClauseCreator &cc, bool check_state) -> bool override {
        auto bound = get_rhs_(solver);
        if (!bound.has_value()) {
            return true;
        }
        auto rhs = *bound;
        auto ass = cc.assignment();
        auto clit = constraint_.literal();

        // Note: this has a noticeable cost because of the shortcuts below
        if (check_state) {
            check_state_(solver);
        }
        assert(!ass.is_false(clit));

        // skip constraints that cannot become false
        if (upper_bound_ <= rhs) {
            solver.mark_inactive(*this);
            return true;
        }
        auto slack = rhs - lower_bound_;

        // this is necessary to correctly handle empty constraints (and do
        // propagation of false constraints)
        if (slack < 0) {
            auto &reason = solver.temp_reason();

            // add reason literals
            for (auto [co, var] : constraint_) {
                if (!add_reason_(solver, cc, slack, var, co, reason)) {
                    return false;
                }
            }

            // append the consequence
            reason.emplace_back(-clit);

            solver.mark_inactive(*this);
            return cc.add_clause(reason, tagged ? Clingo::ClauseFlags::tag : Clingo::ClauseFlags::none);
        }

        if (!ass.is_true(clit)) {
            return true;
        }
        for (auto [co, var] : constraint_) {
            if (!with_view(solver.var_state(var), co, [&, var = var](auto view, sum_t co) -> bool {
                    return propagate_(solver, cc, slack, var, view, co);
                })) {
                return false;
            }
        }
        return true;
    }

  protected:
    T &constraint_;        // NOLINT
    sum_t lower_bound_{0}; // NOLINT
    sum_t upper_bound_{0}; // NOLINT

  private:
    //! Get the right-hand-side if there is any.
    [[nodiscard]] auto get_rhs_([[maybe_unused]] Solver &solver) const -> std::optional<sum_t> {
        if constexpr (tagged) {
            return solver.minimize_bound();
        } else {
            return constraint_.rhs();
        }
    }

    void check_state_(Solver &solver) {
        auto [lower, upper] = calculate_bounds(solver, constraint_);
        if (lower != lower_bound_) {
            throw std::logic_error("invalid lower bound");
        }
        if (upper != upper_bound_) {
            throw std::logic_error("invalid upper bound");
        }
        if (lower > upper) {
            throw std::logic_error("lower bound exceeds upper bound");
        }
    }

    //! Propagate the upper bound of the given view.
    //!
    //! The slack has to be non-negative.
    template <class V>
    [[nodiscard]] auto propagate_(Solver &solver, AbstractClauseCreator &cc, sum_t slack, var_t var, V view, sum_t co)
        -> bool {
        auto ass = cc.assignment();
        auto clit = constraint_.literal();

        // calculate the first value that would violate the constraint
        auto delta = ceildiv<sum_t>(slack + 1, co);
        auto value = view.lower() + delta;
        assert(slack - (co * delta) < 0 && 0 <= slack - (co * (delta - 1)));

        // values above the upper bound are already excluded
        if (value > view.upper()) {
            return true;
        }
        auto bound = static_cast<val_t>(value - 1);

        // the literal has already been propagated
        if (view.has_literal(bound) && ass.is_true(view.get_literal(solver, cc, bound))) {
            return true;
        }

        // build the reason
        slack -= co * delta;
        assert(slack < 0);
        auto &reason = solver.temp_reason();
        if (!ass.is_fixed(-clit)) {
            reason.emplace_back(-clit);
        }
        for (auto [co_a, var_a] : constraint_) {
            if (var_a != var && !add_reason_(solver, cc, slack, var_a, co_a, reason)) {
                return false;
            }
        }

        // append the consequence
        auto lit = view.update_literal(solver, cc, bound, reason.empty() && !tagged);
        reason.emplace_back(lit);

        // propagate the clause
        if (!cc.add_clause(reason, tagged ? Clingo::ClauseFlags::tag : Clingo::ClauseFlags::none)) {
            return false;
        }

        // Literals might not be propagated on level 0.
        assert(ass.is_true(lit) || ass.decision_level() == 0);
        return true;
    }

    //! Add the reason literal for the given variable unless it is fixed.
    [[nodiscard]] auto add_reason_(Solver &solver, AbstractClauseCreator &cc, sum_t &slack, var_t var, val_t co,
                                   std::vector<lit_t> &reason) -> bool {
        auto [ret, lit] = with_view(solver.var_state(var), co, [&](auto view, sum_t co) -> std::pair<bool, lit_t> {
            return calculate_reason_(solver, cc, slack, view, co);
        });
        if (ret && !cc.assignment().is_fixed(lit)) {
            reason.emplace_back(lit);
        }
        return ret;
    }

    //! Calculate a literal explaining the lower bound of the given view.
    //!
    //! If there is enough slack, literals for smaller bounds can be used. The
    //! slack is adjusted accordingly but always stays negative.
    template <class V>
    [[nodiscard]] auto calculate_reason_(Solver &solver, AbstractClauseCreator &cc, sum_t &slack, V view, sum_t co)
        -> std::pair<bool, lit_t> {
        auto ass = cc.assignment();
        sum_t current = view.lower();
        // the direct reason literal
        auto lit = view.get_literal(solver, cc, static_cast<val_t>(current - 1));
        assert(ass.is_false(lit));
        if (!solver.config().refine_reasons() || slack + co >= 0 || ass.decision_level() == 0) {
            return {true, lit};
        }

        auto value = std::max<sum_t>(current + ceildiv<sum_t>(slack + 1, co), view.min());
        if (value >= current) {
            return {true, lit};
        }

        bool ret = true;
        uint64_t found = 0;
        // refine reason literal
        if (auto olit = view.order_lit_ge(static_cast<val_t>(value - 1));
            olit.has_value() && olit->second + 1 < current) {
            found = 1;
            slack -= co * (olit->second + 1 - current);
            assert(slack < 0);
            current = olit->second + 1;
            // Note: The literal might have been introduced and made true
            // during constraint propagation.
            if (!ass.is_false(olit->first)) {
                assert(ass.is_true(olit->first));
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
            slack -= co * (value - current);
            assert(slack < 0);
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
                                 [[maybe_unused]] ConstraintVec &added) -> Translation override {
        auto ass = cc.assignment();

        sum_t rhs = constraint_.rhs();
        if (ass.is_false(constraint_.literal()) || upper_bound_ <= rhs) {
            return Translation::remove;
        }

        auto lower = rhs - lower_bound_;
        auto upper = rhs - upper_bound_;

        // Note: otherwise propagation is broken
        assert(lower >= 0);

        // translation to weight constraints
        if (literal_variable_ratio_(solver) <= config.weight_constraint_ratio() && weights_fit_(solver, lower)) {
            return weight_translate_(solver, cc, lower) ? Translation::remove : Translation::conflict;
        }
        bool translate = cc.statistics().translate_clauses < config.clause_limit_total() &&
                         clause_estimate_(solver, lower, upper, config.clause_limit());
        if (translate) {
            if (!clause_translate_(solver, cc, lower, upper, config.literals_only)) {
                return Translation::conflict;
            }
            return config.literals_only ? Translation::keep : Translation::remove;
        }

        return Translation::keep;
    }

  private:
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
    auto literal_variable_ratio_(Solver &solver) const -> double {
        sum_t n = 0;
        sum_t estimate = 0;
        visit_ranges_(solver, constraint_.rhs() - lower_bound_, [&](auto view, sum_t, sum_t end) -> void {
            if (view.lower() != view.upper()) {
                n += 1;
            }
            estimate += end - view.lower();
        });
        return n > 0 ? static_cast<double>(estimate) / static_cast<double>(n) : 0;
    }

    //! Get the weight of literals in the weight constraint.
    //!
    //! Weights exceeding the slack violate the constraint alone and can be
    //! reduced.
    static auto weight_(sum_t co, sum_t slack) -> sum_t { return std::min(co, slack + 1); }

    //! Check if the sum of weights is in the range supported by clasp.
    auto weights_fit_(Solver &solver, sum_t slack) const -> bool {
        constexpr sum_t max = std::numeric_limits<val_t>::max();
        sum_t sum = 0;
        visit_ranges_(solver, slack, [&](auto view, sum_t co, sum_t end) -> void {
            sum = std::min(max, sum + (weight_(co, slack) * (end - view.lower())));
        });
        return slack < max && sum < max;
    }

    //! Translate the constraint to a weight constraint.
    auto weight_translate_(Solver &solver, InitClauseCreator &cc, sum_t slack) const -> bool {
        std::vector<Clingo::WeightedLiteral> wlits;
        visit_ranges_(solver, slack, [&](auto view, sum_t co, sum_t end) -> void {
            for (sum_t value = view.lower(); value != end; ++value) {
                wlits.emplace_back(-view.get_literal(solver, cc, static_cast<val_t>(value)),
                                   static_cast<val_t>(weight_(co, slack)));
            }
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
            sum_t lower;  //!< value of parameter lower after selecting last
            sum_t upper;  //!< value of parameter upper after selecting last
        };
        std::vector<Node> todo;

        auto push = [&](size_t index, sum_t lower, sum_t upper) -> bool {
            assert(lower >= 0 && upper < 0 && index < constraint_.size());
            auto [co, var] = constraint_[index];
            return with_view(solver.var_state(var), co, [&](auto view, sum_t co) -> bool {
                auto first = std::max<sum_t>(view.lower() - 1, view.upper() + floordiv<sum_t>(upper, co));
                auto last = std::min<sum_t>(view.upper() - 1, view.lower() + floordiv<sum_t>(lower, co));
                assert(view.lower() <= last + 1 && first <= view.upper());
                todo.emplace_back(Node{index, first, last, lower - (co * (last - view.lower() + 1)),
                                       upper + (co * (view.upper() - last - 1))});
                return expand(last - first + 1);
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
            auto co = std::abs(static_cast<sum_t>(constraint_[index].first));
            --node.last;
            node.lower += co;
            node.upper += co;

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

    //! Objectives do not restrict the solutions.
    //!
    //! Note: There can be assignments exceeding the current bound because it only
    //! applies if the step literal is true, which might not yet be assigned on
    //! the top level.
    [[nodiscard]] auto check_solution([[maybe_unused]] Solver const &solver) const -> bool override { return true; }

    [[nodiscard]] auto copy() const -> UniqueConstraintState override {
        return UniqueConstraintState{new MinimizeConstraintState(*this)};
    }

    //! Get the number of literals required to translate the minimize constraint.
    [[nodiscard]] auto required_literals(Solver &solver) const -> int64_t {
        int64_t size = 0;
        for (auto [co, var] : constraint_) {
            auto &vs = solver.var_state(var);
            size += static_cast<int64_t>(vs.max_bound()) - vs.min_bound();
        }
        return size;
    }

    //! Translate the minimize constraint into clasp's minimize constraint.
    [[nodiscard]] auto translate(Config const &config, Solver &solver, InitClauseCreator &cc,
                                 [[maybe_unused]] ConstraintVec &added) -> Translation override {

        // Note: Once enabled, the objective always has to be translated.
        bool translate = config.translate_minimize() == std::numeric_limits<uint32_t>::max() ||
                         required_literals(solver) < config.translate_minimize();
        bool fits = weights_fit_(solver);
        if (!solver.translate_minimize() && (!translate || !fits)) {
            return Translation::keep;
        }
        if (!fits) {
            throw std::overflow_error("values too large to extend translated objective");
        }

        solver.enable_translate_minimize();
        cc.add_minimize(TRUE_LIT, -constraint_.adjust(), 0);
        for (auto [co, var] : constraint_) {
            auto &vs = solver.var_state(var);
            cc.add_minimize(TRUE_LIT, co * vs.min_bound(), 0);
            for (auto value = vs.min_bound(); value < vs.max_bound(); ++value) {
                cc.add_minimize(-solver.get_literal(cc, vs, value), co, 0);
            }
        }

        return Translation::remove;
    }

  private:
    //! Check if the constant weights are in the range supported by clasp.
    auto weights_fit_(Solver &solver) const -> bool {
        return std::ranges::all_of(constraint_, [&solver](auto co_var) -> bool {
            auto weight = static_cast<sum_t>(co_var.first) * solver.var_state(co_var.second).min_bound();
            return std::in_range<val_t>(weight);
        });
    }
};

} // namespace

auto SumConstraint::create_state() -> UniqueConstraintState {
    return UniqueConstraintState{new SumConstraintState{*this}};
}

auto MinimizeConstraint::create_state() -> UniqueConstraintState {
    return UniqueConstraintState{new MinimizeConstraintState{*this}};
}

} // namespace Clingcon
