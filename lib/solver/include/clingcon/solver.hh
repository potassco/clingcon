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

#ifndef CLINGCON_SOLVER_H
#define CLINGCON_SOLVER_H

#include <clingcon/clause_creator.hh>
#include <clingcon/config.hh>
#include <clingcon/cycles.hh>
#include <clingcon/directives.hh>
#include <clingcon/domain.hh>
#include <clingcon/interval_set.hh>
#include <clingcon/objective.hh>
#include <clingcon/statistics.hh>
#include <clingcon/types.hh>

#include <array>
#include <bit>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <span>
#include <unordered_map>
#include <utility>
#include <variant>

//! @file clingcon/solver.hh
//! This module implements a CSP solver for thread-specific propagation and
//! defines interfaces for constraints.
//!
//! @author Roland Kaminski

namespace Clingcon {

struct Destroy {
    template <class T> void operator()(T *x) const;
};

class Solver;
class AbstractConstraint;
class AbstractConstraintState;
using UniqueConstraint = std::unique_ptr<AbstractConstraint, Destroy>;
using ConstraintVec = std::vector<UniqueConstraint>;

//! Constraints and variables added while translating constraints.
struct Additions {
    ConstraintVec &constraints;       //!< the vector to append constraints to
    std::map<CoVarVec, var_t> sums{}; //!< variables that are equal to partial sums
};
using UniqueConstraintState = std::unique_ptr<AbstractConstraintState, Destroy>;

constexpr val_t MOGRIFY_FACTOR = 10;

//! Base class of all constraints.
class AbstractConstraint {
  public:
    AbstractConstraint() = default;
    AbstractConstraint(AbstractConstraint &&) = delete;
    virtual ~AbstractConstraint() = default;

    virtual void destroy() { delete this; }

    //! Create thread specific state for the constraint.
    [[nodiscard]] virtual auto create_state() -> UniqueConstraintState = 0;

    //! Get the literal associated with the constraint.
    [[nodiscard]] virtual auto literal() const -> lit_t = 0;
};

//! The result of translating a constraint.
enum class Translation : uint8_t {
    conflict, //!< the problem became unsatisfiable
    keep,     //!< the constraint still has to be propagated
    remove,   //!< the constraint is no longer needed
};

//! Abstract class to capture the state of constraints.
class AbstractConstraintState {
  public:
    AbstractConstraintState() = default;
    AbstractConstraintState(AbstractConstraintState &&) = delete;
    auto operator=(AbstractConstraintState const &) -> AbstractConstraintState & = delete;
    auto operator=(AbstractConstraintState &&) -> AbstractConstraintState & = delete;
    virtual ~AbstractConstraintState() = default;

    virtual void destroy() { delete this; }

    //! Get the associated constraint.
    virtual auto constraint() -> AbstractConstraint & = 0;

    //! @name Initialization Functions
    //! @{

    //! Attach the constraint to a solver.
    virtual void attach(Solver &solver) = 0;
    //! Translate a constraint to simpler constraints.
    //!
    //! By default, constraints are not translated.
    [[nodiscard]] virtual auto translate([[maybe_unused]] Config const &config, [[maybe_unused]] Solver &solver,
                                         [[maybe_unused]] InitClauseCreator &cc, [[maybe_unused]] Additions &added)
        -> Translation {
        return Translation::keep;
    }
    //! Copy the constraint state (for another solver)
    [[nodiscard]] virtual auto copy() const -> UniqueConstraintState = 0;

    //! @}

    //! @name Functions for Constraint Propagation
    //! @{

    //! Inform the constraint that a bound of a variable changed.
    //!
    //! Value i is the value passed when registering the watch and lower
    //! indicates whether the lower or upper bound of the watched variable
    //! changed. The function returns whether the constraint has to be
    //! propagated, which is the default.
    [[nodiscard]] virtual auto update([[maybe_unused]] Solver &solver, [[maybe_unused]] val_t i,
                                      [[maybe_unused]] bool lower) -> bool {
        return true;
    }
    //! Inform the constraint that a level has been backtracked.
    //!
    //! The function is called for each undo watch added on the level with the
    //! value passed when registering the watch. By default, there is no state
    //! to restore.
    virtual void undo([[maybe_unused]] val_t i) {}
    //! Propagates the constraint.
    [[nodiscard]] virtual auto propagate(Solver &solver, AbstractClauseCreator &cc) -> bool = 0;
    //! Check if the constraint is satisfied by the values of the variables.
    //!
    //! This function must only be called if all variables are assigned.
    [[nodiscard]] virtual auto check_solution(Solver const &solver) const -> bool = 0;

    //! @}

    //! @name Functions to Manage Todo Sets
    //! @{

    //! Get the number of elements to consider when propagating the constraint.
    //!
    //! Constraints with fewer elements are propagated earlier. By default,
    //! constraints are propagated last.
    [[nodiscard]] virtual auto propagation_size() const -> size_t { return std::numeric_limits<size_t>::max(); }

    //! Mark the constraint state as todo item and return the previous mark.
    auto mark_todo(bool todo) -> bool { return std::exchange(todo_, todo); }
    //! Returns true if the constraint is marked as todo item.
    [[nodiscard]] auto marked_todo() const -> bool { return todo_; }

