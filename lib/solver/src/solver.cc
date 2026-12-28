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

#include "clingcon/solver.hh"
#include "clingcon/view.hh"

#include <algorithm>
#include <array>
#include <ranges>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace Clingcon {

//! Class that helps to maintain per decision level state.
class Solver::Level {
  public:
    Level(Solver &solver, level_t level)
        : level_{level}, undo_lower_offset_{solver.lower_changes_.undo.size()},
          undo_upper_offset_{solver.upper_changes_.undo.size()}, inactive_offset_{solver.inactive_.size()},
          removed_var_watches_offset_{solver.removed_var_watches_.size()},
          undo_watches_offset_{solver.undo_watches_.size()} {}

    [[nodiscard]] auto level() const -> level_t { return level_; }

    //! Update the lower or upper bound of a variable.
    void update_bound(VarState &vs, BoundChanges &changes, val_t value) const {
        auto var = vs.var();
        auto &bound = changes.bound(vs);
        if (level_ > 0 && bound.push(level_)) {
            changes.undo.emplace_back(var);
        }
        if (!bound.mark_changed(true)) {
            changes.changed.emplace_back(var);
        }
        bound.update(value);
    }

    //! Inform the constraints watching the given variable about a change of one
    //! of its bounds and enqueue them if necessary.
    //!
    //! This also removes watches of constraints that became inactive on a lower
    //! level.
    void update_constraints_(Solver &solver, var_t var, bool lower) const {
        auto &watches = solver.var_watches_[var];
        erase_if(watches, [&](auto const &value_cs) -> auto {
            if (!value_cs.second->removable(level_)) {
                if (value_cs.second->update(solver, value_cs.first, lower)) {
                    Level::mark_todo(solver, *value_cs.second);
                }
                return false;
            }
            solver.removed_var_watches_.emplace_back(var, value_cs.first, value_cs.second);
            return true;
        });
    }

    //! Inform the given constraint state when the level is backtracked.
    void add_undo_watch(Solver &solver, AbstractConstraintState &cs, val_t i) const {
        // Note: There is nothing to undo on the top level.
        if (level_ > 0) {
            solver.undo_watches_.emplace_back(i, &cs);
        }
    }

    //! Mark a constraint state as inactive.
    void mark_inactive(Solver &solver, AbstractConstraintState &cs) const {
        if (cs.removable() && !cs.marked_inactive()) {
            solver.inactive_.emplace_back(&cs);
            cs.mark_inactive(level_);
        }
    }

    //! Add the given constraint state to the todo list if it is not yet
    //! contained.
    static void mark_todo(Solver &solver, AbstractConstraintState &cs) {
        // Note: We have to enqueue only active constraints. The states of
        // inactive constraints are not updated once their watches have been
        // removed. Hence, they must not be propagated.
        if (!cs.marked_inactive() && !cs.mark_todo(true)) {
            solver.todo_.push(cs);
        }
    }

    //! This function undoes decision level specific state.
    //!
    //! This includes undoing changed bounds of variables clearing constraints
    //! that where not propagated on the current decision level.
    void undo(Solver &solver) const {
        undo_bounds_(solver, solver.lower_changes_, undo_lower_offset_);
        undo_bounds_(solver, solver.upper_changes_, undo_upper_offset_);

        solver.directives_.undo(level_);

        // inform constraints that maintain a state
        for (auto &[i, cs] : solver.undo_watches_ | std::views::drop(undo_watches_offset_)) {
            cs->undo(i);
        }
        solver.undo_watches_.resize(undo_watches_offset_);

        // mark constraints as active again
        for (auto it = solver.inactive_.begin() + static_cast<ptrdiff_t>(inactive_offset_), ie = solver.inactive_.end();
             it != ie; ++it) {
            auto *cs = *it;
            cs->mark_active();
        }
        solver.inactive_.resize(inactive_offset_);

        // add removed watches
        for (auto it = solver.removed_var_watches_.begin() + static_cast<ptrdiff_t>(removed_var_watches_offset_),
                  ie = solver.removed_var_watches_.end();
             it != ie; ++it) {
            auto [var, val, cs] = *it;
            solver.var_watches_[var].emplace_back(val, cs);
        }
        solver.removed_var_watches_.resize(removed_var_watches_offset_);

        // clear remaining todo items
        solver.todo_.clear();
    }

    //! Remove a set of constraints from the propagation state.
    template <class F> void remove_constraints(Solver &solver, F const &in_removed) const {
        static_cast<void>(level_);
        assert(level_ == 0);

        for (auto &watches : solver.var_watches_) {
            erase_if(watches, [&](auto const &watch) -> bool { return in_removed(*watch.second); });
        }
        erase_if(solver.inactive_, [&](auto *cs) -> bool { return in_removed(*cs); });
        solver.todo_.erase_if(in_removed);
    }

