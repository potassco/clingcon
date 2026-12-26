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

#ifndef CLINGCON_VIEW_H
#define CLINGCON_VIEW_H

#include <clingcon/lexicographic.hh>
#include <clingcon/solver.hh>

#include <algorithm>

//! @file clingcon/view.hh
//! This module provides views on integer variables to handle positive and
//! negative coefficients uniformly.
//!
//! @author Roland Kaminski

namespace Clingcon {

//! View on a variable `x` or its negation `-x`.
//!
//! The literal for `-x <= v` is the complement of the one for `x <= -v-1`.
//! Values are bounded by `MIN_VAL` and `MAX_VAL`, which ensures that they can
//! be negated and that one can be added or subtracted.
template <bool is_negated> class View {
  public:
    //! Whether this is a view on the negation of the variable.
    static constexpr bool negated = is_negated;

    explicit View(VarState &vs) : vs_{vs} {}

    //! Get the current lower bound.
    [[nodiscard]] auto lower() const -> val_t {
        if constexpr (negated) {
            return -vs_.upper_bound();
        } else {
            return vs_.lower_bound();
        }
    }

    //! Get the current upper bound.
    [[nodiscard]] auto upper() const -> val_t {
        if constexpr (negated) {
            return -vs_.lower_bound();
        } else {
            return vs_.upper_bound();
        }
    }

    //! Get the lower bound on the top level.
    [[nodiscard]] auto min() const -> val_t {
        if constexpr (negated) {
            return -vs_.max_bound();
        } else {
            return vs_.min_bound();
        }
    }

    //! Get the largest value in the domain less than or equal to the given one.
    [[nodiscard]] auto floor(val_t value) const -> val_t {
        return negated ? -vs_.domain().next(-value - 1) : vs_.domain().floor(value);
    }

    //! Get the smallest value in the domain greater than the given one.
    [[nodiscard]] auto next(val_t value) const -> val_t {
        return negated ? -vs_.domain().floor(-value - 1) : vs_.domain().next(value);
    }

    //! Count the values in the domain that are at least lower but smaller than
    //! upper.
    [[nodiscard]] auto count(val_t lower, val_t upper) const -> val_t {
        auto const &dom = vs_.domain();
        return negated ? dom.position(-lower) - dom.position(-upper)
                       : dom.position(upper - 1) - dom.position(lower - 1);
    }

    //! Traverse the literals for `view <= v` with `v > value`.
    //!
    //! See VarState::with_gt().
    template <class F> auto with_gt(val_t value, F &&f) const {
        if constexpr (negated) {
            return vs_.with_lt(map_(value), [&](auto ib, auto ie, auto get_lit, auto get_val, auto inc) {
                return std::invoke(
                    std::forward<F>(f), ib, ie, [&](auto it) -> lit_t { return map_lit_(get_lit(it)); },
                    [&](auto it) -> val_t { return map_(get_val(it)); }, inc);
            });
        } else {
            return vs_.with_gt(value, std::forward<F>(f));
        }
    }

    //! Check if there is an order literal for `view <= value`.
    [[nodiscard]] auto has_literal(val_t value) const -> bool { return vs_.has_literal(map_(value)); }

    //! Get the literal for `view <= value`.
    //!
    //! See Solver::get_literal().
    [[nodiscard]] auto get_literal(Solver &solver, AbstractClauseCreator &cc, val_t value) const -> lit_t {
        return map_lit_(solver.get_literal(cc, vs_, map_(value)));
    }

    //! Get the literal for `view <= value` where the literal can become a fact
    //! if there is none yet.
    //!
    //! See Solver::update_literal().
    [[nodiscard]] auto update_literal(Solver &solver, AbstractClauseCreator &cc, val_t value, bool fact) const
        -> lit_t {
        auto truth = fact ? (negated ? TruthValue::False : TruthValue::True) : TruthValue::Free;
        return map_lit_(solver.update_literal(cc, vs_, map_(value), truth));
    }

    //! Get the existing order literal `view <= v` with the smallest `v >= value`.
    [[nodiscard]] auto order_lit_ge(val_t value) const -> VarState::OrderLiteralOpt {
        if constexpr (negated) {
            auto ret = vs_.order_lit_le(map_(value));
            return ret.has_value() ? VarState::OrderLiteralOpt{{-ret->first, map_(ret->second)}} : std::nullopt;
        } else {
            return vs_.order_lit_ge(value);
        }
    }

  private:
    [[nodiscard]] static auto map_(val_t value) -> val_t { return negated ? -value - 1 : value; }
    [[nodiscard]] static auto map_lit_(lit_t lit) -> lit_t { return negated ? -lit : lit; }

    VarState &vs_; // NOLINT
};

//! Call the given function with a view and a positive coefficient such that
//! their product is equal to the one of the given variable and coefficient.
//!
//! The coefficient is passed with type `sum_t` to avoid overflows.
template <class F> auto with_view(VarState &vs, val_t co, F &&f) -> decltype(auto) {
    if (co > 0) {
        return std::forward<F>(f)(View<false>{vs}, static_cast<sum_t>(co));
    }
    return std::forward<F>(f)(View<true>{vs}, -static_cast<sum_t>(co));
}

//! Overload of the above function for coefficient vectors.
template <class F> auto with_view(VarState &vs, LexCoefficient co, F &&f) -> decltype(auto) {
    if (co.positive()) {
        return std::forward<F>(f)(View<false>{vs}, co);
    }
    return std::forward<F>(f)(View<true>{vs}, -co);
}

//! Calculate the lower and upper bound of a linear term.
template <class T> [[nodiscard]] auto calculate_bounds(Solver &solver, T const &elements) -> std::pair<sum_t, sum_t> {
    sum_t lower = 0;
    sum_t upper = 0;
    for (auto [co, var] : elements) {
        auto const &vs = solver.var_state(var);
        auto [min, max] =
            std::minmax({static_cast<sum_t>(co) * vs.lower_bound(), static_cast<sum_t>(co) * vs.upper_bound()});
        lower += min;
        upper += max;
    }
    return {lower, upper};
}

} // namespace Clingcon

#endif // CLINGCON_VIEW_H
