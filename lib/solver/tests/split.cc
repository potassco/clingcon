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

struct Result {
    S models;
    double variables;
    double constraints;
};

//! Compute all solutions without translating constraints.
auto solve(std::string const &str, uint32_t split_limit, uint32_t domain_limit = DEFAULT_DOMAIN_LIMIT,
           val_t max_int = MAX_VAL) -> Result {
    auto lib = Clingo::Library{};
    auto ctl = Clingo::Control{lib, {"0"}};
    auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
    prp.config() = make_config(0, 0, 0, 0, 0, -max_int, max_int, true, false, false);
    prp.config().set_split_limit(split_limit);
    prp.config().set_domain_limit(domain_limit);
    ctl.parse_string(THEORY);
    auto prg = Clingo::AST::Program{lib};
    auto state = RewriteState{};
    Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
        transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
    });
    ctl.join(prg);
    ctl.ground();
    auto hnd = SolveEventHandler{prp};
    static_cast<void>(ctl.solve({}, std::ref(hnd)));
    std::ranges::sort(hnd.models);
    auto stats = ctl.stats()["user_step"]["Clingcon"]["Translate"];
    return {hnd.models, stats["Variables added"].value(), stats["Constraints added"].value()};
}

} // namespace

TEST_CASE("split sums", "[solving]") {
    std::string const doms = "&dom{ 0..2 } = x(I) :- I=1..6. ";
    SECTION("solutions") {
        for (auto const &str : {
                 doms + "&sum{ x(I) : I=1..6 } <= 3.",
                 doms + "&sum{ (I+2)*x(I) : I=1..6 } = 20.",
                 doms + "&sum{ (I-3)*x(I) : I=1..6 } >= 9.",
                 doms + "{ a }. &sum{ (I+2)*x(I) : I=1..6 } <= 9 :- a. &sum{ x(I) : I=1..6 } >= 11 :- not a.",
                 doms + "a :- &sum{ (I+2)*x(I) : I=1..6 } <= 9. &sum{ x(I) : I=1..6 } <= 3.",
                 // the values of partial sums have gaps
                 std::string{"&dom{ 0; 7 } = x(I) :- I=1..6. &sum{ (I+2)*x(I) : I=1..6 } <= 90."},
                 // there are assigned variables
                 doms + "&sum{ x(2) } = 1. &sum{ (I+2)*x(I) : I=1..6 } <= 20.",
             }) {
            CAPTURE(str);
            auto expected = solve(str, 0);
            REQUIRE(!expected.models.empty());
            REQUIRE(expected.variables == 0);
            for (uint32_t split_limit : {1, 3, 4}) {
                for (uint32_t domain_limit : {0U, 3U, DEFAULT_DOMAIN_LIMIT}) {
                    CAPTURE(split_limit, domain_limit);
                    auto res = solve(str, split_limit, domain_limit);
                    REQUIRE(res.models == expected.models);
                    REQUIRE(res.variables > 0);
                }
            }
        }
    }
    SECTION("limit") {
        auto str = doms + "&sum{ (I+2)*x(I) : I=1..6 } <= 9.";
        REQUIRE(solve(str, 5).variables == 2);
        REQUIRE(solve(str, 6).variables == 0);
    }
    SECTION("sharing") {
        // a constraint, its negation, and a multiple use the same variables
        auto str = doms + "a :- &sum{ (I+2)*x(I) : I=1..6 } <= 9. "
                          "b :- &sum{ -(I+2)*x(I) : I=1..6 } <= -12. ";
        auto res = solve(str, 5);
        REQUIRE(res.models == solve(str, 0).models);
        REQUIRE(res.variables == 2);
        REQUIRE(res.constraints == 8);
    }
    SECTION("bounds") {
        // the variables of partial sums are not subject to --max-int
        auto str = doms + "&sum{ (I+2)*x(I) : I=1..6 } >= 62.";
        REQUIRE(solve(str, 3, DEFAULT_DOMAIN_LIMIT, 2).models == solve(str, 0).models);
        // the partial sums are not representable
        str = "&dom{ 0; 1000000000 } = x(I) :- I=1..6. &sum{ x(I) : I=1..6 } <= 1000000000.";
        auto res = solve(str, 3);
        REQUIRE(res.models.size() == 7);
        REQUIRE(res.variables == 0);
    }
}
