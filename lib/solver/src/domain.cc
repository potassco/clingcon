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

#include "clingcon/domain.hh"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <limits>

namespace Clingcon {

namespace {

//! Get the last range not starting after the given value or position.
//!
//! The first range is returned if there is no such range.
template <class R, class P> auto find_range(R const &ranges, val_t value, P projection) {
    auto it = std::ranges::upper_bound(ranges, value, std::less{}, projection);
    return it != ranges.begin() ? it - 1 : it;
}

} // namespace

Domain::Domain(IntervalSet<val_t> const &intervals) {
    std::vector<Range> ranges;
    val_t position = 0;
    for (auto [begin, end] : intervals) {
        ranges.emplace_back(begin, position);
        position += end - begin;
    }
    if (ranges.size() > 1) {
        ranges_ = std::make_shared<std::vector<Range> const>(std::move(ranges));
    }
}

auto Domain::position_(val_t value) const -> val_t {
    auto it = find_range(*ranges_, value, &Range::value);
    auto position = it->position + (value - it->value);
    // the value is in the gap after the range
    if (auto next = it + 1; next != ranges_->end()) {
        position = std::min(position, next->position - 1);
    }
    return position;
}

auto Domain::value_(val_t position) const -> val_t {
    auto it = find_range(*ranges_, position, &Range::position);
    return it->value + (position - it->position);
}

auto Domain::intervals(val_t lower, val_t upper) const -> IntervalSet<val_t> {
    IntervalSet<val_t> res;
    if (!has_gaps()) {
        res.add(lower, upper + 1);
        return res;
    }
    for (auto it = ranges_->begin(), ie = ranges_->end(); it != ie; ++it) {
        auto begin = it != ranges_->begin() ? std::max(lower, it->value) : lower;
        auto end = it + 1 != ie ? std::min(upper, value_((it + 1)->position - 1)) : upper;
        res.add(begin, end + 1);
    }
    return res;
}

auto add_term(IntervalSet<sum_t> &values, ValueTerm const &term, uint64_t &budget) -> bool {
    IntervalSet<sum_t> res;
    auto charge = [&budget](uint64_t effort) -> bool {
        auto ret = effort <= budget;
        budget -= ret ? effort : 0;
        return ret;
    };
    auto const &[co, domain] = term;
    auto step = std::abs(static_cast<sum_t>(co));
    for (auto [begin, end] : domain) {
        // the values step*i + first with 0 <= i < size have to be added
        auto first = std::min(static_cast<sum_t>(co) * begin, static_cast<sum_t>(co) * (end - 1));
        auto size = static_cast<sum_t>(end) - begin;
        IntervalSet<sum_t> sums;
        for (auto [lower, upper] : values) {
            if (!charge(1)) {
                return false;
            }
            // Note: There are no gaps if the interval is at least as large as
            // the distance between the values added.
            if (upper - lower >= step) {
                res.add(lower + first, upper + first + (step * (size - 1)));
            } else {
                sums.add(lower + first, upper + first);
            }
        }
        // Note: The number of values considered is doubled in each iteration.
        // This way, intervals can be merged early.
        for (sum_t count = 1; count < size && !sums.empty();) {
            if (!charge(std::distance(sums.begin(), sums.end()))) {
                return false;
            }
            auto next = std::min(count, size - count);
            auto current = sums;
            for (auto [lower, upper] : current) {
                sums.add(lower + (step * next), upper + (step * next));
            }
            count += next;
        }
        res.extend(sums);
    }
    values = std::move(res);
    return true;
}

auto restrict_sum(std::span<ValueTerm const> terms, sum_t rhs, uint64_t &budget)
    -> std::optional<std::vector<IntervalSet<val_t>>> {
    // make sure that sums are representable
    auto range = (std::numeric_limits<sum_t>::max() / 2) - std::abs(rhs);
    for (auto const &[co, domain] : terms) {
        if (domain.empty()) {
            return std::vector<IntervalSet<val_t>>(terms.size());
        }
        auto value = std::max(std::abs(domain.begin()->first), std::abs(domain.rbegin()->second));
        range -= std::min(range, std::abs(static_cast<sum_t>(co)) * value);
    }
    if (range <= 0) {
        return std::nullopt;
    }

    // the sums of the terms following each term minus the right-hand side
    std::vector<IntervalSet<sum_t>> rest(terms.size() + 1);
    rest.back().add(-rhs, -rhs + 1);
    for (auto i = terms.size(); i != 0; --i) {
        rest[i - 1] = rest[i];
        if (!add_term(rest[i - 1], terms[i - 1], budget)) {
            return std::nullopt;
        }
    }

    std::vector<IntervalSet<val_t>> res;
    res.reserve(terms.size());
    // the sums of the terms preceding the current term
    IntervalSet<sum_t> sums;
    sums.add(0, 1);
    for (size_t i = 0; i != terms.size(); ++i) {
        auto const &[co, domain] = terms[i];
        auto size = [](auto const &set) -> uint64_t { return std::distance(set.begin(), set.end()); };
        auto effort = size(sums) * size(rest[i + 1]);
        if (budget < effort) {
            return std::nullopt;
        }
        budget -= effort;
        // the term has to be equal to the negation of the sum of the others
        IntervalSet<val_t> values;
        for (auto [a, b] : sums) {
            for (auto [c, d] : rest[i + 1]) {
                auto lower = -(b - 1) - (d - 1);
                auto upper = -a - c;
                auto [first, last] = co > 0 ? std::pair{ceildiv<sum_t>(lower, co), floordiv<sum_t>(upper, co)}
                                            : std::pair{ceildiv<sum_t>(upper, co), floordiv<sum_t>(lower, co)};
                first = std::max<sum_t>(first, MIN_VAL);
                last = std::min<sum_t>(last, MAX_VAL);
                if (first <= last) {
                    values.add(static_cast<val_t>(first), static_cast<val_t>(last + 1));
                }
            }
        }
        values.intersect(domain);
        res.emplace_back(std::move(values));
        if (!add_term(sums, terms[i], budget)) {
            return std::nullopt;
        }
    }
    return res;
}

} // namespace Clingcon