    //! Copy the given level.
    //!
    //! This function must only be called on the top level. It does not update
    //! variable and constraint states. This has to happen in
    //! Solver::copy_state.
    static void copy_state(Solver &solver, Solver const &master) {
        assert(solver.levels_.size() == 1 && master.levels_.size() == 1);

        // Note: There is nothing to undo on the top level.
        assert(solver.lower_changes_.undo.empty() && master.lower_changes_.undo.empty());
        assert(solver.upper_changes_.undo.empty() && master.upper_changes_.undo.empty());
        assert(solver.removed_var_watches_.empty() && master.removed_var_watches_.empty());
        assert(solver.undo_watches_.empty() && master.undo_watches_.empty());

        // copy bound changes
        solver.lower_changes_ = master.lower_changes_;
        solver.upper_changes_ = master.upper_changes_;

        // copy inactive
        solver.inactive_.clear();
        solver.inactive_.reserve(master.inactive_.size());
        for (auto *cs : master.inactive_) {
            solver.inactive_.emplace_back(&solver.constraint_state(cs->constraint()));
        }

        // copy watches
        solver.var_watches_ = master.var_watches_;
        for (auto &var_watches : solver.var_watches_) {
            for (auto &watch : var_watches) {
                watch.second = &solver.constraint_state(watch.second->constraint());
            }
        }

        // copy todo queue
        // Note: The marks have already been copied together with the states.
        solver.todo_ = {};
        for (auto *cs : master.todo_.states()) {
            solver.todo_.push(solver.constraint_state(cs->constraint()));
        }
    }

  private:
    //! Restore the lower or upper bounds of variables.
    static void undo_bounds_(Solver &solver, BoundChanges &changes, size_t offset) {
        for (auto var : changes.undo | std::views::drop(offset)) {
            changes.bound(solver.var_state(var)).pop();
            solver.cycle_detector_.reset(var, changes.upper);
            solver.directives_.mark_changed(var);
        }
        changes.undo.resize(offset);
        solver.clear_changed_(changes);
    }

    //! The associated decision level.
    level_t level_;
    size_t undo_lower_offset_;
    size_t undo_upper_offset_;
    size_t inactive_offset_;
    size_t removed_var_watches_offset_;
    size_t undo_watches_offset_;
};

//! Helper class to efficiently handle order literal lookups
class Solver::LitmapEntry {
  public:
    LitmapEntry() : var_{0}, sign_{0} {}

    LitmapEntry(lit_t lit, var_t var, val_t value, lit_t prev, lit_t succ)
        : var_{var}, sign_{get_sign_(lit)}, value_{value}, prev_{prev}, succ_{succ} {
        assert(!invalid());
    }

    [[nodiscard]] auto valid(lit_t lit) const -> bool { return prev_ != 0 && get_sign_(lit) == sign_; }

    [[nodiscard]] auto invalid() const -> bool { return prev_ == 0; }

    [[nodiscard]] auto var() const -> var_t {
        assert(!invalid());
        return var_;
    }

    [[nodiscard]] auto value() const -> val_t {
        assert(!invalid());
        return value_;
    }

    [[nodiscard]] auto prev() const -> lit_t {
        assert(!invalid());
        return prev_;
    }

    void set_prev(lit_t prev) {
        assert(!invalid());
        prev_ = prev;
    }

    [[nodiscard]] auto succ() const -> lit_t {
        assert(!invalid());
        return succ_;
    }

    void set_succ(lit_t succ) {
        assert(!invalid());
        succ_ = succ;
    }

    void unset() { prev_ = 0; }

    [[nodiscard]] static auto map_offset(lit_t lit) -> size_t { return std::abs(lit) - 1; }

  private:
    [[nodiscard]] static auto get_sign_(lit_t lit) -> var_t { return lit > 0 ? 1 : 0; }

    var_t var_ : 31;
    var_t sign_ : 1;
    val_t value_{0};
    lit_t prev_{0};
    lit_t succ_{0};
};

Solver::Solver(SolverConfig const &config, SolverStatistics &stats) : config_{config}, stats_{stats} {
    levels_.emplace_back(*this, 0);
}

Solver::Solver(Solver &&x) noexcept = default;

Solver::~Solver() = default;

void Solver::shrink_to_fit() {
    var2vs_.shrink_to_fit();
    litmap_.shrink_to_fit();
    factmap_.shrink_to_fit();
    c2cs_.rehash(0);
    for (auto &watches : var_watches_) {
        watches.shrink_to_fit();
    }
    var_watches_.shrink_to_fit();
    for (auto &[lit, states] : lit2cs_) {
        states.shrink_to_fit();
    }
    lit2cs_.rehash(0);
}

void Solver::copy_state(Solver const &master) {
    // just to be thorough
    split_last_ = master.split_last_;
    trail_offset_ = master.trail_offset_;
    minimize_level_ = master.minimize_level_;
    objective_state_ = master.objective_state_;

    // copy var states and lookups
    var2vs_ = master.var2vs_;
    factmap_ = master.factmap_;
    litmap_ = master.litmap_;

    // copy constraint states and lookups
    cycle_detector_.clear();
    c2cs_.clear();
    lit2cs_.clear();
    c2cs_.reserve(master.c2cs_.size());
    lit2cs_.reserve(master.lit2cs_.size());
    for (auto const &[c, cs] : master.c2cs_) {
        c2cs_.emplace(c, cs->copy());
    }
    for (auto const &[lit, states] : master.lit2cs_) {
        auto &copies = lit2cs_[lit];
        copies.reserve(states.size());
        for (auto *cs : states) {
            copies.emplace_back(&constraint_state(cs->constraint()));
        }
    }

    // adjust levels
    Level::copy_state(*this, master);
}

auto Solver::add_variable(val_t min_int, val_t max_int) -> var_t {
    var_t idx = var2vs_.size();
    var2vs_.emplace_back(idx, min_int, max_int);
    var_watches_.emplace_back();
    return idx;
}

