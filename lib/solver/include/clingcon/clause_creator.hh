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

#ifndef CLINGCON_CLAUSE_CREATOR_H
#define CLINGCON_CLAUSE_CREATOR_H

#include <clingcon/statistics.hh>
#include <clingcon/types.hh>

#include <clingo/core.hh>
#include <clingo/propagate.hh>

#include <cassert>
#include <concepts>
#include <optional>
#include <tuple>
#include <vector>

//! @file clingcon/clause_creator.hh
//! Adding literals and constraints during initialization and search.
//!
//! @author Roland Kaminski

namespace Clingcon {

enum class TruthValue : uint8_t {
    True,
    False,
    Free,
};

inline auto map_truth(std::optional<bool> tv) {
    if (tv) {
        return *tv ? TruthValue::True : TruthValue::False;
    }
    return TruthValue::Free;
}

//! Class to add solver literals, create clauses, and access the current
//! assignment.
class AbstractClauseCreator {
  public:
    AbstractClauseCreator(const Clingo::Assignment &assignment, Clingo::PropagateControl &control)
        : control_{control}, assignment_{assignment} {}

    AbstractClauseCreator(AbstractClauseCreator &&) = delete;
    AbstractClauseCreator(AbstractClauseCreator const &) = delete;
    auto operator=(AbstractClauseCreator &&) -> AbstractClauseCreator & = delete;
    auto operator=(AbstractClauseCreator const &) -> AbstractClauseCreator & = delete;

    virtual ~AbstractClauseCreator() = default;

    //! Add a new solver literal.
    [[nodiscard]] auto add_literal() -> lit_t { return new_literal(control_.add_literal()); }

    //! Watch the given solver literal.
    void add_watch(lit_t lit) { control_.add_watch(lit); }

    //! Call unit propagation on the solver.
    auto propagate() -> bool { return prepare_propagate() && control_.propagate(); }

    //! Add the given clause to the solver.
    auto add_clause(Clingo::SolverLiteralSpan clause, Clingo::ClauseFlags type = Clingo::ClauseFlags::none) -> bool {
        return defer_clause(clause, type) || (control_.add_clause(clause, type) && propagate());
    }

    //! Get the assignment.
    [[nodiscard]] auto assignment() const -> Clingo::Assignment { return assignment_; }

  protected:
    template <std::derived_from<Clingo::PropagateControl> T> auto control() -> T & {
        return static_cast<T &>(control_);
    }

  private:
    virtual auto new_literal(lit_t) -> lit_t = 0;
    //! Store the clause to add it later.
    //!
    //! Returns false if the clause has to be added right away.
    virtual auto defer_clause(Clingo::SolverLiteralSpan clause, Clingo::ClauseFlags type) -> bool = 0;
    virtual auto prepare_propagate() -> bool = 0;

    Clingo::PropagateControl &control_;
    Clingo::Assignment assignment_;
};

enum class InitState : uint8_t { Init = 0, Translate = 1 };

//! Implement an `AbstractClauseCreator` using a `Clingo::PropagateInit`
//! object and extra functions.
class InitClauseCreator final : public AbstractClauseCreator {
  public:
    using Clause = std::vector<lit_t>;
    using WeightConstraint =
        std::tuple<lit_t, std::vector<Clingo::WeightedLiteral>, val_t, Clingo::WeightConstraintType>;
    using MinimizeLiteral = std::tuple<lit_t, val_t, int>;

    InitClauseCreator(const Clingo::Assignment &ass, Clingo::PropagateInit &init, Statistics &stats)
        : AbstractClauseCreator(ass, init), stats_{stats} {}

    //! Get the propagator statistics.
    [[nodiscard]] auto statistics() const -> Statistics const & { return stats_; }

    //! Set the state to log either init literals or additionally translation
    //! literals.
    void set_state(InitState state) { state_ = state; }

    //! Map the literal to a solver literal.
    [[nodiscard]] auto solver_literal(std::optional<lit_t> literal) -> lit_t {
        return control<Clingo::PropagateInit>().solver_literal(literal);
    }