    //! @}

    //! @name Functions to Manage Sets of Inactive Constraint States
    //! @{

    //! Returns true if the constraint is marked inactive.
    [[nodiscard]] auto marked_inactive() const -> bool { return inactive_level_ > 0; }
    //! Returns true if the constraint is removable.
    [[nodiscard]] virtual auto removable() const -> bool { return true; }
    //! Mark a constraint inactive on the given level.
    void mark_inactive(level_t level) {
        assert(!marked_inactive());
        inactive_level_ = level + 1;
    }
    //! Mark a constraint active.
    void mark_active() { inactive_level_ = 0; }
    //! A constraint is removable if it has been marked inactive on a lower
    //! level.
    [[nodiscard]] auto removable(level_t level) const -> bool { return marked_inactive() && inactive_level_ <= level; }

    //! @}

  protected:
    //! Constraint states can only be copied using function copy.
    AbstractConstraintState(AbstractConstraintState const &) = default;

  private:
    level_t inactive_level_{0}; //!< level on which the constraint became inactive plus one or zero
    bool todo_{false};          //!< whether the constraint is marked as todo item
};

template <class T> void Destroy::operator()(T *x) const {
    x->destroy();
}

//! Queue of constraint states to propagate.
//!
//! Short constraints are cheap to propagate and result in short clauses.
//! Hence, they come first. The size is only considered roughly, though, by
//! rounding it up to a power of two. States with a similar size are propagated
//! in the order they have been added. Sorting by the exact size turned out to
//! be bad for problems with sums of similar lengths, like knapsack problems.
//!
//! The queue does not add marks to constraint states.
class TodoQueue {
  public:
    //! Check if there are no states in the queue.
    [[nodiscard]] auto empty() const -> bool { return used_ == 0; }
    //! Append a state.
    void push(AbstractConstraintState &cs) {
        auto idx = index_(cs.propagation_size());
        buckets_[idx].states.emplace_back(&cs);
        used_ |= uint64_t{1} << idx;
    }
    //! Get the state to propagate next.
    [[nodiscard]] auto front() const -> AbstractConstraintState & {
        assert(!empty());
        auto const &[states, offset] = buckets_[std::countr_zero(used_)];
        return *states[offset];
    }
    //! Remove the state to propagate next.
    void pop() {
        assert(!empty());
        auto idx = std::countr_zero(used_);
        if (auto &[states, offset] = buckets_[idx]; ++offset == states.size()) {
            reset_(idx);
        }
    }
    //! Remove all states and their marks.
    void clear() {
        while (!empty()) {
            front().mark_todo(false);
            pop();
        }
    }
    //! Remove all states satisfying the predicate.
    template <class P> void erase_if(P pred) {
        for (auto *cs : std::exchange(*this, {}).states()) {
            if (!pred(*cs)) {
                push(*cs);
            }
        }
    }
    //! Get all states in the order they are propagated.
    [[nodiscard]] auto states() const -> std::vector<AbstractConstraintState *> {
        std::vector<AbstractConstraintState *> res;
        for (auto const &[states, offset] : buckets_) {
            res.insert(res.end(), states.begin() + static_cast<ptrdiff_t>(offset), states.end());
        }
        return res;
    }

  private:
    //! States with a similar size.
    struct Bucket {
        std::vector<AbstractConstraintState *> states; //!< the states including already removed ones
        size_t offset{0};                              //!< the offset of the first state
    };
    static constexpr size_t NUM_BUCKETS = 64;

    //! Get the index of the bucket for states with the given size.
    static auto index_(size_t size) -> size_t {
        return std::min<size_t>(size > 2 ? std::bit_width(size - 1) : 0, NUM_BUCKETS - 1);
    }
    //! Make the bucket with the given index empty.
    void reset_(size_t idx) {
        buckets_[idx].states.clear();
        buckets_[idx].offset = 0;
        used_ &= ~(uint64_t{1} << idx);
    }

    std::array<Bucket, NUM_BUCKETS> buckets_; //!< states grouped by size
    uint64_t used_{0};                        //!< bitset of non-empty buckets
};

//! A lower or upper bound of a variable together with its values on lower
//! levels.
class Bound {
  public:
    explicit Bound(val_t value) : value_{value} {}

    //! Get the current value.
    [[nodiscard]] auto value() const -> val_t { return value_; }
    //! Get the value on the top level.
    [[nodiscard]] auto top() const -> val_t { return stack_.empty() ? value_ : stack_.front().second; }
    //! Set a new value.
    void update(val_t value) { value_ = value; }
    //! Mark that constraints have to be informed about the bound and return the
    //! previous mark.
    auto mark_changed(bool changed) -> bool { return std::exchange(changed_, changed); }
    //! Store the value to restore it when backtracking from the given level.
    //!
    //! Returns false if there already is a value for the level.
    auto push(level_t level) -> bool {
        if (!stack_.empty() && stack_.back().first == level) {
            return false;
        }
        stack_.emplace_back(level, value_);
        return true;
    }
    //! Restore the last stored value.
    void pop() {
        assert(!stack_.empty());
        value_ = stack_.back().second;
        stack_.pop_back();
    }

