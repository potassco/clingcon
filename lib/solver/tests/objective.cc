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
    // neither the distance nor targets overflow
    for (int i = 0; i != 200; ++i) {
        sel.reached(1);
    }
    REQUIRE(sel.select(-1000, 1000) == 0);
    auto low = std::numeric_limits<sum_t>::min() + 10;
    REQUIRE(sel.select(low, low + 2) == low + 1);
}

TEST_CASE("target selector effort", "[objective]") {
    TargetSelector sel{{.min_effort = 10}};
    auto initial = sel.limit();
    REQUIRE(initial == 10);
    // the limit grows with targets given up in a row
    sel.give_up(5, 10);
    auto once = sel.limit();
    REQUIRE(once > initial);
    sel.give_up(7, 10);
    REQUIRE(sel.limit() > once);
    // but only depends on the average effort if targets are reached
    sel.reached(1);
    REQUIRE(sel.limit() == initial);
    sel.reached(100000);
    auto high = sel.limit();
    REQUIRE(high > 100000);
    sel.reached(1);
    REQUIRE(sel.limit() < high);
}

TEST_CASE("shared objective", "[objective]") {
    constexpr uint64_t effort = 1000000;
    SharedObjective shared;
    Objective obj;
    uint64_t version = 0;
    auto load = [&]() -> bool { return shared.load(version, obj); };
    // check if the target has been settled since the last call
    auto settled = [&, step = uint64_t{0}]() mutable -> bool {
        load();
        return std::exchange(step, obj.step) != obj.step;
    };

    SECTION("joint") {
        REQUIRE(shared.improve({10, 5}, 0));
        REQUIRE(load());
        REQUIRE(!load());
        // the last level has to improve
        REQUIRE(obj.bound == CostVec{10, 4});
        REQUIRE(obj.level == 0);
        REQUIRE(!obj.guarded);
        REQUIRE(!shared.improve({10, 5}, 0));
        REQUIRE(shared.statistics().empty());
    }
    SECTION("levels") {
        shared.reset(TargetScheme::Linear, {}, {0, 0});
        REQUIRE(load());
        REQUIRE(obj.guarded);
        // there is no target yet
        shared.refute(obj.step);
        REQUIRE(!load());
        REQUIRE(shared.improve({10, 5}, 0));
        REQUIRE((load() && obj.target == 9));
        REQUIRE(shared.improve({8, 7}, 0));
        REQUIRE((load() && obj.target == 7 && !settled()));
        // all better costs are accepted
        shared.give_up(obj.step, effort);
        REQUIRE(!load());
        shared.refute(obj.step);
        REQUIRE(settled());
        REQUIRE(obj.level == 1);
        REQUIRE(!obj.guarded);
        // the lower bound has been reached
        REQUIRE(shared.improve({8, 0}, 0));
        REQUIRE(load());
        REQUIRE(obj.level == 2);
        REQUIRE(shared.statistics().empty());
    }
    SECTION("bisect") {
        shared.reset(TargetScheme::Bisect, {}, {0, -10});
        REQUIRE(shared.improve({10, 5}, 0));
        REQUIRE((load() && obj.target == 9));
        REQUIRE(obj.restrictive);
        // targets only change if the cost falls below them
        REQUIRE(shared.improve({10, 4}, 1));
        REQUIRE((load() && obj.target == 9));
        REQUIRE(shared.improve({9, 8}, 1));
        REQUIRE((load() && obj.target == 7));
        REQUIRE(shared.improve({8, 8}, 1));
        REQUIRE((load() && obj.target == 7));
        REQUIRE(shared.improve({7, 6}, 1));
        REQUIRE((load() && obj.target == 3));
        REQUIRE(!settled());
        // give up
        shared.give_up(obj.step, 0);
        REQUIRE(!load());
        auto old = obj.step;
        shared.give_up(old, effort);
        REQUIRE(settled());
        REQUIRE(obj.target == 5);
        // targets are only settled once
        shared.give_up(old, effort);
        shared.refute(old);
        REQUIRE(!load());
        // the best cost is optimal
        shared.refute(obj.step);
        REQUIRE(settled());
        REQUIRE(obj.target == 6);
        shared.refute(obj.step);
        REQUIRE(settled());
        REQUIRE(obj.level == 1);
        // the first target on the last level accepts all better costs
        REQUIRE(obj.guarded);
        REQUIRE(obj.target == 5);
        REQUIRE(!obj.restrictive);
        REQUIRE(shared.improve({7, 3}, 1));
        REQUIRE((load() && obj.target == 1 && obj.restrictive));
        // costs have been bisected
        auto stats = shared.statistics();
        REQUIRE(stats.size() == 2);
        REQUIRE(stats[0].reached == 2);
        REQUIRE(stats[0].refuted == 2);
        REQUIRE(stats[0].given_up == 1);
        REQUIRE(stats[1].reached == 1);
        shared.reset();
        REQUIRE(load());
        REQUIRE((obj.bound.empty() && !obj.guarded));
        REQUIRE(shared.statistics().empty());
    }
}

// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)
