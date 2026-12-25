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

#include "clingcon/objective.hh"

#include <catch2/catch_test_macros.hpp>

using namespace Clingcon;

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers)

TEST_CASE("target selector", "[objective]") {
    TargetSelector sel{{.min_effort = 10}};
    // the distance is doubled until the range is bisected
    REQUIRE(sel.select(0, 100) == 100);
    sel.reached(10);
    REQUIRE(sel.select(0, 99) == 98);
    sel.reached(10);
    REQUIRE(sel.select(0, 97) == 94);
    REQUIRE(sel.select(-97, -10) == -13);
    REQUIRE(sel.select(95, 97) == 96);
    // there is just one or no better cost
    REQUIRE(sel.select(97, 97) == 97);
    REQUIRE(sel.select(98, 97) == 97);
    // the distance is halved when giving up
    sel.give_up(94, 97);
    REQUIRE(sel.select(0, 97) == 96);
    sel.give_up(96, 97);
    REQUIRE(sel.select(0, 97) == 97);
    sel.give_up(97, 97);
    REQUIRE(sel.select(0, 97) == 97);
    // the distance does not overflow
    for (int i = 0; i != 200; ++i) {
        sel.reached(1);
    }
    REQUIRE(sel.select(-1000, 1000) == 0);
}

TEST_CASE("target selector effort", "[objective]") {
    auto limit = [](TargetSelector const &sel) -> uint64_t {
        uint64_t effort = 0;
        while (!sel.exhausted(effort)) {
            ++effort;
        }
        return effort;
    };
    TargetSelector sel{{.min_effort = 10}};
    auto initial = limit(sel);
    REQUIRE(initial == 10);
    // the limit grows with targets given up in a row
    sel.give_up(5, 10);
    auto once = limit(sel);
    REQUIRE(once > initial);
    sel.give_up(7, 10);
    REQUIRE(limit(sel) > once);
    // but only depends on the average effort if targets are reached
    sel.reached(1);
    REQUIRE(limit(sel) == initial);
    sel.reached(100000);
    auto high = limit(sel);
    REQUIRE(high > 100000);
    sel.reached(1);
    REQUIRE(limit(sel) < high);
}

TEST_CASE("shared bound", "[objective]") {
    auto linear = TargetScheme::Linear;
    auto bisect = TargetScheme::Bisect;
    SharedBound shared;
    REQUIRE(shared.improve({10, 5}));
    // the first level can stay the same but the last one has to improve
    REQUIRE(SharedBound::improving_cost({10, 4}, 0) == 9);
    REQUIRE(SharedBound::improving_cost({10, 4}, 1) == 4);
    REQUIRE(shared.target(0, 0, bisect, 0, 1) == 9);
    REQUIRE(shared.target(1, 0, bisect, -10, 1) == 4);
    REQUIRE(shared.target(0, 1, linear, 0, 1) == 9);
    // targets only change if there is a cost smaller than or equal to them
    REQUIRE(shared.improve({10, 4}));
    REQUIRE(shared.target(0, 0, bisect, 0, 1) == 9);
    REQUIRE(shared.improve({9, 8}));
    REQUIRE(shared.target(0, 0, bisect, 0, 1) == 7);
    REQUIRE(shared.target(0, 1, linear, 0, 1) == 8);
    REQUIRE(shared.improve({8, 8}));
    REQUIRE(shared.target(0, 0, bisect, 0, 1) == 7);
    REQUIRE(!shared.improve({9, 0}));
    // give up
    REQUIRE(!shared.given_up(0, 0));
    REQUIRE(!shared.give_up(0, 0, 0));
    REQUIRE(shared.improve({8, 6}));
    REQUIRE(shared.improve({7, 6}));
    REQUIRE(shared.target(0, 0, bisect, 0, 1) == 3);
    constexpr uint64_t effort = 1000000;
    REQUIRE(shared.give_up(0, 0, effort));
    REQUIRE(shared.give_up(0, 0, 0));
    REQUIRE(shared.given_up(0, 0));
    REQUIRE(shared.target(0, 2, bisect, 0, 1) == 5);
    // targets that accept all better costs are not given up
    REQUIRE(shared.target(0, 1, linear, 0, 1) == 6);
    REQUIRE(!shared.give_up(0, 1, effort));
    // there is no such target
    REQUIRE(!shared.give_up(7, 0, effort));
    REQUIRE(!shared.give_up(0, 7, effort));
    REQUIRE(!shared.given_up(7, 0));
    REQUIRE(!shared.given_up(0, 7));
    // each target is only counted once and stays given up
    shared.refuted(0, 2);
    shared.refuted(0, 2);
    shared.refuted(0, 0);
    auto stats = shared.statistics(0);
    REQUIRE(stats.reached == 2);
    REQUIRE(stats.refuted == 1);
    REQUIRE(stats.given_up == 1);
    REQUIRE(shared.statistics(1).reached == 0);
    REQUIRE(shared.statistics(7).reached == 0);
    shared.reset();
    REQUIRE(shared.statistics(0).reached == 0);
    REQUIRE(!shared.given_up(0, 0));
}

// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)