  private:
    val_t value_;                                  //!< the current value
    bool changed_{false};                          //!< whether constraints have to be informed
    std::vector<std::pair<level_t, val_t>> stack_; //!< values to restore for each level
};

// NOLINTBEGIN(performance-unnecessary-value-param)

//! The preferred values of a variable.
enum class Preference : uint8_t { None, Small, Large };

//! Class to facilitate handling order literals associated with an integer
//! variable.
//!
//! The class maintains a stack of lower and upper bounds, which initially
//! contain the smallest and largest allowed integer.
//!
//! The domain of the variable can have gaps. The bounds are always values in
//! the domain. Order literals for values in a gap are the same as the one for
//! the preceding value in the domain. All functions accept values in gaps but
//! the values obtained when traversing literals are always in the domain.
class VarState {
    using OrderMap = std::map<val_t, lit_t>;                     //!< Map to store order literals.
    using OrderVec = std::vector<lit_t>;                         //!< Vector to store order literals.
    using ReverseIteratorMap = OrderMap::const_reverse_iterator; //!< Reverse iterator over order literals in map.
    using IteratorVec = OrderVec::const_iterator;                //!< Iterator over order literals in vector.
    using ReverseIteratorVec = OrderVec::const_reverse_iterator; //!< Reverse iterator over order literals in vector.

    //! Call a function traversing the given range of the vector.
    //!
    //! The function receives the range and functions to get the literal and value
    //! of an iterator and to increment it.
    template <typename F, typename It> auto call_vec_(F &&f, It ib, It ie) const {
        for (; ib != ie && *ib == 0; ++ib) {
        };
        return std::invoke(
            std::forward<F>(f), ib, ie, [](auto it) -> auto { return *it; },
            [&](auto it) -> auto { return get_val_(it); },
            [ie](auto &it) -> auto {
                for (++it; it != ie && *it == 0; ++it) {
                };
            });
    }

    //! Call a function traversing the given range of the map.
    template <typename F, typename It> auto call_map_(F &&f, It ib, It ie) const {
        return std::invoke(
            std::forward<F>(f), ib, ie, [](auto it) -> auto { return it->second; },
            [](auto it) -> auto { return it->first; }, [](auto &it) -> auto { ++it; });
    }

  public:
    using OrderLiteral = std::pair<lit_t, val_t>;
    using OrderLiteralOpt = std::optional<OrderLiteral>;

    //! Create an initial state for the given variable.
    //!
    //! Initially, the state has the given bounds and is associated with no
    //! literals.
    VarState(var_t var, val_t lower_bound, val_t upper_bound) : var_{var}, lower_{lower_bound}, upper_{upper_bound} {}

    //! @name Functions for Bounds
    //! @{

    //! Get current lower bound.
    [[nodiscard]] auto lower_bound() const -> val_t { return lower_.value(); }
    //! Get current upper bound.
    [[nodiscard]] auto upper_bound() const -> val_t { return upper_.value(); }
    //! Get the smallest possible value the variable can take.
    [[nodiscard]] auto min_bound() const -> val_t { return lower_.top(); }
    //! Get the largest possible value the variable can take.
    [[nodiscard]] auto max_bound() const -> val_t { return upper_.top(); }
    //! Access the lower bound to change it.
    [[nodiscard]] auto lower() -> Bound & { return lower_; }
    //! Access the upper bound to change it.
    [[nodiscard]] auto upper() -> Bound & { return upper_; }

    //! @}

    //! @name Functions for Values and Literals
    //! @{

    //! Get the variable index of the state.
    [[nodiscard]] auto var() const -> var_t { return var_; }

    //! Determine if the variable is assigned, i.e., the current lower bound
    //! equals the current upper bound.
    [[nodiscard]] auto is_assigned() const -> bool { return lower_bound() == upper_bound(); }

    //! Get the number of values the variable can take minus one.
    [[nodiscard]] auto size() const -> val_t { return domain_.position(max_bound()) - domain_.position(min_bound()); }

    //! Get the domain of the variable.
    [[nodiscard]] auto domain() const -> Domain const & { return domain_; }
    //! Get the values between the current bounds.
    [[nodiscard]] auto values() const -> IntervalSet<val_t> { return domain_.intervals(lower_bound(), upper_bound()); }
    //! Set the domain of the variable.
    //!
    //! This is only possible as long as there are no order literals. The bounds
    //! must be values in the domain.
    void set_domain(Domain domain) {
        assert(!has_literals());
        domain_ = std::move(domain);
        lits_ = OrderMap{};
        assert(domain_.floor(lower_bound()) == lower_bound() && domain_.floor(upper_bound()) == upper_bound());
    }

    //! Get a reference to an existing or newly created literal.
    [[nodiscard]] auto get_or_add_literal(val_t value) -> lit_t & {
        if (auto *map = map_(); map != nullptr && !mogrify_(*map)) {
            return map->emplace(domain_.floor(value), 0).first->second;
        }
        return vec_()[index_(value)];
    }

    //! Get the preferred values of the variable.
    [[nodiscard]] auto preference() const -> Preference { return preference_; }
    //! Set the preferred values of the variable.
    //!
    //! This just affects the signs of order literals introduced from now on.
    void set_preference(Preference preference) { preference_ = preference; }

