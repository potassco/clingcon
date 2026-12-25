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

#include <clingcon/lexicographic.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>

using namespace Clingcon;

namespace {

// calculate slack - co * n
auto subtract(CostVec slack, std::array<val_t, 3> const &co, sum_t n) -> CostVec {
    for (size_t i = 0; i != co.size(); ++i) {
        slack[i] -= co[i] * n;
    }
    return slack;
}

} // namespace

TEST_CASE("lexicographic", "[lexicographic]") {
    auto const zero = CostVec{0, 0, 0};

    SECTION("operations") {
        constexpr sum_t limit = static_cast<sum_t>(MAX_VAL) - MIN_VAL + 2;
        size_t errors = 0;
        size_t num = 0;
        for (val_t c = 0; c != 5 * 5 * 5; ++c) {
            auto co = std::array{(c / 25) - 2, (c / 5 % 5) - 2, (c % 5) - 2};
            std::vector<LexCoefficient::Term> terms;
            for (uint32_t i = 0; i != co.size(); ++i) {
                if (co[i] != 0) {
                    terms.push_back({i, co[i]});
                }
            }
            if (terms.empty()) {
                continue;
            }
            auto lex = LexCoefficient{terms};
            errors += lex.positive() != (CostVec(co.begin(), co.end()) > zero) ? 1 : 0;
            if (!lex.positive()) {
                lex = -lex;
                for (auto &x : co) {
                    x = -x;
                }
            }
            errors += !lex.positive() ? 1 : 0;
            for (sum_t s = 0; s != 9 * 9 * 9; ++s) {
                auto slack = CostVec{(s / 81) - 4, (s / 9 % 9) - 4, (s % 9) - 4};
                errors += is_negative(slack) != (slack < zero) ? 1 : 0;
                for (sum_t n = -6; n <= 6; ++n) {
                    auto expected = subtract(slack, co, n);
                    errors += fits(lex, n, slack) != (expected >= zero) ? 1 : 0;
                    auto result = slack;
                    add_multiple(result, lex, -n);
                    errors += result != expected ? 1 : 0;
                }
                // the largest multiple is in range or there is none
                auto n = max_multiple(lex, slack);
                if (n == limit || n == -limit) {
                    errors += (subtract(slack, co, 100) >= zero) != (n > 0) ? 1 : 0;
                    errors += (subtract(slack, co, -100) >= zero) != (n > 0) ? 1 : 0;
                } else {
                    errors += subtract(slack, co, n) < zero || subtract(slack, co, n + 1) >= zero ? 1 : 0;
                }
                ++num;
            }
        }
        REQUIRE(num == 124 * 729);
        REQUIRE(errors == 0);
    }

    SECTION("large values") {
        auto max = std::numeric_limits<val_t>::max();
        auto sum = static_cast<sum_t>(max) * MAX_VAL;
        auto terms = std::vector<LexCoefficient::Term>{{0, 1}, {1, max}};
        auto co = LexCoefficient{terms};
        // the result is limited before multiplying the second value
        REQUIRE(max_multiple(co, {sum, 0}) > static_cast<sum_t>(MAX_VAL) - MIN_VAL);
        REQUIRE(max_multiple(co, {-sum, 0}) < static_cast<sum_t>(MIN_VAL) - MAX_VAL);
        REQUIRE(max_multiple(co, {MAX_VAL, sum}) == MAX_VAL);
        REQUIRE(max_multiple(co, {MAX_VAL, sum - 1}) == MAX_VAL - 1);
    }

    SECTION("bound depends on later levels") {
        // x*(1,0) <= (1,-1) requires x <= 0
        auto terms = std::vector<LexCoefficient::Term>{{0, 1}};
        REQUIRE(max_multiple(LexCoefficient{terms}, {1, -1}) == 0);
        REQUIRE(max_multiple(LexCoefficient{terms}, {1, 0}) == 1);
    }
}
