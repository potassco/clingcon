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

#ifndef CLINGCON_OBJECTIVE_H
#define CLINGCON_OBJECTIVE_H

#include <clingcon/clause_creator.hh>
#include <clingcon/config.hh>
#include <clingcon/statistics.hh>
#include <clingcon/types.hh>

#include <atomic>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

//! @file clingcon/objective.hh
//! This module manages the bounds of objectives during search.
//!
//! Costs have one value for each level of an objective. By default, the cost of
//! a solution just has to be lexicographically smaller than the best cost.
//! Levels can also be optimized one after the other using guards. The search
//! for better costs is then determined by the schemes to select targets.
//!
//! @author Roland Kaminski

namespace Clingcon {

//! Schemes to select targets for the cost on a level.
enum class TargetScheme : uint8_t {
    Linear, //!< accept all better costs
    Bisect, //!< halve the range of better costs starting with small steps
};

//! Class to select targets among the better costs on a level.
//!
//! The distance between the target and the best cost starts small and is
//! doubled whenever a target is reached until the range of better costs is
//! bisected. If it takes too much effort to reach or refute a target, it should
//! be given up. The distance is then halved.
//!
//! What is too much depends on the effort to reach previous targets. The limit
//! also grows with each target that is given up in a row. Hence, it is adjusted
//! to the difficulty of the problem.
class TargetSelector {
  public:
    //! Create a selector with the given limit for giving up.
    explicit TargetSelector(TargetLimit const &limit) : limit_{limit} {}

    //! Select a target between the lower bound and the largest better cost.
    //!
    //! If there are no better costs, it is equal to the upper bound.
    [[nodiscard]] auto select(sum_t lower, sum_t upper) const -> sum_t;

    //! Tell the selector that a target has been reached with the given effort.
    void reached(uint64_t effort);

    //! Get the effort after which a target should be given up.
    [[nodiscard]] auto limit() const -> double;

    //! Tell the selector that the given target has been given up.
    void give_up(sum_t target, sum_t upper);

  private:
    TargetLimit limit_;    //!< limit for giving up
    sum_t distance_{1};    //!< the number of better costs to skip plus one
    double effort_{0};     //!< average effort to reach a target
    uint32_t failures_{0}; //!< number of targets given up in a row
};

//! The current state of an objective.
//!
//! If the levels are optimized one after the other, there is a target for the
//! current level. Otherwise, all levels are optimized together.
struct Objective {
    //! Costs have to be lexicographically smaller than or equal to the bound.
    //!
    //! There is one value per level. It is empty if there is no bound yet.
    CostVec bound;
    size_t level{0};     //!< the current level; all levels before are optimal
    uint64_t step{0};    //!< a unique number for the current target
    sum_t target{0};     //!< the target for the cost on the current level
    bool guarded{false}; //!< whether there has to be a guard
    //! Whether the target has to be propagated.
    //!
    //! This is not necessary on the last level if the target accepts all better
    //! costs because the bound already requires this.
    bool restrictive{false};
    //! The effort after which the target should be given up.
    double limit{std::numeric_limits<double>::infinity()};
};

//! The objective shared among threads.
//!
//! All threads work on the same target. A target is settled once a thread
//! refutes it, gives it up, or its level turns out to be optimal. The next
//! target is then selected. Until then, it only decreases if there are better
//! costs.
class SharedObjective {
  public:
    //! Remove the bound and optimize all levels together.
    //!
    //! This function must not be called during search.
    void reset();

    //! Optimize levels with the given lower bounds one after the other.
    //!
    //! This function must not be called during search.
    void reset(TargetScheme scheme, TargetLimit const &limit, CostVec lower);

    //! Require costs to be strictly smaller than the given one.
    //!
    //! The effort is the one spent by the calling thread on the current target.
    //! Returns false if the cost exceeds the current bound.
    auto improve(CostVec cost, uint64_t effort) -> bool;

    //! Update the given objective and version if there is a newer one.
    //!
    //! Returns true if there was a newer objective.
    auto load(uint64_t &version, Objective &objective) const -> bool;

