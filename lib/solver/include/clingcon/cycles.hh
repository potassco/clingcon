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

#ifndef CLINGCON_CYCLES_H
#define CLINGCON_CYCLES_H

#include <clingcon/types.hh>

#include <clingo/propagate.hh>

#include <cstdint>
#include <optional>
#include <vector>

//! @file clingcon/cycles.hh
//! This module detects cycles of constraints that keep tightening each other's
//! bounds.
//!
//! For example, propagating `x <= y-1`, `y <= z-1`, and `z <= x-1` tightens the
//! bounds of the variables by one in each round. Without further measures, the
//! conflict is only found after enumerating the domains of the variables.
//!
//! Adding up the constraints on such a cycle cancels the variables that connect
//! them. In the example, this gives `0 <= -3`. If the resulting constraint is
//! violated by the current bounds, then there is a conflict. Otherwise, it can
//! be used to tighten bounds right away instead of in many small steps.
//!
//! @author Roland Kaminski

namespace Clingcon {

class SumConstraint;

//! The sum of the constraints on a cycle multiplied by positive factors.
struct Cycle {
    std::vector<SumConstraint const *> constraints; //!< the constraints on the cycle
    CoVarVec elements;                              //!< the elements of the sum
    val_t rhs{0};                                   //!< the upper bound of the sum
};

//! Class to find cycles of sum constraints.
//!
//! For each bound, the detector stores the constraint that tightened it last.
//! The information just guides the search for cycles. Constraints obtained by
//! adding up constraints are always valid as long as their literals are true.
//!
//! The effort to find cycles is limited by the effort to tighten bounds, both
//! measured in terms of the sizes of the constraints involved. Otherwise, long
//! chains of constraints would be followed over and over again. A cycle is still
//! found because its bounds are tightened repeatedly.
class CycleDetector {
  public:
    //! Record that a constraint tightened the lower or upper bound of a
    //! variable on the given decision level.
    //!
    //! Returns true if the bound has been tightened so often that it is time to
    //! look for a cycle. This happens whenever the number of times reaches the
    //! limit multiplied by a power of two.
    //!
    //! Only the current decision level counts because constraints on a cycle
    //! keep tightening bounds without further decisions. Adding up constraints
    //! that tighten a bound once per decision introduces order literals that
    //! can misguide the search.
    [[nodiscard]] auto record(var_t var, bool upper, SumConstraint const &constraint, uint32_t level, uint32_t limit)
        -> bool;

    //! Forget about a bound because it is restored when backtracking.
    void reset(var_t var, bool upper) {
        if (auto &origins = origins_(upper); var < origins.size()) {
            origins[var] = {};
        }
    }

    //! Forget about all bounds.
    //!
    //! This has to be called before constraints are destroyed.
    void clear() {
        lower_.clear();
        upper_.clear();
        effort_ = 0;
    }

    //! Find a cycle starting from the given bound and add up its constraints.
    //!
    //! Returns nothing if there is no cycle or the sum has too large
    //! coefficients.
    [[nodiscard]] auto find(Clingo::Assignment const &assignment, var_t var, bool upper) -> std::optional<Cycle>;

  private:
    //! A lower or upper bound of a variable.
    struct Node {
        var_t var;
        bool upper;
    };

    //! Where a bound comes from.
    struct Origin {
        SumConstraint const *constraint{nullptr}; //!< the constraint that tightened the bound last
        uint32_t level{0};                        //!< the decision level the bound has been tightened on last
        uint32_t count{0};                        //!< how often the bound has been tightened on this level
        uint32_t position{0};                     //!< position on the current path or zero
    };

    //! Get the origins of either the lower or upper bounds.
    [[nodiscard]] auto origins_(bool upper) -> std::vector<Origin> & { return upper ? upper_ : lower_; }

    //! Get the origin of the given bound.
    //!
    //! Returns a null pointer if there is none.
    [[nodiscard]] auto origin_(Node node) -> Origin *;

    //! Get the bound of another variable the origin of the given one depends on.
    //!
    //! This is the one that has been tightened most often. Returns a null
    //! pointer if there is none.
    [[nodiscard]] auto next_(Node &node) -> Origin *;

    //! Follow the origins from the given bound until one is reached again.
    //!
    //! Afterward, the path contains the bounds on the cycle. Returns false if
    //! there is no cycle or following the path takes too much effort.
    [[nodiscard]] auto follow_(Clingo::Assignment const &assignment, Node node) -> bool;

    std::vector<Origin> lower_; //!< the origins of the lower bounds
    std::vector<Origin> upper_; //!< the origins of the upper bounds
    std::vector<Node> path_;    //!< temporary path to find a cycle
    uint64_t effort_{0};        //!< remaining effort to find cycles
};

} // namespace Clingcon

#endif // CLINGCON_CYCLES_H
