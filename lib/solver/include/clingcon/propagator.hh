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

#ifndef CLINGCON_PROPAGATOR_H
#define CLINGCON_PROPAGATOR_H

#include <clingcon/constraints.hh>
#include <clingcon/preferences.hh>
#include <clingcon/solver.hh>

#include <clingo/solve.hh>

#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

//! @file clingcon/propagator.hh
//! This module implements a theory propagator for CSP constraints.
//!
//! @author Roland Kaminski

namespace Clingcon {

using UniqueMinimizeConstraint = std::unique_ptr<MinimizeConstraint, Destroy>;

//! Sums that are equal to the associated values.
using EqualityVec = std::vector<std::pair<CoVarVec, val_t>>;

//! A propagator for CSP constraints.
class Propagator final : public Clingo::Heuristic {
  public:
    using Sig = std::pair<std::string, size_t>;
    using VarMap = std::map<var_t, Clingo::Symbol>;
    using SymMap = std::unordered_map<Clingo::Symbol, var_t>;
    using SymSet = std::unordered_set<Clingo::Symbol>;
    using SigSet = std::set<Sig>;

    explicit Propagator(Clingo::Library lib) : lib_{std::move(lib)} {}
    Propagator(Propagator &&) = delete;

    //! Return statistics object.
    auto statistics() -> Statistics const & { return stats_step_; }

    auto config() -> Config & { return config_; }

    //! Extend the model with the assignment and take care of minimization.
    //!
    //! Warns if the solver has an objective in addition to the minimize
    //! constraint. The two are optimized independently of each other.
    void on_model(Clingo::Model &model);

    //! Callback to update step and accumulated statistics.
    void on_statistics(Clingo::Stats step, Clingo::Stats accu);

    //! Add a variable to the program.
    auto add_variable(Clingo::Symbol const &sym) -> var_t;

    //! Get an auxiliary variable for the given (variable, lit) pair.
    [[nodiscard]] auto add_cond_var(var_t var, lit_t lit) -> std::pair<var_t, bool>;

    //! Enable show statement.
    //!
    //! If the show statement has not been enabled, then all variables are
    //! shown.
    void show() { show_ = true; }

    //! Show the variable with the given name.
    //!
    //! Names that do not refer to variables are ignored.
    void show_variable(Clingo::Symbol name);

    //! Show variables with the given signature.
    void show_signature(std::string_view name, size_t arity);

    //! Set the preferred values of variables.
    //!
    //! Depending on the configuration, the preferences are extended by
    //! following constraints first.
    void set_preferences(PreferenceVec preferences);

    //! Add a directive to select variables and values to decide on.
    //!
    //! Directives are ignored if no solver is configured to follow them.
    void add_directive(Directive directive);

    //! Add a domain for the given variable.
    [[nodiscard]] auto add_dom(AbstractClauseCreator &cc, lit_t lit, var_t var, IntervalSet<val_t> const &domain)
        -> bool;

    //! Restrict the domains of variables using equalities that always hold.
    //!
    //! This has to be called before adding constraints introducing order
    //! literals. The option for the maximum effort limits how often equalities
    //! are considered and how precise the domains are. The effort includes the
    //! equalities enqueued if a domain changes.
    [[nodiscard]] auto restrict_domains(AbstractClauseCreator &cc, EqualityVec const &equalities) -> bool;

    //! Make the literal true if and only if the variable has the given value.
    [[nodiscard]] auto add_value(AbstractClauseCreator &cc, lit_t lit, var_t var, val_t value) -> bool;

    //! Restrict the domains of auxiliary variables for conditional terms.
    //!
    //! They can only take the values of the associated variable and zero. This
    //! has to be called before adding constraints introducing order literals.
    [[nodiscard]] auto restrict_aux_domains(AbstractClauseCreator &cc) -> bool;

    //! Add a constraint that can be represented by an order literal.
    [[nodiscard]] auto add_simple(AbstractClauseCreator &cc, lit_t clit, val_t co, var_t var, val_t rhs, bool strict)
        -> bool;

    //! Add a constraint to the program.
    void add_constraint(UniqueConstraint constraint);

    //! Initializes the propagator extracting constraints from the theory data.
    //!
    //! The function handles reinitialization for multi-shot solving and
    //! multi-threaded solving.
    void do_init(Clingo::Assignment assignment, Clingo::PropagateInit init) override;

    //! Delegates propagation to the respective solver.
    void do_propagate(Clingo::Assignment assignment, Clingo::PropagateControl control,
                      Clingo::SolverLiteralSpan changes) override;

    //! Delegates checking to the respective solver and makes sure that all
    //! order variables are assigned if the assigment is total.
    void do_check(Clingo::Assignment assignment, Clingo::PropagateControl control) override;

    //! Delegates undoing to the respective solver.
    void do_undo(Clingo::Assignment assignment, Clingo::ProgramLiteralSpan changes) noexcept override;

    [[nodiscard]] auto do_decide(Clingo::Assignment assign, lit_t fallback) -> lit_t override;

    //! Determine if the given variable should be shown.
    [[nodiscard]] auto shown(var_t var) const -> bool;

    //! Get the map from indices to variable names.
    [[nodiscard]] auto var_map() const -> VarMap const & { return var_map_; }

    //! Get the index associated with the given variable index.
    [[nodiscard]] auto get_index(Clingo::Symbol const &sym) const -> std::optional<var_t>;

    //! Get the symbol associated with the given variable index.
    [[nodiscard]] auto get_symbol(var_t var) const -> std::optional<Clingo::Symbol>;

