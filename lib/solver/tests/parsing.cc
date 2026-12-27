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

#include "clingcon/parsing.hh"
#include "clingcon/rewriting.hh"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>

#include <clingo/ast.hh>
#include <clingo/control.hh>
#include <map>
#include <sstream>
#include <string_view>

namespace Clingcon {

namespace {

class TestBuilder : public Clingcon::AbstractConstraintBuilder {
  public:
    explicit TestBuilder(std::ostringstream &oss) : oss_{oss} {}
    TestBuilder(TestBuilder const &) = delete;
    TestBuilder(TestBuilder &&) = delete;
    auto operator=(TestBuilder const &) -> TestBuilder & = delete;
    auto operator=(TestBuilder &&) -> TestBuilder & = delete;
    ~TestBuilder() override = default;

    auto solver_literal(std::optional<lit_t> literal) -> lit_t override { return literal ? 2 : 1; }

    auto add_value(lit_t lit, var_t var, val_t value) -> bool override {
        oss_ << lit << " <-> " << vars_[var] << " = " << value << ".";
        return true;
    }

    void add_equality(CoVarVec const & /*elems*/, val_t /*rhs*/) override {}

    auto is_true(lit_t literal) -> bool override { return literal == 1; }

    auto value(lit_t literal) -> std::optional<bool> override {
        if (literal == 1) {
            return true;
        }
        if (literal == -1) {
            return false;
        }
        return std::nullopt;
    }

    auto add_literal() -> lit_t override { return ++literals_; }

    auto add_clause(Clingo::SolverLiteralSpan clause) -> bool override {
        bool sep{false};
        oss_ << "{ ";
        for (auto const &lit : clause) {
            oss_ << (sep ? ", " : "") << lit;
            sep = true;
        }
        oss_ << " }.";
        return true;
    }

    void add_show() override {
        if (!show_) {
            oss_ << "#show.";
            show_ = true;
        }
    }

    void show_signature(std::string_view name, size_t arity) override {
        oss_ << "#show " << name << "/" << arity << ".";
    }

    void show_variable(Clingo::Symbol name) override { oss_ << "#show " << name << "."; }

    auto add_variable(Clingo::Symbol var) -> var_t override {
        auto it = std::ranges::find(vars_, var);
        if (it == vars_.end()) {
            vars_.emplace_back(var);
            return static_cast<var_t>(vars_.size() - 1);
        }
        return static_cast<var_t>(it - vars_.begin());
    }

    auto add_constraint(lit_t lit, CoVarVec const &elems, val_t rhs, bool strict) -> bool override {
        oss_ << lit << (strict ? " <> " : " -> ");
        bool sep{false};
        for (auto const &[co, var] : elems) {
            oss_ << (sep ? " + " : "") << co << "*" << vars_[var];
            sep = true;
        }
        if (elems.empty()) {
            oss_ << "0";
        }
        oss_ << " <= " << rhs << ".";
        return true;
    }

    auto add_nonlinear(lit_t lit, val_t co_ab, var_t var_a, var_t var_b, val_t co_c, var_t var_c, val_t rhs,
                       bool strict) -> bool override {
        oss_ << lit << (strict ? " <> " : " -> ");
        if (co_ab != 0) {
            oss_ << co_ab << "*" << vars_[var_a] << "*" << vars_[var_b];
        }
        if (co_c != 0) {
            oss_ << (co_ab != 0 ? " + " : "") << co_c << "*" << vars_[var_c];
        }
        if (co_ab == 0 && co_c == 0) {
            oss_ << "0";
        }
        oss_ << " <= " << rhs << ".";
        return true;
    }

    void add_directive(Directive directive) override {
        oss_ << "#heuristic " << directive.name << "@" << directive.level;
        for (auto const &key : directive.keys) {
            oss_ << "," << static_cast<int>(key.type) << ":" << key.value;
        }
        oss_ << " " << static_cast<int>(directive.target) << ":" << directive.value;
        for (auto const &lit : directive.condition) {
            oss_ << " if " << lit;
        }
        oss_ << ".";
    }

