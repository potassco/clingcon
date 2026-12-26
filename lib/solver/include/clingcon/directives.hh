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

#ifndef CLINGCON_DIRECTIVES_H
#define CLINGCON_DIRECTIVES_H

#include <clingcon/types.hh>

#include <clingo/propagate.hh>
#include <clingo/symbol.hh>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

//! @file clingcon/directives.hh
//! This module handles directives to select variables and values to decide on.
//!
//! Directives affect the search but not the solutions.
//!
//! @author Roland Kaminski

namespace Clingcon {

class VarState;

//! A key to order variables.
struct DirectiveKey {
    //! The available keys.
    enum class Type : uint8_t {
        Number, //!< a fixed number
        Size,   //!< the number of values between the current bounds
        Min,    //!< the current lower bound
        Max,    //!< the current upper bound
    };

    Type type;   //!< the type of the key
    val_t value; //!< the number or a factor for the other keys
};

//! The values to try first.
enum class DirectiveTarget : uint8_t {
    None,      //!< split the domain using the sign of the order literal
    Min,       //!< the smallest value
    Max,       //!< the largest value
    LowerHalf, //!< the lower half of the domain
    UpperHalf, //!< the upper half of the domain
    Value,     //!< the values closest to a given one
};

//! A directive to decide on a variable.
//!
//! Without keys, the variable is selected by the solver and the directive just
//! affects its value.
//!
//! Directives do not introduce variables. They are inactive as long as there is
//! no variable with the given name.
struct Directive {
    int level;                      //!< directives with higher levels are considered first
    Clingo::Symbol name;            //!< the name of the variable
    std::vector<DirectiveKey> keys; //!< keys to order variables on the same level
    DirectiveTarget target;         //!< the values to try first
    val_t value;                    //!< the value for DirectiveTarget::Value
    std::vector<lit_t> condition;   //!< the directive is active if all literals are true
    var_t var{INVALID_VAR};         //!< the variable to decide on

    //! Get the order literal to decide on.
    //!
    //! The result is a value together with the truth value the corresponding
    //! literal should have. The variable must not be assigned.
    [[nodiscard]] auto decision(VarState const &vs) const -> std::pair<val_t, bool>;
};

//! A set of directives shared among solvers.
class Directives {
  public:
    //! Add a directive.
    //!
    //! Directives without keys and values to try first are dropped because they
    //! have no effect.
    //!
    //! Throws if the keys do not match the ones of other directives on the same
    //! level. Directives without keys are not compared with others.
    void add(Directive directive);

    //! Look up variables using the given function and sort the directives.
    //!
    //! This has to be called on the top level. Directives that cannot become
    //! active anymore are removed.
    //!
    //! Directives with keys come first followed by the ones without. Both are
    //! sorted by level and then by the names of variables.
    void prepare(std::function<std::optional<var_t>(Clingo::Symbol const &)> const &get_index,
                 Clingo::Assignment const &assignment);

    //! Get the directives.
    [[nodiscard]] auto elements() const -> std::span<Directive const> { return elements_; }

  private:
    std::vector<Directive> elements_;               //!< the directives
    std::map<int, std::vector<DirectiveKey>> keys_; //!< the keys on each level
};

//! The state of the directives in a solver.
//!
//! The best directive with keys is determined using a tournament tree. Each
//! directive is a leaf and each inner node contains the better one of its two
//! children. If the bounds of a variable change, then just the nodes on the
//! paths from its leaves to the root have to be updated. The tree is stored in
//! an array where the children of node `i` are at indices `2*i` and `2*i+1`.
class DirectiveState {
  public:
    //! Initialize the state on the top level.
    //!
    //! The directives must be sorted and have to outlive the state.
    void init(std::span<Directive const> directives, Clingo::Assignment const &assignment);

    //! Inform the state that a bound of the given variable changed.
    void mark_changed(var_t var) {
        if (var < occurrences_.size()) {
            for (auto index : occurrences_[var]) {
                mark_(index);
            }
        }
    }

    //! Inform the state that a literal became true.
    void propagate(lit_t lit, level_t level) {
        if (!conditions_.empty()) {
            propagate_(lit, level);
        }
    }

    //! Undo changes on the given and higher levels.
    void undo(level_t level) {
        for (; !trail_.empty() && trail_.back().first >= level; trail_.pop_back()) {
            undo_(*trail_.back().second);
        }
    }

    //! Get the best active directive with keys whose variable is not assigned.
    //!
    //! Returns a null pointer if there is none.
    [[nodiscard]] auto select(std::span<VarState const> vars) -> Directive const * {
        return num_leaves_ > 0 ? select_(vars) : nullptr;
    }

    //! Get the first active directive without keys for the given variable.
    //!
    //! Returns a null pointer if there is none.
    [[nodiscard]] auto find(var_t var) const -> Directive const *;

    //! Check that the state is consistent with the given variables and
    //! assignment.
    //!
    //! This function is meant for debugging and throws a logic error if there is
    //! an inconsistency. It must be called right after selecting a directive.
    void check(std::span<VarState const> vars, Clingo::Assignment const &assignment);

  private:
    using index_t = uint32_t;
    static constexpr auto NONE = static_cast<index_t>(-1);

    //! A literal in the conditions of directives.
    struct Condition {
        bool holds{false};            //!< whether the literal is known to be true
        std::vector<index_t> indices; //!< the affected directives
    };

    //! See DirectiveState::propagate.
    void propagate_(lit_t lit, level_t level);

    //! Reset a condition when backtracking.
    void undo_(Condition &condition);

    //! See DirectiveState::select.
    [[nodiscard]] auto select_(std::span<VarState const> vars) -> Directive const *;

    //! Mark a directive to be updated before the next selection.
    void mark_(index_t index) {
        if (index < num_leaves_ && !marked_[index]) {
            marked_[index] = true;
            changed_.emplace_back(index);
        }
    }

    //! Update a leaf using the state of the associated variable.
    void update_leaf_(index_t index, std::span<VarState const> vars);

    //! Update an inner node of the tree.
    void update_node_(size_t node) { tree_[node] = better_(tree_[2 * node], tree_[(2 * node) + 1]); }

    //! Get the better one of two directives.
    [[nodiscard]] auto better_(index_t a, index_t b) const -> index_t;

    //! Get the values to compare the given directive.
    [[nodiscard]] auto values_at_(index_t index) -> std::span<sum_t> {
        return std::span{values_}.subspan(index * num_values_, num_values_);
    }
    [[nodiscard]] auto values_at_(index_t index) const -> std::span<sum_t const> {
        return std::span{values_}.subspan(index * num_values_, num_values_);
    }

    std::span<Directive const> directives_;              //!< the sorted directives
    std::vector<std::vector<index_t>> occurrences_;      //!< map from variables to directives
    std::unordered_map<lit_t, Condition> conditions_;    //!< map from literals to directives
    std::vector<uint32_t> unmet_;                        //!< the number of literals not known to be true
    std::vector<std::pair<level_t, Condition *>> trail_; //!< conditions to reset when backtracking
    std::vector<index_t> tree_;                          //!< the tournament tree
    std::vector<sum_t> values_;                          //!< the level and values of the keys of each leaf
    std::vector<index_t> changed_;                       //!< the leaves to update
    std::vector<bool> marked_;                           //!< whether a leaf is in the above vector
    size_t num_leaves_{0};                               //!< the number of directives with keys
    size_t num_values_{0};                               //!< the number of values for each leaf
};

} // namespace Clingcon

#endif // CLINGCON_DIRECTIVES_H
