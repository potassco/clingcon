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

#ifndef CLINGCON_PREFERENCES_H
#define CLINGCON_PREFERENCES_H

#include <clingcon/constraints.hh>

#include <span>
#include <vector>

//! @file clingcon/preferences.hh
//! This module determines preferred values of variables.
//!
//! They only affect the signs of order literals and, thus, the search but not
//! the solutions.
//!
//! @author Roland Kaminski

namespace Clingcon {

//! Vector mapping variables to their preferred values.
//!
//! Variables without a preference might not be contained.
using PreferenceVec = std::vector<Preference>;

//! Extend the given preferences by following sum constraints.
//!
//! The aim is to make room for variables with a preference to take their
//! preferred values. For example, if `x` should be large and `x <= y - z`, then
//! `y` should be large and `z` should be small.
//!
//! Variables are considered in the order of their distance to the ones with
//! given preferences. They follow the majority of the variables with a smaller
//! distance they share constraints with. In case of a tie, they do not get a
//! preference.
void follow_constraints(std::span<UniqueConstraint const> constraints, PreferenceVec &preferences);

} // namespace Clingcon

#endif // CLINGCON_PREFERENCES_H
