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

#include "clingcon/directives.hh"
#include "clingcon/solver.hh"

#include <algorithm>
#include <bit>
#include <cassert>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace Clingcon {

namespace {

//! Check if the values of two keys can be compared.
auto comparable(DirectiveKey const &a, DirectiveKey const &b) -> bool {
    return a.type == b.type && (a.type == DirectiveKey::Type::Number || a.value == b.value);
}

//! Get the value of a key for a variable.
auto evaluate(DirectiveKey const &key, VarState const &vs) -> sum_t {
    sum_t factor = key.value;
    switch (key.type) {
        case DirectiveKey::Type::Number: {
            break;
        }
        case DirectiveKey::Type::Size: {
            auto const &dom = vs.domain();
            return factor * (dom.position(vs.upper_bound()) - dom.position(vs.lower_bound()));
        }
        case DirectiveKey::Type::Min: {
            return factor * vs.lower_bound();
        }
        case DirectiveKey::Type::Max: {
            return factor * vs.upper_bound();
        }
    }
    return factor;
}

} // namespace

auto Directive::decision(VarState const &vs) const -> std::pair<val_t, bool> {
    assert(!vs.is_assigned());
    auto const &dom = vs.domain();
    auto lower = vs.lower_bound();
    auto upper = vs.upper_bound();
    auto previous = [&dom](val_t val) -> val_t { return dom.value(dom.position(val) - 1); };
    auto middle = [&]() -> val_t { return dom.value(midpoint(dom.position(lower), dom.position(upper))); };
    switch (target) {
        case DirectiveTarget::None:
        case DirectiveTarget::LowerHalf: {
            break;
        }
        case DirectiveTarget::Min: {
            return {lower, true};
        }
        case DirectiveTarget::Max: {
            return {previous(upper), false};
        }
        case DirectiveTarget::UpperHalf: {
            return {middle(), false};
        }
        case DirectiveTarget::Value: {
            // Note: The variable is first made greater than or equal to the
            // closest value and then less than or equal to it.
            if (value <= lower) {
                return {lower, true};
            }
            if (value >= upper) {
                return {previous(upper), false};
            }
            auto closest = dom.floor(value);
            if (auto next = dom.next(value); next - value < value - closest) {
                closest = next;
            }
            return closest == lower ? std::pair{lower, true} : std::pair{previous(closest), false};
        }
    }
    return {middle(), true};
}

void Directives::add(Directive directive) {
    if (directive.keys.empty() && directive.target == DirectiveTarget::None) {
        return;
    }
    if (!directive.keys.empty()) {
        auto [it, inserted] = keys_.try_emplace(directive.level, directive.keys);
        if (!inserted && !std::ranges::equal(it->second, directive.keys, comparable)) {
            std::ostringstream oss;
            oss << "Invalid Syntax: the keys for variable " << directive.name
                << " do not match the ones of other heuristic directives on level " << directive.level;
            throw std::runtime_error(oss.str());
        }
    }
    elements_.emplace_back(std::move(directive));
}

void Directives::prepare(std::function<std::optional<var_t>(Clingo::Symbol const &)> const &get_index,
                         Clingo::Assignment const &assignment) {
    assert(assignment.decision_level() == 0);
    std::erase_if(elements_, [&assignment](auto const &directive) -> bool {
        return std::ranges::any_of(directive.condition,
                                   [&assignment](lit_t lit) -> bool { return assignment.is_false(lit); });
    });
    for (auto &directive : elements_) {
        directive.var = get_index(directive.name).value_or(INVALID_VAR);
        std::erase_if(directive.condition, [&assignment](lit_t lit) -> bool { return assignment.is_true(lit); });
    }
    std::ranges::stable_sort(elements_, [](auto const &a, auto const &b) -> bool {
        return std::tuple{a.keys.empty(), b.level, a.name, a.target, a.value} <
               std::tuple{b.keys.empty(), a.level, b.name, b.target, b.value};
    });
}

