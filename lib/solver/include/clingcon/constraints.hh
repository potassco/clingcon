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

#pragma once

#include <clingcon/lexicographic.hh>
#include <clingcon/solver.hh>

#include <clingo/core.hh>

#include <algorithm>
#include <memory>
#include <span>

//! @file clingcon/constraints.hh
//! Module implementing constraints.
//!
//! @author Roland Kaminski

namespace Clingcon {

//! Base class for constraints over a sequence of coefficient/variable pairs.
//!
//! The pairs are stored in the memory directly following the constraint. Thus,
//! constraints have to be constructed using function create_().
template <class T> class CoVarConstraint : public AbstractConstraint {
  public:
    CoVarConstraint(CoVarConstraint &&) = delete;

    void destroy() final {
        auto *self = static_cast<T *>(this);
        self->~T();
        operator delete(self);
    }

    //! Get the number of elements in the constraint.
    [[nodiscard]] auto size() const -> size_t { return size_; }

    //! Access the i-th element.
    [[nodiscard]] auto operator[](size_t i) const -> co_var_t const & {
        return begin()[i]; // NOLINT
    }

    //! Pointer to the first element of the constraint.
    [[nodiscard]] auto begin() const -> co_var_t const * {
        return reinterpret_cast<co_var_t const *>(static_cast<T const *>(this) + 1); // NOLINT
    }

    //! Pointer after the last element of the constraint.
    [[nodiscard]] auto end() const -> co_var_t const * {
        return begin() + size_; // NOLINT
    }

  protected:
    CoVarConstraint() = default;
    ~CoVarConstraint() override = default;

    //! Create a constraint with the given elements passing the remaining
    //! arguments to its constructor.
    //!
    //! If parameter sort is true, elements are sorted by descending absolute
    //! values of their coefficients.
    template <class... Args>
    [[nodiscard]] static auto create_(CoVarVec const &elems, bool sort, Args... args) -> std::unique_ptr<T, Destroy> {
        static_assert(alignof(T) % alignof(co_var_t) == 0);
        auto *mem = operator new(sizeof(T) + (elems.size() * sizeof(co_var_t)));
        auto res = std::unique_ptr<T, Destroy>{new (mem) T(args...)};
        auto rng = std::span{reinterpret_cast<co_var_t *>(res.get() + 1), elems.size()}; // NOLINT
        std::ranges::uninitialized_copy(elems, rng);
        if (sort) {
            std::ranges::sort(rng, [](auto a, auto b) -> auto { return std::abs(a.first) > std::abs(b.first); });
        }
        res->size_ = static_cast<uint32_t>(elems.size());
        return res;
    }

  private:
    //! Number of elements in the constraint.
    uint32_t size_{0};
};

//! Class to capture sum constraints of form `a_0*x_0 + ... + a_n * x_n <= rhs`.
class SumConstraint final : public CoVarConstraint<SumConstraint> {
  public:
    //! Create a new sum constraint.
    [[nodiscard]] static auto create(lit_t lit, val_t rhs, CoVarVec const &elems, bool sort)
        -> std::unique_ptr<SumConstraint, Destroy> {
        return create_(elems, sort, lit, rhs);
    }

    //! Create thread specific state for the constraint.
    [[nodiscard]] auto create_state() -> UniqueConstraintState override;

    //! Get the literal associated with the constraint.
    [[nodiscard]] auto literal() const -> lit_t override { return lit_; }

    //! Get the rhs of the constraint.
    [[nodiscard]] auto rhs() const -> val_t { return rhs_; }

  private:
    friend class CoVarConstraint<SumConstraint>;

    SumConstraint(lit_t lit, val_t rhs) : lit_{lit}, rhs_{rhs} {}

    //! Solver literal associated with the constraint.
    lit_t lit_;
    //! Integer bound of the constraint.
    val_t rhs_;
};

//! Class to capture nonlinear constraints of form `ab*v_a*v_b + c*v_c <= rhs`
class NonlinearConstraint final : public AbstractConstraint {
  public:
    NonlinearConstraint(lit_t lit, val_t co_a, var_t var_x, var_t var_y, val_t co_b, var_t var_z, val_t rhs)
        : lit_{lit}, rhs_{rhs}, co_a_{co_a}, var_x_{var_x}, var_y_{var_y}, co_b_{co_b}, var_z_{var_z} {}
    NonlinearConstraint(NonlinearConstraint &&) = delete;

    //! Create thread specific state for the constraint.
    [[nodiscard]] auto create_state() -> UniqueConstraintState override;