void Solver::update_minimize(AbstractConstraint &constraint, level_t level, bool changed) {
    if (!objective_state_.objective().bound.empty() && (changed || level < minimize_level_)) {
        minimize_level_ = level;
        Level::mark_todo(*this, constraint_state(constraint));
    }
}

auto Solver::get_value(var_t var) const -> val_t {
    return var2vs_[var].lower_bound();
}

auto Solver::level_() -> Solver::Level & {
    assert(!levels_.empty());
    return levels_.back();
}

void Solver::push_level_(level_t level) {
    assert(!levels_.empty());
    if (levels_.back().level() < level) {
        levels_.emplace_back(*this, level);
    }
}

auto Solver::litmap_at_(lit_t lit) -> Solver::LitmapEntry & {
    static LitmapEntry invalid;
    auto offset{LitmapEntry::map_offset(lit)};
    return offset < litmap_.size() ? litmap_[offset] : invalid;
}

void Solver::litmap_add_(VarState &vs, val_t val, lit_t lit) {
    size_t offset{LitmapEntry::map_offset(lit)};
    if (offset >= litmap_.size()) {
        litmap_.resize(offset + 1);
    }
    val = vs.domain().floor(val);
    auto ps = update_litmap_(vs, lit, val);
    litmap_[offset] = LitmapEntry{lit, vs.var(), val, ps.first, ps.second};
}

auto Solver::get_literal(AbstractClauseCreator &cc, VarState &vs, val_t value) -> lit_t {
    if (value < vs.min_bound()) {
        return -TRUE_LIT;
    }
    if (value >= vs.max_bound()) {
        return TRUE_LIT;
    }
    auto &lit = vs.get_or_add_literal(value);
    if (lit == 0) {
        lit = cc.add_literal();
        // Note: By default clasp's heuristic makes literals false. By flipping
        // the literal for non-negative values, assignments close to zero are
        // preferred. This way, we might get solutions with small numbers
        // first. Variables in objectives instead prefer values with small costs.
        auto preference = vs.preference();
        if (preference == Preference::None ? value >= config().sign_value() : preference == Preference::Small) {
            lit = -lit;
        }
        litmap_add_(vs, value, lit);
        cc.add_watch(lit);
        cc.add_watch(-lit);
    }
    return lit;
}

auto Solver::update_litmap_(VarState &vs, lit_t lit, val_t value) -> std::pair<lit_t, lit_t> {
    std::pair<lit_t, lit_t> ret{-TRUE_LIT, TRUE_LIT};
    if (auto prev = vs.lit_lt(value); prev != 0) {
        ret.first = prev;
        if (auto &olit = litmap_at_(prev); olit.valid(prev)) {
            olit.set_succ(lit != 0 ? lit : vs.lit_succ(value));
        }
    }
    if (auto succ = vs.lit_gt(value); succ != 0) {
        ret.second = succ;
        if (auto &olit = litmap_at_(succ); olit.valid(succ)) {
            olit.set_prev(lit != 0 ? lit : vs.lit_prev(value));
        }
    }
    return ret;
}

auto Solver::update_literal(AbstractClauseCreator &cc, VarState &vs, val_t value, TruthValue truth) -> lit_t {
    // order literals can only be updated on level 0
    if (truth == TruthValue::Free || cc.assignment().decision_level() > 0) {
        return get_literal(cc, vs, value);
    }
    // the value is out of bounds
    if (value < vs.min_bound()) {
        return -TRUE_LIT;
    }
    if (value >= vs.max_bound()) {
        return TRUE_LIT;
    }
    // we keep an existing literal
    if (auto lit = vs.get_literal(value); lit.has_value()) {
        return *lit;
    }
    return add_fact_(vs, value, truth == TruthValue::True);
}

auto Solver::add_fact_(VarState &vs, val_t value, bool truth) -> lit_t {
    auto lit = truth ? TRUE_LIT : -TRUE_LIT;
    value = vs.domain().floor(value);
    update_litmap_(vs, lit, value);
    vs.set_literal(value, lit);
    factmap_.emplace_back(lit, vs.var(), value);
    return lit;
}

void Solver::add_var_watch(var_t var, val_t i, AbstractConstraintState &cs) {
    assert(var < var_watches_.size());
    var_watches_[var].emplace_back(i, &cs);
}

void Solver::add_undo_watch(AbstractConstraintState &cs, val_t i) {
    level_().add_undo_watch(*this, cs, i);
}

void Solver::mark_inactive(AbstractConstraintState &cs) {
    level_().mark_inactive(*this, cs);
}

auto Solver::add_constraint(AbstractConstraint &constraint) -> AbstractConstraintState & {
    auto &cs = c2cs_.emplace(&constraint, UniqueConstraintState{nullptr}).first->second;

    if (cs == nullptr) {
        cs = constraint.create_state();
        lit2cs_[constraint.literal()].emplace_back(cs.get());
        cs->attach(*this);
        Level::mark_todo(*this, *cs);
    }

    return *cs;
}

void Solver::remove_constraint(AbstractConstraint &constraint) {
    remove_constraints_([&constraint](AbstractConstraintState &cs) -> bool { return &cs.constraint() == &constraint; });
}

template <class F> void Solver::remove_constraints_(F const &in_removed) {
    level_().remove_constraints(*this, in_removed);
    cycle_detector_.clear();
    for (auto &[lit, states] : lit2cs_) {
        erase_if(states, [&](auto *cs) -> bool { return in_removed(*cs); });
    }
    erase_if(lit2cs_, [](auto const &lit_states) -> bool { return lit_states.second.empty(); });
    // this destroys the constraint states
    erase_if(c2cs_, [&](auto const &c_cs) -> bool { return in_removed(*c_cs.second); });
}

