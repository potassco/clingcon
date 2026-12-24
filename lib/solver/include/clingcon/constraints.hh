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

#include <clingcon/solver.hh>

#include <clingo/core.hh>

#include <algorithm>
#include <memory>
#include <span>

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4200)
#else
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#endif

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
    [[nodiscard]] auto has_co_c() const -> bool { return co_b_ != 0; }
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

//! Class to capture minimize constraints of form `a_0*x_0 + ... + a_n * x_n + adjust`.
class MinimizeConstraint final : public CoVarConstraint<MinimizeConstraint> {
  public:
    //! Create a new minimize constraint.
    [[nodiscard]] static auto create(val_t adjust, CoVarVec const &elems, bool sort)
        -> std::unique_ptr<MinimizeConstraint, Destroy> {
        return create_(elems, sort, adjust);
    }

    //! Create thread specific state for the constraint.
    [[nodiscard]] auto create_state() -> UniqueConstraintState override;

    //! Get the literal associated with the constraint.
    [[nodiscard]] auto literal() const -> lit_t override { return TRUE_LIT; }

    //! Get the adjustment of the constraint.
    [[nodiscard]] auto adjust() const -> val_t { return adjust_; }

  private:
    friend class CoVarConstraint<MinimizeConstraint>;

    explicit MinimizeConstraint(val_t adjust) : adjust_{adjust} {}

    //! Integer adjustment of the constraint.
    val_t adjust_;
};

class DistinctElement {
  public:
#ifdef _MSC_VER
    DistinctElement() : fixed_{0}, size_{0}, elements_{nullptr} {}
#endif
    DistinctElement(val_t fixed, size_t size, co_var_t *elements, bool sort);

    //! Get the fixed part of the term.
    [[nodiscard]] auto fixed() const -> val_t { return fixed_; }

    //! Check if the element is constant.
    [[nodiscard]] auto empty() const -> bool { return size_ == 0; }

    //! Get the number of elements in the constraint.
    [[nodiscard]] auto size() const -> size_t { return size_; }

    //! Access the i-th element.
    [[nodiscard]] auto operator[](size_t i) const -> co_var_t const & {
        return elements_[i]; // NOLINT
    }

    //! Pointer to the first element of the constraint.
    [[nodiscard]] auto begin() const -> co_var_t * { return elements_; }

    //! Pointer after the last element of the constraint.
    [[nodiscard]] auto end() const -> co_var_t * {
        return elements_ + size_; // NOLINT
    }

  private:
    val_t fixed_;
    uint32_t size_;
    co_var_t *elements_;
};

//! Class to capture distinct constraints.
class DistinctConstraint final : public AbstractConstraint {
  public:
    using Elements = std::vector<std::pair<CoVarVec, val_t>>;

    //! Create a new distinct constraint.
    [[nodiscard]] static auto create(lit_t lit, Elements const &elements, bool sort)
        -> std::unique_ptr<DistinctConstraint, Destroy>;

    void destroy() override {
        DistinctConstraint::~DistinctConstraint();
        operator delete(this);
    }

    DistinctConstraint(DistinctConstraint &&) = delete;

    //! Create thread specific state for the constraint.
    [[nodiscard]] auto create_state() -> UniqueConstraintState override;

    //! Get the literal associated with the constraint.
    [[nodiscard]] auto literal() const -> lit_t override { return lit_; }

    //! Get the number of elements in the constraint.
    [[nodiscard]] auto size() const -> size_t { return size_; }

    //! Access the i-th element.
    [[nodiscard]] auto operator[](size_t i) const -> DistinctElement const & {
        return elements_[i]; // NOLINT
    }

    //! Pointer to the first element of the constraint.
    [[nodiscard]] auto begin() const -> DistinctElement const * {
        return elements_; // NOLINT
    }

    //! Pointer after the last element of the constraint.
    [[nodiscard]] auto end() const -> DistinctElement const * {
        return elements_ + size_; // NOLINT
    }

  private:
    DistinctConstraint(lit_t lit, Elements const &elements, bool sort);

    //! Solver literal associated with the constraint.
    lit_t lit_;
    //! The elements of the distinct constraint.
    uint32_t size_;
    //! List of integer/string pairs representing coefficient and variable.
    DistinctElement elements_[]; // NOLINT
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

#ifdef _MSC_VER
#pragma warning(pop)
#else
#pragma GCC diagnostic pop
#endif
