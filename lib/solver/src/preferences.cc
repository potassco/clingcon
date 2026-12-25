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

#include <algorithm>
#include <cstdint>
#include <utility>

namespace Clingcon {

namespace {

//! A sum constraint with the number of variables it keeps from taking their
//! preferred values.
struct Voter {
    SumConstraint const *constraint;
    int64_t votes{0};
};

//! The state of a variable.
struct Candidate {
    //! The indices of voters the variable occurs in with its coefficients.
    std::vector<std::pair<size_t, val_t>> occurrences;
    //! The number of votes for small minus the ones for large values.
    int64_t votes{0};
    //! Whether it has already been determined if there is a preference.
    bool done{false};
};

} // namespace

void follow_constraints(std::span<UniqueConstraint const> constraints, PreferenceVec &preferences) {
    std::vector<Voter> voters;
    std::vector<Candidate> candidates(preferences.size());
    for (auto const &constraint : constraints) {
        if (auto const *sum = dynamic_cast<SumConstraint const *>(constraint.get()); sum != nullptr) {
            for (auto [co, var] : *sum) {
                if (var >= candidates.size()) {
                    candidates.resize(var + 1);
                }
                candidates[var].occurrences.emplace_back(voters.size(), co);
            }
            voters.emplace_back(sum);
        }
    }
    preferences.resize(candidates.size(), Preference::None);

    std::vector<var_t> layer;
    for (var_t var = 0; var != candidates.size(); ++var) {
        if (preferences[var] != Preference::None) {
            candidates[var].done = true;
            layer.emplace_back(var);
        }
    }

    std::vector<size_t> active;
    while (!layer.empty()) {
        // determine constraints that affect variables in the layer
        active.clear();
        for (auto var : layer) {
            for (auto [idx, co] : candidates[var].occurrences) {
                if ((preferences[var] == Preference::Large) == (co > 0) && voters[idx].votes++ == 0) {
                    active.emplace_back(idx);
                }
            }
        }
        // vote for values that make the sums smaller
        //
        // Note: Each constraint has to be traversed at most once because all
        // its variables are done afterward. Hence, votes are not reset.
        layer.clear();
        for (auto idx : active) {
            auto const &[constraint, votes] = voters[idx];
            for (auto [co, var] : *constraint) {
                if (auto &candidate = candidates[var]; !candidate.done) {
                    if (candidate.votes == 0) {
                        layer.emplace_back(var);
                    }
                    candidate.votes += co > 0 ? votes : -votes;
                }
            }
        }
        // determine the variables in the next layer
        std::erase_if(layer, [&](var_t var) -> bool {
            auto &candidate = candidates[var];
            if (std::exchange(candidate.done, true) || candidate.votes == 0) {
                return true;
            }
            preferences[var] = candidate.votes > 0 ? Preference::Small : Preference::Large;
            return false;
        });
    }
}

} // namespace Clingcon
