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

#include "clingcon/types.hh"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <stdexcept>

using namespace Clingcon;

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers)

TEST_CASE("types", "[util]") { // NOLINT
    SECTION("midpoint") {
        auto a = std::numeric_limits<int>::max();
        auto b = std::numeric_limits<int>::min();

        REQUIRE(midpoint(1, 1) == 1);
        REQUIRE(midpoint(1, 2) == 1);
        REQUIRE(midpoint(1, 3) == 2);
        REQUIRE(midpoint(a - 0, a) == a - 0);
        REQUIRE(midpoint(a - 1, a) == a - 1);
        REQUIRE(midpoint(a - 2, a) == a - 1);
        REQUIRE(midpoint(a - 3, a) == a - 2);
        REQUIRE(midpoint(b, b + 0) == b + 0);
        REQUIRE(midpoint(b, b + 1) == b + 0);
        REQUIRE(midpoint(b, b + 2) == b + 1);
        REQUIRE(midpoint(b, b + 3) == b + 1);
    }

    SECTION("division") {
        for (int n = -7; n <= 7; ++n) {
            for (int m : {-3, -2, -1, 1, 2, 3}) {
                CAPTURE(n, m);
                auto q = static_cast<double>(n) / m;
                REQUIRE(floordiv(n, m) == static_cast<int>(std::floor(q)));
                REQUIRE(ceildiv(n, m) == static_cast<int>(std::ceil(q)));
            }
        }
    }

    SECTION("safe-int") {
        using O = std::overflow_error;
        using U = std::underflow_error;
        auto a = std::numeric_limits<int>::max();
        auto b = std::numeric_limits<int>::min();

        REQUIRE(safe_add(3, 7) == 10);
        REQUIRE(safe_add(a, 0) == a);
        REQUIRE(safe_add(b, 0) == b);
        REQUIRE_THROWS_AS(safe_add(a, 1), O);
        REQUIRE_THROWS_AS(safe_add(b, -1), U);

        REQUIRE(safe_sub(3, 7) == -4);
        REQUIRE(safe_sub(a, 0) == a);
        REQUIRE(safe_sub(b, 0) == b);
        REQUIRE_THROWS_AS(safe_sub(a, -1), O);
        REQUIRE_THROWS_AS(safe_sub(b, 1), U);

        REQUIRE(safe_mul(3, 7) == 21);
        REQUIRE(safe_mul(a, 1) == a);
        REQUIRE(safe_mul(b, 1) == b);
        REQUIRE(safe_mul(a, -1) == -a);
        REQUIRE_THROWS_AS(safe_mul(b, -1), O);
        REQUIRE_THROWS_AS(safe_mul(b, -2), O);
        REQUIRE_THROWS_AS(safe_mul(a, 2), O);
        REQUIRE_THROWS_AS(safe_mul(b, 2), U);
        REQUIRE_THROWS_AS(safe_mul(a, -2), U);

        REQUIRE(safe_div(3, 7) == 0);
        REQUIRE(safe_div(-7, 2) == -4);
        REQUIRE(safe_div(7, -2) == -4);
        REQUIRE(safe_div(-7, -2) == 3);
        REQUIRE(safe_div(-6, 2) == -3);
        REQUIRE(safe_div(a, -1) == -a);
        REQUIRE_THROWS_AS(safe_div(b, -1), O);
        REQUIRE_THROWS_AS(safe_div(1, 0), std::runtime_error);
        REQUIRE_THROWS_AS(safe_div(0, 0), std::runtime_error);
        REQUIRE_THROWS_AS(safe_div(-1, 0), std::runtime_error);

        REQUIRE(safe_mod(3, 7) == 3);
        REQUIRE(safe_mod(-7, 2) == 1);
        REQUIRE(safe_mod(7, -2) == -1);
        REQUIRE(safe_mod(-7, -2) == -1);
        REQUIRE(safe_mod(-6, 2) == 0);
        REQUIRE(safe_mod(a, -1) == 0);
        REQUIRE_THROWS_AS(safe_mod(b, -1), O);
        REQUIRE_THROWS_AS(safe_mod(1, 0), std::runtime_error);
        REQUIRE_THROWS_AS(safe_mod(0, 0), std::runtime_error);
        REQUIRE_THROWS_AS(safe_mod(-1, 0), std::runtime_error);

        REQUIRE(safe_pow(0, 0) == 1);
        REQUIRE(safe_pow(0, 2) == 0);
        REQUIRE(safe_pow(1, a) == 1);
        REQUIRE(safe_pow(-1, a) == -1);
        REQUIRE(safe_pow(3, 5) == 243);
        REQUIRE(safe_pow(2, 30) == 1073741824);
        REQUIRE(safe_pow(-2, 31) == b);
        REQUIRE_THROWS_AS(safe_pow(2, 31), O);
        REQUIRE_THROWS_AS(safe_pow(-2, 33), O);
        REQUIRE_THROWS_AS(safe_pow(-5, 15), U);
        REQUIRE_THROWS_AS(safe_pow(2, -1), std::runtime_error);

        REQUIRE(safe_inv(3) == -3);
        REQUIRE(safe_inv(-7) == 7);
        REQUIRE(safe_inv(a) == -a);
        REQUIRE_THROWS_AS(safe_inv(b), O);
    }
}

// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)