    void add_minimize(val_t co, var_t var, int priority) override { minimize_.emplace_back(co, var, priority); }

    auto add_distinct(lit_t lit, std::vector<std::pair<CoVarVec, val_t>> const &elems) -> bool override {
        oss_ << lit << " -> ";
        bool sep{false};
        if (elems.size() > 1) {
            for (auto const &elem : elems) {
                if (sep) {
                    oss_ << " != ";
                }
                sep = true;
                bool plus{false};
                for (auto const &[co, var] : elem.first) {
                    oss_ << (plus ? " + " : "") << co << "*" << vars_[var];
                    plus = true;
                }
                if (elem.second != 0) {
                    oss_ << (plus ? " + " : "") << elem.second;
                }
            }
        } else {
            oss_ << "true";
        }
        oss_ << ".";
        return true;
    }

    auto add_disjoint(lit_t lit, DisjointElementVec const &elems) -> bool override {
        oss_ << lit << " -> ";
        bool sep{false};
        if (elems.size() > 1) {
            for (auto const &elem : elems) {
                if (sep) {
                    oss_ << " != ";
                }
                sep = true;
                if (elem.var == INVALID_VAR) {
                    oss_ << elem.offset;
                } else {
                    oss_ << vars_[elem.var];
                    if (elem.offset != 0) {
                        oss_ << (elem.offset > 0 ? "+" : "") << elem.offset;
                    }
                }
                oss_ << "@" << elem.weight;
            }
        } else {
            oss_ << "true";
        }
        oss_ << ".";
        return true;
    }

    auto add_dom(lit_t lit, var_t var, IntervalSet<val_t> const &elems) -> bool override {
        oss_ << lit << " -> " << vars_[var] << " = { ";
        bool sep{false};
        for (auto const &[l, r] : elems) {
            oss_ << (sep ? ", " : "") << l << ".." << r;
            sep = true;
        }
        oss_ << "}.";
        return true;
    }

    auto add_cond_var(var_t var, lit_t lit) -> std::pair<var_t, bool> override {
        auto [it, inserted] = cond_vars_.try_emplace({var, lit});
        if (inserted) {
            vars_.emplace_back(Clingo::Number(static_cast<int>(vars_.size()) + 1));
            it->second = static_cast<var_t>(vars_.size() - 1);
        }
        return {it->second, inserted};
    }

    void commit() {
        if (!minimize_.empty()) {
            oss_ << "#minimize { ";
            bool sep{false};
            for (auto const &[co, var, priority] : minimize_) {
                oss_ << (sep ? " + " : "") << co << "*" << vars_[var];
                if (priority != 0) {
                    oss_ << "@" << priority;
                }
                sep = true;
            }
            oss_ << " }.";
        }
    }

  private:
    std::ostringstream &oss_;
    bool show_{false};
    lit_t literals_{2};
    std::vector<Clingo::Symbol> vars_;
    std::map<std::pair<var_t, lit_t>, var_t> cond_vars_;
    std::vector<std::tuple<val_t, var_t, int>> minimize_;
};

struct Fixture {
    using sret = std::pair<CoVarVec, val_t>;

    static auto simplify(CoVarVec const &vec, bool drop_zero = true) -> sret {
        CoVarVec ret = vec;
        auto rhs = Clingcon::simplify(ret, drop_zero);
        return {ret, rhs};
    }

    [[nodiscard]] auto transform(std::string_view str, bool shift = true) const -> std::string {
        std::ostringstream oss;
        auto state = Clingcon::RewriteState{};
        Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
            Clingcon::transform(
                lib, stm, state,
                [&](Clingo::AST::Node const &stm) -> void {
                    if (stm.type() != Clingo::AST::NodeType::statement_program) {
                        oss << stm.to_string();
                    }
                },
                shift);
        });
        return oss.str();
    }

