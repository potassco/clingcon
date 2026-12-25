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
#include <span>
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
    //! Create a selector that does not give up below the given effort.
    explicit TargetSelector(uint64_t min_effort) : min_effort_{min_effort} {}

    //! Select a target between the lower bound and the largest better cost.
    //!
    //! If there are no better costs, it is equal to the upper bound.
    [[nodiscard]] auto select(sum_t lower, sum_t upper) const -> sum_t;

    //! Tell the selector that a target has been reached with the given effort.
    void reached(uint64_t effort);

    //! Check if a target should be given up after the given effort.
    [[nodiscard]] auto exhausted(uint64_t effort) const -> bool;

    //! Tell the selector that the given target has been given up.
    void give_up(sum_t target, sum_t upper);

  private:
    uint64_t min_effort_;  //!< minimum effort before giving up
    sum_t distance_{1};    //!< the number of better costs to skip plus one
    double effort_{0};     //!< average effort to reach a target
    uint32_t failures_{0}; //!< number of targets given up in a row
};

//! Bound of the minimize constraint shared between threads.
class SharedBound {
  public:
    //! Remove the bound and set the minimum effort before giving up on targets.
    //!
    //! This function must not be called during search.
    void reset(uint64_t min_effort = DEFAULT_BISECT_EFFORT);

    //! Require costs to be strictly smaller than the given one.
    //!
    //! Returns false if the cost exceeds the current bound.
    auto improve(CostVec cost) -> bool;

    //! Update the given bound and version if there is a newer bound.
    //!
    //! Returns true if there was a newer bound. The version of a missing bound
    //! is zero.
    auto load(uint64_t &version, CostVec &bound) const -> bool;

    //! Get the current target for the given level and step.
    //!
    //! The target is selected using the given scheme and lower bound. All
    //! threads get the same target for the same step. It only changes if a
    //! better cost falls below it and then decreases. There must be a bound.
    //!
    //! The effort is the one spent by the calling thread on the target so far.
    auto target(size_t level, size_t step, TargetScheme scheme, sum_t lower, uint64_t effort) -> sum_t;

    //! Give up on the current target if the given effort is too high.
    //!
    //! Returns true if the target has been given up now or before. Targets that
    //! accept all better costs are never given up.
    auto give_up(size_t level, size_t step, uint64_t effort) -> bool;

    //! Check if the target for the given level and step has been given up.
    [[nodiscard]] auto given_up(size_t level, size_t step) const -> bool;

    //! Mark the target for the given level and step as refuted.
    //!
    //! This just affects the statistics.
    void refuted(size_t level, size_t step);

    //! Get statistics about the targets selected for the given level.
    //!
    //! The number of available targets is not set.
    [[nodiscard]] auto statistics(size_t level) const -> TargetStatistics;

    //! Get the largest cost that improves on the given level.
    [[nodiscard]] static auto improving_cost(CostVec const &bound, size_t level) -> sum_t {
        // Note: The bound of the last level is already smaller than its cost.
        return bound[level] - (level + 1 < bound.size() ? 1 : 0);
    }

  private:
    //! The state of a target.
    enum class State : uint8_t { Open, Refuted, GivenUp };

    //! The targets for a level.
    struct Targets {
        //! The target for a step.
        struct Step {
            sum_t target{std::numeric_limits<sum_t>::max()};
            State state{State::Open};
        };
        std::vector<Step> steps;
        TargetSelector selector;
        uint64_t reached{0};
    };

    mutable std::mutex mutex_;
    std::atomic<uint64_t> version_{0};
    uint64_t min_effort_{DEFAULT_BISECT_EFFORT};
    CostVec bound_;
    std::vector<Targets> targets_;
};

//! The progress when optimizing levels one after the other.
struct MinimizeProgress {
    size_t level{0}; //!< the current level; all levels before are optimal
    size_t step{0};  //!< the index of the current guard of the level
    //! A lower bound for the cost on the current level.
    sum_t lower{std::numeric_limits<sum_t>::min()};
    //! An upper bound for the cost on the current level.
    //!
    //! It only holds if the current guard is true and is unset otherwise.
    std::optional<sum_t> upper;

    friend auto operator==(MinimizeProgress const &a, MinimizeProgress const &b) -> bool = default;
};

