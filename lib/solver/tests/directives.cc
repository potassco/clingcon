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

#include "solve.hh"

#include <catch2/catch_test_macros.hpp>

using namespace Clingcon;

namespace {

auto make_directives_config() -> Config {
    auto cfg = make_config(0, 0, 0, 0, 0, MIN_VAL, MAX_VAL, true, false, false);
    cfg.set_heuristic(Heuristic::Directives);
    return cfg;
}

//! Get the first model of a program.
auto first(std::string const &str, Heuristic heuristic = Heuristic::Directives) -> std::string {
    auto lib = Clingo::Library{};
    auto ctl = Clingo::Control{lib, {"1"}};
    auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
    prp.config() = make_directives_config();
    prp.config().set_heuristic(heuristic);
    ctl.parse_string(THEORY);
    ctl.parse_string(str);
    ctl.ground();
    auto hnd = SolveEventHandler{prp};
    static_cast<void>(ctl.solve({}, std::ref(hnd)));
    return hnd.models.empty() ? "" : hnd.models.front();
}

} // namespace

TEST_CASE("heuristic directives", "[solving]") {
    std::string const doms = "&dom { 0..9 } = x. &dom { 0..4 } = y. ";
    std::string const sum = doms + "&__sum_h { x+y } <= 9. ";

    SECTION("values") {
        std::string const dom = "&dom { 0..100 } = x. ";
        REQUIRE(first(dom + "&heuristic { x, 0 } = min.") == "x=0");
        REQUIRE(first(dom + "&heuristic { x, 0 } = max.") == "x=100");
        REQUIRE(first(dom + "&heuristic { x, 0 } = 42.") == "x=42");
        REQUIRE(first(dom + "&heuristic { x, 0 } = -7.") == "x=0");
        REQUIRE(first(dom + "&heuristic { x, 0 } = 200.") == "x=100");
        REQUIRE(first(dom + "&heuristic { x, 0 } <= mid.") == "x=0");
        REQUIRE(first(dom + "&heuristic { x, 0 } >= mid.") == "x=100");
    }
    SECTION("values in gaps") {
        std::string const dom = "&dom { 0..3; 10..20; 40 } = x. ";
        REQUIRE(first(dom + "&heuristic { x, 0 } = 5.") == "x=3");
        REQUIRE(first(dom + "&heuristic { x, 0 } = 8.") == "x=10");
        REQUIRE(first(dom + "&heuristic { x, 0 } = 31.") == "x=40");
        REQUIRE(first(dom + "&heuristic { x, 0 } = max.") == "x=40");
    }
    SECTION("order of variables") {
        REQUIRE(first(sum + "&heuristic { x, size; y, size } = max.") == "x=5 y=4");
        REQUIRE(first(sum + "&heuristic { x, -size; y, -size } = max.") == "x=9 y=0");
        REQUIRE(first(sum + "&heuristic { x, 1; y, 2 } = max.") == "x=9 y=0");
        REQUIRE(first(sum + "&heuristic { x, 2; y, 1 } = max.") == "x=5 y=4");
        REQUIRE(first(sum + "&heuristic { x, max; y, max } = max.") == "x=5 y=4");
        REQUIRE(first(sum + "&heuristic { x, -min; y, -min } = max.") == "x=9 y=0");
        // ties are broken by name
        REQUIRE(first(sum + "&heuristic { y, 0; x, 0 } = max.") == "x=9 y=0");
        // higher levels come first
        REQUIRE(first(sum + "&heuristic { x, 0; y@1, 5 } = max.") == "x=5 y=4");
        // later keys break ties
        REQUIRE(first(sum + "&heuristic { x, 0, 2; y, 0, 1 } = max.") == "x=5 y=4");
    }
    SECTION("conditions") {
        REQUIRE(first("a. {b}. :- b. " + sum + "&heuristic { x, 0 : b } = min. &heuristic { x, 1 : a } = max.") ==
                "a x=9 y=0");
        // directives become active during the search
        REQUIRE(first("{a}. :- not a. {b} :- a. :- a, not b. " + sum + "&heuristic { x, 0 } = max :- b.") ==
                "a b x=9 y=0");
    }
    SECTION("keys on a level have to match") {
        REQUIRE_THROWS(first(doms + "&heuristic { x, size; y, 1 } = min."));
        REQUIRE_THROWS(first(doms + "&heuristic { x, size; y, -size } = min."));
        REQUIRE_THROWS(first(doms + "&heuristic { x, 1; y, 1, 2 } = min."));
        REQUIRE_NOTHROW(first(doms + "&heuristic { x, size; y@1, 1; x } = min."));
    }
    SECTION("directives without effect do not hide others") {
        REQUIRE(first(doms + "&heuristic { x } = max.").starts_with("x=9 "));
        REQUIRE(first(doms + "&heuristic { x } = max. &heuristic { x; x@1 }.").starts_with("x=9 "));
    }
    SECTION("unknown variables are not added") {
        REQUIRE(first("&dom { 1..1 } = x. &heuristic { z, 0 } = min.") == "x=1");
        REQUIRE(first("&dom { 1..1 } = x. &heuristic { z }.", Heuristic::None) == "x=1");
    }
}

TEST_CASE("directives do not affect solutions", "[solving]") {
    std::string const prg = "{ a; b }. &dom { 0..3; 6..8 } = x(I) :- I=1..3. &__sum_h { x(1); x(2) } <= x(3) :- a. "
                            "&__sum_h { x(1) } != x(2). ";
    Fixture fixture;
    auto cfg = make_directives_config();
    auto expected = fixture.solve_multi(make_config(0, 0, 0, 0, 0, MIN_VAL, MAX_VAL, true, false, false), prg,
                                        {{"base", {}}}, "-t1");
    REQUIRE(!expected.empty());
    for (auto const *str : {
             "&heuristic { x(I), size : I=1..3 } = min.",
             "&heuristic { x(I), -min, I : I=1..3 } = max :- a.",
             "&heuristic { x(I)@I, size : I=1..3, a; x(I), max : I=1..3 } <= mid.",
             "&heuristic { x(I) : I=1..3 } >= mid. &heuristic { x(1)@2 : b } = 7.",
             "&heuristic { x(I), 0 : I=1..3 }.",
         }) {
        for (auto const *threads : {"-t1", "-t4"}) {
            INFO(str);
            REQUIRE(fixture.solve_multi(cfg, prg + str, {{"base", {}}}, threads) == expected);
        }
    }

    SECTION("multi-shot") {
        std::string const steps = "#program base. { a }. &dom { 0..3 } = x(0). "
                                  "#program step(t). { b(t) }. &dom { 0..3 } = x(t). &__sum_h { x(t-1) } < x(t) :- a. ";
        // the variables of the first directive are defined in later steps
        std::string const directives = "#program base. &heuristic { x(I)@1, -size : I=0..2 } = max :- a. "
                                       "#program step(t). &heuristic { x(t-1), min : b(t); x(t) } = min. ";
        auto parts = Clingo::PartList{{"base", {}}, {"step", {Clingo::Number(1)}}, {"step", {Clingo::Number(2)}}};
        auto expected =
            fixture.solve_multi(make_config(0, 0, 0, 0, 0, MIN_VAL, MAX_VAL, true, false, false), steps, parts, "-t1");
        for (auto const *threads : {"-t1", "-t4"}) {
            REQUIRE(fixture.solve_multi(cfg, steps + directives, parts, threads) == expected);
        }
    }
}