    [[nodiscard]] auto parse(std::string_view str) const -> std::string {
        Clingo::Control ctl{lib};
        ctl.parse_string(THEORY);
        {
            auto prg = Clingo::AST::Program{lib};
            auto state = Clingcon::RewriteState{};
            Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
                Clingcon::transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> void { prg.add(stm); }, true);
            });
            ctl.join(prg);
        }
        ctl.ground();

        auto oss = std::ostringstream{};
        auto bld = TestBuilder{oss};
        std::ignore = Clingcon::parse(lib, bld, ctl.base().theory());
        bld.commit();
        return oss.str();
    }

    Clingo::Library lib;
};

} // namespace

TEST_CASE_METHOD(Fixture, "parsing simplify") {
    REQUIRE(simplify({}) == sret({}, 0));
    REQUIRE(simplify({{1, 0}, {1, 1}}) == sret({{1, 0}, {1, 1}}, 0));
    REQUIRE(simplify({{1, INVALID_VAR}}) == sret({}, -1));
    REQUIRE(simplify({{0, 0}}) == sret({}, 0));
    REQUIRE(simplify({{0, 0}, {0, 0}}, false) == sret({{0, 0}}, 0));
    REQUIRE(simplify({{0, 0}, {1, INVALID_VAR}, {2, INVALID_VAR}, {3, 0}, {4, 0}}) == sret({{7, 0}}, -3));

    REQUIRE_THROWS_AS(simplify({{std::numeric_limits<int>::max(), 0}, {std::numeric_limits<int>::max(), 0}}),
                      std::overflow_error);
    REQUIRE_THROWS_AS(simplify({{std::numeric_limits<int>::min(), INVALID_VAR}}), std::overflow_error);
    // the difference between a sum and a bound has to be representable
    CoVarVec large;
    for (var_t var = 0; var != 8; ++var) {
        large.emplace_back(MAX_VAL, var);
    }
    large.emplace_back(15, 8);
    REQUIRE(simplify(large).first == large);
    large.back().first = 16;
    REQUIRE_THROWS_AS(simplify(large), std::underflow_error);
}

TEST_CASE_METHOD(Fixture, "parsing transform") {
    REQUIRE(transform("&sum{ } = 0 :- &sum{ } = 1.") == "&__sum_h { } = 0 :- &__sum_b { } = 1.");
    REQUIRE(transform(":- &sum{ } = 0.") == "&__sum_h { } != 0.");
    REQUIRE(transform(":- &sum{ } = 0, &sum{ } = 1.") == "&__sum_h { } != 0 :- &__sum_b { } = 1.");

    REQUIRE(transform(":- &nsum{ x*y } = 0.") == "&__nsum_h { x * y } != 0.");
    REQUIRE(transform("&sum{ X } = 0.") == "&__sum_h { X } = 0.");
    REQUIRE(transform("&sum{ X : p(X,Y) } = 0.") == "&__sum_h { X,Y: p(X,Y) } = 0.");
    REQUIRE(transform("&sum{ X : p(X,Y); X : q(X,Y) } = 0.") == "&__sum_h { X,0,Y: p(X,Y); X,1,Y: q(X,Y) } = 0.");
    REQUIRE(transform("&sum{ X : p(X,_) } = 0.") == "&__sum_h { X,__CLINGCON_0: p(X,__CLINGCON_0) } = 0.");
    REQUIRE(transform("&sum{ X : p(X,_) } = 0 :- q(__CLINGCON_0).") ==
            "&__sum_h { X,__CLINGCON_1: p(X,__CLINGCON_1) } = 0 :- q(__CLINGCON_0).");
    REQUIRE(transform("&sum{ x : p(X), not q(X,_) } = 0.") == "&__sum_h { x,X: p(X), not q(X,_) } = 0.");
    REQUIRE(transform("&sum { 1:p(1..10,X;Y) } <= 5.") ==
            "&__sum_h { 1,0,X,__CLINGCON_0: p(__CLINGCON_0,X), __CLINGCON_0=1..10; 1,1,Y: p(Y) } <= 5.");
    REQUIRE(transform("&sum { 1:1 < 1..10 < 15 } <= 5.") ==
            "&__sum_h { 1,__CLINGCON_0: 1<__CLINGCON_0<15, __CLINGCON_0=1..10 } <= 5.");
    REQUIRE(transform("&sum { X:p(@f) } <= 5.") ==
            "&__sum_h { X,__CLINGCON_0: p(__CLINGCON_0), __CLINGCON_0=@f } <= 5.");
    REQUIRE(transform("&sum { X:p((X;Y)+Z) } <= 5.") == "&__sum_h { X,0,Z: p(X+Z); X,1,Y,Z: p(Y+Z) } <= 5.");
    REQUIRE(transform("&sum { X:p(|X;Y|) } <= 5.") == "&__sum_h { X,0: p(|X|); X,1,Y: p(|Y|) } <= 5.");
    REQUIRE(transform("&sum { X:p(-(X;Y)) } <= 5.") == "&__sum_h { X,0: p(-X); X,1,Y: p(-Y) } <= 5.");
    REQUIRE(transform("&distinct{ p(Q) - p(P) : P < Q, P=1..o-1, Q=P+1..o }.") ==
            "&distinct { p(Q) - p(P),__CLINGCON_0,__CLINGCON_1: P<Q, P=__CLINGCON_0, Q=__CLINGCON_1, "
            "__CLINGCON_0=1..o-1, __CLINGCON_1=P+1..o }.");
}