auto Solver::translate(InitClauseCreator &cc, Statistics &stats, Config const &conf, ConstraintVec &constraints)
    -> bool {
    size_t jdx = 0, kdx = constraints.size(); // NOLINT
    auto num_variables = var2vs_.size();
    auto added = Additions{constraints};
    for (size_t idx = jdx; idx < constraints.size(); ++idx) {
        auto &cs = add_constraint(*constraints[idx]);
        if (idx >= kdx) {
            ++stats.num_constraints;
            ++stats.translate_added;
        }
        auto ret = cs.translate(conf, *this, cc, added);
        if (ret == Translation::conflict) {
            return false;
        }
        if (ret == Translation::remove) {
            --stats.num_constraints;
            ++stats.translate_removed;
        } else {
            if (idx != jdx) {
                std::swap(constraints[idx], constraints[jdx]);
            }
            ++jdx;
        }
    }

    stats.num_variables += var2vs_.size() - num_variables;
    stats.translate_variables += var2vs_.size() - num_variables;

    // Note: Constraints are removed by traversing the whole lookup table to
    // avoid potentially quadratic overhead if a large number of constraints
    // has to be removed.
    if (jdx < constraints.size()) {
        std::sort(constraints.begin() + static_cast<ptrdiff_t>(jdx), constraints.end());
        auto in_removed = [jdx, &constraints](AbstractConstraintState &cs) -> bool {
            struct {
                auto operator()(UniqueConstraint const &a, AbstractConstraint const *b) -> bool { return a.get() < b; }
                auto operator()(AbstractConstraint const *b, UniqueConstraint const &a) -> bool { return b < a.get(); }
            } pred;
            return std::binary_search(constraints.begin() + static_cast<ptrdiff_t>(jdx), constraints.end(),
                                      &cs.constraint(), pred);
        };

        remove_constraints_(in_removed);
    }

    constraints.erase(constraints.begin() + static_cast<ptrdiff_t>(jdx), constraints.end());

    // This re-adds binary clauses when multishot-solving. Probably clasp can
    // handle this.
    if (conf.add_order_clauses) {
        for (auto &vs : var2vs_) {
            if (!vs.with(
                    [&](auto ib, auto ie, auto get_lit, auto, auto inc) -> auto { // NOLINT(readability-named-parameter)
                        lit_t prev = -TRUE_LIT;
                        for (auto it = ib; it != ie; inc(it)) {
                            auto lit = get_lit(it);
                            // lit<=val-1  => lit<=val
                            if (prev != -TRUE_LIT && !cc.add_clause(std::to_array({-prev, lit}))) {
                                return false;
                            }
                            prev = lit;
                        }
                        return true;
                    })) {
                return false;
            }
        }
    }

    return true;
}

auto Solver::simplify(AbstractClauseCreator &cc, bool check_state) -> bool {
    auto ass = cc.assignment();
    auto trail = ass.trail();

    // Note: The initial propagation below, will not introduce any order
    // literals other than true or false.
    while (true) {
        if (!cc.propagate()) {
            return false;
        }

        // Note: Facts can be pending even if the trail did not change because
        // there are no clauses for values that did not have a literal before.
        auto trail_offset = trail.size();
        if (trail_offset_ == trail_offset && todo_.empty() && factmap_.empty()) {
            return true;
        }

        if (!propagate_(cc, trail.begin() + static_cast<int32_t>(trail_offset_),
                        trail.begin() + static_cast<int32_t>(trail_offset))) {
            return false;
        }
        trail_offset_ = trail_offset;

        if (!check(cc, check_state)) {
            return false;
        }
    }
}

[[nodiscard]] auto Solver::propagate(AbstractClauseCreator &cc, Clingo::SolverLiteralSpan changes) -> bool {
    return propagate_(cc, changes.begin(), changes.end());
}

template <class It> [[nodiscard]] auto Solver::propagate_(AbstractClauseCreator &cc, It begin, It end) -> bool {
    Timer timer{stats_.time_propagate};

    auto ass = cc.assignment();

    // open a new decision level if necessary
    push_level_(ass.decision_level());

    // propagate order literals that became true/false
    for (auto it = begin; it != end; ++it) {
        if (!propagate_(cc, *it)) {
            return false;
        }
    }

    return true;
}

auto Solver::propagate_(AbstractClauseCreator &cc, lit_t lit) -> bool {
    if (auto it = lit2cs_.find(lit); it != lit2cs_.end()) {
        for (auto *cs : it->second) {
            Level::mark_todo(*this, *cs);
        }
    }
    directives_.propagate(lit, level_().level());
    return update_domain_(cc, lit);
}

