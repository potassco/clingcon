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

#include "clingcon/cycles.hh"
#include "clingcon/constraints.hh"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cstdlib>
#include <limits>
#include <map>
#include <numeric>

namespace Clingcon {

namespace {

//! A linear constraint with arbitrary coefficients.
class LinearSum {
  public:
    explicit LinearSum(SumConstraint const &constraint) : rhs_{constraint.rhs()} {
        for (auto [co, var] : constraint) {
            elements_.emplace(var, co);
        }
    }

    //! Add a multiple of the constraint such that the given variable cancels.
    //!
    //! Returns false if this is not possible with positive factors or numbers
    //! get too large.
    [[nodiscard]] auto eliminate(var_t var, SumConstraint const &constraint) -> bool {
        auto it = elements_.find(var);
        auto const *jt = std::ranges::find(constraint, var, &co_var_t::second);
        assert(jt != constraint.end());
        if (it == elements_.end() || (it->second > 0) == (jt->first > 0)) {
            return false;
        }
        auto divisor = std::gcd<sum_t, sum_t>(it->second, jt->first);
        auto factor = std::abs(jt->first) / divisor;
        auto factor_constraint = std::abs(it->second) / divisor;

        // Note: All numbers fit into 32 bits. Hence, there are no overflows.
        rhs_ = factor * rhs_ + factor_constraint * constraint.rhs();
        for (auto &element : elements_) {
            element.second *= factor;
        }
        for (auto [co, var] : constraint) {
            elements_[var] += factor_constraint * co;
        }
        return normalize_();
    }

    //! Get the elements and right hand side.
    void get(CoVarVec &elements, val_t &rhs) const {
        elements.reserve(elements_.size());
        for (auto [var, co] : elements_) {
            elements.emplace_back(static_cast<val_t>(co), var);
        }
        rhs = static_cast<val_t>(rhs_);
    }

  private:
    //! Remove zeros, divide by the greatest common divisor, and check if the
    //! sum can be evaluated without overflows.
    [[nodiscard]] auto normalize_() -> bool {
        std::erase_if(elements_, [](auto const &element) -> bool { return element.second == 0; });
        sum_t divisor = 0;
        for (auto const &element : elements_) {
            divisor = std::gcd(divisor, element.second);
        }
        if (divisor > 1) {
            for (auto &element : elements_) {
                element.second /= divisor;
            }
            rhs_ = floordiv(rhs_, divisor);
        }
        constexpr sum_t limit = std::numeric_limits<val_t>::max();
        auto total = std::abs(rhs_);
        for (auto const &element : elements_) {
            // Note: This check avoids that the total overflows.
            if (total > limit || std::abs(element.second) > limit) {
                return false;
            }
            total += std::abs(element.second);
        }
        return total <= limit;
    }

    std::map<var_t, sum_t> elements_;
    sum_t rhs_;
};

} // namespace

auto CycleDetector::record(var_t var, bool upper, SumConstraint const &constraint, uint32_t level, uint32_t limit)
    -> bool {
    assert(limit > 0);
    auto &origins = origins_(upper);
    if (var >= origins.size()) {
        origins.resize(var + 1);
    }
    auto &origin = origins[var];
    origin.constraint = &constraint;
    if (origin.level != level) {
        origin.level = level;
        origin.count = 0;
    }
    ++origin.count;
    effort_ += constraint.size();
    return origin.count % limit == 0 && std::has_single_bit(origin.count / limit);
}

auto CycleDetector::find(Clingo::Assignment const &assignment, var_t var, bool upper) -> std::optional<Cycle> {
    if (!follow_(assignment, {var, upper})) {
        return std::nullopt;
    }
    auto cycle = Cycle{};
    for (auto node : path_) {
        auto const *constraint = origin_(node)->constraint;
        if (std::ranges::find(cycle.constraints, constraint) == cycle.constraints.end()) {
            cycle.constraints.emplace_back(constraint);
        }
    }
    // Note: Each constraint tightens a bound using the bound of the next one on
    // the path. Hence, the variables of all but the first bound are eliminated.
    auto sum = LinearSum{*origin_(path_.front())->constraint};
    for (auto it = path_.begin() + 1; it != path_.end(); ++it) {
        if (!sum.eliminate(it->var, *origin_(*it)->constraint)) {
            return std::nullopt;
        }
    }
    sum.get(cycle.elements, cycle.rhs);
    return cycle;
}

auto CycleDetector::origin_(Node node) -> Origin * {
    auto &origins = origins_(node.upper);
    return node.var < origins.size() && origins[node.var].constraint != nullptr ? &origins[node.var] : nullptr;
}

auto CycleDetector::next_(Node &node) -> Origin * {
    Origin *res = nullptr;
    auto current = node.var;
    for (auto [co, var] : *origin_(node)->constraint) {
        if (var != current) {
            auto other = Node{var, co < 0};
            if (auto *origin = origin_(other); origin != nullptr && (res == nullptr || origin->count > res->count)) {
                res = origin;
                node = other;
            }
        }
    }
    return res;
}

auto CycleDetector::follow_(Clingo::Assignment const &assignment, Node node) -> bool {
    path_.clear();
    uint32_t start = 0;
    for (auto *origin = origin_(node); origin != nullptr && assignment.is_true(origin->constraint->literal());
         origin = next_(node)) {
        if (origin->position > 0) {
            start = origin->position;
            break;
        }
        if (effort_ < origin->constraint->size()) {
            effort_ = 0;
            break;
        }
        effort_ -= origin->constraint->size();
        path_.emplace_back(node);
        origin->position = static_cast<uint32_t>(path_.size());
    }
    for (auto visited : path_) {
        origin_(visited)->position = 0;
    }
    if (start > 0) {
        path_.erase(path_.begin(), path_.begin() + (start - 1));
    }
    return start > 0;
}

} // namespace Clingcon
