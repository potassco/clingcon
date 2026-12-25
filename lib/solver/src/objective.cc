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

#include "clingcon/objective.hh"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <ranges>
#include <utility>

namespace Clingcon {

namespace {

//! The effort before giving up relative to the average effort to reach targets.
constexpr double EFFORT_FACTOR = 3;
//! The factor to increase the effort with for targets given up in a row.
constexpr double EFFORT_GROWTH = 1.5;
//! The number of guards relative to the number of steps to bisect a range.
//!
//! The additional guards are for targets that are given up.
constexpr size_t GUARD_FACTOR = 2;

} // namespace

auto TargetSelector::select(sum_t lower, sum_t upper) const -> sum_t {
    return lower < upper ? std::max(midpoint(lower, upper), upper - (distance_ - 1)) : upper;
}

void TargetSelector::reached(uint64_t effort) {
    auto value = static_cast<double>(effort);
    effort_ = effort_ > 0 ? (effort_ + value) / 2 : value;
    failures_ = 0;
    // Note: The distance might exceed the range, which is handled when selecting.
    if (distance_ <= std::numeric_limits<sum_t>::max() / 4) {
        distance_ *= 2;
    }
}

auto TargetSelector::exhausted(uint64_t effort) const -> bool {
    return static_cast<double>(effort) >=
           std::max(static_cast<double>(min_effort_), EFFORT_FACTOR * effort_) * std::pow(EFFORT_GROWTH, failures_);
}

void TargetSelector::give_up(sum_t target, sum_t upper) {
    // Note: The distance might be larger than the range of better costs.
    distance_ = std::max<sum_t>(1, (upper - target + 1) / 2);
    ++failures_;
}

void SharedBound::reset(uint64_t min_effort) {
    min_effort_ = min_effort;
    version_ = 0;
    bound_.clear();
    targets_.clear();
}

auto SharedBound::improve(CostVec cost) -> bool {
    assert(!cost.empty());
    std::scoped_lock lock{mutex_};
    if (!bound_.empty() && cost > bound_) {
        return false;
    }
    bound_ = std::move(cost);
    --bound_.back();
    ++version_;
    return true;
}

auto SharedBound::load(uint64_t &version, CostVec &bound) const -> bool {
    if (version_.load(std::memory_order_acquire) == version) {
        return false;
    }
    std::scoped_lock lock{mutex_};
    version = version_;
    bound = bound_;
    return true;
}

auto SharedBound::target(size_t level, size_t step, TargetScheme scheme, sum_t lower, uint64_t effort) -> sum_t {
    std::scoped_lock lock{mutex_};
    auto upper = improving_cost(bound_, level);
    targets_.resize(bound_.size(), Targets{.steps = {}, .selector = TargetSelector{min_effort_}, .reached = 0});
    auto &[steps, selector, reached] = targets_[level];
    auto is_new = steps.size() <= step;
    if (is_new) {
        steps.resize(step + 1);
    }
    auto &target = steps[step].target;
    if (target > upper) {
        if (scheme == TargetScheme::Linear) {
            target = upper;
        } else {
            if (!is_new) {
                selector.reached(effort);
                ++reached;
            }
            target = selector.select(lower, upper);
        }
    }
    return target;
}

auto SharedBound::give_up(size_t level, size_t step, uint64_t effort) -> bool {
    std::scoped_lock lock{mutex_};
    if (level >= targets_.size() || step >= targets_[level].steps.size()) {
        return false;
    }
    auto &[steps, selector, reached] = targets_[level];
    auto &current = steps[step];
    auto upper = improving_cost(bound_, level);
    if (current.state == State::Open && current.target < upper && selector.exhausted(effort)) {
        current.state = State::GivenUp;
        selector.give_up(current.target, upper);
    }
    return current.state == State::GivenUp;
}

auto SharedBound::given_up(size_t level, size_t step) const -> bool {
    std::scoped_lock lock{mutex_};
    return level < targets_.size() && step < targets_[level].steps.size() &&
           targets_[level].steps[step].state == State::GivenUp;
}

void SharedBound::refuted(size_t level, size_t step) {
    std::scoped_lock lock{mutex_};
    if (auto &state = targets_[level].steps[step].state; state == State::Open) {
        state = State::Refuted;
    }
}

auto SharedBound::statistics(size_t level) const -> TargetStatistics {
    std::scoped_lock lock{mutex_};
    auto stats = TargetStatistics{};
    if (level < targets_.size()) {
        auto const &targets = targets_[level];
        auto count = [&targets](State state) -> uint64_t {
            return static_cast<uint64_t>(std::ranges::count(targets.steps, state, &Targets::Step::state));
        };
        stats.reached = targets.reached;
        stats.refuted = count(State::Refuted);
        stats.given_up = count(State::GivenUp);
    }
    return stats;
}

LevelGuards::LevelGuards(Config const &config, InitClauseCreator &cc, std::span<Range const> costs,
                         std::vector<lit_t> &literals) {
    // determine the guards for each level
    size_t num = 0;
    if (config.guard_levels()) {
        for (auto const &[lower, upper] : costs) {
            auto &guards = levels_.emplace_back(std::vector<Guard>{}, lower).guards;
            // Note: There are at most upper - lower better costs. Each refuted
            // target at least halves them because targets are never below the
            // middle.
            auto range = static_cast<uint64_t>(upper - lower);
            guards.resize(
                std::min<size_t>(config.bisect_minimize(), GUARD_FACTOR * static_cast<size_t>(std::bit_width(range))),
                {0, TargetScheme::Bisect});
            if (range > 0 && levels_.size() < costs.size()) {
                guards.push_back({0, TargetScheme::Linear});
            }
            num += guards.size();
        }
    }
    if (num > 0) {
        // add a literal for the tagged fact
        ++num;
    }

    // Note: Unused literals are fixed to not duplicate solutions.
    for (; literals.size() > num; literals.pop_back()) {
        static_cast<void>(cc.add_clause({{-literals.back()}}));
    }
    if (num == 0) {
        levels_.clear();
        return;
    }

    // Note: Literals are reused if possible. This works because their truth
    // values usually just hold in the solve step in which they were derived.
    literals.resize(num, 0);
    for (auto &lit : literals) {
        if (lit == 0 || cc.assignment().is_fixed(lit)) {
            lit = cc.add_literal();
            cc.add_watch(lit);
            cc.add_watch(-lit);
        }
    }

    fact_ = literals.back();
    auto it = literals.begin();
    for (auto &level : levels_) {
        for (auto &guard : level.guards) {
            guard.lit = *it++;
        }
    }
}

auto LevelGuards::statistics(SharedBound const &shared) const -> std::vector<TargetStatistics> {
    std::vector<TargetStatistics> stats;
    auto any = false;
    for (auto const &level : levels_) {
        stats.emplace_back(shared.statistics(stats.size()));
        stats.back().available =
            static_cast<uint64_t>(std::ranges::count(level.guards, TargetScheme::Bisect, &Guard::scheme));
        any = any || stats.back().available > 0;
    }
    if (!any) {
        stats.clear();
    }
    return stats;
}

auto LevelGuards::literal(MinimizeProgress const &progress) const -> lit_t {
    auto const *guard = guard_(progress);
    return guard != nullptr ? guard->lit : 0;
}

auto LevelGuards::add_clauses(AbstractClauseCreator &cc, SharedBound &shared, MinimizeState &state) const -> bool {
    if (empty()) {
        return true;
    }
    auto ass = cc.assignment();
    if (!ass.is_true(fact_) && !cc.add_clause({{fact_}}, Clingo::ClauseFlags::tag)) {
        return false;
    }

    // Discard the guards of optimal levels. Otherwise, the remaining guards would
    // depend on them and could not be refuted.
    //
    // Note: Guards that are false because of assumptions have to be discarded
    // later.
    for (; state.discarded < state.progress.level; ++state.discarded) {
        auto done = true;
        for (auto const &guard : levels_[state.discarded].guards) {
            done = done && is_refuted_(ass, guard.lit);
            if (!ass.is_false(guard.lit) && !cc.add_clause({{-guard.lit}}, Clingo::ClauseFlags::tag)) {
                return false;
            }
        }
        if (!done) {
            break;
        }
    }

    // Give up on the current target if it is too difficult.
    //
    // Note: The target is marked as given up before adding the clause so that
    // other threads do not consider the guard refuted.
    auto const &progress = state.progress;
    auto lit = literal(progress);
    if (lit == 0 || ass.is_false(lit)) {
        return true;
    }
    if (ass.is_true(lit) && progress.upper) {
        ++state.effort;
    }
    return !shared.give_up(progress.level, progress.step, state.effort) ||
           cc.add_clause({{-lit}}, Clingo::ClauseFlags::tag);
}

auto LevelGuards::update(Clingo::Assignment const &ass, SharedBound &shared, MinimizeState &state) const -> bool {
    auto &[bound, version, progress, effort, discarded] = state;
    if (empty()) {
        return shared.load(version, bound);
    }

    auto changed = false;
    auto old = progress;
    progress.upper.reset();
    while (progress.level < levels_.size()) {
        // Note: Guards are refuted w.r.t. bounds that might not have been
        // loaded yet. Hence, the guard has to be inspected first.
        auto const *guard = guard_(progress);
        auto is_refuted = guard != nullptr && is_refuted_(ass, guard->lit);
        changed = shared.load(version, bound) || changed;
        if (bound.empty()) {
            break;
        }
        progress.lower = std::max(progress.lower, levels_[progress.level].lower);
        if (is_refuted && shared.given_up(progress.level, progress.step)) {
            ++progress.step;
        } else if (is_refuted) {
            auto target = shared.target(progress.level, progress.step, guard->scheme, progress.lower, effort);
            // Note: The guards of optimal levels are also false. They do not
            // improve the lower bound.
            if (guard->scheme == TargetScheme::Bisect && target >= progress.lower) {
                shared.refuted(progress.level, progress.step);
            }
            progress.lower = std::max(progress.lower, target + 1);
            ++progress.step;
        } else if (SharedBound::improving_cost(bound, progress.level) < progress.lower) {
            // the best cost is optimal
            progress = {.level = progress.level + 1};
        } else {
            if (guard != nullptr && ass.is_true(guard->lit)) {
                progress.upper = shared.target(progress.level, progress.step, guard->scheme, progress.lower, effort);
            }
            break;
        }
    }
    if (changed || old.level != progress.level || old.step != progress.step) {
        effort = 0;
    }
    return changed || old != progress;
}

auto LevelGuards::decide(Clingo::Assignment const &ass, MinimizeState const &state) const -> lit_t {
    auto step = state.progress.step;
    for (auto const &level : levels_ | std::views::drop(state.progress.level)) {
        for (auto const &guard : level.guards | std::views::drop(std::exchange(step, 0))) {
            if (!ass.is_true(guard.lit) && !ass.is_false(guard.lit)) {
                return guard.lit;
            }
        }
    }
    return 0;
}

auto LevelGuards::guard_(MinimizeProgress const &progress) const -> Guard const * {
    if (progress.level < levels_.size()) {
        auto const &guards = levels_[progress.level].guards;
        return progress.step < guards.size() ? &guards[progress.step] : nullptr;
    }
    return nullptr;
}

auto LevelGuards::is_refuted_(Clingo::Assignment const &ass, lit_t lit) const -> bool {
    auto fact_level = ass.is_true(fact_) ? ass.level(fact_) : 0;
    assert(fact_level <= 1);
    return ass.is_false(lit) && ass.level(lit) <= fact_level;
}

} // namespace Clingcon