    //! Get the value of the variable with the given index in the solver
    //! associated with `thread_id`.
    //!
    //! Should be called on total assignments.
    [[nodiscard]] auto get_value(var_t var, uint32_t thread_id) const -> val_t;

    //! Set whether a mode or bounds to optimize have been selected in clasp.
    //!
    //! They only affect objectives that are translated. There is a warning if
    //! they are ignored.
    void set_opt_mode(bool selected) { opt_mode_ = selected; }

    //! Set whether the search space is split among threads.
    //!
    //! Levels are then always optimized together because solvers whose first
    //! decision is a thread-local literal cannot be split.
    void set_split_search(bool split) { split_search_ = split; }

    //! Set whether only assumptions of the solve call are on the root level.
    //!
    //! Otherwise, it might also have literals that restrict the search to a part
    //! of the search space. Targets are then only refuted if this does not
    //! depend on assumptions.
    void set_fixed_root(bool fixed) { fixed_root_ = fixed; }

    //! Check if the propagator has a minimize constraint.
    [[nodiscard]] auto has_minimize() const -> bool { return minimize_ != nullptr; }
    //! Get a reference to the propagator's minimize constraint.
    auto get_minimize() -> MinimizeConstraint const & {
        assert(has_minimize());
        return *minimize_;
    }

    //! Prepare to optimize the given levels one after the other.
    //!
    //! Returns false if this is not enabled.
    auto prepare_objective(std::span<MinimizeConstraint::Level const> levels) -> bool;

    //! Removes the minimize constraint from the lookup lists.
    auto remove_minimize() -> UniqueMinimizeConstraint;

  private:
    //! Get the solver associated with the given `thread_id`.
    [[nodiscard]] auto solver_(uint32_t thread_id) -> Solver & {
        assert(thread_id < solvers_.size());
        return solvers_[thread_id];
    }
    //! Get the solver associated with the given `thread_id`.
    [[nodiscard]] auto solver_(uint32_t thread_id) const -> Solver const & { return solvers_[thread_id]; }

    //! Get the master config.
    //!
    //! Upon first use this will also apply the default config to the master.
    //! This means that the default config should be modified before the first
    //! functions in this class are accessed.
    auto master_() -> Solver & {
        if (solvers_.empty()) {
            solvers_.emplace_back(SolverConfig(config_, 0), stats_step_.solver_stats(0));
        }
        return solver_(0);
    }

    //! Determine if the variable with the given symbol should be shown.
    [[nodiscard]] auto shown_(Clingo::Symbol const &sym) const -> bool;

    //! Add collected statistics in stats to the clingo's statistics.
    static void add_statistics_(Clingo::Stats root, Statistics &stats);

    //! Add a constraint to the program that has already been added to the
    //! master solver.
    void add_constraint_(UniqueConstraint constraint);

    //! Propagate constraints refining bounds.
    auto simplify_(AbstractClauseCreator &cc) -> bool;

    //! Count the variables in the program that have neither a lower nor an upper
    //! bound.
    [[nodiscard]] auto count_unbounded_() const -> uint64_t;

    //! Translates constraints and take care of handling the minimize
    //! constraint.
    auto translate_(InitClauseCreator &cc, UniqueMinimizeConstraint minimize) -> bool;

    //! Add a new minimize constraint.
    //!
    //! There must only be one active minimize constraints. Any previous
    //! minimize constraints have to be removed first.
    void add_minimize_(UniqueMinimizeConstraint minimize);

    //! Hash to map variable/literal pairs.
    struct PairHash : private std::hash<std::string_view> {
        static_assert(sizeof(std::pair<var_t, lit_t>) == sizeof(var_t) + sizeof(lit_t));
        auto operator()(std::pair<var_t, lit_t> const &p) const -> std::size_t {
            auto bytes = std::as_bytes(std::span{std::addressof(p), 1});
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            const auto *ptr = reinterpret_cast<char const *>(bytes.data());
            return std::hash<std::string_view>::operator()(std::string_view{ptr, bytes.size()});
        }
    };
    //! Map from variable/literal pairs to auxiliary variables.
    using AuxMap = std::unordered_map<std::pair<var_t, lit_t>, var_t, PairHash>;

    Clingo::Library lib_;                   //!< The associated library.
    Config config_;                         //!< configuration
    ConstraintVec constraints_;             //!< the set of constraints
    std::vector<Solver> solvers_;           //!< map thread id to solvers
    SymMap sym_map_;                        //!< map from variable names to indices
    VarMap var_map_;                        //!< map from indices to variable names
    Statistics stats_step_;                 //!< statistics of the current call
    Statistics stats_accu_;                 //!< accumulated statistics
    SymSet show_variable_;                  //!< names of variables to show
    SigSet show_signature_;                 //!< signatures to show
    AuxMap aux_map_;                        //!< map from (var, cond) pairs to aux vars
    MinimizeConstraint *minimize_{nullptr}; //!< minimize constraint
    SharedObjective objective_;             //!< state of the minimize constraint
    Directives directives_;                 //!< directives to select variables and values to decide on
    std::optional<Clingo::Logger> logger_;  //!< logger to warn once per step about mixed objectives
    bool ignored_directives_{false};        //!< whether there are directives that no solver follows
    bool opt_mode_{false};                  //!< whether a mode or bounds to optimize have been selected
    bool split_search_{false};              //!< whether the search space is split among threads
    bool fixed_root_{false};                //!< whether only assumptions are on the root level
    bool warned_opt_mode_{false};           //!< whether there has been a warning about the mode
    bool show_{false};                      //!< whether there is a show statement
};

} // namespace Clingcon

#endif // CLINGCON_PROPAGATOR_H