    //! Get the literal associated with the constraint.
    [[nodiscard]] auto literal() const -> lit_t override { return lit_; }
    //! Get the coefficient of the nonlinear term.
    [[nodiscard]] auto co_a() const -> val_t { return co_a_; }
    //! Get the first variable of the nonlinear term.
    [[nodiscard]] auto var_x() const -> var_t { return var_x_; }
    //! Get the second variable of the nonlinear term.
    [[nodiscard]] auto var_y() const -> var_t { return var_y_; }
    //! Check if the constraint has a linear term.
    [[nodiscard]] auto has_var_z() const -> bool { return co_b_ != 0; }
    //! Get the coefficient of the linear term.
    [[nodiscard]] auto co_b() const -> val_t { return co_b_; }
    //! Get the variable of the linear term.
    [[nodiscard]] auto var_z() const -> var_t { return var_z_; }
    //! Get the rhs of the constraint.
    [[nodiscard]] auto rhs() const -> val_t { return rhs_; }

  private:
    //! Solver literal associated with the constraint.
    lit_t lit_;
    //! Integer bound of the constraint.
    val_t rhs_;
    //! Nonzero coefficient of the nonlinear term.
    val_t co_a_;
    //! First variable of the nonlinear term.
    var_t var_x_;
    //! Second variable of the nonlinear term.
    var_t var_y_;
    //! Coefficient of the linear term.
    val_t co_b_;
    //! Variable of the linear term.
    var_t var_z_;
};

//! Literals to optimize the levels of a minimize constraint one after the
//! other.
//!
//! The guards of a level are used one after the other. If a guard is true, the
//! cost on its level has to be smaller than or equal to a target:
//!
//! - The first guards bisect the cost. The target is halfway between the lower
//!   bound and the best cost and decreases if there is a better cost. Once the
//!   guard has been refuted, the target plus one is the next lower bound.
//! - The last guard is only needed if there are further levels. The target is always
//!   smaller than the best cost. Once the guard has been refuted, the best cost
//!   is optimal for its level.
//!
//! The guards are otherwise unconstrained. Constant levels are always optimal
//! and do not have guards. The last level is optimized without
//! guards once all of them have been refuted.
struct LevelGuards {
    //! The guards for a level.
    struct Level {
        std::vector<lit_t> guards; //!< the guards in the order they are used
        size_t bisect{0};          //!< the number of guards to bisect the cost
        sum_t lower{0};            //!< a lower bound for the cost
    };
    //! The guards for each level.
    std::vector<Level> levels;
    //! A literal that is added as a tagged fact by each solver.
    //!
    //! All literals up to its decision level hold in the current solve step.
    //! Literals on higher levels might depend on assumptions about a part of
    //! the search space, for example, if it is split among threads. Hence,
    //! guards are often not refuted with assumptions or multiple threads. The
    //! remaining levels are then optimized together.
    lit_t fact{0};

    //! Check if there are no guards.
    [[nodiscard]] auto empty() const -> bool { return levels.empty(); }
};

//! Class to capture minimize constraints.
//!
//! The cost of a solution is a vector with one value for each level. Costs are
//! compared lexicographically starting with the level with the highest
//! priority.
class MinimizeConstraint final : public AbstractConstraint {
  public:
    //! A level of form `a_0*x_0 + ... + a_n * x_n - adjust`.
    struct Level {
        int priority;     //!< the priority of the level
        val_t adjust;     //!< the integer adjustment of the level
        CoVarVec co_vars; //!< the coefficient/variable pairs of the level
    };
    using Levels = std::vector<Level>;
    //! Pairs of coefficient vectors and variables.
    using LexCoVarVec = std::vector<std::pair<LexCoefficient, var_t>>;

    //! Create a new minimize constraint.
    //!
    //! Levels have to be ordered by descending priority. If parameter sort is
    //! true, their pairs are sorted by descending absolute values of their
    //! coefficients. Levels are optimized one after the other if there are
    //! guards.
    [[nodiscard]] static auto create(Levels levels, bool sort, LevelGuards guards = {})
        -> std::unique_ptr<MinimizeConstraint, Destroy> {
        return std::unique_ptr<MinimizeConstraint, Destroy>{
            new MinimizeConstraint(std::move(levels), sort, std::move(guards))};
    }

    //! Create thread specific state for the constraint.
    [[nodiscard]] auto create_state() -> UniqueConstraintState override;

    //! Get the literal associated with the constraint.
    [[nodiscard]] auto literal() const -> lit_t override { return TRUE_LIT; }

    //! Get the levels ordered by descending priority.
    [[nodiscard]] auto levels() const -> Levels const & { return levels_; }

    //! Get the constraint as a single sum with coefficient vectors.
    //!
    //! The sum is only available if there is more than one level.
    [[nodiscard]] auto lex_co_vars() const -> LexCoVarVec const & { return lex_co_vars_; }

    //! Get the guards to optimize levels one after the other (if enabled).
    [[nodiscard]] auto guards() const -> LevelGuards const & { return guards_; }

    //! Get the current guard or 0 if there is none.
    [[nodiscard]] auto guard(MinimizeProgress const &progress) const -> lit_t;

