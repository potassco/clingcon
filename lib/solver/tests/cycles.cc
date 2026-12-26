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

#include "clingcon/cycles.hh"
#include "clingcon/constraints.hh"

#include "solve.hh"

#include <catch2/catch_test_macros.hpp>

using namespace Clingcon;

namespace {

struct Result {
    bool satisfiable;
    double cycles;
    double literals;
};

//! Search for one solution with a single thread.
//!
//! Note: The domains are too large to be enumerated by the tests.
auto solve(std::string const &str, uint32_t limit = DEFAULT_CYCLE_LIMIT) -> Result {
    auto lib = Clingo::Library{};
    auto ctl = Clingo::Control{lib, {"1", "--rand-freq=0"}};
    auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
    prp.config() = make_config(0, 0, 0, 0, 0, MIN_VAL, MAX_VAL, true, false, false);
    prp.config().set_cycle_limit(limit);
    ctl.parse_string(THEORY);
    auto prg = Clingo::AST::Program{lib};
    auto state = RewriteState{};
    Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
        transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
    });
    ctl.join(prg);
    ctl.ground();
    auto hnd = SolveEventHandler{prp};
    auto satisfiable = ctl.solve({}, std::ref(hnd)).satisfiable();
    auto stats = ctl.stats()["user_step"]["Clingcon"]["Thread"][0];
    return {satisfiable, stats["Cycles"].value(), stats["Literals introduced"].value()};
}

} // namespace

TEST_CASE("cycles", "[solving]") {
    std::string const chain = "&sum{ x } <= y - 1. &sum{ y } <= z - 1. ";
    SECTION("facts") {
        for (auto const &str : {
                 chain + "&sum{ z } <= x - 1.",
                 std::string{"&sum{ x; y } <= 3. &sum{ y; z } >= 5. &sum{ x } >= z."},
                 // the variables only cancel using factors
                 std::string{"&sum{ 2*x } <= y. &sum{ y } <= z. &sum{ z } <= 2*x - 1."},
                 std::string{"&sum{ 2*x } <= 3*y - 1. &sum{ 5*y } <= 7*z. &sum{ 21*z } <= 10*x."},
                 // variable w is not on the cycle
                 std::string{"&dom{ 0..5 } = w. &sum{ x; w } <= y - 1. &sum{ y } <= x."},
             }) {
            CAPTURE(str);
            auto res = solve(str);
            REQUIRE(!res.satisfiable);
            REQUIRE(res.cycles == 1);
        }
    }
    SECTION("guesses") {
        // prefer to make the last constraint true
        for (auto const &str : {
                 chain + "{ a }. &sum{ z } <= x - 1 :- not a.",
                 chain + "{ a }. &dom{ 0..5 } = w. &sum{ z; w } <= x - 1 :- not a.",
                 // there is only a conflict because of the value of w
                 chain + "{ a }. &dom{ -5..5 } = w. &sum{ z; w } <= x - 1 :- not a. &sum{ w } >= -1 :- not a.",
             }) {
            CAPTURE(str);
            auto res = solve(str);
            REQUIRE(res.satisfiable);
            REQUIRE(res.cycles >= 1);
            REQUIRE(res.literals < 1000);
        }
    }
    SECTION("bounds") {
        // Note: Without tightening bounds using the cycle, a lot of literals
        // have to be introduced.
        for (auto const &str : {
                 // implies x >= 1000000
                 std::string{"{ a }. &sum{ x } >= 0. &sum{ 100000*x } >= 99999*y + 1000000 :- not a. "
                             "&sum{ y } >= x :- not a."},
                 // implies x + w >= 1000000 where w is not on the cycle
                 std::string{"{ a }. &sum{ x } >= 0. &dom{ 0..5 } = w. "
                             "&sum{ 100000*x; w } >= 99999*y + 1000000 :- not a. &sum{ y } >= x :- not a."},
                 // implies x <= 0
                 std::string{"{ a }. &dom{ 0..1000000 } = x. &dom{ 0..1000000 } = y. "
                             "&sum{ 1000*x } <= 999*y :- not a. &sum{ y } <= x :- not a."},
             }) {
            CAPTURE(str);
            auto res = solve(str);
            REQUIRE(res.satisfiable);
            REQUIRE(res.cycles >= 1);
            REQUIRE(res.literals < 1000);
        }
    }
    SECTION("nothing to propagate") {
        auto res = solve("&dom{ 0..10 } = x. &dom{ 5..100 } = y. &sum{ x } <= y. &sum{ y } <= x.", 1);
        REQUIRE(res.satisfiable);
        REQUIRE(res.cycles == 0);
    }
}

