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

#include "clingcon/solver.hh"
#include "clingcon/constraints.hh"
#include "clingcon/view.hh"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace Clingcon;

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers)

TEST_CASE("shared bound", "[solver]") { // NOLINT
    SharedBound shared;
    REQUIRE(shared.improve({10, 5}));
    // the first level can stay the same but the last one has to improve
    REQUIRE(SharedBound::improving_cost({10, 4}, 0) == 9);
    REQUIRE(SharedBound::improving_cost({10, 4}, 1) == 4);
    REQUIRE(shared.bisect(0, 0, 0) == 4);
    REQUIRE(shared.bisect(1, 0, -10) == -3);
    // targets do not change until there is a cost smaller than or equal to them
    REQUIRE(shared.improve({5, 8}));
    REQUIRE(shared.bisect(0, 0, 0) == 4);
    REQUIRE(shared.improve({4, 8}));
    REQUIRE(shared.bisect(0, 0, 0) == 1);
    // the next step starts above the refuted target
    REQUIRE(shared.bisect(0, 1, 2) == 2);
    // there is just one or no value left
    REQUIRE(shared.bisect(0, 2, 3) == 3);
    REQUIRE(shared.bisect(0, 3, 4) == 3);
    REQUIRE(!shared.improve({5, 0}));
    shared.reset();
    REQUIRE(shared.improve({-6}));
    REQUIRE(shared.bisect(0, 0, -10) == -9);
}

TEST_CASE("varstate", "[varstate]") { // NOLINT
    auto n = 3;
    VarState vs(0, -n, n);
    for (val_t i = -n; i < n; ++i) {
        vs.set_literal(i, i + n + 1);
        int c = 0;
        vs.with([&c, n](auto ib, auto ie, auto get_lit, auto get_val, auto inc) -> auto {
            for (auto it = ib; it != ie; inc(it)) {
                ++c;
                REQUIRE(get_lit(it) == get_val(it) + n + 1);
            }
        });
        REQUIRE(c == i + n + 1);
        for (val_t j = -n; j <= n; ++j) {
            if (j < n) {
                REQUIRE(vs.has_literal(j) == (j <= i));
            }
            if (j <= i) {
                REQUIRE(vs.get_literal(j) == j + n + 1);
            }
            // check lt
            c = 0;
            vs.with_lt(j,
                       [&c, j, n](auto it, auto ie, const auto &get_lit, const auto &get_val, const auto &inc) -> auto {
                           for (; it != ie; inc(it)) {
                               ++c;
                               REQUIRE(get_val(it) < j);
                               REQUIRE(get_lit(it) == get_val(it) + n + 1);
                           }
                       });
            REQUIRE(c == std::min(j + n, i + n + 1));
            // check le
            c = 0;
            vs.with_le(j,
                       [&c, j, n](auto it, auto ie, const auto &get_lit, const auto &get_val, const auto &inc) -> auto {
                           for (; it != ie; inc(it)) {
                               ++c;
                               REQUIRE(get_val(it) <= j);
                               REQUIRE(get_lit(it) == get_val(it) + n + 1);
                           }
                       });
            REQUIRE(c == std::min(j + n + 1, i + n + 1));
            // check gt
            c = 0;
            vs.with_gt(j,
                       [&c, j, n](auto it, auto ie, const auto &get_lit, const auto &get_val, const auto &inc) -> auto {
                           for (; it != ie; inc(it)) {
                               ++c;
                               REQUIRE(get_val(it) > j);
                               REQUIRE(get_lit(it) == get_val(it) + n + 1);
                           }
                       });
            REQUIRE(c == std::min(std::max(0, i - j), i + n + 1));
            // check ge
            c = 0;
            vs.with_ge(j,
                       [&c, j, n](auto it, auto ie, const auto &get_lit, const auto &get_val, const auto &inc) -> auto {
                           for (; it != ie; inc(it)) {
                               ++c;
                               REQUIRE(get_val(it) >= j);
                               REQUIRE(get_lit(it) == get_val(it) + n + 1);
                           }
                       });
            REQUIRE(c == std::min(std::max(0, i - j + 1), i + n + 1));
        }
    }
}

