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

#ifndef CLINGCON_STATISTICS_H
#define CLINGCON_STATISTICS_H

#include <clingcon/types.hh>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <forward_list>
#include <optional>
#include <vector>

//! @file clingcon/statistics.hh
//! Statistics of the propagator and its solvers.
//!
//! @author Roland Kaminski

namespace Clingcon {

//! Simple timer that adds the elapsed time to the given `double` upon
//! destruction.
class Timer {
    using Clock = std::chrono::steady_clock;
    using Time = std::chrono::time_point<Clock>;
    using Duration = std::chrono::duration<double>;

  public:
    //! Start the timer given a target where to store the elapsed time.
    explicit Timer(double &target) : target_{target}, start_{Clock::now()} {}

    //! Stop the timer storing the result.
    ~Timer() { target_ += Duration{Clock::now() - start_}.count(); }

    Timer(Timer const &) = delete;
    Timer(Timer &&) = delete;
    auto operator=(Timer const &) -> Timer & = delete;
    auto operator=(Timer &&) -> Timer & = delete;

  private:
    double &target_;
    Time start_;
};

//! Solver specific statistics.
struct SolverStatistics {
    //! Reset all statistics to their starting values.
    void reset() { *this = SolverStatistics(); }

    //! Accumulate statistics in `stats`.
    void accu(SolverStatistics const &stats) {
        time_propagate += stats.time_propagate;
        time_check += stats.time_check;
        time_undo += stats.time_undo;
        refined_reason += stats.refined_reason;
        introduced_reason += stats.introduced_reason;
        literals += stats.literals;
        cycles += stats.cycles;
    }

    double time_propagate{0};
    double time_check{0};
    double time_undo{0};
    uint64_t refined_reason{0};
    uint64_t introduced_reason{0};
    uint64_t literals{0};
    uint64_t cycles{0}; //!< number of conflicts and tightened bounds due to cycles of constraints
};

//! Statistics about the targets to bisect costs on a level.
//!
//! Targets that are refuted or given up are replaced by the next available one.
//! There is no bisection anymore if there are none left.
struct TargetStatistics {
    //! Accumulate statistics in `stats`.
    void accu(TargetStatistics const &stats) {
        available += stats.available;
        reached += stats.reached;
        refuted += stats.refuted;
        given_up += stats.given_up;
    }

    uint64_t available{0}; //!< number of targets that can be refuted or given up
    uint64_t reached{0};   //!< number of times a target has been reached
    uint64_t refuted{0};   //!< number of refuted targets
    uint64_t given_up{0};  //!< number of targets given up
};

//! Propagator specific statistics.
struct Statistics {
    //! Reset all statistics to their starting values.
    void reset() {
        time_init = 0;
        time_translate = 0;
        time_simplify = 0;
        num_variables = 0;
        num_unbounded = 0;
        num_constraints = 0;
        num_clauses = 0;
        num_literals = 0;
        translate_removed = 0;
        translate_added = 0;
        translate_variables = 0;
        translate_clauses = 0;
        translate_wcs = 0;
        translate_literals = 0;
        cost.clear();
        targets.clear();
        for (auto &s : solver_statistics) {
            s.reset();
        }
    }

    //! Accumulate statistics in `stat`.
    void accu(Statistics &stat) {
        time_init += stat.time_init;
        time_translate += stat.time_translate;
        time_simplify += stat.time_simplify;
        num_variables += stat.num_variables;
        // Note: This is the current number and not the one added in a step.
        num_unbounded = stat.num_unbounded;
        num_constraints += stat.num_constraints;
        num_clauses += stat.num_clauses;
        num_literals += stat.num_literals;
        translate_removed += stat.translate_removed;
        translate_added += stat.translate_added;
        translate_variables += stat.translate_variables;
        translate_clauses += stat.translate_clauses;
        translate_wcs += stat.translate_wcs;
        translate_literals += stat.translate_literals;
        cost = stat.cost;
        targets.resize(std::max(targets.size(), stat.targets.size()));
        for (size_t i = 0; i != stat.targets.size(); ++i) {
            targets[i].accu(stat.targets[i]);
        }

        auto it = solver_statistics.before_begin();
        for (auto &solver_stat : stat.solver_statistics) {
            auto jt = it++;
            if (it != solver_statistics.end()) {
                it->accu(solver_stat);
            } else {
                it = solver_statistics.emplace_after(jt, solver_stat);
            }
        }
    }

    auto solver_stats(uint32_t thread_id) -> SolverStatistics & {
        auto it = solver_statistics.before_begin();

        for (uint32_t i = 0; i <= thread_id; ++i) {
            auto jt = it++;
            if (it == solver_statistics.end()) {
                it = solver_statistics.emplace_after(jt);
            }
        }

        return *it;
    }

    double time_init = 0;
    double time_translate = 0;
    double time_simplify = 0;
    uint64_t num_variables = 0;
    uint64_t num_unbounded = 0; //!< number of variables without bounds after simplification
    uint64_t num_constraints = 0;
    uint64_t num_clauses = 0;
    uint64_t num_literals = 0;
    uint64_t translate_removed = 0;
    uint64_t translate_added = 0;
    uint64_t translate_variables = 0;
    uint64_t translate_clauses = 0;
    uint64_t translate_wcs = 0;
    uint64_t translate_literals = 0;
    CostVec cost;
    //! Statistics about targets for each level.
    //!
    //! This is empty if costs are not bisected.
    std::vector<TargetStatistics> targets;
    std::forward_list<SolverStatistics> solver_statistics;
};

} // namespace Clingcon

#endif // CLINGCON_STATISTICS_H