void DirectiveState::init(std::span<Directive const> directives, Clingo::Assignment const &assignment) {
    *this = {};
    directives_ = directives;
    unmet_.resize(directives.size());
    for (index_t index = 0; index != directives.size(); ++index) {
        auto const &directive = directives[index];
        if (is_valid_var(directive.var)) {
            if (directive.var >= occurrences_.size()) {
                occurrences_.resize(directive.var + 1);
            }
            occurrences_[directive.var].emplace_back(index);
        } else {
            // the directive can never become active
            ++unmet_[index];
        }
        for (auto lit : directive.condition) {
            auto &condition = conditions_[lit];
            condition.holds = assignment.is_true(lit);
            condition.indices.emplace_back(index);
            unmet_[index] += condition.holds ? 0 : 1;
        }
        if (!directive.keys.empty()) {
            ++num_leaves_;
            num_values_ = std::max(num_values_, directive.keys.size() + 1);
        }
    }
    tree_.resize(2 * num_leaves_, NONE);
    values_.resize(num_leaves_ * num_values_);
    marked_.resize(num_leaves_);
    for (index_t index = 0; index != num_leaves_; ++index) {
        mark_(index);
    }
}

void DirectiveState::propagate_(lit_t lit, level_t level) {
    if (auto it = conditions_.find(lit); it != conditions_.end() && !it->second.holds) {
        auto &condition = it->second;
        condition.holds = true;
        for (auto index : condition.indices) {
            --unmet_[index];
            mark_(index);
        }
        if (level > 0) {
            trail_.emplace_back(level, &condition);
        }
    }
}

void DirectiveState::undo_(Condition &condition) {
    condition.holds = false;
    for (auto index : condition.indices) {
        ++unmet_[index];
        mark_(index);
    }
}

void DirectiveState::update_leaf_(index_t index, std::span<VarState const> vars) {
    auto const &directive = directives_[index];
    auto active = unmet_[index] == 0 && !vars[directive.var].is_assigned();
    tree_[num_leaves_ + index] = active ? index : NONE;
    if (active) {
        auto const &vs = vars[directive.var];
        auto values = values_at_(index);
        values.front() = -static_cast<sum_t>(directive.level);
        std::ranges::transform(directive.keys, values.begin() + 1,
                               [&vs](auto const &key) -> sum_t { return evaluate(key, vs); });
    }
}

auto DirectiveState::better_(index_t a, index_t b) const -> index_t {
    if (a == NONE || b == NONE) {
        return a == NONE ? b : a;
    }
    // Note: The directives are sorted. Hence, their indices can be used to
    // break ties.
    auto order = std::ranges::mismatch(values_at_(a), values_at_(b));
    if (order.in1 == values_at_(a).end()) {
        return std::min(a, b);
    }
    return *order.in1 < *order.in2 ? a : b;
}

auto DirectiveState::select_(std::span<VarState const> vars) -> Directive const * {
    for (auto index : changed_) {
        update_leaf_(index, vars);
        marked_[index] = false;
    }
    // Note: If many leaves changed, it is cheaper to update all nodes once.
    if (changed_.size() * std::bit_width(num_leaves_) >= num_leaves_) {
        for (auto node = num_leaves_ - 1; node > 0; --node) {
            update_node_(node);
        }
    } else {
        for (auto index : changed_) {
            for (auto node = (num_leaves_ + index) / 2; node > 0; node /= 2) {
                update_node_(node);
            }
        }
    }
    changed_.clear();
    auto best = tree_[1];
    return best != NONE ? &directives_[best] : nullptr;
}

void DirectiveState::check(std::span<VarState const> vars, Clingo::Assignment const &assignment) {
    auto require = [](bool condition) -> void {
        if (!condition) {
            throw std::logic_error("invalid directive state");
        }
    };
    for (auto const &[lit, condition] : conditions_) {
        require(!condition.holds || assignment.is_true(lit));
    }
    if (num_leaves_ > 0) {
        // compare the tree with one that is not computed incrementally
        require(changed_.empty());
        auto tree = tree_;
        auto values = values_;
        auto best = NONE;
        for (index_t index = 0; index != num_leaves_; ++index) {
            auto const &condition = directives_[index].condition;
            auto unmet = std::ranges::count_if(
                condition, [this](lit_t lit) -> bool { return !conditions_.find(lit)->second.holds; });
            require(!is_valid_var(directives_[index].var) || unmet_[index] == unmet);
            update_leaf_(index, vars);
            best = better_(best, tree_[num_leaves_ + index]);
        }
        require(tree == tree_ && values == values_ && best == tree_[1]);
    }
}

auto DirectiveState::find(var_t var) const -> Directive const * {
    if (var < occurrences_.size()) {
        for (auto index : occurrences_[var]) {
            if (index >= num_leaves_ && unmet_[index] == 0) {
                return &directives_[index];
            }
        }
    }
    return nullptr;
}

} // namespace Clingcon