    //! Determine if the given value is associated with an order literal.
    [[nodiscard]] auto has_literal(val_t value) const -> bool {
        if (auto const *map = map_(); map != nullptr) {
            return map->contains(domain_.floor(value));
        }
        return vec_()[index_(value)] != 0;
    }
    //! Get the literal associated with the value.
    [[nodiscard]] auto get_literal(val_t value) const -> std::optional<lit_t> {
        if (auto const *map = map_(); map != nullptr) {
            if (auto it = map->find(domain_.floor(value)); it != map->end()) {
                return it->second;
            }
        } else if (auto lit = vec_()[index_(value)]; lit != 0) {
            return lit;
        }
        return std::nullopt;
    }

    //! Set the literal of the given value.
    void set_literal(val_t value, lit_t lit) { get_or_add_literal(value) = lit; }
    //! Unset the literal of the given value.
    void unset_literal(val_t value) {
        if (auto *map = map_(); map != nullptr) {
            map->erase(domain_.floor(value));
        } else {
            vec_()[index_(value)] = 0;
        }
    }

    //! @}

    //! @name Functions for Traversing Order Literals
    //! @{

    //! Traverse all literals.
    template <typename F> [[nodiscard]] auto with(F &&f) const {
        if (auto const *map = map_(); map != nullptr) {
            return call_map_(std::forward<F>(f), map->begin(), map->end());
        }
        return call_vec_(std::forward<F>(f), vec_().begin(), vec_().end());
    }

    //! Traverse literals preceding value.
    template <typename F> [[nodiscard]] auto with_lt(val_t value, F &&f) const {
        if (auto const *map = map_(); map != nullptr) {
            return call_map_(std::forward<F>(f), ReverseIteratorMap{map->lower_bound(domain_.floor(value))},
                             map->rend());
        }
        return call_vec_(std::forward<F>(f), ReverseIteratorVec{vec_at_(index_(value))}, vec_().rend());
    }
    //! Traverse literals preceding and including value.
    template <typename F> [[nodiscard]] auto with_le(val_t value, F &&f) const {
        if (auto const *map = map_(); map != nullptr) {
            return call_map_(std::forward<F>(f), ReverseIteratorMap{map->upper_bound(value)}, map->rend());
        }
        return call_vec_(std::forward<F>(f), ReverseIteratorVec{vec_at_(index_(value) + 1)}, vec_().rend());
    }
    //! Traverse literals succeeding value.
    template <typename F> [[nodiscard]] auto with_gt(val_t value, F &&f) const {
        if (auto const *map = map_(); map != nullptr) {
            return call_map_(std::forward<F>(f), map->upper_bound(value), map->end());
        }
        return call_vec_(std::forward<F>(f), vec_at_(index_(value) + 1), vec_().end());
    }
    //! Traverse literals succeeding and including value.
    template <typename F> [[nodiscard]] auto with_ge(val_t value, F &&f) const {
        if (auto const *map = map_(); map != nullptr) {
            return call_map_(std::forward<F>(f), map->lower_bound(domain_.floor(value)), map->end());
        }
        return call_vec_(std::forward<F>(f), vec_at_(index_(value)), vec_().end());
    }

    //! Determine if there are any order literals.
    [[nodiscard]] auto has_literals() const -> bool {
        return with([](auto ib, auto ie, auto, auto, auto) -> bool { return ib != ie; });
    }

    //! Get preceding literal.
    [[nodiscard]] auto lit_lt(val_t value) const -> lit_t { return with_lt(value, first_lit_); }
    //! Get succeeding literal.
    [[nodiscard]] auto lit_gt(val_t value) const -> lit_t { return with_gt(value, first_lit_); }
    //! Get succeeding or equal literal.
    [[nodiscard]] auto lit_ge(val_t value) const -> lit_t { return with_ge(value, first_lit_); }

    //! Get preceding or equal order literal.
    [[nodiscard]] auto order_lit_le(val_t value) const -> OrderLiteralOpt { return with_le(value, first_order_lit_); }
    //! Get succeeding or equal order literal.
    [[nodiscard]] auto order_lit_ge(val_t value) const -> OrderLiteralOpt { return with_ge(value, first_order_lit_); }

    //! Common access pattern involving lit_lt.
    [[nodiscard]] auto lit_prev(val_t value) const -> lit_t {
        auto lit = lit_lt(value);
        return lit != 0 ? lit : -TRUE_LIT;
    }

    //! Common access pattern involving lit_gt.
    [[nodiscard]] auto lit_succ(val_t value) const -> lit_t {
        auto lit = lit_gt(value);
        return lit != 0 ? lit : TRUE_LIT;
    }

    //! @}

  private:
    //! Get the first literal of a traversal or 0 if there is none.
    static constexpr auto first_lit_ = [](auto ib, auto ie, auto get_lit, [[maybe_unused]] auto get_val,
                                          [[maybe_unused]] auto inc) -> lit_t { return ib != ie ? get_lit(ib) : 0; };
    //! Get the first literal of a traversal together with its value.
    static constexpr auto first_order_lit_ = [](auto ib, auto ie, auto get_lit, auto get_val,
                                                [[maybe_unused]] auto inc) -> OrderLiteralOpt {
        return ib != ie ? OrderLiteralOpt{{get_lit(ib), get_val(ib)}} : std::nullopt;
    };

