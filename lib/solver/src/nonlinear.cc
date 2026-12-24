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
#include <functional>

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
    //! The bounds of both the variable in the linear term and the variables in
    //! the nonlinear term are propagated. The latter only happens if the sign of
    //! the other variable is fixed. Otherwise, there is either no bound or the
    //! constraint excludes values in the middle of the domain.
    [[nodiscard]] auto propagate(Solver &solver, AbstractClauseCreator &cc) -> bool override {

        auto ass = cc.assignment();
        auto clit = constraint_.literal();
        assert(!ass.is_false(clit));

        auto [lower_xy, upper_xy] = nonlinear_bounds_(solver);
        auto [lower_z, upper_z] = linear_bounds_(solver);

        // skip constraints that cannot become false
        if (upper_xy <= limit_(upper_z)) {
            solver.mark_inactive(*this);
            return true;
        }

        // the constraint literal has to be false
        if (lower_xy > limit_(lower_z)) {
            auto &reason = solver.temp_reason();
            add_nonlinear_reason_(solver, cc, reason);
            add_linear_reason_(solver, cc, reason);
            reason.emplace_back(-clit);
            solver.mark_inactive(*this);
            return cc.add_clause(reason);
        }

        // bounds are only propagated if the constraint literal is true
        if (!ass.is_true(clit)) {
            return true;
        }

        if (lower_xy > limit_(upper_z) && !propagate_linear_(solver, cc, lower_xy)) {
            return false;
        }
        auto var_x = constraint_.var_x();
        auto var_y = constraint_.var_y();
        auto limit = limit_(lower_z);
        return propagate_factor_(solver, cc, var_x, var_y, limit) &&
               (var_x == var_y || propagate_factor_(solver, cc, var_y, var_x, limit));
    }

    [[nodiscard]] auto check_solution(Solver const &solver) const -> bool override {
        sum_t xy = sum_t{solver.get_value(constraint_.var_x())} * solver.get_value(constraint_.var_y());
        sum_t z = constraint_.has_var_z() ? sum_t{constraint_.co_b()} * solver.get_value(constraint_.var_z()) : 0;
        return (constraint_.co_a() > 0 ? xy : -xy) <= limit_(z);
    }

  private:
    //! Get the absolute value of the coefficient of the nonlinear term.
    [[nodiscard]] auto co_xy_() const -> sum_t { return std::abs(constraint_.co_a()); }

    //! Get the largest value of the nonlinear term without its coefficient that
    //! satisfies the constraint for the given value of the linear term.
    //!
    //! The nonlinear term multiplied with its coefficient does not necessarily
    //! fit into Clingcon::sum_t. This is avoided by dividing the other side.
    [[nodiscard]] auto limit_(sum_t linear) const -> sum_t { return floordiv(constraint_.rhs() - linear, co_xy_()); }

    //! Calculate the bounds of the linear term.
    [[nodiscard]] auto linear_bounds_(Solver &solver) const -> std::pair<sum_t, sum_t> {
        if (!constraint_.has_var_z()) {
            return {0, 0};
        }
        return visit_z_(solver, [](auto view, sum_t co) -> std::pair<sum_t, sum_t> {
            return {co * view.lower(), co * view.upper()};
        });
    }

    //! Calculate the bounds of the nonlinear term.
    //!
    //! Only the sign of its coefficient is taken into account.
    [[nodiscard]] auto nonlinear_bounds_(Solver &solver) const -> std::pair<sum_t, sum_t> {
        auto &vs_x = solver.var_state(constraint_.var_x());
        auto &vs_y = solver.var_state(constraint_.var_y());
        sum_t sign = constraint_.co_a() > 0 ? 1 : -1;
        auto lower_x = sign * vs_x.lower_bound();
        auto upper_x = sign * vs_x.upper_bound();
        return std::minmax({lower_x * vs_y.lower_bound(), lower_x * vs_y.upper_bound(), upper_x * vs_y.lower_bound(),
                            upper_x * vs_y.upper_bound()});
    }

    //! Call the given function with views on the given variables of the
    //! nonlinear term such that the product of the views is equal to the
    //! nonlinear term and the second view is non-negative.
    //!
    //! If the sign of the second variable is not fixed, the function is not
    //! called and the given default is returned.
    template <class F>
    [[nodiscard]] auto visit_factors_(Solver &solver, var_t var_a, var_t var_b, bool otherwise, F &&f) const -> bool {
        auto &vs_b = solver.var_state(var_b);
        if (vs_b.lower_bound() < 0 && vs_b.upper_bound() > 0) {
            return otherwise;
        }
        val_t sign_b = vs_b.lower_bound() >= 0 ? 1 : -1;
        val_t sign_a = constraint_.co_a() > 0 ? sign_b : -sign_b;
        return with_view(solver.var_state(var_a), sign_a, [&](auto a, sum_t) -> bool {
            return with_view(vs_b, sign_b,
                             [&](auto b, sum_t) -> bool { return std::invoke(std::forward<F>(f), a, b); });
        });
    }

    //! Propagate the upper bound of the linear term.
    //!
    //! This function must only be called if the bound changes.
    [[nodiscard]] auto propagate_linear_(Solver &solver, AbstractClauseCreator &cc, sum_t lower_xy) const -> bool {
        // z <= floor((rhs - lower_xy) / co)
        // Note: The product cannot overflow because its value lies between
        // rhs-upper_z and rhs-lower_z.
        auto slack = constraint_.rhs() - (co_xy_() * lower_xy);
        return visit_z_(solver, [&](auto view, sum_t co) -> bool {
            auto bound = floordiv(slack, co);
            assert(view.lower() <= bound && bound < view.upper());
            auto lit = view.get_literal(solver, cc, static_cast<val_t>(bound));
            if (cc.assignment().is_true(lit)) {
                return true;
            }
            auto &reason = solver.temp_reason();
            add_nonlinear_reason_(solver, cc, reason);
            reason.emplace_back(-constraint_.literal());
            reason.emplace_back(lit);
            return cc.add_clause(reason);
        });
    }

    //! Propagate the upper bound of factor a in `a*b <= limit`.
    //!
    //! Since factor b is non-negative, the bound follows from its smallest value
    //! if the limit is non-negative and from its largest value otherwise:
    //!   example: a*b <= 10
    //!     b >= 3 => a <= 3
    //!   example: a*b <= -10
    //!     b >= 0 & b <= 3 => a <= -4
    [[nodiscard]] auto propagate_factor_(Solver &solver, AbstractClauseCreator &cc, var_t var_a, var_t var_b,
                                         sum_t limit) const -> bool {
        return visit_factors_(solver, var_a, var_b, true, [&](auto a, auto b) -> bool {
            sum_t divisor = limit >= 0 ? b.lower() : b.upper();
            if (divisor == 0) {
                return true;
            }
            auto bound = floordiv(limit, divisor);
            assert(a.lower() <= bound);
            if (bound >= a.upper()) {
                return true;
            }
            auto lit = a.get_literal(solver, cc, static_cast<val_t>(bound));
            if (cc.assignment().is_true(lit)) {
                return true;
            }
            auto &reason = solver.temp_reason();
            reason.emplace_back(b.get_literal(solver, cc, b.lower() - 1));
            if (limit < 0) {
                reason.emplace_back(-b.get_literal(solver, cc, b.upper()));
            }
            add_linear_reason_(solver, cc, reason);
            reason.emplace_back(-constraint_.literal());
            reason.emplace_back(lit);
            return cc.add_clause(reason);
        });
    }

    //! Add literals explaining the lower bound of the linear term.
    void add_linear_reason_(Solver &solver, AbstractClauseCreator &cc, std::vector<lit_t> &reason) const {
        if (constraint_.has_var_z()) {
            reason.emplace_back(visit_z_(
                solver, [&](auto view, sum_t) -> lit_t { return view.get_literal(solver, cc, view.lower() - 1); }));
        }
    }

    //! Add literals explaining the lower bound of the nonlinear term.
    //!
    //! If the sign of a factor is fixed, not all bounds are necessary:
    //!   a >= 2  & b >= 3          => a*b >= 6
    //!   a >= -2 & b >= 0 & b <= 3 => a*b >= -6
    void add_nonlinear_reason_(Solver &solver, AbstractClauseCreator &cc, std::vector<lit_t> &reason) const {
        auto var_x = constraint_.var_x();
        auto var_y = constraint_.var_y();
        auto explain = [&](auto a, auto b) -> bool {
            reason.emplace_back(a.get_literal(solver, cc, a.lower() - 1));
            reason.emplace_back(b.get_literal(solver, cc, b.lower() - 1));
            if (a.lower() < 0) {
                reason.emplace_back(-b.get_literal(solver, cc, b.upper()));
            }
            return true;
        };
        if (visit_factors_(solver, var_x, var_y, false, explain) ||
            visit_factors_(solver, var_y, var_x, false, explain)) {
            return;
        }
        for (auto var : {var_x, var_y}) {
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
