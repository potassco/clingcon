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

#ifndef CLINGCON_DOMAIN_H
#define CLINGCON_DOMAIN_H

#include <clingcon/interval_set.hh>
#include <clingcon/types.hh>

#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

//! @file clingcon/domain.hh
//! This module provides domains of integer variables that can have gaps and
//! functions to calculate the values of sums over such variables.
//!
//! @author Roland Kaminski

namespace Clingcon {

//! The sequence of values a variable can take.
//!
//! A domain numbers its values consecutively. The position of a value in a gap
//! is the one of the preceding value in the domain. For example, given
//! `{0, 1, 5}`, the values from 1 to 4 have position 1 because constraints
//! `x <= 1` and `x <= 4` are equivalent.
//!
//! Domains just capture gaps. There are none before the smallest and after the
//! largest value, which have to be captured by the bounds of the variable. If
//! there are no gaps at all, then the position of a value is the value itself.
//!
//! Domains cannot be changed. Hence, copies share the same data.
class Domain {
  public:
    //! Create a domain without gaps.
    Domain() = default;

    //! Create a domain with the gaps between the given intervals.
    explicit Domain(IntervalSet<val_t> const &intervals);

    //! Check if the domain has gaps.
    [[nodiscard]] auto has_gaps() const -> bool { return ranges_ != nullptr; }

    //! Check if two domains have the same gaps.
    [[nodiscard]] friend auto operator==(Domain const &a, Domain const &b) -> bool {
        return a.ranges_ == b.ranges_ || (a.has_gaps() && b.has_gaps() && *a.ranges_ == *b.ranges_);
    }

    //! Get the number of ranges of consecutive values.
    [[nodiscard]] auto num_ranges() const -> size_t { return has_gaps() ? ranges_->size() : 1; }

    //! Get the position of the largest value less than or equal to the given
    //! one.
    [[nodiscard]] auto position(val_t value) const -> val_t { return has_gaps() ? position_(value) : value; }

    //! Get the value at the given position.
    [[nodiscard]] auto value(val_t position) const -> val_t { return has_gaps() ? value_(position) : position; }

    //! Get the largest value less than or equal to the given one.
    [[nodiscard]] auto floor(val_t value) const -> val_t { return has_gaps() ? value_(position_(value)) : value; }

    //! Get the smallest value greater than the given one.
    [[nodiscard]] auto next(val_t value) const -> val_t {
        return has_gaps() ? value_(position_(value) + 1) : value + 1;
    }

    //! Get the intervals with the values between the given bounds.
    [[nodiscard]] auto intervals(val_t lower, val_t upper) const -> IntervalSet<val_t>;

  private:
    //! A maximal range of consecutive values.
    struct Range {
        val_t value;    //!< the first value in the range
        val_t position; //!< the position of the first value

        [[nodiscard]] friend auto operator==(Range const &a, Range const &b) -> bool = default;
    };

    [[nodiscard]] auto position_(val_t value) const -> val_t;
    [[nodiscard]] auto value_(val_t position) const -> val_t;

    std::shared_ptr<std::vector<Range> const> ranges_; //!< the ranges if there are gaps
};

//! A coefficient together with the values of the variable it is multiplied
//! with.
struct ValueTerm {
    val_t co;
    IntervalSet<val_t> values;
};

//! Add each possible value of a term to each value in the given set.
//!
//! The number of intervals can grow exponentially with the number of terms
//! added. Hence, the effort in terms of the number of intervals added is
//! subtracted from the given budget. The function returns false without
//! changing the values if the budget is too small. All sums must be
//! representable.
[[nodiscard]] auto add_term(IntervalSet<sum_t> &values, ValueTerm const &term, uint64_t &budget) -> bool;

//! Restrict the values of the terms to those for which their sum can be equal
//! to the given value.
//!
//! The function returns nothing if the budget is too small (see add_term()) or
//! the sums are too large. The values are exact otherwise. If there is no solution, all of them are
//! empty.
[[nodiscard]] auto restrict_sum(std::span<ValueTerm const> terms, sum_t rhs, uint64_t &budget)
    -> std::optional<std::vector<IntervalSet<val_t>>>;

} // namespace Clingcon

#endif // CLINGCON_DOMAIN_H
