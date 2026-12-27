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
#include <iterator>
#include <limits>
#include <ranges>

namespace Clingcon {

namespace {

//! Capture the state of a disjoint constraint.
class DisjointConstraintState final : public AbstractConstraintState {
    //! The values an element can occupy together with intermediate results of
    //! the propagation.
    struct Interval {
        var_t var;
        val_t offset;
        val_t weight;
        val_t next;   //!< largest weight of the intervals after this one
        sum_t left;   //!< smallest value the element can occupy
        sum_t right;  //!< largest value the element can occupy
        sum_t u;      //!< earliest end of all intervals starting at or after this one
        bool changed; //!< whether a bound changed since the last propagation
    };

    //! Propagates the lower bounds of (negated) elements.
    //!
    //! To propagate upper bounds, the intervals are mirrored: an element
    //! occupying `[x+c, x+c+w-1]` becomes `[-x-c-(w-1), -x-c]`. Hence, the lower
    //! bound of a mirrored interval is the one of view `-x` minus `c+w-1`.
    template <bool negated> struct Algorithm { // NOLINT(cppcoreguidelines-pro-type-member-init)
        using It = std::vector<Interval>::iterator;

        [[nodiscard]] static auto lower(Interval const &i) -> sum_t { return negated ? -i.right : i.left; }

        [[nodiscard]] static auto upper(Interval const &i) -> sum_t { return negated ? -i.left : i.right; }

        //! Propagate that interval k starts after all intervals in the window
        //! [a, upper(i)] have ended.
        [[nodiscard]] auto update_bound(It k, sum_t a, sum_t end, It i) -> bool {
            auto ass = cc.assignment();
            if (ass.is_false(clit)) {
                return true;
            }
            // intervals with a fixed start cannot be moved
            if (k->var == INVALID_VAR) {
                return cc.add_clause(calculate_reason(a, i + 1));
            }
            auto view = View<negated>{solver.var_state(k->var)};
            // Note: we cap the new lower bound here to the upper bound to
            // avoid introducing variables above the upper bound. It is
            // possible to introduce a new variable, but it would have to be
            // implied by the closest order literal to not have it dangling
            // around later. And it should only be done on the current
            // decision level to avoid backtracking without a conflict.
            //
            // See for example the sum constraint state, which refines
            // reasons in the hope of getting better conflict but making
            // sure to avoid the above-mentioned cases.
            auto value = static_cast<val_t>(
                std::min<sum_t>(negated ? end + k->offset + k->weight - 1 : end - k->offset, view.upper()));
            // bounds are only propagated if the constraint literal is true
            if (!ass.is_true(clit) && value < view.upper()) {
                return true;
            }
            auto lit = -view.get_literal(solver, cc, value);
            if (ass.is_true(lit)) {
                return true;
            }
            auto &reason = calculate_reason(a, i + 1);
            reason.emplace_back(view.get_literal(solver, cc, view.lower() - 1));
            reason.emplace_back(lit);
            return cc.add_clause(reason);
        }

        //! Get the reason for the intervals up to but excluding j starting at or
        //! after a.
        [[nodiscard]] auto calculate_reason(sum_t a, It j) -> std::vector<lit_t> & {
            auto ass = cc.assignment();
            auto &reason = solver.temp_reason();
            if (!ass.is_fixed(clit)) {
                reason.emplace_back(-clit);
            }
            for (auto i = begin; i != j; ++i) {
                // Note: Intervals are ordered by upper bounds. Hence, the
                // intervals end at or before the last one.
                if (lower(*i) >= a && i->var != INVALID_VAR) {
                    auto &vs = solver.var_state(i->var);
                    auto l = solver.get_literal(cc, vs, vs.lower_bound() - 1);
                    auto u = -solver.get_literal(cc, vs, vs.upper_bound());
                    if (!ass.is_fixed(l)) {
                        reason.emplace_back(l);
                    }
                    if (!ass.is_fixed(u)) {
                        reason.emplace_back(u);
                    }
                }
            }
            return reason;
        }

        //! Propagate intervals that do not fit into a window.
        //!
        //! For each interval j up to i, the intervals up to i starting at or
        //! after j have to be placed in the window [lower(j), upper(i)] and end at
        //! j->u or later. If an interval k after i or a loose interval k starting
        //! at or after j does not fit into the window, too, it has to be placed
        //! after all of them. The interval j with the largest value j->u gives
        //! both the strongest condition and the strongest bound.
        [[nodiscard]] auto propagate(It i) -> bool {
            if (order.empty()) {
                for (auto i = begin; i != end; ++i) {
                    order.emplace_back(i);
                }
                for (auto k = loose_begin; k != loose_end; ++k) {
                    order.emplace_back(k);
                }
                std::ranges::sort(
                    order, [](auto a, auto b) -> auto { return std::pair{lower(*a), a} < std::pair{lower(*b), b}; });
            }
            auto push = [&](It k, It j, sum_t bound) -> bool {
                return bound < lower(*k) || update_bound(k, lower(*j), bound, i);
            };
            // intervals k starting at or after j
            auto j = end;
            for (auto k : order) {
                if (k <= i) {
                    if (j == end || k->u >= j->u) {
                        j = k;
                    }
                } else if (j != end && j->u + k->weight > upper(*i) && !push(k, j, j->u)) {
                    return false;
                }
            }
            // intervals k starting before j
            // Note: The intervals after k starting with the first one have to be
            // placed in the window. Together, they are at least as long as the
            // value of variable length.
            j = end;
            sum_t bound = 0;
            sum_t length = 0;
            for (auto k : std::views::reverse(order)) {
                if (k <= i) {
                    bound = j == end ? k->u : std::max(bound, k->u);
                    length = std::max(length, k->u - lower(*k) + 1);
                    j = k;
                } else if (j != end && lower(*k) + (length + k->weight - 1) > upper(*i) && !push(k, j, bound)) {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] auto insert(It i) -> bool {
            i->u = lower(*i) + i->weight - 1;
            auto max_u = std::numeric_limits<sum_t>::min();
            for (auto j = begin; j != i; ++j) {
                if (lower(*j) < lower(*i)) {
                    j->u += i->weight;
                    if (j->u > upper(*i)) {
                        return cc.add_clause(calculate_reason(lower(*j), i + 1));
                    }
                } else {
                    i->u += j->weight;
                }
                max_u = std::max(max_u, j->u);
            }
            if (i->u > upper(*i)) {
                return cc.add_clause(calculate_reason(lower(*i), i + 1));
            }
            // nothing can be propagated if the longest remaining interval fits
            return std::max(max_u, i->u) + i->next <= upper(*i) || propagate(i);
        }

        [[nodiscard]] auto propagate() -> bool {
            val_t next = 0;
            for (auto k = loose_begin; k != loose_end; ++k) {
                next = std::max(next, k->weight);
            }
            for (auto i = end; i != begin;) {
                --i;
                i->next = next;
                next = std::max(next, i->weight);
            }
            for (auto i = begin; i != end; ++i) {
                if (!insert(i)) {
                    return false;
                }
                if (cc.assignment().is_false(clit)) {
                    break;
                }
            }
            return true;
        }

        //! Propagate the given intervals, where length is the sum and weight the
        //! maximum of their weights.
        //!
        //! An interval is loose if all intervals together fit between its bounds.
        //! The intervals in a window containing a loose interval can neither be
        //! overloaded nor push another interval out of the window. Hence, loose
        //! intervals can only be pushed, namely by the intervals of a component
        //! that their earliest placement intersects.
        [[nodiscard]] static auto run(Solver &solver, AbstractClauseCreator &cc, lit_t clit, bool force_update,
                                      It begin, It end, sum_t length, val_t weight) -> bool {
            // Note: the constraint could also be disabled as soon as all
            // subsequences became singletons.
            auto loose =
                std::partition(begin, end, [length](auto const &x) -> auto { return x.right - x.left + 1 < length; });
            std::sort(begin, loose, [](auto const &a, auto const &b) -> auto { return upper(a) < upper(b); });
            std::sort(loose, end, [](auto const &a, auto const &b) -> auto { return lower(a) < lower(b); });
            for (auto it = std::make_reverse_iterator(loose), ie = std::make_reverse_iterator(begin);
                 it != ie && !cc.assignment().is_false(clit);) {
                auto min = lower(*it);
                auto max = upper(*it);
                auto je = it.base();
                bool has_change = force_update || it->changed;
                for (++it; it != ie && upper(*it) >= min; ++it) {
                    min = std::min(lower(*it), min);
                    has_change = has_change || it->changed;
                }
                auto kb =
                    std::partition_point(loose, end, [&](auto const &x) -> auto { return lower(x) + weight <= min; });
                auto ke = std::partition_point(kb, end, [&](auto const &x) -> auto { return lower(x) <= max; });
                has_change = has_change || std::any_of(kb, ke, [](auto const &x) -> auto { return x.changed; });
                if (has_change && !Algorithm{solver, cc, it.base(), je, kb, ke, clit, {}}.propagate()) {
                    return false;
                }
            }
            return true;
        }

        Solver &solver;            // NOLINT
        AbstractClauseCreator &cc; // NOLINT
        It begin;                  //!< intervals of the component ordered by upper bounds
        It end;
        It loose_begin; //!< loose intervals that can be pushed by the component
        It loose_end;
        lit_t clit;
        std::vector<It> order; //!< intervals ordered by lower bounds (if needed)
    };

  public:
    explicit DisjointConstraintState(DisjointConstraint &constraint) : constraint_{constraint} {
        intervals_.reserve(constraint.size());
        for (auto const &[weight, var, offset] : constraint_) {
            intervals_.emplace_back(Interval{var, offset, weight, 0, 0, 0, 0, true});
        }
    }

    auto constraint() -> DisjointConstraint & override { return constraint_; }

    void attach(Solver &solver) override {
        for (auto const &element : constraint_) {
            if (element.var != INVALID_VAR) {
                solver.add_var_watch(element.var, 1, *this);
            }
        }
    }

    [[nodiscard]] auto copy() const -> UniqueConstraintState override {
        return UniqueConstraintState{new DisjointConstraintState(*this)};
    }

    void undo([[maybe_unused]] val_t i) override { force_update_ = true; }

    [[nodiscard]] auto propagate(Solver &solver, AbstractClauseCreator &cc) -> bool override {
        // Note: One could even track whole partitions but currently the
        // sorting does not dominate the runtime. Maybe this would change with
        // a fast O(n*log(n)) propagation algorithm.

        // Note: Bounds are only propagated if the constraint literal is true.
        // Hence, everything has to be propagated on the level where it became
        // true.
        auto ass = cc.assignment();
        auto clit = constraint_.literal();
        bool force_update = force_update_ || (ass.is_true(clit) && ass.level(clit) == ass.decision_level());
        force_update_ = false;
        solver.add_undo_watch(*this);

        sum_t length = 0;
        val_t weight = 0;
        for (auto &x : intervals_) {
            length += x.weight;
            weight = std::max(weight, x.weight);
            sum_t left = x.offset;
            sum_t right = left + x.weight - 1;
            if (x.var != INVALID_VAR) {
                auto &vs = solver.var_state(x.var);
                left += vs.lower_bound();
                right += vs.upper_bound();
            }
            x.changed = x.left != left || x.right != right;
            x.left = left;
            x.right = right;
        }

        return Algorithm<false>::run(solver, cc, clit, force_update, intervals_.begin(), intervals_.end(), length,
                                     weight) &&
               Algorithm<true>::run(solver, cc, clit, force_update, intervals_.begin(), intervals_.end(), length,
                                    weight);
    }

    [[nodiscard]] auto check_solution(Solver const &solver) const -> bool override {
        IntervalSet<sum_t> used;
        for (auto [weight, var, offset] : constraint_) {
            auto value = sum_t{offset} + (var != INVALID_VAR ? solver.get_value(var) : 0);
            if (used.intersects(value, value + weight)) {
                return false;
            }
            used.add(value, value + weight);
        }
        return true;
    }

  private:
    DisjointConstraint &constraint_; // NOLINT
    std::vector<Interval> intervals_;
    bool force_update_{true};
};

} // namespace

auto DisjointConstraint::create_state() -> UniqueConstraintState {
    return UniqueConstraintState{new DisjointConstraintState{*this}};
}

} // namespace Clingcon
