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

#ifndef CLINGCON_TYPES_H
#define CLINGCON_TYPES_H

#include <clingo/core.hh>

#include <cstdint>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

//! @file clingcon/types.hh
//! Basic types and arithmetic functions.
//!
//! @author Roland Kaminski

namespace Clingcon {

using level_t = uint32_t;            //!< type for decision levels
using lit_t = Clingo::SolverLiteral; //!< type for solver and program literals
using var_t = uint32_t;              //!< indexes of variables
using val_t = int32_t;               //!< type for values of variables and coefficients
using sum_t = int64_t;               //!< type for summing up values
//! Type to represent costs, which are ordered lexicographically.
using CostVec = std::vector<sum_t>;
using co_var_t = std::pair<val_t, var_t>; //!< coefficient/variable pair
using CoVarVec = std::vector<co_var_t>;

//! The maximum value for variables/coefficients in clingcon.
//!
//! This is the largest supported integer value. It is chosen like this so that
//! MAX_VAL-MIN_VAL does not overflow and we can always add 1 even to the
//! difference.
constexpr val_t MAX_VAL = std::numeric_limits<val_t>::max() / 2;
//! The minimum value for variables/coefficients in clingcon.
//!
//! The minimum is chosen so that the product of two values will always fit
//! into Clingcon::sum_t.
constexpr val_t MIN_VAL = -MAX_VAL;

constexpr lit_t TRUE_LIT{1}; //!< The true literal.
constexpr var_t INVALID_VAR{std::numeric_limits<var_t>::max()};

//! Test whether a variable is valid.
inline auto is_valid_var(var_t var) -> bool {
    return var < INVALID_VAR;
}

//! An interval of a disjoint constraint.
//!
//! The interval starts at the sum of the variable and the offset. It starts at
//! the offset if the variable is invalid.
struct DisjointElement {
    val_t weight; //!< the length of the interval
    var_t var;    //!< the variable or INVALID_VAR
    val_t offset; //!< the offset added to the variable
};
using DisjointElementVec = std::vector<DisjointElement>;

template <class I> inline auto check_valid_value(I val) -> val_t {
    if (val < MIN_VAL) {
        throw std::underflow_error("value out of range");
    }
    if (val > MAX_VAL) {
        throw std::overflow_error("value out of range");
    }
    return val;
}

namespace detail {

template <int X> using int_type = std::integral_constant<int, X>;
template <class T, class S> inline void sc_check(S s, int_type<0> t) { // same sign
    static_cast<void>(t);
    if (!std::is_same_v<T, S> && (s < std::numeric_limits<T>::min() || s > std::numeric_limits<T>::max())) {
        throw std::overflow_error("safe cast failed");
    }
}
template <class T, class S> inline void sc_check(S s, int_type<-1> t) { // Signed -> Unsigned
    static_cast<void>(t);
    if (s < 0 || static_cast<S>(static_cast<T>(s)) != s) {
        throw std::overflow_error("safe cast failed");
    }
}
template <class T, class S> inline void sc_check(S s, int_type<1> t) { // Unsigned -> Signed
    static_cast<void>(t);
    if (s > static_cast<std::make_unsigned_t<T>>(std::numeric_limits<T>::max())) {
        throw std::overflow_error("safe cast failed");
    }
}

} // namespace detail

//! A safe numeric cast raising an exception if the target type cannot hold the value.
template <class T, class S> inline auto safe_cast(S s) -> T {
    constexpr int sv =
        static_cast<int>(std::numeric_limits<T>::is_signed) - static_cast<int>(std::numeric_limits<S>::is_signed);
    detail::sc_check<T>(s, detail::int_type<sv>());
    return static_cast<T>(s);
}

//! Calculate the midpoint of two values of integral type.
template <typename I> auto midpoint(I a, I b) noexcept -> I {
    using U = std::make_unsigned_t<I>;
    return static_cast<I>(static_cast<U>(a) + ((static_cast<U>(b) - static_cast<U>(a)) / 2));
}

template <typename I> auto floordiv(I n, I m) -> I {
    I quot = n / m;
    // division truncates, which rounds up if the quotient is negative
    return (n < 0) != (m < 0) && n % m != 0 ? quot - 1 : quot;
}

template <typename I> auto ceildiv(I n, I m) -> I {
    I quot = n / m;
    // division truncates, which rounds down if the quotient is positive
    return (n < 0) == (m < 0) && n % m != 0 ? quot + 1 : quot;
}

//! Safely add a and b throwing an exception in case of overflow/underflow.
template <typename Int> auto safe_add(Int a, Int b) -> Int {
    if (b > 0) {
        if (a > std::numeric_limits<Int>::max() - b) {
            throw std::overflow_error("integer overflow");
        }
    } else if (b < 0) {
        if (a < std::numeric_limits<Int>::min() - b) {
            throw std::underflow_error("integer underflow");
        }
    }
    return a + b;
}

//! Safely subtract a and b throwing an exception in case of
//! overflow/underflow.
template <typename Int> auto safe_sub(Int a, Int b) -> Int {
    if (b > 0) {
        if (a < std::numeric_limits<Int>::min() + b) {
            throw std::underflow_error("integer underflow");
        }
    } else if (b < 0) {
        if (a > std::numeric_limits<Int>::max() + b) {
            throw std::overflow_error("integer overflow");
        }
    }
    return a - b;
}

//! Safely multiply a and b throwing an exception in case of
//! overflow/underflow.
template <typename Int> auto safe_mul(Int a, Int b) -> Int {
    if (a > 0) {
        if (b > 0) {
            if (a > (std::numeric_limits<Int>::max() / b)) {
                throw std::overflow_error("integer overflow");
            }
        } else if (b < (std::numeric_limits<Int>::min() / a)) {
            throw std::underflow_error("integer underflow");
        }
    } else {
        if (b > 0) {
            if (a < (std::numeric_limits<Int>::min() / b)) {
                throw std::underflow_error("integer underflow");
            }
        } else if (a < 0 && b < (std::numeric_limits<Int>::max() / a)) {
            throw std::overflow_error("integer overflow");
        }
    }
    return a * b;
}

//! Safely divide a and b throwing an exception in case of overflow or if b
//! is zero.
//!
//! Like in clingo, the result is rounded down.
template <typename Int> auto safe_div(Int a, Int b) -> Int {
    if (a == std::numeric_limits<Int>::min() && b == -1) {
        throw std::overflow_error("integer overflow");
    }
    if (b == 0) {
        throw std::runtime_error("division by zero");
    }
    return floordiv(a, b);
}

//! Safely calculate the modulo of a and b throwing an exception in case of
//! overflow or if b is zero.
//!
//! Like in clingo, the result has the same sign as b.
template <typename Int> auto safe_mod(Int a, Int b) -> Int {
    if (a == std::numeric_limits<Int>::min() && b == -1) {
        throw std::overflow_error("integer overflow");
    }
    if (b == 0) {
        throw std::runtime_error("division by zero");
    }
    auto r = a % b;
    return r != 0 && (r < 0) != (b < 0) ? r + b : r;
}

//! Safely raise a to the power of b throwing an exception in case of
//! overflow/underflow or if the exponent is negative.
template <typename Int> auto safe_pow(Int a, Int b) -> Int {
    if (b < 0) {
        throw std::runtime_error("negative exponent");
    }
    Int res = 1;
    while (true) {
        if (b % 2 != 0) {
            res = safe_mul(res, a);
        }
        b /= 2;
        if (b == 0) {
            return res;
        }
        // Note: this can only fail if the result does not fit either
        a = safe_mul(a, a);
    }
}

//! Safely invert a throwing an exception in case of an underflow.
template <typename Int> auto safe_inv(Int a) -> Int {
    if (a == std::numeric_limits<Int>::min()) {
        throw std::overflow_error("integer overflow");
    }
    return -a;
}

//! Get the greatest common divisor of the coefficients of the given elements.
//!
//! The function returns zero if there are no elements.
template <class Elements> [[nodiscard]] auto gcd_coefficients(Elements const &elements) -> val_t {
    val_t divisor = 0;
    for (auto const &element : elements) {
        divisor = std::gcd(divisor, element.first);
    }
    return divisor;
}

} // namespace Clingcon

#endif // CLINGCON_TYPES_H