TEST_CASE("check solution", "[solver]") {
    auto config = Config{};
    auto stats = SolverStatistics{};
    auto solver = Solver{SolverConfig{config, 0}, stats};
    auto x = solver.add_variable(2, 2);
    auto y = solver.add_variable(-3, -3);
    auto z = solver.add_variable(5, 5);
    auto check = [&solver](AbstractConstraint &constraint) -> bool {
        return constraint.create_state()->check_solution(solver);
    };

    // 2*2 - 3*(-3) = 13
    REQUIRE(check(*SumConstraint::create(TRUE_LIT, 13, {{2, x}, {-3, y}}, true)));
    REQUIRE(!check(*SumConstraint::create(TRUE_LIT, 12, {{2, x}, {-3, y}}, true)));
    // -2*2*(-3) + 3*5 = 27
    auto nonlinear = [&](val_t rhs) -> bool {
        auto constraint = NonlinearConstraint{TRUE_LIT, -2, x, y, 3, z, rhs};
        return check(constraint);
    };
    REQUIRE(nonlinear(27));
    REQUIRE(!nonlinear(26));
    // 2+3 = 5 and -(-3)+1 = 4
    REQUIRE(check(*DistinctConstraint::create(TRUE_LIT, {{{{1, x}}, 3}, {{{-1, y}}, 1}, {{}, 6}}, true)));
    REQUIRE(!check(*DistinctConstraint::create(TRUE_LIT, {{{{1, x}}, 3}, {{{1, z}}, 0}}, true)));
    // the variables are the start of intervals with the given lengths
    REQUIRE(check(*DisjointConstraint::create(TRUE_LIT, {{3, x}, {5, y}, {1, z}})));
    REQUIRE(!check(*DisjointConstraint::create(TRUE_LIT, {{4, x}, {5, y}, {1, z}})));
    // objectives do not restrict solutions
    REQUIRE(check(*MinimizeConstraint::create({{0, 0, {{1, x}}}}, true)));
}

TEST_CASE("view", "[view]") {
    // order literals x<=-1 and x<=2
    VarState vs(0, -4, 7);
    vs.set_literal(-1, 5);
    vs.set_literal(2, 6);
    REQUIRE(vs.lower().push(1));
    vs.lower().update(-2);

    using Opt = VarState::OrderLiteralOpt;
    with_view(vs, 3, [](auto view, sum_t co) -> void {
        REQUIRE(!view.negated);
        REQUIRE(co == 3);
        REQUIRE(view.lower() == -2);
        REQUIRE(view.upper() == 7);
        REQUIRE(view.min() == -4);
        REQUIRE(view.has_literal(2));
        REQUIRE(!view.has_literal(1));
        REQUIRE(view.order_lit_ge(-1) == Opt{{5, -1}});
        REQUIRE(view.order_lit_ge(0) == Opt{{6, 2}});
        REQUIRE(view.order_lit_ge(3) == std::nullopt);
    });
    // -x<=-3 is equivalent to not x<=2 and -x<=0 to not x<=-1
    with_view(vs, -3, [](auto view, sum_t co) -> void {
        REQUIRE(view.negated);
        REQUIRE(co == 3);
        REQUIRE(view.lower() == -7);
        REQUIRE(view.upper() == 2);
        REQUIRE(view.min() == -7);
        REQUIRE(view.has_literal(-3));
        REQUIRE(view.has_literal(0));
        REQUIRE(!view.has_literal(-2));
        REQUIRE(view.order_lit_ge(-7) == Opt{{-6, -3}});
        REQUIRE(view.order_lit_ge(-2) == Opt{{-5, 0}});
        REQUIRE(view.order_lit_ge(1) == std::nullopt);
    });
}

// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)