    //! Get the map with the literals or a null pointer if a vector is used.
    [[nodiscard]] auto map_() -> OrderMap * { return std::get_if<OrderMap>(&lits_); }
    [[nodiscard]] auto map_() const -> OrderMap const * { return std::get_if<OrderMap>(&lits_); }
    //! Get the vector with the literals assuming that no map is used.
    [[nodiscard]] auto vec_() -> OrderVec & {
        assert(map_() == nullptr);
        return *std::get_if<OrderVec>(&lits_);
    }
    [[nodiscard]] auto vec_() const -> OrderVec const & {
        assert(map_() == nullptr);
        return *std::get_if<OrderVec>(&lits_);
    }

    //! Get the index of the literal for the given value in the vector.
    [[nodiscard]] auto index_(val_t value) const -> val_t { return domain_.position(value) - offset_; }
    //! Get an iterator to the literal with the given index.
    //!
    //! Indices outside of the vector are mapped to its beginning and end.
    [[nodiscard]] auto vec_at_(val_t index) const -> IteratorVec {
        return vec_().begin() + std::clamp<val_t>(index, 0, static_cast<val_t>(vec_().size()));
    }

    //! Replace the map by a vector if it contains sufficiently many literals.
    //!
    //! The map must not be used anymore if the function returns true.
    [[nodiscard]] auto mogrify_(OrderMap const &map) -> bool {
        // Note: The second part of the condition is necessary because the
        // solver might clean up literals at a later point. It is only
        // guaranteed that it will not introduce literals for values out of
        // bounds.
        if (static_cast<val_t>(map.size()) > size() / MOGRIFY_FACTOR && min_bound() <= map.begin()->first &&
            map.rbegin()->first < max_bound()) {
            offset_ = domain_.position(min_bound());
            OrderVec vec(size());
            for (auto [val, lit] : map) {
                vec[index_(val)] = lit;
            }
            lits_ = std::move(vec);
            return true;
        }
        return false;
    }

    [[nodiscard]] auto get_val_(IteratorVec it) const -> val_t {
        return domain_.value(static_cast<val_t>(it - vec_().begin() + offset_));
    }

    [[nodiscard]] val_t get_val_(ReverseIteratorVec it) const { // NOLINT
        return domain_.value(static_cast<val_t>(vec_().rend() - it + offset_) - 1);
    }

    var_t var_;                               //!< variable associated with the state
    val_t offset_{0};                         //!< position of the first literal in the vector
    Domain domain_;                           //!< the values the variable can take
    Bound lower_;                             //!< lower bound of the variable
    Bound upper_;                             //!< upper bound of the variable
    std::variant<OrderMap, OrderVec> lits_;   //!< map from values to literals
    Preference preference_{Preference::None}; //!< preferred values of the variable
};

// NOLINTEND(performance-unnecessary-value-param)

class Solver {
    class Level;
    class LitmapEntry;

    //! Changes to either the lower or upper bounds of variables.
    struct BoundChanges {
        //! Get the bound of a variable the changes refer to.
        [[nodiscard]] auto bound(VarState &vs) const -> Bound & { return upper ? vs.upper() : vs.lower(); }

        bool upper;                 //!< whether these are changes to upper bounds
        std::vector<var_t> changed; //!< variables that changed since the last check call
        std::vector<var_t> undo;    //!< variables whose bound has to be restored when backtracking
    };

  public:
    Solver(SolverConfig const &config, SolverStatistics &stats);

    Solver() = delete;
    Solver(Solver const &x) = delete;
    Solver(Solver &&x) noexcept;
    auto operator=(Solver const &x) -> Solver & = delete;
    auto operator=(Solver &&x) -> Solver & = delete;
    ~Solver();

    //! Get the solver's configuration.
    [[nodiscard]] auto config() const -> SolverConfig const & { return config_; }
    //! Get the solver's statistics.
    [[nodiscard]] auto statistics() -> SolverStatistics & { return stats_; }

    //! Get temporary reason valid until the next call to this function.
    [[nodiscard]] auto temp_reason() -> std::vector<lit_t> & {
        temp_reason_.clear();
        return temp_reason_;
    }

    //! An element of a sum whose lower bound can be part of a reason.
    struct ReasonTerm {
        val_t co;       //!< coefficient of the variable
        var_t var;      //!< variable with a bound larger than the initial one
        sum_t cost;     //!< how much the bound contributes to the sum
        uint32_t level; //!< decision level on which the bound became true
    };

    //! Get temporary terms valid until the next call to this function.
    [[nodiscard]] auto temp_terms() -> std::vector<ReasonTerm> & {
        temp_terms_.clear();
        return temp_terms_;
    }

    //! Get the solver's statistics.
    [[nodiscard]] auto statistics() const -> SolverStatistics const & { return stats_; }

    //! Get the Clingcon::VarState object associated with the given variable.
    [[nodiscard]] auto var_state(var_t var) -> VarState & {
        assert(var < var2vs_.size());
        return var2vs_[var];
    }
    //! Get the Clingcon::VarState object associated with the given variable.
    [[nodiscard]] auto var_state(var_t var) const -> VarState const & {
        assert(var < var2vs_.size());
        return var2vs_[var];
    }

