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
#include <limits>
#include <map>
#include <optional>
#include <set>

namespace Clingcon {

namespace {

//! Capture the state of a distinct constraint.
class DistinctConstraintState final : public AbstractConstraintState {
    using DiffElement = std::tuple<val_t, val_t, var_t>;
    using DiffVec = std::vector<DiffElement>;

  public:
    explicit DistinctConstraintState(DistinctConstraint &constraint)
        : constraint_{constraint}, assigned_(constraint.size()), dirty_{constraint.size()}, lower_{constraint.size()},
          upper_{constraint.size()} {}

    auto constraint() -> DistinctConstraint & override { return constraint_; }

    void attach(Solver &solver) override {
        val_t idx = 0;
        for (auto const &element : constraint_) {
            auto [lower, upper] = init_(solver, idx);
            lower_.order.emplace(lower, idx);
            upper_.order.emplace(upper, idx);
            // Note: There are no bound updates for elements that are already
            // assigned.
            if (lower == upper) {
                lower_.todo.add(idx);
            }
            for (auto [co, var] : element) {
                solver.add_var_watch(var, co > 0 ? idx + 1 : -idx - 1, *this);
            }
            ++idx;
        }
    }

    //! Translate small enough distinct constraints to weight constraints.
    //!
    //! If Hall intervals should be propagated, constraints are replaced by
    //! disjoint constraints with intervals of length one instead.
    [[nodiscard]] auto translate(Config const &config, Solver &solver, InitClauseCreator &cc, Additions &added)
        -> Translation override {
        // Note: The bounds of the elements might still stem from the previous
        // solve call because they are recalculated lazily.
        update_(solver);

        if (config.propagate_hall && add_disjoint_(config, solver, added)) {
            return Translation::remove;
        }

        if (!estimate_(config.distinct_limit())) {
            return Translation::keep;
        }

        // count how often values occur in term domains
        std::map<sum_t, uint32_t> counts;
        std::vector<IntervalSet<sum_t>> domains;
        for (uint32_t idx = 0, end = constraint_.size(); idx != end; ++idx) {
            domains.emplace_back(domain_(solver, idx));
            domains.back().enumerate([&](sum_t value) -> bool {
                ++counts[value];
                return true;
            });
        }

        DiffVec diff_elems;

        // calculate variables for terms avoiding unnecessary variables
        for (uint32_t idx = 0, end = constraint_.size(); idx != end; ++idx) {
            DiffElement elem{constraint_[idx].fixed(), 1, INVALID_VAR};
            if (!constraint_[idx].empty()) {
                domains[idx].enumerate([&](sum_t value) -> bool {
                    if (counts[value] > 1) {
                        elem = var_(config, solver, idx, domains[idx], added);
                        return false;
                    }
                    return true;
                });
            }
            diff_elems.emplace_back(elem);
        }

        // add weight constraints
        for (auto [value, count] : counts) {
            if (count <= 1) {
                continue;
            }
            // variables that have to be different
            std::vector<Clingo::WeightedLiteral> wlits;

            for (uint32_t idx = 0, end = constraint_.size(); idx != end; ++idx) {
                auto &domain = domains[idx];
                if (!domain.contains(value)) {
                    continue;
                }
                auto [fixed, co, var] = diff_elems[idx];
                auto lit = TRUE_LIT;
                if (var != INVALID_VAR) {
                    auto equal = equal_(solver, cc, var, static_cast<val_t>((value - fixed) / co));
                    if (!equal.has_value()) {
                        return Translation::conflict;
                    }
                    lit = *equal;
                }
                wlits.emplace_back(lit, 1);
            }

            assert(wlits.size() > 1);
            if (!cc.add_weight_constraint(constraint_.literal(), wlits, 1,
                                          Clingo::WeightConstraintType::implication_right)) {
                return Translation::conflict;
            }
        }

        return Translation::remove;
    }

    [[nodiscard]] auto copy() const -> UniqueConstraintState override {
        return UniqueConstraintState{new DistinctConstraintState(*this)};
    }

    //! Add an element whose bound has changed to the todo list and mark it as
    //! dirty.
    [[nodiscard]] auto update(Solver &solver, val_t i, bool lower) -> bool override {
        uint32_t idx = std::abs(i) - 1;

        dirty_.add(idx);
        solver.add_undo_watch(*this, static_cast<val_t>(idx));
        // Note: The lower bound of the element changes if the lower bound of a
        // variable with a positive coefficient or the upper bound of a variable
        // with a negative coefficient changes. Otherwise, it is the upper bound.
        // Terms over multiple variables can also become unit if the other bound
        // changes.
        bool is_lower = (i > 0) == lower;
        bool is_unit = constraint_[idx].size() == 1;
        if (is_lower || !is_unit) {
            lower_.todo.add(idx);
        }
        if (!is_lower || !is_unit) {
            upper_.todo.add(idx);
        }
        return true;
    }

