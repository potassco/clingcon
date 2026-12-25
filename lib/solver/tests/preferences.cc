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

#include "clingcon/preferences.hh"

#include <catch2/catch_test_macros.hpp>

using namespace Clingcon;

TEST_CASE("follow constraints", "[preferences]") {
    auto n = Preference::None;
    auto s = Preference::Small;
    auto l = Preference::Large;
    // follow sums of form `elems <= 0`
    auto follow = [](PreferenceVec prefs, std::vector<CoVarVec> const &sums) -> PreferenceVec {
        std::vector<UniqueConstraint> constraints;
        for (auto const &elems : sums) {
            constraints.emplace_back(SumConstraint::create(TRUE_LIT, 0, elems, true));
        }
        follow_constraints(constraints, prefs);
        return prefs;
    };
    REQUIRE(follow({}, {}).empty());
    REQUIRE(follow({l}, {}) == PreferenceVec{l});
    REQUIRE(follow({n}, {{{1, 0}, {1, 1}}}) == PreferenceVec{n, n});
    // x <= y - z
    REQUIRE(follow({l}, {{{1, 0}, {-1, 1}, {1, 2}}}) == PreferenceVec{l, l, s});
    // the constraint does not keep the variable from being small
    REQUIRE(follow({s}, {{{1, 0}, {-1, 1}, {1, 2}}}) == PreferenceVec{s, n, n});
    // x = y + z
    REQUIRE(follow({l}, {{{1, 0}, {-1, 1}, {-1, 2}}, {{-1, 0}, {1, 1}, {1, 2}}}) == PreferenceVec{l, l, l});
    REQUIRE(follow({s}, {{{1, 0}, {-1, 1}, {-1, 2}}, {{-1, 0}, {1, 1}, {1, 2}}}) == PreferenceVec{s, s, s});
    // preferences are followed transitively
    REQUIRE(follow({l}, {{{1, 0}, {-1, 1}}, {{1, 1}, {1, 2}}, {{-1, 2}, {1, 3}}}) == PreferenceVec{l, l, s, s});
    // given preferences are kept
    REQUIRE(follow({l, l}, {{{1, 0}, {1, 1}}}) == PreferenceVec{l, l});
    // the majority counts
    REQUIRE(follow({l, l, l}, {{{1, 0}, {1, 3}}, {{1, 1}, {-1, 3}}, {{1, 2}, {-1, 3}}}) == PreferenceVec{l, l, l, l});
    REQUIRE(follow({l, l, l}, {{{1, 0}, {1, 1}, {1, 3}}, {{1, 2}, {-1, 3}}}) == PreferenceVec{l, l, l, s});
    // ties are not followed
    REQUIRE(follow({l, l}, {{{1, 0}, {1, 2}}, {{1, 1}, {-1, 2}}, {{1, 2}, {1, 3}}}) == PreferenceVec{l, l, n, n});
    // variables with a smaller distance decide
    REQUIRE(follow({l}, {{{1, 0}, {-1, 1}}, {{1, 0}, {-1, 2}}, {{1, 1}, {1, 2}}}) == PreferenceVec{l, l, l});
}