template <bool negated>
auto Solver::update_bound_(Level &lvl, AbstractClauseCreator &cc, var_t var, lit_t lit, val_t value, lit_t next_lit)
    -> bool {
    auto ass = cc.assignment();
    auto &vs = var_state(var);
    // Note: In terms of the view, literal lit implies view <= bound.
    auto view = View<negated>{vs};
    auto bound = negated ? -vs.domain().next(value) : value;
    // Note: This keeps the state consistent.
    if (bound < view.lower()) {
        static_cast<void>(cc.add_clause(std::to_array({view.get_literal(*this, cc, view.lower() - 1), -lit})) &&
                          cc.propagate());
        return false;
    }
    if (bound < view.upper()) {
        if constexpr (negated) {
            lvl.update_bound(vs, lower_changes_, -bound);
        } else {
            lvl.update_bound(vs, upper_changes_, bound);
        }
    }
    assert(vs.lower_bound() <= vs.upper_bound());
    if (ass.is_true(negated ? -next_lit : next_lit)) {
        return true;
    }
    // Note: The bound can be smaller than the value of the literal in the view.
    auto start = negated ? -value - 1 : value;
    return view.with_gt(start, [&](auto it, auto ie, auto get_lit, [[maybe_unused]] auto get_val, auto inc) -> bool {
        auto reason_lit = lit;
        for (; it != ie; inc(it)) {
            auto succ_lit = get_lit(it);
            if (ass.is_true(succ_lit)) {
                break;
            }
            if (!cc.add_clause(std::to_array({-reason_lit, succ_lit}),
                               reason_lit != TRUE_LIT ? Clingo::ClauseFlags::none : Clingo::ClauseFlags::lock)) {
                return false;
            }
            // Note: Literal reason_lit is already guaranteed to be a fact on level 0.
            if (config_.propagate_chain() && ass.decision_level() > 0) {
                reason_lit = succ_lit;
            }
        }
        return true;
    });
}

auto Solver::update_domain_(AbstractClauseCreator &cc, lit_t lit) -> bool {
    auto &lvl = level_();
    auto ass = cc.assignment();
    assert(ass.is_true(lit));

    // On-the-fly simplification on the top-level.
    if (lit != TRUE_LIT && ass.decision_level() == 0 && ass.is_fixed(lit)) {
        if (auto &olit = litmap_at_(lit); !olit.invalid()) {
            auto &vs = var_state(olit.var());
            auto truth = olit.valid(lit);
            assert(vs.get_literal(olit.value()) == (truth ? lit : -lit));
            add_fact_(vs, olit.value(), truth);
            olit.unset();
        }
        lit = TRUE_LIT;
    }

    // Note: Neither factmap_ nor litmap_ will be modified by update_bound_.

    // Fact propagation. (Could also be put in the litmap...)
    if (lit == TRUE_LIT) {
        assert(ass.decision_level() == 0);
        // Note: Propagation can fail without a conflict on the top level if the
        // search is interrupted. In this case, the facts that have not been
        // integrated yet are kept for the next call. The neighboring literals
        // are looked up here because they can change while a fact is pending.
        auto integrate = [&](auto const &fact) -> bool {
            auto [fact_lit, var, value] = fact;
            auto &vs = var_state(var);
            assert(vs.get_literal(value) == fact_lit);
            if (!(fact_lit == TRUE_LIT ? update_bound_<false>(lvl, cc, var, TRUE_LIT, value, vs.lit_succ(value))
                                       : update_bound_<true>(lvl, cc, var, TRUE_LIT, value, vs.lit_prev(value)))) {
                return false;
            }
            update_litmap_(vs, 0, value);
            vs.unset_literal(value);
            return true;
        };
        auto it = std::ranges::find_if_not(factmap_, integrate);
        auto ret = it == factmap_.end();
        factmap_.erase(factmap_.begin(), it);
        return ret;
    }

    auto const &olit = litmap_at_(lit);
    if (olit.invalid()) {
        return true;
    }
    return olit.valid(lit) ? update_bound_<false>(lvl, cc, olit.var(), lit, olit.value(), olit.succ())
                           : update_bound_<true>(lvl, cc, olit.var(), lit, olit.value(), olit.prev());
}

auto Solver::update_bound(AbstractClauseCreator &cc, lit_t lit) -> bool {
    // Note: On the top level, bounds are updated by integrating facts.
    // Furthermore, clauses can be added on levels that have not been propagated
    // yet. In this case, bounds must not be changed.
    auto ass = cc.assignment();
    if (ass.decision_level() == 0 || ass.decision_level() != level_().level() || !ass.is_true(lit)) {
        return true;
    }
    return update_domain_(cc, lit);
}

auto Solver::check(AbstractClauseCreator &cc, bool check_state) -> bool {
    Timer timer(stats_.time_check);

    auto ass = cc.assignment();
    auto &lvl = level_();

    // Note: Most of the time check has to be called only for levels that have
    // also been propagated. The exception is if a minimize constraint has to
    // be integrated when backtracking from a bound update.
    if (ass.decision_level() != lvl.level() && lvl.level() >= minimize_level_) {
        return true;
    }
    if (check_state) {
        check_state_();
    }

    // Note: We have to loop here because watches for the true/false literals
    // do not fire again.
    while (true) {
        // Note: This integrates any facts that have not been integrated yet on
        // the top level.
        if (!propagate_facts(cc)) {
            return false;
        }

        // propagate affected constraints
        //
        // Note: Constraints that have not been propagated are kept if
        // propagation fails. On higher levels, they are removed when
        // backtracking. A failed constraint can already be inactive. It must not
        // be propagated on higher levels because its watches are removed.
        enqueue_changed_();
        while (!todo_.empty()) {
            auto &cs = todo_.front();
            if (ass.is_false(cs.constraint().literal())) {
                lvl.mark_inactive(*this, cs);
            } else if (!cs.removable(lvl.level()) && !cs.propagate(*this, cc)) {
                return false;
            }
            cs.mark_todo(false);
            todo_.pop();
            enqueue_changed_();
        }
        if (factmap_.empty()) {
            if (check_state) {
                check_state_();
            }
            return true;
        }
    }
}