    void undo(val_t i) override {
        dirty_.add(i);
        clear_todo_();
    }

    //! See `propagate_` for examples what is propagated.
    [[nodiscard]] auto propagate(Solver &solver, AbstractClauseCreator &cc) -> bool override {
        update_(solver);

        // Note: Bounds are only propagated if the constraint literal is true.
        // Hence, all assigned elements have to be propagated on the level where
        // it became true.
        auto ass = cc.assignment();
        auto clit = constraint_.literal();
        if (ass.is_true(clit) && ass.level(clit) == ass.decision_level()) {
            for (uint32_t idx = 0, end = constraint_.size(); idx != end; ++idx) {
                if (assigned_[idx].first == assigned_[idx].second) {
                    lower_.todo.add(idx);
                }
            }
        }

        if (!propagate_todo_(solver, cc, lower_) || !propagate_todo_(solver, cc, upper_)) {
            return false;
        }

        clear_todo_();

        return true;
    }

    [[nodiscard]] auto check_solution(Solver const &solver) const -> bool override {
        std::set<sum_t> values;
        return std::ranges::all_of(constraint_, [&](auto const &element) -> bool {
            sum_t value = element.fixed();
            for (auto [co, var] : element) {
                value += static_cast<sum_t>(co) * solver.get_value(var);
            }
            return values.emplace(value).second;
        });
    }

  private:
    //! Set of indices of elements in insertion order.
    struct IndexSet {
        explicit IndexSet(size_t size) : contained(size, false) { indices.reserve(size); }

        void add(uint32_t idx) {
            if (!contained[idx]) {
                contained[idx] = true;
                indices.emplace_back(idx);
            }
        }

        void clear() {
            for (auto idx : indices) {
                contained[idx] = false;
            }
            indices.clear();
        }

        std::vector<uint32_t> indices;
        std::vector<bool> contained;
    };

    //! Data structures to propagate either the lower or upper bounds of
    //! elements.
    struct Bounds {
        explicit Bounds(size_t size) : todo{size} {}

        //! Call the given function for all elements with the given bound until
        //! it returns false.
        template <class F> [[nodiscard]] auto visit(sum_t value, F f) const -> bool {
            for (auto it = order.lower_bound({value, 0}), ie = order.end(); it != ie && it->first == value; ++it) {
                if (!f(it->second)) {
                    return false;
                }
            }
            return true;
        }

        //! Change the bound of an element.
        void update(uint32_t idx, sum_t old_value, sum_t new_value) {
            auto node = order.extract(std::pair{old_value, idx});
            node.value().first = new_value;
            order.insert(std::move(node));
        }

        std::set<std::pair<sum_t, uint32_t>> order; //!< bounds and indices of elements
        IndexSet todo;                              //!< elements to propagate
    };

    //! Get a literal that is true if and only if the variable has the given
    //! value.
    //!
    //! Returns nothing in case of a conflict.
    [[nodiscard]] static auto equal_(Solver &solver, InitClauseCreator &cc, var_t var, val_t value)
        -> std::optional<lit_t> {
        // lit == var<=value && var>=value
        //     == var<=value && not var<=value-1
        auto &vs = solver.var_state(var);
        auto a = solver.get_literal(cc, vs, value);
        auto b = -solver.get_literal(cc, vs, value - 1);
        if (a == TRUE_LIT) {
            return b;
        }
        if (b == TRUE_LIT) {
            return a;
        }
        // the value is not in the domain
        if (a == -b) {
            return -TRUE_LIT;
        }
        auto lit = cc.add_literal();
        return solver.add_value(cc, lit, var, value) ? std::optional{lit} : std::nullopt;
    }

    //! Introduce a variable and make it equal to the term.
    [[nodiscard]] auto var_(Config const &config, Solver &solver, uint32_t idx, IntervalSet<sum_t> const &domain,
                            Additions &added) -> DiffElement {
        auto const &elements = constraint_[idx];

        assert(!elements.empty());
        if (elements.size() == 1) {
            auto [co, var] = *elements.begin();
            return {elements.fixed(), co, var};
        }

        auto var = add_sum_variable(config, solver, {elements.begin(), elements.end()}, elements.fixed(), domain,
                                    added.constraints);
        return {0, 1, var};
    }

