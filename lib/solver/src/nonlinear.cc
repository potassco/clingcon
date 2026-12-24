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

#include "clingcon/constraints.hh"
#include "clingcon/view.hh"

#include <algorithm>

namespace Clingcon {

namespace {

//! Capture the state of a nonlinear constraint.
class NonlinearConstraintState final : public AbstractConstraintState {
    //! Call the given function with a view on variable z such that its
    //! coefficient is positive.
    //!
    //! This function must only be called if there is a linear term.
    template <class F> auto visit_z_(Solver &solver, F &&f) const -> decltype(auto) {
        assert(constraint_.has_var_z());
        return with_view(solver.var_state(constraint_.var_z()), constraint_.co_b(), std::forward<F>(f));
    }

  public:
    explicit NonlinearConstraintState(NonlinearConstraint &constraint) : constraint_{constraint} {}

    //! Get the associated nonlinear constraint.
    auto constraint() -> AbstractConstraint & override { return constraint_; }

    //! Attach the constraint to a solver.
    void attach(Solver &solver) override {
        solver.add_var_watch(constraint_.var_x(), 0, *this);
        solver.add_var_watch(constraint_.var_y(), 1, *this);
        if (constraint_.has_var_z()) {
            solver.add_var_watch(constraint_.var_z(), 2, *this);
        }
    }

    //! Copy the constraint state (for another solver)
    [[nodiscard]] auto copy() const -> UniqueConstraintState override {
        return UniqueConstraintState{new NonlinearConstraintState(*this)};
    }

    //! Propagates the constraint.
    //!
    //! TODO: So far, only the linear term is propagated. The nonlinear term
    //! should be propagated, too. For example, a better upper bound for `x*y`
    //! gives an upper bound for `x` if `y` is positive. The case that `y` is
    //! negative should be similar. The remaining cases are more complicated
    //! because the bound excludes an interval in the middle of the domain. Then,
    //! something can be propagated only if one end of the domain is excluded as
    //! well.
    [[nodiscard]] auto propagate(Solver &solver, AbstractClauseCreator &cc, [[maybe_unused]] bool check_state)
        -> bool override {

        auto ass = cc.assignment();
        auto clit = constraint_.literal();
        assert(!ass.is_false(clit));

        nsum_t rhs = constraint_.rhs();
        auto [lower_xy, upper_xy] = nonlinear_bounds_(solver);
        auto [lower_z, upper_z] = linear_bounds_(solver);

        // skip constraints that cannot become false
        if (upper_xy + upper_z <= rhs) {
            solver.mark_inactive(*this);
            return true;
        }

        // the constraint literal has to be false
        if (lower_xy + lower_z > rhs) {
            auto &reason = solver.temp_reason();
            add_nonlinear_reason_(solver, cc, reason);
            if (constraint_.has_var_z()) {
                reason.emplace_back(visit_z_(
                    solver, [&](auto view, sum_t) -> lit_t { return view.get_literal(solver, cc, view.lower() - 1); }));
            }
            reason.emplace_back(-clit);
            solver.mark_inactive(*this);
            return cc.add_clause(reason);
        }

        // bounds are only propagated if the constraint literal is true
        if (!ass.is_true(clit) || !constraint_.has_var_z()) {
            return true;
        }

        // propagate the linear term: z <= floor((rhs - lower_xy) / co)
        nsum_t slack = rhs - lower_xy;
        return visit_z_(solver, [&](auto view, sum_t co) -> bool {
            nsum_t bound = floordiv(slack, nsum_t{co});
            if (bound >= view.upper()) {
                return true;
            }
            auto &reason = solver.temp_reason();
            add_nonlinear_reason_(solver, cc, reason);
            reason.emplace_back(-clit);
            reason.emplace_back(view.get_literal(solver, cc, static_cast<val_t>(bound)));
            return cc.add_clause(reason);
        });
    }

    [[nodiscard]] auto check_solution(Solver const &solver) const -> bool override {
        auto lhs =
            nsum_t{constraint_.co_a()} * solver.get_value(constraint_.var_x()) * solver.get_value(constraint_.var_y());
        if (constraint_.has_var_z()) {
            lhs += nsum_t{constraint_.co_b()} * solver.get_value(constraint_.var_z());
        }
        return lhs <= nsum_t{constraint_.rhs()};
    }

  private:
    //! Calculate the bounds of the linear term.
    [[nodiscard]] auto linear_bounds_(Solver &solver) const -> std::pair<nsum_t, nsum_t> {
        if (!constraint_.has_var_z()) {
            return {0, 0};
        }
        return visit_z_(solver, [](auto view, sum_t co) -> std::pair<nsum_t, nsum_t> {
            return {nsum_t{co} * view.lower(), nsum_t{co} * view.upper()};
        });
    }

    //! Calculate the bounds of the nonlinear term.
    [[nodiscard]] auto nonlinear_bounds_(Solver &solver) const -> std::pair<nsum_t, nsum_t> {
        auto &vs_x = solver.var_state(constraint_.var_x());
        auto &vs_y = solver.var_state(constraint_.var_y());
        nsum_t lower_x = nsum_t{constraint_.co_a()} * vs_x.lower_bound();
        nsum_t upper_x = nsum_t{constraint_.co_a()} * vs_x.upper_bound();
        return std::minmax({nsum_t{lower_x * vs_y.lower_bound()}, nsum_t{lower_x * vs_y.upper_bound()},
                            nsum_t{upper_x * vs_y.lower_bound()}, nsum_t{upper_x * vs_y.upper_bound()}});
    }

    //! Add literals explaining the bounds of the nonlinear term.
    //!
    //! TODO: In general, the bounds depend on the lower and upper bounds of both
    //! variables. But there are cases where some of them are not required. For
    //! example, if all bounds are positive, the term is monotone.
    void add_nonlinear_reason_(Solver &solver, AbstractClauseCreator &cc, std::vector<lit_t> &reason) const {
        for (auto var : {constraint_.var_x(), constraint_.var_y()}) {
            auto &vs = solver.var_state(var);
            reason.emplace_back(-solver.get_literal(cc, vs, vs.upper_bound()));
            reason.emplace_back(solver.get_literal(cc, vs, vs.lower_bound() - 1));
        }
    }

    NonlinearConstraint &constraint_;
};

} // namespace

auto NonlinearConstraint::create_state() -> UniqueConstraintState {
    return UniqueConstraintState{new NonlinearConstraintState{*this}};
}

} // namespace Clingcon
