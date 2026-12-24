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
#include "clingcon/view.hh"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace Clingcon;

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers)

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