    //! Add an equivalent disjoint constraint.
    //!
    //! Variables are introduced for terms that are not of form x+c or c.
    //! Nothing is added if their values cannot be represented.
    [[nodiscard]] auto add_disjoint_(Config const &config, Solver &solver, Additions &added) -> bool {
        auto is_simple = [](DistinctElement const &element) -> bool {
            return element.empty() || (element.size() == 1 && element.begin()->first == 1);
        };
        for (uint32_t idx = 0, end = constraint_.size(); idx != end; ++idx) {
            auto [lower, upper] = assigned_[idx];
            if (!is_simple(constraint_[idx]) && (lower < MIN_VAL || upper > MAX_VAL)) {
                return false;
            }
        }
        DisjointElementVec elements;
        for (uint32_t idx = 0, end = constraint_.size(); idx != end; ++idx) {
            auto const &element = constraint_[idx];
            if (is_simple(element)) {
                auto var = element.empty() ? INVALID_VAR : element.begin()->second;
                elements.push_back({.weight = 1, .var = var, .offset = element.fixed()});
            } else {
                auto [lower, upper] = assigned_[idx];
                IntervalSet<sum_t> values;
                values.add(lower, upper + 1);
                auto var = add_sum_variable(config, solver, {element.begin(), element.end()}, element.fixed(), values,
                                            added.constraints);
                elements.push_back({.weight = 1, .var = var, .offset = 0});
            }
        }
        added.constraints.emplace_back(DisjointConstraint::create(constraint_.literal(), std::move(elements)));
        return true;
    }

    //! Estimate the size of the translation in terms of the number of weight
    //! constraints and return whether the constraint should be translated.
    //!
    //! Since terms might be represented by auxiliary variables, we also
    //! make sure that they can be represented by auxiliary variables.
    auto estimate_(sum_t maximum) -> bool {
        sum_t cost = 0;

        IntervalSet<sum_t> intervals;
        for (auto [lower, upper] : assigned_) {
            if (lower < MIN_VAL || upper > MAX_VAL) {
                return false;
            }
            intervals.add(lower, upper);
        }
        for (auto [lower, upper] : intervals) {
            cost += upper - lower;
        }

        return cost < maximum;
    }

    //! Calculate the domain of a term.
    //!
    //! The size of the domain is limited by the estimate.
    auto domain_(Solver &solver, uint32_t idx) -> IntervalSet<sum_t> {
        IntervalSet<sum_t> values;
        sum_t fixed = constraint_[idx].fixed();
        values.add(fixed, fixed + 1);
        auto budget = std::numeric_limits<uint64_t>::max();
        for (auto [co, var] : constraint_[idx]) {
            static_cast<void>(add_term(values, {co, solver.var_state(var).values()}, budget));
        }
        return values;
    }

    //! Propagate the enqueued elements.
    [[nodiscard]] auto propagate_todo_(Solver &solver, AbstractClauseCreator &cc, Bounds const &bounds) -> bool {
        bool is_lower = &bounds == &lower_;
        for (auto i : bounds.todo.indices) {
            auto [lower, upper] = assigned_[i];
            if (lower == upper) {
                if (!propagate_assigned_(solver, cc, lower, i)) {
                    return false;
                }
                continue;
            }
            // find an assigned element whose value is equal to the bound
            std::optional<uint32_t> assigned;
            static_cast<void>(bounds.visit(is_lower ? lower : upper, [&](uint32_t j) -> bool {
                if (assigned_[j].first == assigned_[j].second) {
                    assigned = j;
                }
                return !assigned.has_value();
            }));
            // enqueued elements that are assigned propagate all other elements
            if (assigned.has_value() && !lower_.todo.contained[*assigned] && !upper_.todo.contained[*assigned] &&
                !propagate_(solver, cc, !is_lower, *assigned, i)) {
                return false;
            }
        }
        return true;
    }

    //! Propagate all elements that have a bound equal to the value of the given
    //! assigned element.
    [[nodiscard]] auto propagate_assigned_(Solver &solver, AbstractClauseCreator &cc, sum_t value, uint32_t idx)
        -> bool {
        auto propagate = [&](bool upper) -> bool {
            return (upper ? upper_ : lower_).visit(value, [&](uint32_t j) -> bool {
                return j == idx || propagate_(solver, cc, upper, idx, j);
            });
        };
        return propagate(true) && propagate(false);
    }