    //! Get the Clingcon::ConstraintState object associated with the given constraint.
    [[nodiscard]] auto constraint_state(AbstractConstraint &constraint) -> AbstractConstraintState & {
        return *c2cs_.find(&constraint)->second;
    }

    //! Returns the literal associated with the `vs.var/value` pair.
    //!
    //! Values smaller below the smallest lower bound are associated with the
    //! false literal and values greater or equal to the largest upper bound
    //! with the true literal.
    //!
    //! This function creates a new literal using `cc` if there is no literal
    //! for the given value.
    [[nodiscard]] auto get_literal(AbstractClauseCreator &cc, VarState &vs, val_t value) -> lit_t;

    //! This function is an extended version of Solver::get_literal that can
    //! assign a fact literal if the value did not have a literal before.
    [[nodiscard]] auto update_literal(AbstractClauseCreator &cc, VarState &vs, val_t value, TruthValue truth) -> lit_t;

    //! Get the current value of a variable.
    //!
    //! This function should be called on the solver corresponding to the thread
    //! where a model has been found.
    [[nodiscard]] auto get_value(var_t var) const -> val_t;

    //! Get the detector for cycles of sum constraints.
    [[nodiscard]] auto cycle_detector() -> CycleDetector & { return cycle_detector_; }

    //! Get the state of the minimize constraint.
    [[nodiscard]] auto objective_state() -> ObjectiveState & { return objective_state_; }

    //! Propagate the minimize constraint if its state changed or if it might not
    //! have been propagated on the given level.
    void update_minimize(AbstractConstraint &constraint, level_t level, bool changed);

    //! Watch the given variable notifying given constraint state on changes.
    //!
    //! The integer `i` is additional information passed to the constraint
    //! state upon notification.
    void add_var_watch(var_t var, val_t i, AbstractConstraintState &cs);

    //! Inform the given constraint state when the current level is backtracked.
    //!
    //! The integer `i` is additional information passed to the constraint
    //! state upon notification.
    void add_undo_watch(AbstractConstraintState &cs, val_t i = 0);

    //! Mark a constraint state as inactive.
    void mark_inactive(AbstractConstraintState &cs);

    //! @name Initialization
    //! @{

    //! This function resets a state and should be called when a new solve step is
    //! started.
    //!
    //! This function removes all order literals introduced during the last solve
    //! step from the state and resets the bound of the minimize constraint.
    void update();

    //! Integrate the lower and upper bounds from State `other`.
    //!
    //! The function might add clauses to fix literals that have to be updated.
    //! This can lead to a conflict if states have conflicting lower/upper
    //! bounds.
    //!
    //! Precondition: update should be called before this function to really
    //! integrate all bounds.
    [[nodiscard]] auto update_bounds(AbstractClauseCreator &cc, Solver &other, bool check_state) -> bool;

    //! Restrict the values of a variable to the given range on the top level.
    //!
    //! The bounds of the variable are updated by the next call to
    //! Solver::propagate_facts or Solver::simplify.
    [[nodiscard]] auto restrict_bounds(AbstractClauseCreator &cc, VarState &vs, val_t lower, val_t upper) -> bool;

    //! Restrict the values of a variable on the top level.
    //!
    //! Values in gaps are only removed from the domain of the variable if there
    //! are no order literals yet. Otherwise, they are excluded using clauses.
    [[nodiscard]] auto restrict_domain(AbstractClauseCreator &cc, VarState &vs, IntervalSet<val_t> values) -> bool;

    //! Restrict the values of a variable to the ones in the given domain and
    //! bounds.
    //!
    //! In contrast to restrict_domain(), the variable shares the given domain if
    //! possible. This should be used if there are many variables with the same
    //! domain.
    [[nodiscard]] auto share_domain(AbstractClauseCreator &cc, VarState &vs, Domain const &domain, val_t lower,
                                    val_t upper) -> bool;

    //! Integrate pending facts into the bounds of variables without propagating
    //! constraints.
    [[nodiscard]] auto propagate_facts(AbstractClauseCreator &cc) -> bool;

    //! Adds a new VarState object and returns its index;
    [[nodiscard]] auto add_variable(val_t min_int, val_t max_int) -> var_t;

    //! Integrates the given domain for variable var.
    //!
    //! Consider x in {[1,3), [4,6), [7,9)}. We can simply add the binary
    //! constraints:
    //! - right to left
    //!   - true => x < 9
    //!   - x < 7 => x < 6
    //!   - x < 4 => x < 3
    //! - left to right
    //!   - true => x >= 1
    //!   - x >= 3 => x >= 4
    //!   - x >= 6 => x >= 7
    [[nodiscard]] auto add_dom(AbstractClauseCreator &cc, lit_t lit, var_t var, IntervalSet<val_t> const &domain)
        -> bool;

    //! This function integrates singleton constraints into the state.
    //!
    //! We explicitly handle the strict case here to avoid introducing
    //! unnecessary literals.
    [[nodiscard]] auto add_simple(AbstractClauseCreator &cc, lit_t clit, val_t co, var_t var, val_t rhs, bool strict)
        -> bool;

    //! Ensure that the literal is true if and only if the variable has the given
    //! value.
    [[nodiscard]] auto add_value(AbstractClauseCreator &cc, lit_t lit, var_t var, val_t value) -> bool;

