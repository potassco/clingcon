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

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <set>

using namespace Clingcon;

namespace {

auto make_set(std::initializer_list<std::pair<val_t, val_t>> intervals) -> IntervalSet<val_t> {
    IntervalSet<val_t> res;
    for (auto [begin, end] : intervals) {
        res.add(begin, end);
    }
    return res;
}

auto values(IntervalSet<val_t> set) -> std::set<val_t> {
    std::set<val_t> res;
    set.enumerate([&](val_t value) -> bool { return res.emplace(value).second; });
    return res;
}

} // namespace

TEST_CASE("domain", "[domain]") {
    SECTION("no gaps") {
        for (auto const &dom :
             {Domain{}, Domain{IntervalSet<val_t>{}}, Domain{make_set({{3, 6}})}, Domain{make_set({{3, 6}, {6, 8}})}}) {
            REQUIRE(!dom.has_gaps());
            for (val_t value : {MIN_VAL, -1, 0, 4, 7, MAX_VAL}) {
                REQUIRE(dom.position(value) == value);
                REQUIRE(dom.value(value) == value);
                REQUIRE(dom.floor(value) == value);
                REQUIRE(dom.next(value) == value + 1);
            }
            REQUIRE(values(dom.intervals(2, 4)) == std::set<val_t>{2, 3, 4});
        }
    }
    SECTION("gaps") {
        for (auto const &set : {make_set({{0, 1}, {457, 458}}), make_set({{-7, -4}, {-2, -1}, {1, 4}, {9, 10}}),
                                make_set({{-20, -10}, {-9, 5}, {6, 7}}), make_set({{1, 2}, {3, 4}, {5, 6}, {7, 8}})}) {
            auto dom = Domain{set};
            auto vals = values(set);
            auto [min, max] = std::pair{*vals.begin(), *vals.rbegin()};
            REQUIRE(dom.has_gaps());
            REQUIRE(dom.position(max) - dom.position(min) + 1 == static_cast<val_t>(vals.size()));
            // there are no gaps before and after the domain
            for (auto value = min - 3; value != max + 3; ++value) {
                CAPTURE(value);
                auto contained = [&](val_t x) -> bool { return x < min || x > max || vals.contains(x); };
                auto floor = value;
                while (!contained(floor)) {
                    --floor;
                }
                auto next = value + 1;
                while (!contained(next)) {
                    ++next;
                }
                REQUIRE(dom.floor(value) == floor);
                REQUIRE(dom.next(value) == next);
                REQUIRE(dom.value(dom.position(value)) == floor);
                REQUIRE(dom.position(next) == dom.position(value) + 1);
            }
            REQUIRE(values(dom.intervals(min, max)) == vals);
            for (auto lower = min; lower <= max; ++lower) {
                auto expected = vals;
                std::erase_if(expected, [&](auto x) -> bool { return x < lower || x > max - 1; });
                REQUIRE(values(dom.intervals(lower, max - 1)) == expected);
            }
            // bounds outside of the domain
            REQUIRE(values(dom.intervals(min - 2, min - 1)) == std::set<val_t>{min - 2, min - 1});
        }
    }
    SECTION("large values") {
        auto dom = Domain{make_set({{MIN_VAL, MIN_VAL + 1}, {0, 1}, {MAX_VAL, MAX_VAL + 1}})};
        REQUIRE(dom.floor(MAX_VAL - 1) == 0);
        REQUIRE(dom.next(MIN_VAL) == 0);
        REQUIRE(dom.next(0) == MAX_VAL);
        REQUIRE(dom.position(MAX_VAL) - dom.position(MIN_VAL) == 2);
    }
}