TEST_CASE_METHOD(Fixture, "parsing sum head") {
    REQUIRE(parse("&sum { 7; 2**3 } >= 0.") == "2 -> 0 <= 15.");
    // rounding is the same as in clingo
    REQUIRE(parse("&sum { ((-7)/2)*x + ((-7)\\5)*y } <= 0**2.") == "2 -> -4*x + 3*y <= 0.");
    REQUIRE(parse("&sum { x; y; z } = 0.") == "2 -> 1*x + 1*y + 1*z <= 0."
                                              "2 -> -1*x + -1*y + -1*z <= 0.");
    REQUIRE(parse("&sum { x; y; z } != 0.") == "{ 3, 4, -2 }."
                                               "{ -3, -4 }."
                                               "{ 2, -3 }."
                                               "{ 2, -4 }."
                                               "3 -> 1*x + 1*y + 1*z <= -1."
                                               "4 -> -1*x + -1*y + -1*z <= -1.");
    REQUIRE(parse("&sum { x; y; z } <= 0.") == "2 -> 1*x + 1*y + 1*z <= 0.");
    REQUIRE(parse("&sum { x; y; z } < 0.") == "2 -> 1*x + 1*y + 1*z <= -1.");
    REQUIRE(parse("&sum { x; y; z } >= 0.") == "2 -> -1*x + -1*y + -1*z <= 0.");
    REQUIRE(parse("&sum { x; y; z } > 0.") == "2 -> -1*x + -1*y + -1*z <= -1.");
}

TEST_CASE_METHOD(Fixture, "parsing sum divisibility") {
    REQUIRE(parse("&sum { 4*x; 6*y } = 4.") == "2 -> 4*x + 6*y <= 4."
                                               "2 -> -4*x + -6*y <= -4.");
    // equality cannot hold
    REQUIRE(parse("&sum { 4*x; 6*y } = 3.") == "{ -2 }.");
    REQUIRE(parse("&sum { 4*x; 6*y } != 3.").empty());
    REQUIRE(parse("a :- &sum { 4*x; 6*y } = 3.") == "{ -2 }.");
    REQUIRE(parse("a :- &sum { 4*x; 6*y } != 3.") == "{ 2 }.");
}

