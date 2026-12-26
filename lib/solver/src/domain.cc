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
#include <functional>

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

} // namespace Clingcon