void Solver::undo() {
    Timer timer{stats_.time_undo};

    auto &lvl = level_();
    assert(lvl.level() != 0);

    lvl.undo(*this);

    levels_.pop_back();
    assert(!levels_.empty());
}

void Solver::set_directives(std::span<Directive const> directives, Clingo::Assignment const &assign) {
    if (config_.heuristic() == Heuristic::Directives) {
        directives_.init(directives, assign);
    }
}

void Solver::prepare_decision(AbstractClauseCreator &cc, bool check_state) {
    auto const *directive = directives_.select(var2vs_);
    if (check_state) {
        directives_.check(var2vs_, cc.assignment());
    }
    if (directive != nullptr) {
        auto &vs = var_state(directive->var);
        static_cast<void>(get_literal(cc, vs, directive->decision(vs).first));
    }
}

auto Solver::closest_free_literal_(Clingo::Assignment const &assign, Directive const &directive) const -> lit_t {
    auto const &vs = var_state(directive.var);
    if (vs.is_assigned()) {
        return 0;
    }
    auto [value, truth] = directive.decision(vs);
    // Note: See Solver::decide why there can be literals that are not free.
    auto find_free = [&](auto ib, auto ie, auto get_lit, auto get_val, auto inc) -> VarState::OrderLiteralOpt {
        for (; ib != ie && vs.lower_bound() <= get_val(ib) && get_val(ib) < vs.upper_bound(); inc(ib)) {
            if (!assign.value(get_lit(ib)).has_value()) {
                return VarState::OrderLiteral{get_lit(ib), get_val(ib)};
            }
        }
        return std::nullopt;
    };
    auto closest = vs.with_ge(value, find_free);
    if (!closest.has_value() || closest->second != value) {
        auto const &dom = vs.domain();
        auto distance = [&](val_t val) -> val_t { return std::abs(dom.position(val) - dom.position(value)); };
        auto smaller = vs.with_lt(value, find_free);
        if (smaller.has_value() && (!closest.has_value() || distance(smaller->second) < distance(closest->second))) {
            closest = smaller;
        }
        if (!closest.has_value()) {
            return 0;
        }
    }
    auto lit = closest->first;
    switch (directive.target) {
        case DirectiveTarget::None: {
            // Note: See Solver::get_literal for the preferred sign.
            return -std::abs(lit);
        }
        case DirectiveTarget::Value: {
            // Note: The given value must not be excluded.
            truth = closest->second > value || (truth && closest->second == value);
            break;
        }
        default: {
            break;
        }
    }
    return truth ? lit : -lit;
}

auto Solver::decide(Clingo::Assignment const &assign, lit_t fallback) -> lit_t {
    // Note: Order literals whose values lie outside of the current bounds are
    // not necessarily assigned. This happens for literals introduced after the
    // bounds have been propagated, e.g., when a constraint is translated into
    // an order literal. In this case, the order literal at the bound can
    // already be assigned and we keep the fallback literal.
    auto is_free = [&assign](lit_t lit) -> bool { return lit != 0 && !assign.value(lit).has_value(); };
    switch (config_.heuristic()) {
        case Heuristic::None: {
            break;
        }
        case Heuristic::MaxChain: {
            if (auto const &olit = litmap_at_(fallback); olit.valid(fallback)) {
                auto &vs = var_state(olit.var());
                // make the literal as small as possible
                if (auto lit = vs.lit_ge(vs.lower_bound()); is_free(lit)) {
                    return lit;
                }
            } else if (auto const &olit = litmap_at_(-fallback); olit.valid(-fallback)) {
                auto &vs = var_state(olit.var());
                // make the literal as large as possible
                if (auto lit = -vs.lit_lt(vs.upper_bound()); is_free(lit)) {
                    return lit;
                }
            }
            break;
        }
        case Heuristic::Directives: {
            auto const *directive = directives_.select(var2vs_);
            if (directive == nullptr) {
                auto const &olit = litmap_at_(fallback);
                if (olit.invalid()) {
                    break;
                }
                directive = directives_.find(olit.var());
                if (directive == nullptr) {
                    break;
                }
            }
            if (auto lit = closest_free_literal_(assign, *directive); lit != 0) {
                return lit;
            }
            break;
        }
    }
    return fallback;
}

void Solver::check_full(AbstractClauseCreator &cc, bool check_solution) {
    auto split = [&](VarState &vs) -> bool {
        if (!vs.is_assigned()) {
            auto const &dom = vs.domain();
            auto value = dom.value(midpoint(dom.position(vs.lower_bound()), dom.position(vs.upper_bound())));
            static_cast<void>(get_literal(cc, vs, value));
            return true;
        }
        return false;
    };

    if (config_.split_all()) {
        bool res{false};
        for (auto &vs : var2vs_) {
            res = split(vs) || res;
        }
        if (res) {
            return;
        }
    } else {
        auto ib = var2vs_.begin();
        auto im = ib + split_last_;
        auto ie = var2vs_.end();

        auto split_once = [&](auto it) -> auto {
            if (split(*it)) {
                split_last_ = it - ib;
                return true;
            }
            return false;
        };

        for (auto it = im; it != ie; ++it) {
            if (split_once(it)) {
                return;
            }
        }
        for (auto it = ib; it != im; ++it) {
            if (split_once(it)) {
                return;
            }
        }
    }

    if (check_solution) {
        auto ass = cc.assignment();
        for (auto const &[constraint, cs] : c2cs_) {
            if (ass.is_true(constraint->literal()) && !cs->check_solution(*this)) {
                throw std::logic_error("invalid solution");
            }
        }
    }
}

