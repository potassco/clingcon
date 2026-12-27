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

#include "clingcon/rewriting.hh"
#include "clingcon/types.hh"

#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace Clingcon {

namespace {

void check_syntax(bool condition, char const *message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

//! Negate a relation symbol.
auto negate_relation(std::string_view op) -> std::string_view {
    if (op == "=") {
        return "!=";
    }
    if (op == "!=") {
        return "=";
    }
    if (op == "<") {
        return ">=";
    }
    if (op == "<=") {
        return ">";
    }
    if (op == ">") {
        return "<=";
    }
    if (op == ">=") {
        return "<";
    }
    throw std::runtime_error("Invalid Syntax: unexpected relation");
}

//! Match if the given node represents a constant with the given name.
template <typename... Views> auto match_constant(Clingo::AST::Node const &ast, Views... names) -> bool {
    using namespace Clingo::AST;
    switch (ast.type()) {
        case NodeType::term_symbolic: {
            return (ast.symbol(Attribute::symbol).match(names, 0) || ...);
        }
        case NodeType::term_function: {
            check_syntax(ast.number(Attribute::external) == 0,
                         "Invalid Syntax: theory atom names must not be external");
            if (((ast.string(Attribute::name) != names) && ...)) {
                return false;
            }
            auto pool = ast.nodes(Attribute::pool);
            check_syntax(pool.size() == 1, "Invalid Syntax: theory atom names must not contain pools");
            return pool.front().nodes(Attribute::arguments).empty();
        }
        default: {
            return false;
        }
    }
}

//! Shift constraints in integrity constraints to the head.
//!
//! Moves the first (nonlinear) sum or difference constraint in the body of an
//! integrity constraint into its head.
auto shift_rule(Clingo::Library const &lib, Clingo::AST::Node ast) -> Clingo::AST::Node {
    using namespace Clingo::AST;
    if (ast.type() != NodeType::statement_rule) {
        return ast;
    }
    auto head = ast.node(Attribute::head);
    if (head.type() != NodeType::head_simple_literal) {
        return ast;
    }
    auto lit = head.node(Attribute::literal);
    if (lit.type() != NodeType::literal_boolean) {
        return ast;
    }
    auto sign = lit.number(Attribute::sign);
    auto value = lit.number(Attribute::value);
    if ((value == 0 && sign == Sign::single) || (value == 1 && sign != Sign::single)) {
        return ast;
    }

    auto body = ast.nodes(Attribute::body);
    for (auto it = body.begin(), ie = body.end(); it != ie; ++it) {
        auto lit = *it;
        if (lit.type() != NodeType::body_theory_atom) {
            continue;
        }
        auto name = lit.node(Attribute::name);
        if (!match_constant(name, "sum", "nsum", "diff")) {
            continue;
        }
        auto elems = lit.nodes(Attribute::elements);
        auto guard = lit.optional_node(Attribute::right);
        if (!guard.has_value()) {
            // reported when parsing the ground atom
            continue;
        }
        if (lit.number(Attribute::sign) != Sign::single) {
            // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
            guard = guard->update<NodeType::theory_right_guard>(lib, [&]<Attribute Attr>() -> auto {
                if constexpr (Attr == Attribute::theory_operator) {
                    return negate_relation(guard->string(Attribute::theory_operator));
                }
            });
        }
        body.erase(it);
        return ast.update<NodeType::statement_rule>(lib, [&]<Attribute Attr>() -> auto {
            if constexpr (Attr == Attribute::head) {
                return Node::create<NodeType::head_theory_atom>(lib, lit.location(Attribute::location), name, elems,
                                                                guard);
            }
            if constexpr (Attr == Attribute::body) {
                return std::move(body);
            }
        });
    }
    return ast;
}

//! Tag terms depending on whether they occur in heads or bodies.
auto tag_terms(Clingo::Library const &lib, Clingo::AST::Node const &ast, std::string_view tag) -> Clingo::AST::Node {
    using namespace Clingo::AST;
    auto tag_string = [tag](std::string_view str) -> std::string {
        auto res = std::string{"__"};
        res.reserve(res.size() + str.size() + tag.size());
        res += str;
        res += tag;
        return res;
    };
    if (ast.type() == NodeType::term_symbolic) {
        auto term = ast.symbol(Attribute::symbol);
        auto sym = Clingo::Function(lib, tag_string(term.name()), {});
        return Node::create<NodeType::term_symbolic>(lib, ast.location(Attribute::location), sym);
    }
    if (ast.type() == NodeType::term_function) {
        return ast.update<NodeType::term_function>(lib, [&]<Attribute Attr>() -> auto {
            if constexpr (Attr == Attribute::name) {
                return tag_string(ast.string(Attribute::name));
            }
        });
    }
    throw std::runtime_error("Invalid Syntax: unexpected theory atom name");
}

using VarSet = std::set<std::string_view>;

//! Collect the names of all variables except for anonymous ones.
void collect_variables(VarSet &vars, Clingo::AST::Node const &ast) {
    using namespace Clingo::AST;
    if (ast.type() == NodeType::term_variable || ast.type() == NodeType::theory_term_variable) {
        if (ast.number(Attribute::anonymous) == 0) {
            vars.emplace(ast.string(Attribute::name));
        }
    } else {
        ast.accept([&vars](Node const &child) -> void { collect_variables(vars, child); });
    }
}

auto collect_variables(std::span<Clingo::AST::Node const> nodes) -> VarSet {
    VarSet vars;
    for (auto const &node : nodes) {
        collect_variables(vars, node);
    }
    return vars;
}

// NOTE: msvc cannot handle nested templated lambdas
template <Clingo::AST::NodeType N> struct Update {
    template <Clingo::AST::Attribute attr> auto operator()() const {
        using namespace Clingo::AST;
        if constexpr (attr == Attribute::name) {
            return tag_terms(lib, term, N == NodeType::body_theory_atom ? "_b" : "_h");
        }
    }
    Clingo::Library const &lib;    // NOLINT
    Clingo::AST::Node const &term; // NOLINT
};

//! Unpool literals and terms.
class Unpooler {
  public:
    explicit Unpooler(Clingo::Library const &lib) : lib_{&lib} {}

    //! Unpool a sequence of nodes into all combinations of unpooled nodes.
    [[nodiscard]] auto unpool(std::span<Clingo::AST::Node const> nodes) const
        -> std::vector<std::vector<Clingo::AST::Node>> {
        using namespace Clingo::AST;
        std::vector<std::vector<Node>> result(1);
        for (auto const &node : nodes) {
            auto unpooled = unpool(node);
            std::vector<std::vector<Node>> next;
            next.reserve(result.size() * unpooled.size());
            for (auto const &partial : result) {
                for (auto const &elem : unpooled) {
                    next.emplace_back(partial);
                    next.back().emplace_back(elem);
                }
            }
            result = std::move(next);
        }
        return result;
    }

    //! Unpool a single node.
    [[nodiscard]] auto unpool(Clingo::AST::Node const &node) const -> std::vector<Clingo::AST::Node> {
        using namespace Clingo::AST;
        auto const &lib = *lib_;
        std::vector<Node> result;
        switch (node.type()) {
            case NodeType::argument_tuple: {
                for (auto const &args : unpool(node.nodes(Attribute::arguments))) {
                    result.emplace_back(Node::create<NodeType::argument_tuple>(lib, args));
                }
                break;
            }
            case NodeType::right_guard: {
                for (auto const &term : unpool(node.node(Attribute::term))) {
                    result.emplace_back(node.update<NodeType::right_guard>(lib, [&]<Attribute Attr>() -> auto {
                        if constexpr (Attr == Attribute::term) {
                            return term;
                        }
                    }));
                }
                break;
            }
            case NodeType::term_function: {
                for (auto const &pool : node.nodes(Attribute::pool)) {
                    for (auto const &args : unpool(pool)) {
                        result.emplace_back(node.update<NodeType::term_function>(lib, [&]<Attribute Attr>() -> auto {
                            if constexpr (Attr == Attribute::pool) {
                                return std::vector{args};
                            }
                        }));
                    }
                }
                break;
            }
            case NodeType::term_format_string: {
                for (auto const &fields : unpool(node.nodes(Attribute::elements))) {
                    result.emplace_back(node.update<NodeType::term_format_string>(lib, [&]<Attribute Attr>() -> auto {
                        if constexpr (Attr == Attribute::elements) {
                            return fields;
                        }
                    }));
                }
                break;
            }
            case NodeType::format_field_expression: {
                for (auto const &term : unpool(node.node(Attribute::left))) {
                    result.emplace_back(
                        node.update<NodeType::format_field_expression>(lib, [&]<Attribute Attr>() -> auto {
                            if constexpr (Attr == Attribute::left) {
                                return term;
                            }
                        }));
                }
                break;
            }
            case NodeType::term_absolute: {
                for (auto const &pool : node.nodes(Attribute::pool)) {
                    for (auto const &term : unpool(pool)) {
                        result.emplace_back(node.update<NodeType::term_absolute>(lib, [&]<Attribute Attr>() -> auto {
                            if constexpr (Attr == Attribute::pool) {
                                return std::vector{term};
                            }
                        }));
                    }
                }
                break;
            }
            case NodeType::term_tuple: {
                for (auto const &pool : node.nodes(Attribute::pool)) {
                    for (auto const &args : unpool(pool)) {
                        result.emplace_back(node.update<NodeType::term_tuple>(lib, [&]<Attribute Attr>() -> auto {
                            if constexpr (Attr == Attribute::pool) {
                                return std::vector{args};
                            }
                        }));
                    }
                }
                break;
            }
            case NodeType::term_unary_operation: {
                for (auto const &rhs : unpool(node.node(Attribute::right))) {
                    result.emplace_back(node.update<NodeType::term_unary_operation>(lib, [&]<Attribute Attr>() -> auto {
                        if constexpr (Attr == Attribute::right) {
                            return rhs;
                        }
                    }));
                }
                break;
            }
            case NodeType::term_binary_operation: {
                for (auto const &lhs : unpool(node.node(Attribute::left))) {
                    for (auto const &rhs : unpool(node.node(Attribute::right))) {
                        result.emplace_back(
                            node.update<NodeType::term_binary_operation>(lib, [&]<Attribute Attr>() -> auto {
                                if constexpr (Attr == Attribute::left) {
                                    return lhs;
                                }
                                if constexpr (Attr == Attribute::right) {
                                    return rhs;
                                }
                            }));
                    }
                }
                break;
            }
            case NodeType::literal_comparison: {
                for (auto const &lhs : unpool(node.node(Attribute::left))) {
                    for (auto const &rhs : unpool(node.nodes(Attribute::right))) {
                        result.emplace_back(
                            node.update<NodeType::literal_comparison>(lib, [&]<Attribute Attr>() -> auto {
                                if constexpr (Attr == Attribute::left) {
                                    return lhs;
                                }
                                if constexpr (Attr == Attribute::right) {
                                    return rhs;
                                }
                            }));
                    }
                }
                break;
            }
            case NodeType::literal_symbolic: {
                for (auto const &atom : unpool(node.node(Attribute::atom))) {
                    result.emplace_back(node.update<NodeType::literal_symbolic>(lib, [&]<Attribute Attr>() -> auto {
                        if constexpr (Attr == Attribute::atom) {
                            return atom;
                        }
                    }));
                }
                break;
            }
            default: {
                // nodes without pools
                result.emplace_back(node);
                break;
            }
        }
        return result;
    }

  private:
    Clingo::Library const *lib_;
};

//! Replace intervals, external functions, and anonymous variables in positive
//! literals in the condition of an element by fresh variables.
//!
//! Intervals and external functions are bound by additional comparisons. This
//! way, the fresh variables can be added to the tuple of the element. Their
//! names do not occur in the given statement.
auto lift(Clingo::Library const &lib, Clingo::AST::Node const &stm, Clingo::AST::Node const &elem)
    -> Clingo::AST::Node {
    using namespace Clingo::AST;
    std::vector<Node> lifted;
    std::optional<VarSet> used;
    int number = 0;
    bool positive = false;
    auto fresh = [&](Node const &node) -> Node {
        if (!used.has_value()) {
            collect_variables(used.emplace(), stm);
        }
        std::string name;
        do {
            name = "__CLINGCON_" + std::to_string(number++);
        } while (used->contains(name));
        return Node::create<NodeType::term_variable>(lib, node.location(Attribute::location), name, false);
    };
    Transformer trans = [&](Node const &node) -> std::optional<Node> {
        auto type = node.type();
        auto sub = node.accept(lib, trans);
        auto const &cur = sub.has_value() ? *sub : node;
        if ((type == NodeType::term_binary_operation &&
             cur.number(Attribute::operator_type) == BinaryOperator::interval) ||
            (type == NodeType::term_function && cur.number(Attribute::external) == 1)) {
            auto var = fresh(cur);
            auto guard = std::vector{Node::create<NodeType::right_guard>(lib, Clingo::AST::Relation::equal, cur)};
            lifted.emplace_back(Node::create<NodeType::literal_comparison>(lib, cur.location(Attribute::location),
                                                                           Sign::no_sign, var, guard));
            return var;
        }
        if (positive && type == NodeType::term_variable && cur.number(Attribute::anonymous) == 1) {
            return fresh(cur);
        }
        return sub;
    };
    auto condition = elem.nodes(Attribute::condition);
    bool changed = false;
    for (auto &lit : condition) {
        positive = lit.type() == NodeType::literal_symbolic && lit.number(Attribute::sign) == Sign::no_sign;
        if (auto res = trans(lit); res.has_value()) {
            lit = *res;
            changed = true;
        }
    }
    if (!changed) {
        return elem;
    }
    condition.insert(condition.end(), lifted.begin(), lifted.end());
    return elem.update<NodeType::theory_atom_element>(lib, [&]<Attribute Attr>() -> auto {
        if constexpr (Attr == Attribute::condition) {
            return condition;
        }
    });
}

//! Rewrite the elements of a theory atom to obtain multiset semantics.
//!
//! Since the elements of theory atoms form a set, the grounder merges
//! identical elements. To count each element and each of its ground instances
//! separately, the index of the element and the variables of its condition
//! not occurring in its term are appended to its tuple. Pools in conditions
//! are unpooled before and intervals, external functions, and anonymous
//! variables are replaced by named variables.
//!
//! Furthermore, the grounder merges identical theory atoms. For objective
//! directives, the directive number and the parameters of the program part
//! are appended to the tuples to keep directives and instances of program
//! parts apart.
template <Clingo::AST::NodeType T>
auto rewrite_elements(Clingo::Library const &lib, Clingo::AST::Node const &stm, Clingo::AST::Node const &atom,
                      std::optional<size_t> directive, std::span<std::string const> params) -> Clingo::AST::Node {
    using namespace Clingo::AST;
    auto unpooler = Unpooler{lib};
    std::vector<Node> elems;
    for (auto const &elem : atom.nodes(Attribute::elements)) {
        for (auto const &condition : unpooler.unpool(elem.nodes(Attribute::condition))) {
            elems.emplace_back(
                lift(lib, stm, elem.update<NodeType::theory_atom_element>(lib, [&]<Attribute Attr>() -> auto {
                    if constexpr (Attr == Attribute::condition) {
                        return condition;
                    }
                })));
        }
    }
    bool enumerate = elems.size() > 1;
    for (size_t i = 0; i < elems.size(); ++i) {
        auto &elem = elems[i];
        auto tuple = elem.nodes(Attribute::tuple);
        check_syntax(tuple.size() == 1, "Invalid Syntax: theory elements must consist of a single term");
        auto vars = collect_variables(elem.nodes(Attribute::condition));
        for (auto const &name : collect_variables(tuple)) {
            vars.erase(name);
        }
        if (!enumerate && vars.empty() && !directive.has_value()) {
            continue;
        }
        auto loc = tuple.front().location(Attribute::location);
        if (directive.has_value()) {
            tuple.emplace_back(
                Node::create<NodeType::theory_term_symbolic>(lib, loc, Clingo::Number(safe_cast<int>(*directive))));
            for (auto const &param : params) {
                tuple.emplace_back(
                    Node::create<NodeType::theory_term_symbolic>(lib, loc, Clingo::Function(lib, param, {})));
            }
        }
        if (enumerate) {
            tuple.emplace_back(
                Node::create<NodeType::theory_term_symbolic>(lib, loc, Clingo::Number(safe_cast<int>(i))));
        }
        for (auto const &name : vars) {
            tuple.emplace_back(Node::create<NodeType::theory_term_variable>(lib, loc, name, false));
        }
        elem = elem.update<NodeType::theory_atom_element>(lib, [&]<Attribute Attr>() -> auto {
            if constexpr (Attr == Attribute::tuple) {
                return tuple;
            }
        });
    }
    return atom.template update<T>(lib, [&]<Attribute Attr>() -> auto {
        if constexpr (Attr == Attribute::elements) {
            return elems;
        }
    });
}

//! Tag sum-like theory atoms and rewrite the elements of theory atoms to
//! obtain multiset semantics.
template <Clingo::AST::NodeType T>
auto rewrite_atom(Clingo::Library const &lib, Clingo::AST::Node const &stm, Clingo::AST::Node const &atom,
                  RewriteState &state) -> std::optional<Clingo::AST::Node> {
    auto term = atom.node(Clingo::AST::Attribute::name);
    if (!match_constant(term, "sum", "nsum", "diff", "distinct", "disjoint", "minimize", "maximize")) {
        return std::nullopt;
    }
    auto directive = std::optional<size_t>{};
    if (match_constant(term, "minimize", "maximize")) {
        directive = state.directives++;
    }
    auto res = rewrite_elements<T>(lib, stm, atom, directive, state.params);
    if (match_constant(term, "sum", "nsum", "diff")) {
        res = res.template update<T>(lib, Update<T>{lib, term});
    }
    return res;
}

//! Rewrite all theory atoms in head and body.
auto rewrite_theory(Clingo::Library const &lib, Clingo::AST::Node const &stm, RewriteState &state)
    -> std::optional<Clingo::AST::Node> {
    using namespace Clingo::AST;
    using T = NodeType;
    Transformer trans = [&](Clingo::AST::Node const &ast) -> std::optional<Node> {
        if (ast.type() == T::body_theory_atom) {
            return rewrite_atom<T::body_theory_atom>(lib, stm, ast, state);
        }
        if (ast.type() == T::head_theory_atom) {
            return rewrite_atom<T::head_theory_atom>(lib, stm, ast, state);
        }
        return ast.accept(lib, trans);
    };
    return trans(stm);
}

} // namespace

void transform(Clingo::Library const &lib, Clingo::AST::Node const &ast, RewriteState &state, NodeCallback const &cb,
               bool shift) {
    if (ast.type() == Clingo::AST::NodeType::statement_program) {
        auto params = ast.strings(Clingo::AST::Attribute::arguments);
        state.params.assign(params.begin(), params.end());
    }
    std::optional<Clingo::AST::Node> res;
    try {
        if (shift) {
            res = shift_rule(lib, ast);
        }
        if (auto x = rewrite_theory(lib, res ? *res : ast, state)) {
            res = std::move(x);
        }
    } catch (std::runtime_error const &e) {
        throw std::runtime_error(ast.location(Clingo::AST::Attribute::location).to_string() + ": " + e.what());
    }
    cb(res ? *std::move(res) : ast);
}

} // namespace Clingcon