//! Thread specific state of the minimize constraint.
struct MinimizeState {
    //! Current bound of the minimize constraint.
    //!
    //! There is one value per level of the constraint. It is empty if there is
    //! no bound yet.
    CostVec bound;
    //! The version of the bound. See SharedBound::load.
    uint64_t version{0};
    //! The progress when optimizing levels one after the other.
    MinimizeProgress progress;
    //! The approximate effort spent on the current target.
    //!
    //! This is the number of checks while the current guard is true since the
    //! last change of the bound or guard. Unlike the number of conflicts, it
    //! also accounts for the time between conflicts.
    uint64_t effort{0};
    //! The number of optimal levels whose guards have been discarded.
    size_t discarded{0};
};

//! Literals to optimize the levels of a minimize constraint one after the
//! other.
//!
//! The guards of a level are used one after the other. If a guard is true, the
//! cost on its level has to be smaller than or equal to a target, which
//! decreases if there are better costs. Guards are otherwise unconstrained.
//! Once a guard has been refuted, the target plus one is a lower bound for the
//! cost and the next guard is used. The best cost is optimal if it cannot be
//! improved without falling below the lower bound.
//!
//! A target can also be given up if it is too difficult. Its guard is then made
//! false without obtaining a lower bound. Furthermore, all guards of optimal
//! levels are made false. If another thread still works on such a level, it can
//! consider them refuted. This is correct because targets are always smaller
//! than the best cost, which is optimal.
//!
//! Except for the last level, the last guard of a level accepts all better
//! costs. Refuting it always shows that the best cost is optimal. The last
//! level does not need such a guard because all solutions have to improve its
//! cost once the other levels are optimal. Constant levels are always optimal
//! and do not have guards.
class LevelGuards {
  public:
    //! The smallest and largest possible cost on a level.
    struct Range {
        sum_t lower;
        sum_t upper;
    };

    //! Do not use guards.
    LevelGuards() = default;

    //! Create guards for levels with the given costs.
    //!
    //! There are only guards if enabled in the configuration. Their literals
    //! are taken from the given vector, which is extended or shortened as
    //! needed. It should be passed again in later solve steps to reuse them.
    LevelGuards(Config const &config, InitClauseCreator &cc, std::span<Range const> costs,
                std::vector<lit_t> &literals);

    //! Check if there are no guards.
    [[nodiscard]] auto empty() const -> bool { return levels_.empty(); }

    //! Get statistics about the targets for each level.
    //!
    //! The result is empty if there are no guards to bisect costs.
    [[nodiscard]] auto statistics(SharedBound const &shared) const -> std::vector<TargetStatistics>;

    //! Get the literal of the current guard or 0 if there is none.
    [[nodiscard]] auto literal(MinimizeProgress const &progress) const -> lit_t;

    //! Add clauses to detect refuted guards and to give up on targets.
    //!
    //! This has to be called before updating the state.
    [[nodiscard]] auto add_clauses(AbstractClauseCreator &cc, SharedBound &shared, MinimizeState &state) const -> bool;

    //! Update the given state to the current assignment and shared bound.
    //!
    //! Returns true if the state changed.
    [[nodiscard]] auto update(Clingo::Assignment const &ass, SharedBound &shared, MinimizeState &state) const -> bool;

    //! Get the next guard to make true.
    //!
    //! Guards have to be decided before all other literals to optimize levels
    //! one after the other. This includes the guards that are not used yet
    //! because the current level might turn out to be optimal at any time. The
    //! function returns 0 if there is no such guard.
    [[nodiscard]] auto decide(Clingo::Assignment const &ass, MinimizeState const &state) const -> lit_t;

  private:
    //! A literal with the scheme to select its targets.
    struct Guard {
        lit_t lit;
        TargetScheme scheme;
    };
    //! The guards for a level.
    struct Level {
        std::vector<Guard> guards; //!< the guards in the order they are used
        sum_t lower;               //!< a lower bound for the cost
    };

    //! Get the current guard or a null pointer if there is none.
    [[nodiscard]] auto guard_(MinimizeProgress const &progress) const -> Guard const *;

    //! Check if a guard is false in the whole solve step.
    //!
    //! A guard can also be false because of a decision or an assumption about a
    //! part of the search space, which does not refute it.
    [[nodiscard]] auto is_refuted_(Clingo::Assignment const &ass, lit_t lit) const -> bool;

    //! The guards for each level.
    std::vector<Level> levels_;
    //! A literal that is added as a tagged fact by each solver.
    //!
    //! All literals up to its decision level hold in the current solve step.
    //! Literals on higher levels might depend on assumptions about a part of
    //! the search space, for example, if it is split among threads. Hence,
    //! guards are often not refuted with assumptions or multiple threads. The
    //! remaining levels are then optimized together.
    lit_t fact_{0};
};

} // namespace Clingcon

#endif // CLINGCON_OBJECTIVE_H