TEST_CASE_METHOD(Fixture, "parsing sum body") {
    REQUIRE(parse("a :- &sum { x; y; z } = 0.") == "{ -2, 3 }."
                                                   "{ -2, 4 }."
                                                   "{ -3, -4, 2 }."
                                                   "{ 3, 4 }."
                                                   "3 -> 1*x + 1*y + 1*z <= 0."
                                                   "-3 -> -1*x + -1*y + -1*z <= -1."
                                                   "4 -> -1*x + -1*y + -1*z <= 0."
                                                   "-4 -> 1*x + 1*y + 1*z <= -1.");
    REQUIRE(parse("a :- &sum { x } = 0.") == "2 <-> x = 0.");
    REQUIRE(parse("a :- &sum { -3*x } = 6.") == "2 <-> x = -2.");
    REQUIRE(parse("a :- &sum { x; y; z } != 0.") == "{ 2, 3 }."
                                                    "{ 2, 4 }."
                                                    "{ -3, -4, -2 }."
                                                    "{ 3, 4 }."
                                                    "3 -> 1*x + 1*y + 1*z <= 0."
                                                    "-3 -> -1*x + -1*y + -1*z <= -1."
                                                    "4 -> -1*x + -1*y + -1*z <= 0."
                                                    "-4 -> 1*x + 1*y + 1*z <= -1.");
    REQUIRE(parse("a :- &sum { x; y; z } <= 0.") == "2 -> 1*x + 1*y + 1*z <= 0."
                                                    "-2 -> -1*x + -1*y + -1*z <= -1.");
    REQUIRE(parse("a :- &sum { x; y; z } < 0.") == "2 -> 1*x + 1*y + 1*z <= -1."
                                                   "-2 -> -1*x + -1*y + -1*z <= 0.");
    REQUIRE(parse("a :- &sum { x; y; z } >= 0.") == "2 -> -1*x + -1*y + -1*z <= 0."
                                                    "-2 -> 1*x + 1*y + 1*z <= -1.");
    REQUIRE(parse("a :- &sum { x; y; z } > 0.") == "2 -> -1*x + -1*y + -1*z <= -1."
                                                   "-2 -> 1*x + 1*y + 1*z <= 0.");
}

TEST_CASE_METHOD(Fixture, "parsing misc") {
    REQUIRE(parse("&sum { x + y + z } = 0.") == "2 -> 1*x + 1*y + 1*z <= 0."
                                                "2 -> -1*x + -1*y + -1*z <= 0.");
    REQUIRE(parse("&sum { 2 * (x + 3 * y) } <= z.") == "2 -> 2*x + 6*y + -1*z <= 0.");
}

TEST_CASE_METHOD(Fixture, "parsing precedence") {
    REQUIRE(parse("&sum { x } <= - 2**2.") == "2 -> 1*x <= -4.");
    REQUIRE(parse("&sum { x } <= (- 2)**2.") == "2 -> 1*x <= 4.");
    REQUIRE(parse("&sum { x } <= 2**3**2.") == "2 -> 1*x <= 512.");
    REQUIRE(parse("&sum { x } <= 2** - 0.") == "2 -> 1*x <= 1.");
    REQUIRE(parse("&sum { - 2*x - - y } <= 0.") == "2 -> -2*x + 1*y <= 0.");
    REQUIRE(parse("&dom { - 2**2..2**2 } = x.") == "2 -> x = { -4..5}.");
    REQUIRE(parse("&minimize { x@ - 2**2 }.") == "#minimize { 1*x@-4 }.");
}

TEST_CASE_METHOD(Fixture, "transform symbolic names") {
    // names of theory atoms are only represented by symbols if created via the API
    using namespace Clingo::AST;
    auto oss = std::ostringstream{};
    auto state = Clingcon::RewriteState{};
    Clingo::AST::parse(lib, "&sum { x } <= 0.", [&](Node const &stm) -> void {
        if (stm.type() != NodeType::statement_rule) {
            return;
        }
        auto atom = stm.node(Attribute::head);
        auto name = Node::create<NodeType::term_symbolic>(lib, atom.location(Attribute::location),
                                                          Clingo::Function(lib, "sum", {}));
        auto head = atom.update<NodeType::head_theory_atom>(lib, [&]<Attribute Attr>() -> auto {
            if constexpr (Attr == Attribute::name) {
                return name;
            }
        });
        auto rule = stm.update<NodeType::statement_rule>(lib, [&]<Attribute Attr>() -> auto {
            if constexpr (Attr == Attribute::head) {
                return head;
            }
        });
        Clingcon::transform(lib, rule, state, [&](Node const &stm) -> void { oss << stm.to_string(); }, true);
    });
    REQUIRE(oss.str() == "&__sum_h { x } <= 0.");
}

