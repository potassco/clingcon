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
#include <cassert>
#include <cmath>
#include <utility>

namespace Clingcon {

auto TargetSelector::select(sum_t lower, sum_t upper) const -> sum_t {
    return lower < upper ? std::max(midpoint(lower, upper), upper - std::min(distance_ - 1, upper - lower)) : upper;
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

auto TargetSelector::limit() const -> double {
    return std::max(static_cast<double>(limit_.min_effort), limit_.factor * effort_) *
           std::pow(limit_.growth, failures_);
}

void TargetSelector::give_up(sum_t target, sum_t upper) {
    // Note: The distance might be larger than the range of better costs.
    distance_ = std::max<sum_t>(1, (upper - target + 1) / 2);
    ++failures_;
}

void SharedObjective::reset() {
    reset(TargetScheme::Linear, DEFAULT_TARGET_LIMIT, {});
}

void SharedObjective::reset(TargetScheme scheme, TargetLimit const &limit, CostVec lower) {
    scheme_ = scheme;
    limit_ = limit;
    selector_ = TargetSelector{limit};
    lower_ = std::move(lower);
    stats_.assign(scheme == TargetScheme::Bisect ? lower_.size() : 0, {});
    objective_ = {};
    // Note: The last level only needs a guard to bisect its cost because all
    // solutions have to improve it.
    objective_.guarded = lower_.size() > (scheme == TargetScheme::Bisect ? 0 : 1);
    // Note: States of threads start with version zero.
    version_ = 1;
}

auto SharedObjective::improve(CostVec cost, uint64_t effort) -> bool {
    assert(!cost.empty());
    std::scoped_lock lock{mutex_};
    auto &bound = objective_.bound;
    if (!bound.empty() && cost > bound) {
        return false;
    }
    auto first = bound.empty();
    bound = std::move(cost);
    --bound.back();
    // Note: The current target has been reached if the cost falls below it.
    auto reached = !first && objective_.level < lower_.size() && improving_cost_() < objective_.target;
    if (reached && scheme_ == TargetScheme::Bisect) {
        selector_.reached(effort);
        ++stats_[objective_.level].reached;
    }
    update_(first || reached);
    return true;
}

auto SharedObjective::load(uint64_t &version, Objective &objective) const -> bool {
    if (version_.load(std::memory_order_acquire) == version) {
        return false;
    }
    std::scoped_lock lock{mutex_};
    version = version_;
    objective = objective_;
    return true;
}

void SharedObjective::refute(uint64_t step) {
    std::scoped_lock lock{mutex_};
    if (step == objective_.step && !objective_.bound.empty()) {
        // Note: The guard has been refuted w.r.t. targets that are greater than
        // or equal to the current one.
        auto &lower = lower_[objective_.level];
        lower = std::max(lower, objective_.target + 1);
        if (scheme_ == TargetScheme::Bisect) {
            ++stats_[objective_.level].refuted;
        }
        ++objective_.step;
        update_(true);
    }
}

void SharedObjective::give_up(uint64_t step, uint64_t effort) {
    std::scoped_lock lock{mutex_};
    // Note: The limit is infinite if there is no target to give up.
    if (step == objective_.step && static_cast<double>(effort) >= objective_.limit) {
        selector_.give_up(objective_.target, improving_cost_());
        ++stats_[objective_.level].given_up;
        ++objective_.step;
        update_(true);
    }
}

auto SharedObjective::statistics() const -> std::vector<TargetStatistics> {
    std::scoped_lock lock{mutex_};
    return stats_;
}

auto SharedObjective::improving_cost_() const -> sum_t {
    auto const &bound = objective_.bound;
    auto level = objective_.level;
    // Note: The bound of the last level is already smaller than its cost.
    return bound[level] - (level + 1 < bound.size() ? 1 : 0);
}

void SharedObjective::update_(bool select) {
    auto &[bound, level, step, target, guarded, restrictive, limit] = objective_;
    // Note: A level is optimal if its cost cannot be improved without falling
    // below the lower bound.
    for (; level < lower_.size() && improving_cost_() < lower_[level]; select = true) {
        ++level;
        ++step;
        selector_ = TargetSelector{limit_};
    }
    guarded = level + (scheme_ == TargetScheme::Bisect ? 0 : 1) < lower_.size();
    if (select && level < lower_.size()) {
        auto upper = improving_cost_();
        target = scheme_ == TargetScheme::Bisect ? selector_.select(lower_[level], upper) : upper;
    }
    auto difficult = level < lower_.size() && target < improving_cost_();
    restrictive = difficult || level + 1 < lower_.size();
    limit = difficult ? selector_.limit() : std::numeric_limits<double>::infinity();
    ++version_;
}

auto ObjectiveState::update(AbstractClauseCreator &cc, SharedObjective &shared, bool fixed_root) -> bool {
    auto ass = cc.assignment();
    auto was_active = std::exchange(active_, false);
    load_(shared);
    // Note: Without a guard, there is nothing to synchronize.
    if (guard_ == 0 && !objective_.guarded) {
        return true;
    }

    // Note: Literals are not added on the top level. There is always a later
    // check if there is anything left to decide.
    if (fact_ == 0 && ass.decision_level() > 0) {
        fact_ = cc.add_literal();
    }
    if (fact_ != 0 && !ass.is_true(fact_) && !cc.add_clause({{fact_}}, Clingo::ClauseFlags::tag)) {
        return false;
    }

    if (fixed_ && !objective_.bound.empty()) {
        // Note: The guard cannot be refuted anymore.
        guard_ = 0;
        fixed_ = false;
    }
    if (guard_ != 0 && objective_.bound.empty()) {
        // Note: Without a bound, the guard does not restrict solutions. Solutions
        // with a false guard would be duplicates.
        if (ass.is_false(guard_)) {
            fixed_ = true;
            return cc.add_clause({{guard_}}, Clingo::ClauseFlags::tag);
        }
    } else if (guard_ != 0 && is_refuted_(ass, fixed_root)) {
        shared.refute(step_);
        guard_ = 0;
        load_(shared);
    } else if (guard_ != 0 && step_ == objective_.step && ass.is_true(guard_)) {
        if (static_cast<double>(++effort_) >= objective_.limit) {
            shared.give_up(step_, effort_);
            load_(shared);
        }
    }

    // Discard the guard of a settled target.
    //
    // Note: The guard has to be forgotten first because the clause makes it look
    // like it has been refuted.
    if (guard_ != 0 && step_ != objective_.step) {
        auto lit = std::exchange(guard_, 0);
        if (!cc.add_clause({{-lit}}, Clingo::ClauseFlags::tag)) {
            return false;
        }
    }

    // Note: The guard is already added if there is no bound yet. This way, it
    // can be decided early.
    if (guard_ == 0 && objective_.guarded && ass.decision_level() > 0) {
        guard_ = cc.add_literal();
        step_ = objective_.step;
        cc.add_watch(guard_);
        cc.add_watch(-guard_);
    }

    active_ = guard_ != 0 && objective_.restrictive && ass.is_true(guard_);
    // Note: The target has to be propagated as soon as the guard is true.
    changed_ = changed_ || (active_ && !was_active);
    return true;
}

auto ObjectiveState::decide(Clingo::Assignment const &ass) const -> lit_t {
    return guard_ != 0 && !ass.is_true(guard_) && !ass.is_false(guard_) ? guard_ : 0;
}

auto ObjectiveState::is_refuted_(Clingo::Assignment const &ass, bool fixed_root) const -> bool {
    auto fact_level = fact_ != 0 && ass.is_true(fact_) ? ass.level(fact_) : 0;
    assert(fact_level <= 1);
    return ass.is_false(guard_) && ass.level(guard_) <= (fixed_root ? ass.root_level() : fact_level);
}

void ObjectiveState::load_(SharedObjective const &shared) {
    if (shared.load(version_, objective_)) {
        effort_ = 0;
        changed_ = true;
    }
}

} // namespace Clingcon