    //! Add the given constraint to the propagation queue and initialize its state.
    auto add_constraint(AbstractConstraint &constraint) -> AbstractConstraintState &;

    //! Remove a constraint.
    void remove_constraint(AbstractConstraint &constraint);

    //! Simplify the state using the fixed literals in the trail, pending facts,
    //! and the enqueued constraints in the todo list.
    //!
    //! Note that this functions assumes that newly added constraints have been
    //! enqueued before.
    [[nodiscard]] auto simplify(AbstractClauseCreator &cc, bool check_state) -> bool;

    //! Translate the given constraints.
    //!
    //! This function removes translated constraints from the vector and the
    //! state. Constraints added during the translation are appended to the
    //! vector.
    auto translate(InitClauseCreator &cc, Statistics &stats, Config const &conf, ConstraintVec &constraints) -> bool;

    //! Enable translation of minimize constraint.
    //!
    //! Note that the translation of minimize constraints cannot be disabled once enabled.
    //! Furthermore, translation only happens in the master solver.
    void enable_translate_minimize() { translate_minimize_ = true; }

    //! Return true if the minimize constraint has to be translated.
    [[nodiscard]] auto translate_minimize() const -> bool { return translate_minimize_; }

    //! Optimize internal data structures.
    //!
    //! Should be called before solving/copying states.
    void shrink_to_fit();

    //! Copy order literals and propagation state from the given `master` state
    //! to the current state.
    //!
    //! This function must be called on the top level.
    void copy_state(Solver const &master);

    //! Mark the number of static variables.
    //!
    //! This function has to be called at the end of propagator initialization
    //! when all static order variables have been introduced.
    //! The marker can then be used in update() to discard order variables introduced during propagation.
    void mark_variables(var_t var) {
        assert(max_static_var_ <= var);
        max_static_var_ = var;
    }

    //! @}

    //! @name Propagation
    //! @{

    //! Propagates constraints and order literals.
    //!
    //! Constraints that became true are added to the todo list and bounds of
    //! variables are adjusted according to the truth of order literals.
    [[nodiscard]] auto propagate(AbstractClauseCreator &cc, Clingo::SolverLiteralSpan changes) -> bool;

    //! Update the bounds of a variable after a constraint propagated the given
    //! order literal.
    //!
    //! This way, the constraints propagated next consider the bound. Otherwise,
    //! bounds are only updated by the next call to Solver::propagate. Returns
    //! false if propagation fails.
    [[nodiscard]] auto update_bound(AbstractClauseCreator &cc, lit_t lit) -> bool;

    //! This functions propagates facts that have not been integrated on the
    //! current level and propagates constraints gathered during Solver::propagate.
    [[nodiscard]] auto check(AbstractClauseCreator &cc, bool check_state) -> bool;

    //! This function selects a variable that is not fully assigned w.r.t. the
    //! current assignment and introduces an additional order literal for it.
    //!
    //! This function should only be called total assignments.
    void check_full(AbstractClauseCreator &cc, bool check_solution);

    //! This function undoes decision level specific state.
    //!
    //! This includes undoing changed bounds of variables clearing constraints
    //! that where not propagated on the current decision level.
    void undo();

    //! Set the directives to follow when making decisions.
    //!
    //! This does nothing if the solver is not configured to follow them. It has
    //! to be called on the top level before solving. The directives must be
    //! sorted and have to outlive the solver.
    void set_directives(std::span<Directive const> directives, Clingo::Assignment const &assign);

    //! Add the order literal for the next decision if it is determined by a
    //! directive.
    //!
    //! This is necessary because Solver::decide cannot add literals.
    void prepare_decision(AbstractClauseCreator &cc, bool check_state);

    //! Select the next literal to make true.
    [[nodiscard]] auto decide(Clingo::Assignment const &assign, lit_t fallback) -> lit_t;
    //! @}

  private:
    //! Update preceding and succeeding literals of order literal with the
    //! given value.
    auto update_litmap_(VarState &vs, lit_t lit, val_t value) -> std::pair<lit_t, lit_t>;

    //! See Solver::propagate.
    template <class It> [[nodiscard]] auto propagate_(AbstractClauseCreator &cc, It begin, It end) -> bool;

    //! See Solver::propagate.
    [[nodiscard]] auto propagate_(AbstractClauseCreator &cc, lit_t lit) -> bool;

    //! Update and propagate a bound of the given variable due to an order
    //! literal that became true or false.
    //!
    //! The template parameter indicates that the order literal `var<=value` is
    //! false. In this case, the lower bound changes and otherwise the upper
    //! bound. Literal `lit` is the reason for the change and `next_lit` the
    //! preceding or succeeding order literal, respectively. Further order
    //! literals are propagated until one that already has the right value is
    //! found.
    template <bool negated>
    [[nodiscard]] auto update_bound_(Level &lvl, AbstractClauseCreator &cc, var_t var, lit_t lit, val_t value,
                                     lit_t next_lit) -> bool;

    //! If the given literal is an order literal, this function updates the lower
    //! or upper bound of the corresponding variables. Furthermore, the preceding
    //! or succeeding order literals are propagated.
    [[nodiscard]] auto update_domain_(AbstractClauseCreator &cc, lit_t lit) -> bool;