TEST_CASE_METHOD(Fixture, "cycles keep solutions", "[solving]") {
    REQUIRE(Fixture::solve("&sum{ x } <= 2*y - 1. &sum{ y } <= x.", -2, 4) ==
            S({"x=1 y=1", "x=2 y=2", "x=3 y=2", "x=3 y=3", "x=4 y=3", "x=4 y=4"}));
    REQUIRE(Fixture::solve("{ a }. &sum{ x } <= y - 1 :- a. &sum{ y } <= x.", 0, 1) ==
            S({"x=0 y=0", "x=1 y=0", "x=1 y=1"}));
    REQUIRE(Fixture::solve("&sum{ x } <= y - 1. &sum{ y } <= z - 1. a :- &sum{ z } >= x.", 0, 2) ==
            S({"a x=0 y=1 z=2"}));
    // the cycles are satisfiable
    REQUIRE(Fixture::solve("{ a }. &sum{ 2*x } >= y + 2 :- a. &sum{ y } >= x :- a.", 0, 3) ==
            S({"a x=2 y=2", "a x=3 y=3", "x=0 y=0", "x=0 y=1", "x=0 y=2", "x=0 y=3", "x=1 y=0", "x=1 y=1", "x=1 y=2",
               "x=1 y=3", "x=2 y=0", "x=2 y=1", "x=2 y=2", "x=2 y=3", "x=3 y=0", "x=3 y=1", "x=3 y=2", "x=3 y=3"}));
    // the bounds of the objective are not part of cycles
    REQUIRE(Fixture::solve("&sum{ x } <= 2*y - 1. &sum{ y } <= x. &minimize{ x }.", -2, 4) == S({"x=1 y=1"}));
    REQUIRE(Fixture::solve("&sum{ x } <= 2*y - 1. &sum{ y } <= x. &maximize{ x }.", -2, 4) ==
            S({"x=4 y=3", "x=4 y=4"}));
    // sums on the cycle have large coefficients
    REQUIRE(Fixture::solve("&sum{ 999999999*x } <= 1000000000*y - 1. &sum{ 999999998*y } <= 999999997*x - 1.", 0, 50)
                .empty());
}

TEST_CASE_METHOD(Fixture, "cycles with multiple solve calls", "[solving]") {
    REQUIRE(solve_multi("&sum{ x } <= 2*y - 1. &sum{ y } <= x. "
                        "#program step1. { a }. &sum{ x } <= y - 1 :- a. "
                        "#program step2. &sum{ x } <= 3.",
                        {{"base", {}}, {"step1", {}}, {"step2", {}}}, -2, 4) ==
            S({"x=1 y=1", "x=2 y=2", "x=3 y=2", "x=3 y=3", "x=4 y=3", "x=4 y=4", "---", "x=1 y=1", "x=2 y=2", "x=3 y=2",
               "x=3 y=3", "x=4 y=3", "x=4 y=4", "---", "x=1 y=1", "x=2 y=2", "x=3 y=2", "x=3 y=3"}));
}

TEST_CASE_METHOD(Fixture, "rounding keeps solutions", "[solving]") {
    REQUIRE(solve("&sum{ 2*x } <= 3.", 0, 3) == S({"x=0", "x=1"}));
    REQUIRE(solve("&sum{ 2*x } >= 3.", 0, 3) == S({"x=2", "x=3"}));
    REQUIRE(solve("&sum{ 2*x } = 3.", 0, 3).empty());
    REQUIRE(solve("&sum{ 2*x } != 3.", 0, 1) == S({"x=0", "x=1"}));
    // elements are counted repeatedly
    REQUIRE(solve("&sum{ 2*x; 2*x } <= 6.", 0, 3) == S({"x=0", "x=1"}));
    // variables on the right-hand side
    REQUIRE(solve("&sum{ 4*x } <= 2*y + 1.", 0, 2) == S({"x=0 y=0", "x=0 y=1", "x=0 y=2", "x=1 y=2"}));
    REQUIRE(solve("&sum{ 2*x } = 2*y + 1.", 0, 3).empty());
    // conditional elements
    REQUIRE(solve("{ a }. &sum{ 2*x: a; 4*y } <= 3.", 0, 1) == S({"a x=0 y=0", "a x=1 y=0", "x=0 y=0", "x=1 y=0"}));
    REQUIRE(solve("{ a }. &sum{ 2*x: a; 4*y } = 3.", 0, 1).empty());
    // both directions of a constraint
    REQUIRE(solve("a :- &sum{ 2*x; -4*y } <= -1.", 0, 1) == S({"a x=0 y=1", "a x=1 y=1", "x=0 y=0", "x=1 y=0"}));
    REQUIRE(solve("a :- &sum{ 2*x; -4*y } > -3.", 0, 1) == S({"a x=0 y=0", "a x=1 y=0", "a x=1 y=1", "x=0 y=1"}));
    // constraints with two elements are represented by sums
    REQUIRE(solve("&distinct{ 2*x; 2*y }.", 0, 1) == S({"x=0 y=1", "x=1 y=0"}));
    REQUIRE(solve("&distinct{ 2*x; 2*y + 1 }.", 0, 1) == S({"x=0 y=0", "x=0 y=1", "x=1 y=0", "x=1 y=1"}));
    // nonlinear constraints
    REQUIRE(solve("&nsum{ 2*x*y } <= 3.", 1, 2) == S({"x=1 y=1"}));
    REQUIRE(solve("&nsum{ 2*x*y } >= 3.", 1, 2) == S({"x=1 y=2", "x=2 y=1", "x=2 y=2"}));
    REQUIRE(solve("a :- &nsum{ 4*x*y } <= 6*z + 1.", 1, 2) ==
            S({"a x=1 y=1 z=1", "a x=1 y=1 z=2", "a x=1 y=2 z=2", "a x=2 y=1 z=2", "x=1 y=2 z=1", "x=2 y=1 z=1",
               "x=2 y=2 z=1", "x=2 y=2 z=2"}));
}