TEST_CASE_METHOD(Fixture, "parsing strings") {
    for (auto const *str : {R"("")", R"("a b")", R"("a\"b\\c\nd\te")"}) {
        auto expected = std::string{"2 -> 1*"} + str + " <= 0.";
        REQUIRE(parse(std::string{"&sum { "} + str + " } <= 0.") == expected);
    }
    REQUIRE(parse(R"(&sum { "\u{41}" } <= 0.)") == R"(2 -> 1*"A" <= 0.)");
}

TEST_CASE_METHOD(Fixture, "parsing names") {
    REQUIRE(parse("&sum { f(#inf); (1,#sup) } <= 0.") == "2 -> 1*f(#inf) + 1*(1,#sup) <= 0.");
    for (auto const *str :
         {"&sum { #inf } <= 0.", "&sum { x } <= #sup.", "&nsum { x*#inf } <= 0.", "&diff { x - #inf } <= 0.",
          "&diff { #sup - x } <= 0.", "&minimize { #inf }.", "&distinct { x; #inf }.", "&disjoint { #inf@1 }.",
          "&dom { 1 } = #inf.", "&dom { #inf..1 } = x.", "&show { #inf }.", "&heuristic { #inf }."}) {
        REQUIRE_THROWS(parse(str));
    }
}

TEST_CASE_METHOD(Fixture, "parsing errors") {
    auto error = [this](char const *str) -> std::string {
        try {
            std::ignore = parse(str);
        } catch (std::exception const &e) {
            return e.what();
        }
        return "";
    };
    REQUIRE(error("&sum { x/1 } <= 2.") ==
            "Invalid Syntax: arithmetic operations need integers\n  in &sum { (x/1) } <= 2");
    REQUIRE(error("a(1..2). &sum { x/1 : a(X) } <= 2.") ==
            "Invalid Syntax: arithmetic operations need integers\n  in &sum { (x/1); (x/1) } <= 2");
    REQUIRE(error("&minimize { x/1; y }.") ==
            "Invalid Syntax: arithmetic operations need integers\n  in &minimize { (x/1); y }");
    REQUIRE(error("&heuristic { x, 1/0 }.") == "division by zero\n  in &heuristic { x,(1/0) }");
    REQUIRE(error("&sum { } <= 1/0.") == "division by zero\n  in &sum { } <= (1/0)");
    REQUIRE(error("a :- &nsum { x } <= 1/0.") == "division by zero\n  in &nsum { x } <= (1/0)");
    for (auto const *str : {"2*x", "-x", "x+y"}) {
        CAPTURE(str);
        REQUIRE(error(("&disjoint { " + std::string{str} + "@1 }.").c_str())
                    .starts_with("Invalid Syntax: start of an interval must have form x, x+c, or c\n"));
    }
    REQUIRE(error(":- &sum { x }.") == "Invalid Syntax: relation expected\n  in &sum { x }");
    REQUIRE(error("&dom { y } = x_h.") == "Invalid Syntax: invalid dom statement\n  in &dom { y } = x_h");
    REQUIRE(error("a. &sum { x,1 } <= 2.")
                .ends_with(":1:4-22: Invalid Syntax: theory elements must consist of a single term"));
}

TEST_CASE_METHOD(Fixture, "parsing diff") {
    REQUIRE(parse("&diff { x - z } <= 0.") == "2 -> 1*x + -1*z <= 0.");
    REQUIRE(parse("a :- &diff { x - z } <= 0.") == "2 -> 1*x + -1*z <= 0."
                                                   "-2 -> -1*x + 1*z <= -1.");
}