    //! Add a weight constraint of form `lit == (wlits <= bound)`.
    [[nodiscard]] auto add_weight_constraint(lit_t lit, Clingo::WeightedLiteralSpan wlits, val_t bound,
                                             Clingo::WeightConstraintType type) -> bool {
        if (is_satisfied_(lit, type)) {
            return true;
        }

        if (state_ == InitState::Translate) {
            ++stats_.translate_wcs;
        }
        weight_constraints_.emplace_back(lit, std::vector<Clingo::WeightedLiteral>{wlits.begin(), wlits.end()}, bound,
                                         type);
        return true;
    }

    //! Add a literal to the objective function.
    void add_minimize(lit_t lit, val_t weight, int level) { minimize_.emplace_back(lit, weight, level); }

    //! Commit accumulated constraints.
    [[nodiscard]] auto commit() -> bool {
        auto &init = control<Clingo::PropagateInit>();
        for (auto it = clauses_.begin(), ie = clauses_.end(); it != ie; ++it) {
            auto ib = it;
            while (*it != 0) {
                ++it;
            }
            if (!init.add_clause(Clingo::SolverLiteralSpan{&*ib, &*it})) {
                return false;
            }
        }
        clauses_ = Clause();

        for (auto const &[lit, wlits, bound, type] : weight_constraints_) {
            // Note: The literal might have been assigned by a constraint added
            // before. Clasp does not handle this case correctly for
            // implications.
            if (is_satisfied_(lit, type)) {
                continue;
            }
            auto inv = type == Clingo::WeightConstraintType::implication_left
                           ? Clingo::WeightConstraintType::implication_right
                           : Clingo::WeightConstraintType::implication_left;
            if (!init.add_weight_constraint(-lit, wlits, bound + 1, inv)) {
                return false;
            }
        }
        weight_constraints_.clear();

        for (auto const &[lit, weight, level] : minimize_) {
            init.add_minimize(lit, weight, level);
        }
        minimize_.clear();

        return true;
    }

  private:
    //! Check if a weight constraint is satisfied because of its literal alone.
    [[nodiscard]] auto is_satisfied_(lit_t lit, Clingo::WeightConstraintType type) const -> bool {
        auto ass = assignment();
        return (type == Clingo::WeightConstraintType::implication_left && ass.is_true(lit)) ||
               (type == Clingo::WeightConstraintType::implication_right && ass.is_false(lit));
    }

    auto new_literal(lit_t lit) -> lit_t override {
        ++stats_.num_literals;
        if (state_ == InitState::Translate) {
            ++stats_.translate_literals;
        }
        return lit;
    }
    auto defer_clause(Clingo::SolverLiteralSpan clause, [[maybe_unused]] Clingo::ClauseFlags type) -> bool override {
        assert(!intersects(type, Clingo::ClauseFlags::tag));

        ++stats_.num_clauses;
        if (state_ == InitState::Translate) {
            ++stats_.translate_clauses;
        }

        for (auto lit : clause) {
            clauses_.emplace_back(lit);
        }
        clauses_.emplace_back(0);

        return true;
    }
    auto prepare_propagate() -> bool override { return commit(); }

    InitState state_{InitState::Init};
    Statistics &stats_;
    Clause clauses_;
    std::vector<WeightConstraint> weight_constraints_;
    std::vector<MinimizeLiteral> minimize_;
};

//! Implement an `AbstractClauseCreator` using a `Clingo::PropagateControl`
//! object.
class ControlClauseCreator final : public AbstractClauseCreator {
  public:
    ControlClauseCreator(const Clingo::Assignment &assignment, Clingo::PropagateControl &control,
                         SolverStatistics &stats)
        : AbstractClauseCreator(assignment, control), stats_{stats} {}

  private:
    auto new_literal(lit_t lit) -> lit_t override {
        ++stats_.literals;
        return lit;
    }
    auto defer_clause([[maybe_unused]] Clingo::SolverLiteralSpan clause, [[maybe_unused]] Clingo::ClauseFlags type)
        -> bool override {
        return false;
    }
    auto prepare_propagate() -> bool override { return true; }
    SolverStatistics &stats_;
};

} // namespace Clingcon

#endif // CLINGCON_CLAUSE_CREATOR_H