    //! Propagate a distinct constraint assuming that element i is assigned and
    //! the upper or lower bound of element j matches the value of element i.
    //!
    //! Clauses are only added if they are unit or conflicting. If more than one
    //! variable of element j is unassigned, nothing can be propagated yet. The
    //! element is propagated again if the bounds of its variables change.
    //!
    //! case upper bound:
    //!   example: x != y+z
    //!     x <= 10 & not x <= 9 & y <= 5 & z <= 5 => y <= 4 | z <= 4
    //!   example: x != -y
    //!     x <= 9 & not x <= 8 &     y >= -9  =>     y >= -8
    //!     x <= 9 & not x <= 8 & not y <= -10 => not y <= -9
    //! case lower bound:
    //!   example: x != y
    //!     x = 9 & y >= 9 => y >= 10
    //!     x <= 9 & not x <= 8 & not y <= 8 => not y <= 9
    //!   example: x != -y
    //!     x <= 9 & not x <= 8 & y <= -9 => y <= -10
    [[nodiscard]] auto propagate_(Solver &solver, AbstractClauseCreator &cc, bool upper, uint32_t i, uint32_t j)
        -> bool {
        auto ass = cc.assignment();

        // the constraint literal became false
        if (ass.is_false(constraint_.literal())) {
            return true;
        }

        // the clause is only unit or conflicting if there is at most one
        // unassigned variable or constraint literal
        auto free = std::ranges::count_if(
            constraint_[j], [&](auto co_var) -> bool { return !solver.var_state(co_var.second).is_assigned(); });
        if (free > (ass.is_true(constraint_.literal()) ? 1 : 0)) {
            return true;
        }

        auto &reason = solver.temp_reason();
        auto add_reason = [&](lit_t lit) -> void {
            if (!ass.is_fixed(lit)) {
                reason.emplace_back(lit);
            }
        };

        add_reason(-constraint_.literal());

        // assigned element
        for (auto [co, var] : constraint_[i]) {
            auto &vs = solver.var_state(var);
            assert(vs.is_assigned());
            for (auto lit :
                 {-solver.get_literal(cc, vs, vs.upper_bound()), solver.get_literal(cc, vs, vs.lower_bound() - 1)}) {
                assert(ass.is_false(lit));
                add_reason(lit);
            }
        }

        // bounded element
        bool is_unit = constraint_[j].size() == 1;
        for (auto [co, var] : constraint_[j]) {
            // Note: The lower bound of an element is the upper bound of its
            // negation.
            auto lit = with_view(solver.var_state(var), upper ? co : -co, [&](auto view, sum_t) -> lit_t {
                auto lit = -view.get_literal(solver, cc, view.upper());
                assert(ass.is_false(lit));
                add_reason(lit);
                return view.update_literal(solver, cc, view.upper() - 1, is_unit && reason.empty());
            });
            // the consequence already holds
            if (ass.is_true(lit)) {
                return true;
            }
            reason.emplace_back(lit);
        }

        return cc.add_clause(reason);
    }

    void clear_todo_() {
        lower_.todo.clear();
        upper_.todo.clear();
    }

    //! Recalculates the bounds of the i-th element of the constraint assuming
    //! that the bounds of this element are not currently in the bound maps.
    [[nodiscard]] auto init_(Solver &solver, uint32_t idx) -> std::pair<sum_t, sum_t> {
        // calculate new values
        auto const &element = constraint_[idx];
        auto [lower, upper] = calculate_bounds(solver, element);
        assigned_[idx] = {element.fixed() + lower, element.fixed() + upper};
        return assigned_[idx];
    }

    //! Recalculate all elements marked dirty.
    void update_(Solver &solver) {
        for (auto i : dirty_.indices) {
            auto [old_lower, old_upper] = assigned_[i];
            auto [new_lower, new_upper] = init_(solver, i);
            lower_.update(i, old_lower, new_lower);
            upper_.update(i, old_upper, new_upper);
        }
        dirty_.clear();
    }

    DistinctConstraint &constraint_; // NOLINT
    // TODO: The members assigned_, dirty_, and the sets of enqueued elements
    // have predetermined sizes and can be packed into contiguous memory. Maybe
    // even the ordered sets can be avoided. The best data structures and
    // algorithms for distinct propagation should be explored in the
    // literature.
    std::vector<std::pair<sum_t, sum_t>> assigned_; //!< lower and upper bounds of elements
    IndexSet dirty_;                                //!< elements whose bounds have to be recalculated
    Bounds lower_;                                  //!< the lower bounds of elements
    Bounds upper_;                                  //!< the upper bounds of elements
};

} // namespace

DistinctElement::DistinctElement(CoVarVec co_vars, val_t fixed, bool sort)
    : co_vars_{std::move(co_vars)}, fixed_{fixed} {
    if (sort) {
        std::ranges::sort(co_vars_, [](auto a, auto b) -> auto { return std::abs(a.first) > std::abs(b.first); });
    }
}

DistinctConstraint::DistinctConstraint(lit_t lit, Elements elements, bool sort) : lit_{lit} {
    elements_.reserve(elements.size());
    for (auto &[co_vars, fixed] : elements) {
        elements_.emplace_back(std::move(co_vars), fixed, sort);
    }
}

auto DistinctConstraint::create_state() -> UniqueConstraintState {
    return UniqueConstraintState{new DistinctConstraintState{*this}};
}

} // namespace Clingcon