TEST_CASE_METHOD(Fixture, "parsing distinct") {
    REQUIRE(parse("&distinct { x; y; z }.") == "2 -> 1*x != 1*y != 1*z.");
    REQUIRE(parse("&distinct { x+y; 3*y+2; z; -1 }.") == "2 -> 1*x + 1*y != 3*y + 2 != 1*z != -1.");
}

TEST_CASE_METHOD(Fixture, "parsing disjoint") {
    REQUIRE(parse("&disjoint { x@10; y@1+11; z@ -10 }.") == "2 -> x@10 != y@12.");
    REQUIRE(parse("&disjoint { x+3@1; 2-3+y@2; 2*3@3; x+y-x@4 }.") == "2 -> x+3@1 != y-1@2 != 6@3 != y@4.");
}

TEST_CASE_METHOD(Fixture, "parsing show") {
    REQUIRE(parse("&show { x/1; y }.") == "#show."
                                          "#show x/1."
                                          "#show y.");
    REQUIRE_THROWS(parse("&show { x/ -1 }."));
    REQUIRE_THROWS(parse("&show { -x/0 }."));
}

TEST_CASE_METHOD(Fixture, "parsing dom") {
    REQUIRE(parse("&dom { 1..2; 5; 10..12 } = x.") == "2 -> x = { 1..3, 5..6, 10..13}.");
}

TEST_CASE_METHOD(Fixture, "parsing optimize") {
    REQUIRE(parse("&minimize { x - z }.") == "#minimize { 1*x + -1*z }.");
    REQUIRE(parse("&maximize { x - z }.") == "#minimize { -1*x + 1*z }.");
    // levels
    REQUIRE(parse("&minimize { x@2; 2*y-z@1+0; z@0; z@ -1 }.") ==
            "#minimize { 1*x@2 + 2*y@1 + -1*z@1 + 1*z + 1*z@-1 }.");
    REQUIRE(parse("&heuristic { x@2, size, -max, -3; y }.") ==
            "#heuristic x@2,1:1,3:-1,0:-3 0:0 if 2.#heuristic y@0 0:0 if 2.");
    REQUIRE(parse("&heuristic { x, min } = min.") == "#heuristic x@0,2:1 1:0 if 2.");
    REQUIRE(parse("&heuristic { x } = max.") == "#heuristic x@0 2:0 if 2.");
    REQUIRE(parse("&heuristic { x } <= mid.") == "#heuristic x@0 3:0 if 2.");
    REQUIRE(parse("&heuristic { x } >= mid.") == "#heuristic x@0 4:0 if 2.");
    REQUIRE(parse("&heuristic { x } = 1+ -8.") == "#heuristic x@0 5:-7 if 2.");
    REQUIRE(parse("{a; b}. &heuristic { x : a } = min :- b.") == "#heuristic x@0 1:0 if 2 if 2.");
    for (auto const *str : {"&heuristic { 1 }.", "&heuristic { x, foo }.", "&heuristic { x, mid }.",
                            "&heuristic { x, size/2 }.", "&heuristic { x@a }.", "&heuristic { x } <= min.",
                            "&heuristic { x } = mid.", "&heuristic { x } = -min.", "&heuristic { x } <= 3."}) {
        REQUIRE_THROWS(parse(str));
    }
    REQUIRE(parse("&maximize { x@2 }.") == "#minimize { -1*x@2 }.");
    REQUIRE_THROWS(parse("&minimize { x@y }."));
    REQUIRE_THROWS(parse("&minimize { x@1@2 }."));
    REQUIRE_THROWS(parse("&sum { x@1 } <= 0."));
}

TEST_CASE_METHOD(Fixture, "parsing nonlinear") {
    REQUIRE(parse("&nsum { 2*x*y + 3*z + 4 } <= 5.") == "2 -> 2*x*y + 3*z <= 1.");
    REQUIRE(parse("&nsum { (2**3)*x*y + (3**4)*z + (5**6) } <= 5.") == "2 -> 8*x*y + 81*z <= -15620.");
}

} // namespace Clingcon