void Solver::update() {
    // Note: The solver is still on a higher level if the search was aborted
    // without backtracking. This happens if there is an exception in a thread
    // other than the first.
    while (levels_.size() > 1) {
        undo();
    }

    // The directives might change.
    directives_ = {};

    // reset minimize state
    objective_state_ = {};
    minimize_level_ = 0;

    // remove solve step local variables from litmap_
    for (auto &olit : litmap_ | std::views::drop(max_static_var_)) {
        if (!olit.invalid()) {
            auto &vs = var_state(olit.var());
            vs.unset_literal(olit.value());
            update_litmap_(vs, 0, olit.value());
            olit.unset();
        }
    }
}

auto Solver::restrict_bounds(AbstractClauseCreator &cc, VarState &vs, val_t lower, val_t upper) -> bool {
    // add a fact ensuring that the view is less than or equal to bound
    auto restrict = [&](auto view, val_t bound) -> bool {
        return view.upper() <= bound || cc.add_clause(std::to_array({view.update_literal(*this, cc, bound, true)}));
    };
    return restrict(View<false>{vs}, upper) &&restrict(View<true>{vs}, -lower);
}

auto Solver::restrict_domain(AbstractClauseCreator &cc, VarState &vs, IntervalSet<val_t> values) -> bool {
    // Note: Pending facts are order literals, too.
    if (!propagate_facts(cc)) {
        return false;
    }
    values.intersect(vs.values());
    if (values.empty()) {
        return cc.add_clause(std::to_array({-TRUE_LIT}));
    }
    if (!restrict_bounds(cc, vs, values.begin()->first, values.rbegin()->second - 1) || !propagate_facts(cc)) {
        return false;
    }
    if (vs.has_literals()) {
        return add_dom_(cc, TRUE_LIT, vs, values);
    }
    vs.set_domain(Domain{values});
    return true;
}

void Solver::enqueue_changed_() {
    auto &lvl = level_();
    for (auto *changes : {&upper_changes_, &lower_changes_}) {
        for (auto var : changes->changed) {
            lvl.update_constraints_(*this, var, !changes->upper);
            directives_.mark_changed(var);
        }
        clear_changed_(*changes);
    }
}

void Solver::clear_changed_(BoundChanges &changes) {
    for (auto var : changes.changed) {
        changes.bound(var_state(var)).mark_changed(false);
    }
    changes.changed.clear();
}

auto Solver::share_domain(AbstractClauseCreator &cc, VarState &vs, Domain const &domain, val_t lower, val_t upper)
    -> bool {
    if (!propagate_facts(cc)) {
        return false;
    }
    if (vs.has_literals() || (vs.domain().has_gaps() && !(vs.domain() == domain))) {
        return restrict_domain(cc, vs, domain.intervals(lower, upper));
    }
    // the bounds have to be values in the domain
    lower = domain.next(std::max(lower, vs.lower_bound()) - 1);
    upper = domain.floor(std::min(upper, vs.upper_bound()));
    if (lower > upper) {
        return cc.add_clause(std::to_array({-TRUE_LIT}));
    }
    if (!restrict_bounds(cc, vs, lower, upper) || !propagate_facts(cc)) {
        return false;
    }
    vs.set_domain(domain);
    return true;
}

auto Solver::propagate_facts(AbstractClauseCreator &cc) -> bool {
    return factmap_.empty() || update_domain_(cc, TRUE_LIT);
}

auto Solver::update_bounds(AbstractClauseCreator &cc, Solver &other, bool check_state) -> bool {
    auto it = var2vs_.begin();
    for (auto const &vs_other : other.var2vs_) {
        if (!restrict_bounds(cc, *it++, vs_other.lower_bound(), vs_other.upper_bound())) {
            return false;
        }
    }

    // update_domain_ in check makes sure that unnecessary facts are removed
    return check(cc, check_state);
}

auto Solver::add_dom(AbstractClauseCreator &cc, lit_t lit, var_t var, IntervalSet<val_t> const &domain) -> bool {
    auto ass = cc.assignment();
    if (ass.is_false(lit)) {
        return true;
    }
    if (ass.is_true(lit)) {
        lit = TRUE_LIT;
    }
    // the variable cannot take any value
    if (domain.empty()) {
        return cc.add_clause(std::to_array({-lit}));
    }
    auto &vs = var_state(var);
    return lit == TRUE_LIT ? restrict_domain(cc, vs, domain) : add_dom_(cc, lit, vs, domain);
}

auto Solver::add_dom_(AbstractClauseCreator &cc, lit_t lit, VarState &vs, IntervalSet<val_t> const &domain) -> bool {
    auto ass = cc.assignment();

    // Traverse the intervals of a view in descending order. If the view is
    // smaller than the values in one interval, then it must not exceed the
    // largest value in the next one.
    auto add = [&](auto view, auto const &intervals) -> bool {
        std::optional<val_t> last;
        for (auto [x, y] : intervals) {
            auto [min, max] = view.negated ? std::pair{1 - y, -x} : std::pair{x, y - 1};
            auto less = last.has_value() ? view.get_literal(*this, cc, *last - 1) : TRUE_LIT;
            auto fact = lit == TRUE_LIT && ass.is_true(less);
            if (!cc.add_clause(std::to_array({-lit, -less, view.update_literal(*this, cc, max, fact)}))) {
                return false;
            }
            last = min;
        }
        return true;
    };
    return add(View<true>{vs}, domain) && add(View<false>{vs}, std::ranges::reverse_view(domain));
}

