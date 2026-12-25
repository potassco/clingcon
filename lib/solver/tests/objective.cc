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

TEST_CASE("select target", "[objective]") {
    REQUIRE(select_target(TargetScheme::Linear, -10, 4) == 4);
    REQUIRE(select_target(TargetScheme::Bisect, -10, 4) == -3);
    REQUIRE(select_target(TargetScheme::Bisect, -10, -9) == -10);
    for (auto scheme : {TargetScheme::Linear, TargetScheme::Bisect}) {
        REQUIRE(select_target(scheme, 3, 3) == 3);
        // there are no better costs
        REQUIRE(select_target(scheme, 4, 3) == 3);
    }
}

TEST_CASE("shared bound", "[objective]") { // NOLINT
    SharedBound shared;
    REQUIRE(shared.improve({10, 5}));
    // the first level can stay the same but the last one has to improve
    REQUIRE(SharedBound::improving_cost({10, 4}, 0) == 9);
    REQUIRE(SharedBound::improving_cost({10, 4}, 1) == 4);
    REQUIRE(shared.target(0, 0, TargetScheme::Bisect, 0) == 4);
    REQUIRE(shared.target(1, 0, TargetScheme::Bisect, -10) == -3);
    // targets do not change until there is a cost smaller than or equal to them
    REQUIRE(shared.improve({5, 8}));
    REQUIRE(shared.target(0, 0, TargetScheme::Bisect, 0) == 4);
    REQUIRE(shared.improve({4, 8}));
    REQUIRE(shared.target(0, 0, TargetScheme::Bisect, 0) == 1);
    // the next step starts above the refuted target
    REQUIRE(shared.target(0, 1, TargetScheme::Bisect, 2) == 2);
    // there is just one or no value left
    REQUIRE(shared.target(0, 2, TargetScheme::Bisect, 3) == 3);
    REQUIRE(shared.target(0, 3, TargetScheme::Bisect, 4) == 3);
    REQUIRE(!shared.improve({5, 0}));
    shared.reset();
    REQUIRE(shared.improve({-6}));
    REQUIRE(shared.target(0, 0, TargetScheme::Bisect, -10) == -9);
}

TEST_CASE("shared bound linear", "[objective]") {
    SharedBound shared;
    REQUIRE(shared.improve({10, 5}));
    REQUIRE(shared.target(0, 0, TargetScheme::Linear, 0) == 9);
    REQUIRE(shared.improve({10, 3}));
    REQUIRE(shared.target(0, 0, TargetScheme::Linear, 0) == 9);
    REQUIRE(shared.improve({8, 3}));
    REQUIRE(shared.target(0, 0, TargetScheme::Linear, 0) == 7);
}

// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)