    //! Update the given state to the current assignment and shared bound.
    //!
    //! Returns true if the state changed.
    [[nodiscard]] auto update(Clingo::Assignment const &ass, SharedBound &shared, MinimizeState &state) const -> bool;

    //! Get the next guard to make true.
    //!
    //! Guards have to be decided before all other literals to optimize levels
    //! one after the other. This includes the guards that are not used yet
    //! because the current level might turn out to be optimal at any time. The
    //! function returns 0 if there is no such guard.
    [[nodiscard]] auto decide(Clingo::Assignment const &ass, MinimizeState const &state) const -> lit_t;

  private:
    MinimizeConstraint(Levels levels, bool sort, LevelGuards guards);

    //! Combine the levels into one sum with coefficient vectors.
    void combine_levels_(bool sort);

    //! The levels of the constraint.
    Levels levels_;
    //! The values of the coefficient vectors.
    std::vector<LexCoefficient::Term> lex_terms_;
    //! The sum over all levels.
    LexCoVarVec lex_co_vars_;
    //! The guards to optimize levels one after the other.
    LevelGuards guards_;
};

//! Class to capture terms of form `a_0*x_0 + ... + a_n * x_n + fixed` in
//! distinct constraints.
class DistinctElement {
  public:
    //! Create a term.
    //!
    //! If parameter sort is true, pairs are sorted by descending absolute values
    //! of their coefficients.
    DistinctElement(CoVarVec co_vars, val_t fixed, bool sort);

    //! Get the fixed part of the term.
    [[nodiscard]] auto fixed() const -> val_t { return fixed_; }

    //! Check if the term is constant.
    [[nodiscard]] auto empty() const -> bool { return co_vars_.empty(); }

    //! Get the number of coefficient/variable pairs in the term.
    [[nodiscard]] auto size() const -> size_t { return co_vars_.size(); }

    //! Get an iterator to the first pair of the term.
    [[nodiscard]] auto begin() const -> CoVarVec::const_iterator { return co_vars_.begin(); }

    //! Get an iterator after the last pair of the term.
    [[nodiscard]] auto end() const -> CoVarVec::const_iterator { return co_vars_.end(); }

  private:
    //! The coefficient/variable pairs of the term.
    CoVarVec co_vars_;
    //! The fixed part of the term.
    val_t fixed_;
};

//! Class to capture distinct constraints.
class DistinctConstraint final : public AbstractConstraint {
  public:
    using Elements = std::vector<std::pair<CoVarVec, val_t>>;

    //! Create a new distinct constraint.
    [[nodiscard]] static auto create(lit_t lit, Elements elements, bool sort)
        -> std::unique_ptr<DistinctConstraint, Destroy> {
        return std::unique_ptr<DistinctConstraint, Destroy>{new DistinctConstraint(lit, std::move(elements), sort)};
    }

    //! Create thread specific state for the constraint.
    [[nodiscard]] auto create_state() -> UniqueConstraintState override;

    //! Get the literal associated with the constraint.
    [[nodiscard]] auto literal() const -> lit_t override { return lit_; }

    //! Get the number of elements in the constraint.
    [[nodiscard]] auto size() const -> size_t { return elements_.size(); }

    //! Access the i-th element.
    [[nodiscard]] auto operator[](size_t i) const -> DistinctElement const & { return elements_[i]; }

    //! Get an iterator to the first element of the constraint.
    [[nodiscard]] auto begin() const -> std::vector<DistinctElement>::const_iterator { return elements_.begin(); }

    //! Get an iterator after the last element of the constraint.
    [[nodiscard]] auto end() const -> std::vector<DistinctElement>::const_iterator { return elements_.end(); }

  private:
    DistinctConstraint(lit_t lit, Elements elements, bool sort);

    //! Solver literal associated with the constraint.
    lit_t lit_;
    //! The elements of the constraint.
    std::vector<DistinctElement> elements_;
};

//! Class to capture disjoint constraints.
//!
//! The elements are pairs of lengths of intervals and variables.
class DisjointConstraint final : public CoVarConstraint<DisjointConstraint> {
  public:
    //! Create a new disjoint constraint.
    [[nodiscard]] static auto create(lit_t lit, CoVarVec const &elems) -> std::unique_ptr<DisjointConstraint, Destroy> {
        return create_(elems, false, lit);
    }

    //! Create thread specific state for the constraint.
    [[nodiscard]] auto create_state() -> UniqueConstraintState override;

    //! Get the literal associated with the constraint.
    [[nodiscard]] auto literal() const -> lit_t override { return lit_; }

  private:
    friend class CoVarConstraint<DisjointConstraint>;

    explicit DisjointConstraint(lit_t lit) : lit_{lit} {}

    //! Solver literal associated with the constraint.
    lit_t lit_;
};

} // namespace Clingcon
