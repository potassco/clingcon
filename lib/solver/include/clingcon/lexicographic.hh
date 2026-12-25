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

#ifndef CLINGCON_LEXICOGRAPHIC_H
#define CLINGCON_LEXICOGRAPHIC_H

#include <clingcon/types.hh>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

//! @file clingcon/lexicographic.hh
//! This module provides arithmetic for linear constraints whose coefficients
//! are integers or vectors of integers.
//!
//! Vectors have one value for each level of an objective and are compared
//! lexicographically. This order is compatible with addition. Hence, linear
//! constraints over vectors can be propagated like linear constraints over
//! integers.
//!
//! @author Roland Kaminski

namespace Clingcon {

//! A non-zero coefficient vector.
//!
//! Only non-zero values are stored because most variables just appear on one
//! level. The class does not own the values.
class LexCoefficient {
  public:
    //! A non-zero value in the vector.
    struct Term {
        uint32_t level; //!< the index of the value
        val_t co;       //!< the non-zero value
    };

    //! Create a coefficient from the given terms ordered by level.
    explicit LexCoefficient(std::span<Term const> terms, bool negate = false) : terms_{terms}, negate_{negate} {
        assert(!terms_.empty());
        assert(std::ranges::is_sorted(terms_, std::less{}, &Term::level));
    }

    //! Get the number of non-zero values.
    [[nodiscard]] auto size() const -> size_t { return terms_.size(); }

    //! Get the index of the i-th non-zero value.
    [[nodiscard]] auto level(size_t i) const -> size_t { return terms_[i].level; }

    //! Get the i-th non-zero value.
    [[nodiscard]] auto value(size_t i) const -> sum_t {
        auto co = static_cast<sum_t>(terms_[i].co);
        return negate_ ? -co : co;
    }

    //! Check if the vector is greater than zero.
    [[nodiscard]] auto positive() const -> bool { return value(0) > 0; }

    //! Get the negated coefficient.
    [[nodiscard]] auto operator-() const -> LexCoefficient { return LexCoefficient{terms_, !negate_}; }

  private:
    std::span<Term const> terms_;
    bool negate_;
};

//! @name Operations on Slacks
//!
//! Coefficients have to be positive. The number `n` must not exceed the
//! difference between two values of a variable by more than one.
//! @{

//! Check if `slack < 0`.
[[nodiscard]] inline auto is_negative(sum_t slack) -> bool {
    return slack < 0;
}

//! Check if `co * n <= slack`.
[[nodiscard]] inline auto fits(sum_t co, sum_t n, sum_t slack) -> bool {
    return co * n <= slack;
}

//! Get the largest `n` with `co * n <= slack`.
[[nodiscard]] inline auto max_multiple(sum_t co, sum_t slack) -> sum_t {
    return floordiv<sum_t>(slack, co);
}

//! Calculate `slack += co * n`.
inline void add_multiple(sum_t &slack, sum_t co, sum_t n) {
    slack += co * n;
}

//! Check if `slack < 0`.
[[nodiscard]] inline auto is_negative(CostVec const &slack) -> bool {
    auto it = std::ranges::find_if(slack, [](sum_t value) -> bool { return value != 0; });
    return it != slack.end() && *it < 0;
}

//! Check if `co * n <= slack`.
[[nodiscard]] inline auto fits(LexCoefficient co, sum_t n, CostVec const &slack) -> bool {
    size_t j = 0;
    for (size_t i = 0; i != slack.size(); ++i) {
        sum_t value = 0;
        if (j != co.size() && co.level(j) == i) {
            value = co.value(j++) * n;
        }
        if (value != slack[i]) {
            return value < slack[i];
        }
    }
    return true;
}

//! Get the largest `n` with `co * n <= slack`.
//!
//! The result is limited to a range exceeding the difference between any two
//! values of a variable because there might be no largest `n`. Values at the
//! limits just indicate that `n` is out of range.
[[nodiscard]] inline auto max_multiple(LexCoefficient co, CostVec const &slack) -> sum_t {
    constexpr sum_t limit = static_cast<sum_t>(MAX_VAL) - MIN_VAL + 2;
    // levels before the first non-zero value do not depend on n
    for (size_t i = 0; i != co.level(0); ++i) {
        if (slack[i] != 0) {
            return slack[i] < 0 ? -limit : limit;
        }
    }
    auto n = floordiv<sum_t>(slack[co.level(0)], co.value(0));
    if (n <= -limit || n >= limit) {
        return std::clamp(n, -limit, limit);
    }
    // the remaining levels matter if there is no remainder
    return fits(co, n, slack) ? n : n - 1;
}

//! Calculate `slack += co * n`.
inline void add_multiple(CostVec &slack, LexCoefficient co, sum_t n) {
    for (size_t j = 0; j != co.size(); ++j) {
        slack[co.level(j)] += co.value(j) * n;
    }
}

//! @}

} // namespace Clingcon

#endif // CLINGCON_LEXICOGRAPHIC_H
