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

#ifndef CLINGCON_UTIL_H
#define CLINGCON_UTIL_H

#include <chrono>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <vector>

//! @file clingcon/util.hh
//! Very general utility functions.
//!
//! @author Roland Kaminski

namespace Clingcon {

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
    using std::div;
    auto a = div(n, m);
    if (((n < 0) ^ (m < 0)) && a.rem != 0) {
        a.quot--;
    }
    return a.quot;
}

template <typename I> auto ceildiv(I n, I m) -> I {
    using std::div;
    auto a = div(n, m);
    // division truncates, which rounds down if the quotient is positive
    if (!((n < 0) ^ (m < 0)) && a.rem != 0) {
        a.quot++;
    }
    return a.quot;
}

//! Simple timer that adds the elapsed time to the given `double` upon
//! destruction.
class Timer {
    using Clock = std::chrono::high_resolution_clock;
    using Time = std::chrono::time_point<Clock>;
    using Duration = std::chrono::duration<double>;

  public:
    //! Start the timer given a target where to store the elapsed time.
    explicit Timer(double &target) : target_{target}, start_{Clock::now()} {}

    //! Stop the timer storing the result.
    ~Timer() { target_ += Duration{Clock::now() - start_}.count(); }

    Timer(Timer const &) = delete;
    Timer(Timer &&) = delete;
    auto operator=(Timer const &) -> Timer & = delete;
    auto operator=(Timer &&) -> Timer & = delete;

  private:
    double &target_;
    Time start_;
};

//! Simplistic interval set class restricted to methods needed to implement
//! `&dom` statements.
template <typename T> class IntervalSet {
  public:
    using Map = std::map<T, T>;
    using Iterator = Map::const_iterator;
    using ReverseIterator = Map::const_reverse_iterator;

    //! Create an empty interval set.
    IntervalSet() = default;

    IntervalSet(const IntervalSet &) = default;
    IntervalSet(IntervalSet &&) noexcept = default;
    auto operator=(const IntervalSet &) -> IntervalSet & = default;
    auto operator=(IntervalSet &&) noexcept -> IntervalSet & = default;
    ~IntervalSet() = default;

    //! Iterator to the beginning of the set.
    [[nodiscard]] auto begin() const -> Iterator { return map_.begin(); }

    //! Iterator to the end of the set.
    [[nodiscard]] auto end() const -> Iterator { return map_.end(); }

    //! Iterator to the last element in the set.
    [[nodiscard]] auto rbegin() const -> ReverseIterator { return map_.rbegin(); }

    //! Iterator to pointing before the first element.
    [[nodiscard]] auto rend() const -> ReverseIterator { return map_.rend(); }

    //! Check if the set is empty.
    [[nodiscard]] auto empty() const -> bool { return map_.empty(); }

    //! Check if the set contains in interval.
    [[nodiscard]] auto contains(T const &a, T const &b) const -> bool {
        //           v
        //   |-------|
        // |---|  |---|  |---|
        //               ^
        auto it = map_.lower_bound(b);
        if (it == map_.begin()) {
            return false;
        }
        --it;
        //   v       v
        //   |-------|
        // |-----------|
        // ^           ^
        return !(a < it->first) && !(it->second < b);
    }

    //! Check if the set contains in interval.
    [[nodiscard]] auto intersects(T const &a, T const &b) const -> bool {
        if (b <= a) {
            return false;
        }
        //           v
        //   |-------|
        // |---|  |---|  |---|
        //               ^
        auto it = map_.lower_bound(b);
        if (it == map_.begin()) {
            return false;
        }
        --it;
        //   v
        //   |-------|
        // ------------|
        //             ^
        return it->second > a;
    }

    //! Check if the set contains a value.
    [[nodiscard]] auto contains(T const &a) const -> bool {
        //           v
        //   |-------|
        // |---|  |---|  |---|
        //               ^
        auto it = map_.upper_bound(a);
        if (it == map_.begin()) {
            return false;
        }
        --it;
        //   v       v
        //   |-------|
        // |-----------|
        // ^           ^
        return a < it->second;
    }

    //! Add an interval to the set.
    void add(T a, T b) {
        if (!(a < b)) {
            return;
        }
        //           v
        //   |-------|
        // |---|  |---|  |---|
        //               ^
        auto it = map_.upper_bound(b);
        while (it != map_.begin()) {
            --it;
            //       v
            //       |-------|
            // |---|            |---|
            //     ^
            if (it->second < a) {
                break;
            }
            // Note: This can only apply in the first iteration.
            //        v
            // -------|
            // -------------|
            //              ^
            if (b < it->second) {
                b = std::move(it->second);
            }
            //    v
            //    |-------|
            // |-----|
            // ^
            if (it->first < a) {
                it->second = std::move(b);
                return;
            }
            // |-------|
            //   |---|
            it = map_.erase(it);
        }
        map_.emplace_hint(it, std::move(a), std::move(b));
    }

    //! Inplace union with given interval set.
    void extend(IntervalSet const &other) {
        for (auto &[x, y] : other) {
            add(x, y);
        }
    }

    //! Clear the set.
    void clear() { map_.clear(); }

    //! Enumerate the values in the interval.
    //!
    //! This shoud be used on types that behave like integers.
    template <typename F> void enumerate(F f) {
        for (const auto &[x, y] : map_) {
            for (auto i = x; i < y; ++i) {
                if (!f(i)) {
                    return;
                }
            }
        }
    }

  private:
    std::map<T, T> map_;
};

// Some of the functions below could also be implemented using (much faster)
// compiler specific built-ins. For more information check the following links:
// - https://gcc.gnu.org/onlinedocs/gcc/Integer-Overflow-Builtins.html
// -
// https://wiki.sei.cmu.edu/confluence/display/c/INT32-C.+Ensure+that+operations+on+signed+integers+do+not+result+in+overflow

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

//! Safely divide a and b throwing an exception in case of overflow/underflow.
//!
//! Like in clingo, the result is rounded down.
template <typename Int> auto safe_div(Int a, Int b) -> Int {
    if (a == std::numeric_limits<Int>::min() && b == -1) {
        throw std::overflow_error("integer overflow");
    }
    if (b == 0) {
        if (a < 0) {
            throw std::underflow_error("integer underflow");
        }
        throw std::overflow_error("integer overflow");
    }
    return floordiv(a, b);
}

//! Safely calculate the modulo of a and b throwing an exception in case of
//! overflow/underflow.
//!
//! Like in clingo, the result has the same sign as b.
template <typename Int> auto safe_mod(Int a, Int b) -> Int {
    if (a == std::numeric_limits<Int>::min() && b == -1) {
        throw std::overflow_error("integer overflow");
    }
    if (b == 0) {
        if (a < 0) {
            throw std::underflow_error("integer underflow");
        }
        throw std::overflow_error("integer overflow");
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

} // namespace Clingcon

#endif // CLINGCON_UTIL_H
