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

#include "clingcon/interval_set.hh"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <random>
#include <set>
#include <vector>

using namespace Clingcon;

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers)

TEST_CASE("interval-set", "[util]") { // NOLINT
    auto equal = [](IntervalSet<int> const &a, std::initializer_list<std::pair<const int, int>> b) -> bool {
        return std::ranges::equal(a, b);
    };
    IntervalSet<int> a;

    REQUIRE(a.empty());
    a.add(1, 2);
    REQUIRE(equal(a, {{1, 2}}));
    REQUIRE(!a.empty());
    a.add(3, 4);
    REQUIRE(equal(a, {{1, 2}, {3, 4}}));
    a.add(2, 3);
    REQUIRE(equal(a, {{1, 4}}));
    a.add(0, 5);
    REQUIRE(equal(a, {{0, 5}}));

    IntervalSet<int> b;
    b.add(2, 6);
    b.add(7, 10);
    a.extend(b);

    a.clear();
    a.add(1, 2);
    a.add(3, 4);
    a.add(5, 7);
    std::vector<int> enu;
    a.enumerate([&enu](int x) -> bool {
        enu.emplace_back(x);
        return true;
    });
    REQUIRE(enu == (std::vector<int>{1, 3, 5, 6}));

    REQUIRE(!a.contains(0));
    REQUIRE(a.contains(1));
    REQUIRE(!a.contains(2));
    REQUIRE(a.contains(3));
    REQUIRE(!a.contains(4));
    REQUIRE(a.contains(5));
    REQUIRE(a.contains(6));
    REQUIRE(!a.contains(7));

    REQUIRE(a.contains(1, 2));
    REQUIRE(a.contains(3, 4));
    REQUIRE(a.contains(5, 6));
    REQUIRE(a.contains(6, 7));
    REQUIRE(a.contains(5, 7));
    REQUIRE(!a.contains(0, 2));
    REQUIRE(!a.contains(1, 3));
    REQUIRE(!a.contains(0, 3));

    // {1, 3, 5, 6}
    auto intersect = [&a](IntervalSet<int> const &c) -> IntervalSet<int> {
        auto res = a;
        res.intersect(c);
        return res;
    };
    IntervalSet<int> c;
    REQUIRE(intersect(c).empty());
    c.add(0, 10);
    REQUIRE(equal(intersect(c), {{1, 2}, {3, 4}, {5, 7}}));
    c.clear();
    c.add(2, 3);
    c.add(4, 5);
    REQUIRE(intersect(c).empty());
    c.add(3, 6);
    c.add(8, 9);
    REQUIRE(equal(intersect(c), {{3, 4}, {5, 6}}));
}

TEST_CASE("interval-set operations", "[util]") {
    std::mt19937 rng{1}; // NOLINT
    auto rand = [&rng](int a, int b) -> int { return std::uniform_int_distribution<int>{a, b}(rng); };
    auto values = [](IntervalSet<int> set) -> std::set<int> {
        std::set<int> res;
        set.enumerate([&](int value) -> bool { return res.emplace(value).second; });
        return res;
    };
    // intervals must neither overlap nor touch
    auto valid = [](IntervalSet<int> const &set) -> bool {
        std::optional<int> last;
        return std::ranges::all_of(set, [&](auto const &interval) -> bool {
            auto ret = interval.first < interval.second && (!last.has_value() || *last < interval.first);
            last = interval.second;
            return ret;
        });
    };
    for (int run = 0; run != 1000; ++run) {
        auto make = [&]() -> IntervalSet<int> {
            IntervalSet<int> set;
            for (int i = 0, n = rand(0, 5); i != n; ++i) {
                auto a = rand(0, 20);
                set.add(a, a + rand(0, 5));
            }
            return set;
        };
        auto a = make();
        auto b = make();
        std::set<int> expected;
        std::ranges::set_intersection(values(a), values(b), std::inserter(expected, expected.end()));
        auto c = a;
        c.intersect(b);
        REQUIRE(valid(c));
        REQUIRE(values(c) == expected);

        auto x = rand(0, 25);
        auto y = x + rand(-1, 10);
        expected = values(a);
        std::erase_if(expected, [&](int value) -> bool { return x <= value && value < y; });
        a.remove(x, y);
        REQUIRE(valid(a));
        REQUIRE(values(a) == expected);
    }
}

// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)