    //! Settle the target because there are no better costs satisfying it.
    //!
    //! This is ignored if the target has already been settled or there is no
    //! bound yet.
    void refute(uint64_t step);

    //! Settle the target if the given effort is too high.
    //!
    //! Targets that accept all better costs are never given up.
    void give_up(uint64_t step, uint64_t effort);

    //! Get statistics about the targets for each level.
    //!
    //! The result is empty if costs are not bisected.
    [[nodiscard]] auto statistics() const -> std::vector<TargetStatistics>;

  private:
    //! Get the largest cost that improves on the current level.
    [[nodiscard]] auto improving_cost_() const -> sum_t;

    //! Skip optimal levels and publish the objective.
    //!
    //! Furthermore, select a new target if requested or the level changed.
    void update_(bool select);

    mutable std::mutex mutex_;
    std::atomic<uint64_t> version_{0};
    Objective objective_;
    TargetScheme scheme_{TargetScheme::Linear};
    TargetLimit limit_;
    TargetSelector selector_{limit_};
    CostVec lower_; //!< lower bounds for the levels; empty if optimized together
    std::vector<TargetStatistics> stats_;
};

//! Thread specific state of an objective.
//!
//! If a target has to be guarded, there is a literal requiring the cost to be
//! smaller than or equal to it. The guard is otherwise unconstrained and
//! should be decided before all other literals. If the guard is false because of the
//! current solve step alone, the target has been refuted.
//!
//! The literals are local to the thread and added when needed. Once a target
//! has been settled, its guard is made false. This lets the solver backjump and
//! the next guard can be decided early.
class ObjectiveState {
  public:
    //! Synchronize with the shared objective.
    //!
    //! The flag `fixed_root` indicates that the root level of the assignment only
    //! consists of literals assumed in the whole solve step.
    //!
    //! Returns false if propagation has to stop. In this case, the function has
    //! to be called again later.
    [[nodiscard]] auto update(AbstractClauseCreator &cc, SharedObjective &shared, bool fixed_root) -> bool;

    //! Check if the objective changed since the last call to this function.
    [[nodiscard]] auto changed() -> bool { return std::exchange(changed_, false); }

    //! Get the literal to decide next or 0 if there is none.
    [[nodiscard]] auto decide(Clingo::Assignment const &ass) const -> lit_t;

    //! Get the objective.
    [[nodiscard]] auto objective() const -> Objective const & { return objective_; }

    //! Get the guard if it is true and there is a target to propagate.
    [[nodiscard]] auto active_guard() const -> std::optional<lit_t> {
        return active_ ? std::optional{guard_} : std::nullopt;
    }

    //! The approximate effort spent on the current target.
    //!
    //! This is the number of checks while the current guard is true since the
    //! last change of the objective. Unlike the number of conflicts, it also
    //! accounts for the time between conflicts.
    [[nodiscard]] auto effort() const -> uint64_t { return effort_; }

  private:
    //! Check if the guard is false in the whole solve step.
    //!
    //! A guard can also be false because of a decision or an assumption about a
    //! part of the search space, which does not refute it.
    [[nodiscard]] auto is_refuted_(Clingo::Assignment const &ass, bool fixed_root) const -> bool;

    //! Load the shared objective.
    void load_(SharedObjective const &shared);

    Objective objective_;
    uint64_t version_{0}; //!< the version of the objective
    uint64_t effort_{0};
    uint64_t step_{0}; //!< the step of the guard
    lit_t guard_{0};   //!< the current guard or 0 if there is none
    //! A literal that is added as a tagged fact.
    //!
    //! All literals up to its decision level hold in the current solve step.
    //! Unless the root level is fixed, literals on higher levels might depend on
    //! assumptions about a part of the search space, for example, if it is split
    //! among threads. Guards are then often not refuted with assumptions and the
    //! remaining levels are optimized together.
    lit_t fact_{0};
    bool fixed_{false}; //!< whether the guard has to be true
    bool active_{false};
    bool changed_{false};
};

} // namespace Clingcon

#endif // CLINGCON_OBJECTIVE_H
