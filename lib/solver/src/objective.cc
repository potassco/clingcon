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
#include <ranges>
#include <utility>

namespace Clingcon {

auto select_target(TargetScheme scheme, sum_t lower, sum_t upper) -> sum_t {
    if (lower >= upper) {
        return upper;
    }
    switch (scheme) {
        case TargetScheme::Linear: {
            return upper;
        }
        case TargetScheme::Bisect: {
            return midpoint(lower, upper);
        }
    }
    assert(false && "unexpected scheme");
    return upper;
}

void SharedBound::reset() {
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

auto SharedBound::target(size_t level, size_t step, TargetScheme scheme, sum_t lower) -> sum_t {
    std::scoped_lock lock{mutex_};
    auto upper = improving_cost(bound_, level);
    targets_.resize(bound_.size());
    auto &targets = targets_[level];
    if (targets.size() <= step) {
        targets.resize(step + 1, std::numeric_limits<sum_t>::max());
    }
    if (targets[step] > upper) {
        targets[step] = select_target(scheme, lower, upper);
    }
    return targets[step];
}

LevelGuards::LevelGuards(Config const &config, InitClauseCreator &cc, std::span<Range const> costs,
                         std::vector<lit_t> &literals) {
    // determine the guards for each level
    size_t num = 0;
    if (config.guard_levels()) {
        for (auto const &[lower, upper] : costs) {
            auto &guards = levels_.emplace_back(std::vector<Guard>{}, lower).guards;
            // Note: There are at most upper - lower better costs, which are
            // halved in each step.
            auto range = static_cast<uint64_t>(upper - lower);
            guards.resize(std::min<size_t>(config.bisect_minimize(), static_cast<size_t>(std::bit_width(range))),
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

auto LevelGuards::literal(MinimizeProgress const &progress) const -> lit_t {
    auto const *guard = guard_(progress);
    return guard != nullptr ? guard->lit : 0;
}

auto LevelGuards::add_fact(AbstractClauseCreator &cc) const -> bool {
    return fact_ == 0 || cc.assignment().is_true(fact_) || cc.add_clause({{fact_}}, Clingo::ClauseFlags::tag);
}

auto LevelGuards::update(Clingo::Assignment const &ass, SharedBound &shared, MinimizeState &state) const -> bool {
    auto &[bound, version, progress] = state;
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
        if (is_refuted) {
            auto target = shared.target(progress.level, progress.step, guard->scheme, progress.lower);
            progress.lower = std::max(progress.lower, target + 1);
            ++progress.step;
        } else if (SharedBound::improving_cost(bound, progress.level) < progress.lower) {
            // the best cost is optimal
            progress = {.level = progress.level + 1};
        } else {
            if (guard != nullptr && ass.is_true(guard->lit)) {
                progress.upper = shared.target(progress.level, progress.step, guard->scheme, progress.lower);
            }
            break;
        }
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