    //! Add a new decision level specific state if necessary.
    //!
    //! Has to be called in Solver::propagate.
    void push_level_(level_t level);

    //! Get the state associated with the current decision level.
    //!
    //! Should only be used in propagate, undo, and check. When check is called,
    //! the current decision level can be higher than that of the Level object
    //! returned. This can only happen when backtracking from a model because the
    //! bound of a minimize constraint changed. In this case, check will just
    //! propagate the minimize constraint and return.
    [[nodiscard]] auto level_() -> Level &;

    //! Check the consistency of the data structures of the solver.
    //!
    //! This function is meant for debugging and throws a logic error if there is
    //! an inconsistency. Order literals are only checked if there are no pending
    //! facts.
    void check_state_();

    //! Enqueue the constraints affected by changed bounds.
    void enqueue_changed_();

    //! Clear the variables with changed bounds and their marks.
    void clear_changed_(BoundChanges &changes);

    //! Add clauses ensuring that the variable takes a value in the given
    //! non-empty domain if the literal is true.
    [[nodiscard]] auto add_dom_(AbstractClauseCreator &cc, lit_t lit, VarState &vs, IntervalSet<val_t> const &domain)
        -> bool;

    //! Fix the literal of a value without a literal on the top level.
    //!
    //! The resulting bound is integrated by the next call to Solver::check.
    auto add_fact_(VarState &vs, val_t value, bool truth) -> lit_t;

    //! Remove all constraint states satisfying the given predicate.
    template <class F> void remove_constraints_(F const &in_removed);

    //! Get the free order literal that is closest to the one the given directive
    //! suggests.
    //!
    //! Returns 0 if there is no such literal.
    [[nodiscard]] auto closest_free_literal_(Clingo::Assignment const &assign, Directive const &directive) const
        -> lit_t;

    //! Helper to access the litmap_ always returning a (possibly invalid) entry.
    auto litmap_at_(lit_t lit) -> LitmapEntry &;
    //! Helper to add an element to the litmap_ making sure to resize the container.
    void litmap_add_(VarState &vs, val_t val, lit_t lit);

    //! Solver configuration.
    SolverConfig config_;
    //! Solver statistics;
    SolverStatistics &stats_; // NOLINT
    //! Vector of all VarState objects.
    std::vector<VarState> var2vs_;
    //! Vector for per decision level state.
    std::vector<Level> levels_;
    //! Vector mapping solver variables to order literals.
    //!
    //! If there is an order literal for `var<=value`, then the entry at the
    //! index of its solver variable contains `var`, `value`, the sign of the
    //! literal, and the preceding and succeeding order literals of `var`.
    std::vector<LitmapEntry> litmap_;
    //! Facts that have not been integrated yet.
    //!
    //! Each tuple contains the true or false literal, a variable, and a value.
    std::vector<std::tuple<lit_t, var_t, val_t>> factmap_;
    //! A mapping from constraints to constraint states.
    std::unordered_map<AbstractConstraint *, UniqueConstraintState> c2cs_;
    //! Watches mapping variables to a constraint state and a constraint
    //! specific integer value.
    std::vector<std::vector<std::pair<val_t, AbstractConstraintState *>>> var_watches_;
    //! Changes to the lower bounds of variables.
    BoundChanges lower_changes_{.upper = false, .changed = {}, .undo = {}};
    //! Changes to the upper bounds of variables.
    BoundChanges upper_changes_{.upper = true, .changed = {}, .undo = {}};
    //! Set of constraint states to propagate.
    TodoQueue todo_;
    //! Map from literals to corresponding constraint states.
    //!
    //! Note: A lot of constraints can share the true literal. In a multimap,
    //! inserting them can take quadratic time.
    std::unordered_map<lit_t, std::vector<AbstractConstraintState *>> lit2cs_;
    //! List of constraint states that can become inactive on the next level.
    std::vector<AbstractConstraintState *> inactive_;
    //! List of variable/coefficient/constraint triples that have been removed
    //! from Solver::var_watches_.
    std::vector<std::tuple<var_t, val_t, AbstractConstraintState *>> removed_var_watches_;
    //! Constraint states to inform when backtracking together with constraint
    //! specific integer values.
    std::vector<std::pair<val_t, AbstractConstraintState *>> undo_watches_;
    //! Reason vector to avoid unnecessary allocations.
    std::vector<lit_t> temp_reason_;
    //! Term vector to avoid unnecessary allocations.
    std::vector<ReasonTerm> temp_terms_;
    //! Offset to speed up Solver::check_full.
    uint32_t split_last_{0};
    //! Offset to speed up Solver::simplify.
    uint32_t trail_offset_{0};
    //! Detector for cycles of sum constraints.
    CycleDetector cycle_detector_;
    //! State of the directives to follow.
    DirectiveState directives_;
    //! State of the minimize constraint.
    ObjectiveState objective_state_;
    //! The minimize constraint might not have been fully propagated below this
    //! level. See Solver::update_minimize.
    level_t minimize_level_{0};
    //! The number of static variables in the solver.
    var_t max_static_var_{0};
    //! Flag that indicates whether the minimize constraint is to be translated.
    bool translate_minimize_{false};
};

} // namespace Clingcon

#endif // CLINGCON_SOLVER_H
