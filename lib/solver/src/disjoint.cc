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

namespace Clingcon {

namespace {

//! Capture the state of a disjoint constraint.
class DisjointConstraintState final : public AbstractConstraintState {
    //! The values an element can occupy together with intermediate results of
    //! the propagation.
    struct Interval {
        size_t var;
        val_t left;
        val_t right;
        val_t weight;
        bool changed; //!< whether a bound changed since the last propagation
        sum_t u;      //!< earliest end of all intervals starting at or after this one
    };

    //! Propagates the lower bounds of (negated) elements.
    //!
    //! To propagate upper bounds, the intervals are mirrored: an element
    //! occupying `[x, x+w-1]` becomes `[-x-(w-1), -x]`. Hence, the lower bound of
    //! a mirrored interval is the one of view `-x` minus an offset of `w-1`.
    template <bool negated> struct Algorithm { // NOLINT(cppcoreguidelines-pro-type-member-init)
        using It = std::vector<Interval>::iterator;

        [[nodiscard]] static auto lower(Interval const &i) -> val_t { return negated ? -i.right : i.left; }

        [[nodiscard]] static auto upper(Interval const &i) -> val_t { return negated ? -i.left : i.right; }

        //! Propagate the new lower bound b of an interval.
        [[nodiscard]] auto update_bound(std::vector<lit_t> &reason, Interval &i, val_t b) -> bool {
            auto ass = cc.assignment();
            auto view = View<negated>{solver.var_state(i.var)};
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
            auto value = std::min((negated ? b + i.weight - 1 : b) - 1, view.upper());
            // bounds are only propagated if the constraint literal is true
            if (!ass.is_true(clit) && value < view.upper()) {
                return true;
            }
            auto lit = -view.get_literal(solver, cc, value);
            if (ass.is_true(lit)) {
                return true;
            }
            reason.emplace_back(view.get_literal(solver, cc, view.lower() - 1));
            reason.emplace_back(lit);
            return cc.add_clause(reason);
        }

        [[nodiscard]] auto calculate_reason(val_t a, It j) -> std::vector<lit_t> & {
            auto ass = cc.assignment();
            auto &reason = solver.temp_reason();
            if (!ass.is_fixed(clit)) {
                reason.emplace_back(-clit);
            }
            for (auto i = begin; i != j; ++i) {
                // Since [a, b] is a maximal hall interval, the reason
                // includes all variables contained in the range [a, b].
                // Because b is the current upper bound, all upper
                // bounds of intervals k are smaller or equal than b.
                if (lower(*i) >= a) {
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

        //! Propagate hall interval [a, b].
        [[nodiscard]] auto propagate(val_t a, val_t b, It i) -> bool {
            std::vector<lit_t> *reason{nullptr};
            size_t size{0};
            for (auto j = i + 1; j != end; ++j) {
                if (lower(*j) >= a && lower(*j) <= b) {
                    if (reason == nullptr) {
                        reason = &calculate_reason(a, i + 1);
                        size = reason->size();
                    }
                    if (!update_bound(*reason, *j, b + 1)) {
                        return false;
                    }
                    if (cc.assignment().is_false(clit)) {
                        return true;
                    }
                    reason->resize(size);
                }
            }
            return true;
        }

        [[nodiscard]] auto insert(It i) -> bool {
            auto k = end;

            i->u = lower(*i) + i->weight - 1;

            for (auto j = begin; j != i; ++j) {
                if (lower(*j) < lower(*i)) {
                    j->u += i->weight;
                    if (j->u > upper(*i)) {
                        return cc.add_clause(calculate_reason(lower(*j), i + 1));
                    }
                    if (j->u == upper(*i) && (k == end || lower(*j) < lower(*k))) {
                        k = j;
                    }
                } else {
                    i->u += j->weight;
                }
            }

            if (i->u > upper(*i)) {
                return cc.add_clause(calculate_reason(lower(*i), i + 1));
            }
            if (i->u == upper(*i) && (k == end || lower(*i) < lower(*k))) {
                k = i;
            }

            return k == end || propagate(lower(*k), upper(*i), i);
        }

        [[nodiscard]] auto propagate() -> bool {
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

        [[nodiscard]] static auto run(Solver &solver, AbstractClauseCreator &cc, lit_t clit, bool force_update,
                                      It begin, It end) -> bool {
            // Note: the constraint could also be disabled as soon as all
            // subsequences became singletons.
            std::sort(begin, end, [](auto const &a, auto const &b) -> auto { return upper(a) < upper(b); });
            for (auto it = std::make_reverse_iterator(end), ie = std::make_reverse_iterator(begin);
                 it != ie && !cc.assignment().is_false(clit);) {
                val_t min = lower(*it);
                auto je = it.base();
                bool has_change = force_update || it->changed;
                for (++it; it != ie && upper(*it) >= min; ++it) {
                    min = std::min(lower(*it), min);
                    has_change = has_change || it->changed;
                }
                if (has_change && !Algorithm{solver, cc, it.base(), je, clit}.propagate()) {
                    return false;
                }
            }
            return true;
        }

        Solver &solver;            // NOLINT
        AbstractClauseCreator &cc; // NOLINT
        It begin;
        It end;
        lit_t clit;
    };

  public:
    explicit DisjointConstraintState(DisjointConstraint &constraint) : constraint_{constraint} {
        intervals_.reserve(constraint.size());
        for (auto const &[val, var] : constraint_) {
            intervals_.emplace_back(Interval{var, 0, 0, val, true, 0});
        }
    }

    auto constraint() -> DisjointConstraint & override { return constraint_; }

    void attach(Solver &solver) override {
        for (auto const &element : constraint_) {
            solver.add_var_watch(element.second, 1, *this);
        }
    }

    [[nodiscard]] auto copy() const -> UniqueConstraintState override {
        return UniqueConstraintState{new DisjointConstraintState(*this)};
    }

    void undo([[maybe_unused]] val_t i, [[maybe_unused]] val_t diff) override { force_update_ = true; }

    [[nodiscard]] auto propagate(Solver &solver, AbstractClauseCreator &cc, [[maybe_unused]] bool check_state)
        -> bool override {
        // Note: One could even track whole partitions but currently the
        // sorting does not dominate the runtime. Maybe this would change with
        // a fast O(n*log(n)) propagation algorithm.
        // TODO: the state could still be checked...

        // Note: Bounds are only propagated if the constraint literal is true.
        // Hence, everything has to be propagated on the level where it became
        // true.
        auto ass = cc.assignment();
        auto clit = constraint_.literal();
        bool force_update = force_update_ || (ass.is_true(clit) && ass.level(clit) == ass.decision_level());
        force_update_ = false;

        for (auto &x : intervals_) {
            auto &vs = solver.var_state(x.var);
            auto left = vs.lower_bound();
            auto right = vs.upper_bound() + x.weight - 1;
            x.changed = x.left != left || x.right != right;
            x.left = left;
            x.right = right;
        }

        return Algorithm<false>::run(solver, cc, clit, force_update, intervals_.begin(), intervals_.end()) &&
               Algorithm<true>::run(solver, cc, clit, force_update, intervals_.begin(), intervals_.end());
    }

    [[nodiscard]] auto check_solution(Solver const &solver) const -> bool override {
        IntervalSet<val_t> used;
        for (auto [weight, var] : constraint_) {
            auto value = solver.get_value(var);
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