auto Solver::add_simple(AbstractClauseCreator &cc, lit_t clit, val_t co, var_t var, val_t rhs, bool strict) -> bool {
    auto ass = cc.assignment();

    // the constraint is never propagated
    if (!strict && ass.is_false(clit)) {
        return true;
    }

    auto &vs = var_state(var);

    TruthValue truth{TruthValue::Free};
    val_t value{0};
    if (co > 0) {
        truth = map_truth(ass.value(clit));
        value = floordiv(rhs, co);
    } else {
        truth = map_truth(ass.value(-clit));
        value = -floordiv(rhs, -co) - 1;
    }

    // in this case we can use the literal of the constraint as order variable
    if (strict && vs.min_bound() <= value && value < vs.max_bound() && !vs.has_literal(value)) {
        auto lit = clit;
        if (co < 0) {
            lit = -lit;
        }
        if (truth == TruthValue::Free) {
            if (auto const &olit = litmap_at_(lit); !olit.invalid()) {
                auto old = lit;
                lit = cc.add_literal();
                if (!cc.add_clause(std::to_array({-old, lit})) || !cc.add_clause(std::to_array({-lit, old}))) {
                    return false;
                }
            }
            cc.add_watch(lit);
            cc.add_watch(-lit);
            litmap_add_(vs, value, lit);
            vs.set_literal(value, lit);
        } else {
            add_fact_(vs, value, truth == TruthValue::True);
        }
    }
    // otherwise we just update the existing order literal
    else {
        auto lit = update_literal(cc, vs, value, truth);
        if (co < 0) {
            lit = -lit;
        }
        if (!cc.add_clause(std::to_array({-clit, lit}))) {
            return false;
        }
        if (strict && !cc.add_clause(std::to_array({-lit, clit}))) {
            return false;
        }
    }

    return true;
}

auto Solver::add_value(AbstractClauseCreator &cc, lit_t lit, var_t var, val_t value) -> bool {
    auto &vs = var_state(var);
    // the value cannot be taken
    if (value < vs.min_bound() || value > vs.max_bound() || vs.domain().floor(value) != value) {
        return cc.add_clause(std::to_array({-lit}));
    }
    // the literal is an order literal if there are no smaller or larger values
    if (value == vs.min_bound()) {
        return add_simple(cc, lit, 1, var, value, true);
    }
    if (value == vs.max_bound()) {
        return add_simple(cc, lit, -1, var, -value, true);
    }
    auto less_equal = get_literal(cc, vs, value);
    auto greater_equal = -get_literal(cc, vs, value - 1);
    return cc.add_clause(std::to_array({-lit, less_equal})) && cc.add_clause(std::to_array({-lit, greater_equal})) &&
           cc.add_clause(std::to_array({-less_equal, -greater_equal, lit}));
}

void Solver::check_state_() {
    auto require = [](bool condition, char const *message) -> void {
        if (!condition) {
            throw std::logic_error(message);
        }
    };

    // check that the marks of constraints match the lists containing them
    std::unordered_set<AbstractConstraintState const *> inactive{inactive_.begin(), inactive_.end()};
    auto const states = todo_.states();
    std::unordered_set<AbstractConstraintState const *> todo{states.begin(), states.end()};
    size_t num_inactive = 0;
    size_t num_todo = 0;
    for (auto const &[constraint, cs] : c2cs_) {
        require(cs->marked_inactive() == inactive.contains(cs.get()), "inactive constraint is not marked correctly");
        require(cs->marked_todo() == todo.contains(cs.get()), "enqueued constraint is not marked correctly");
        num_inactive += cs->marked_inactive() ? 1 : 0;
        num_todo += cs->marked_todo() ? 1 : 0;
    }
    require(num_inactive == inactive_.size(), "invalid list of inactive constraints");
    require(num_todo == states.size(), "invalid list of enqueued constraints");

    if (!factmap_.empty()) {
        return;
    }

    // check that each order literal has the right entry
    size_t num_literals = 0;
    for (auto const &vs : var2vs_) {
        for (auto bound : {vs.lower_bound(), vs.upper_bound()}) {
            require(vs.domain().floor(bound) == bound, "bound is not in the domain");
        }
        vs.with([&](auto ib, auto ie, auto get_lit, auto get_val, auto inc) -> void {
            for (auto it = ib; it != ie; inc(it)) {
                auto lit = get_lit(it);
                auto value = get_val(it);
                auto const &olit = litmap_at_(lit);
                require(vs.domain().floor(value) == value, "value of order literal is not in the domain");
                require(olit.valid(lit), "order literal without entry");
                require(olit.var() == vs.var() && olit.value() == value, "invalid order literal");
                require(olit.prev() == vs.lit_prev(value), "invalid preceding order literal");
                require(olit.succ() == vs.lit_succ(value), "invalid succeeding order literal");
                ++num_literals;
            }
        });
    }
    auto is_used = [](LitmapEntry const &olit) -> bool { return !olit.invalid(); };
    require(std::cmp_equal(std::ranges::count_if(litmap_, is_used), num_literals), "entry without order literal");
}

} // namespace Clingcon
