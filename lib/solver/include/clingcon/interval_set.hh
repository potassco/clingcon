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

#ifndef CLINGCON_INTERVAL_SET_H
#define CLINGCON_INTERVAL_SET_H

#include <algorithm>
#include <iterator>
#include <map>
#include <utility>

//! @file clingcon/interval_set.hh
//! Sets of intervals.
//!
//! @author Roland Kaminski

namespace Clingcon {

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

    //! Check if the set contains an interval.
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

    //! Check if the set intersects with an interval.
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

    //! Remove an interval from the set.
    void remove(T const &a, T const &b) {
        if (!(a < b)) {
            return;
        }
        //     v
        //     |-------|
        // |-----|  |-----|
        //          ^
        auto it = map_.lower_bound(a);
        if (it != map_.begin()) {
            auto prev = std::prev(it);
            if (a < prev->second) {
                auto end = std::exchange(prev->second, a);
                // |-----------|
                //   |-------|
                if (b < end) {
                    map_.emplace_hint(it, b, std::move(end));
                    return;
                }
            }
        }
        while (it != map_.end() && it->first < b) {
            //         v
            // |-------|
            //      |-----|
            if (b < it->second) {
                auto end = std::move(it->second);
                map_.emplace_hint(map_.erase(it), b, std::move(end));
                return;
            }
            it = map_.erase(it);
        }
    }

    //! Inplace intersection with given interval set.
    //!
    //! This only touches intervals that are changed. Hence, it is efficient to
    //! intersect a large set with many small ones.
    void intersect(IntervalSet const &other) {
        if (empty() || &other == this) {
            return;
        }
        auto first = begin()->first;
        auto last = rbegin()->second;
        for (auto const &[a, b] : other) {
            remove(first, a);
            first = std::max(first, b);
        }
        remove(first, last);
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

} // namespace Clingcon

#endif // CLINGCON_INTERVAL_SET_H
