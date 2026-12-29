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

#include "solve.hh"

#include <catch2/catch_test_macros.hpp>

using namespace Clingcon;

namespace {

//! Propagator adding two weight constraints over the same literal.
//!
//! The first one determines the value of literal `p`, which already satisfies
//! the second one independent of the value of literal `x`.
class WeightConstraints final : public Clingo::Propagator {
  public:
    WeightConstraints(Clingo::Library lib, Clingo::WeightConstraintType type) : lib_{std::move(lib)}, type_{type} {}

  private:
    void do_init(Clingo::Assignment assignment, Clingo::PropagateInit init) override {
        auto stats = Statistics{};
        auto cc = InitClauseCreator{assignment, init, stats};
        auto lit = [&](char const *name) -> lit_t {
            return init.solver_literal(init.base().get(Clingo::Function(lib_, name, {})).value().literal());
        };
        auto p = lit("p");
        auto x = lit("x");
        std::vector<Clingo::WeightedLiteral> fixed{{TRUE_LIT, 1}};
        if (type_ == Clingo::WeightConstraintType::implication_right) {
            fixed.emplace_back(TRUE_LIT, 1);
        }
        std::vector<Clingo::WeightedLiteral> open{{x, 1}, {TRUE_LIT, 1}};
        REQUIRE(cc.add_weight_constraint(p, fixed, 1, type_));
        REQUIRE(cc.add_weight_constraint(p, open, 1, type_));
        REQUIRE(cc.commit());
        REQUIRE(assignment.value(p) == (type_ == Clingo::WeightConstraintType::implication_left));
        REQUIRE(!assignment.value(x).has_value());
    }

    Clingo::Library lib_;
    Clingo::WeightConstraintType type_;
};

//! Propagator using one literal for constraints over two variables.
//!
//! Literal `p` is equivalent to `x <= 1` and to `co * y <= rhs`. It becomes the
//! order literal of the first variable. The second one needs its own literal.
class SharedLiteral final : public Clingo::Propagator {
  public:
    SharedLiteral(Clingo::Library lib, val_t co, val_t rhs) : lib_{std::move(lib)}, co_{co}, rhs_{rhs} {}

    [[nodiscard]] auto value(var_t var) const -> val_t { return solver_.get_value(var); }

  private:
    void do_init(Clingo::Assignment assignment, Clingo::PropagateInit init) override {
        init.check_mode(Clingo::PropagatorCheckMode::fixpoint);
        auto cc = InitClauseCreator{assignment, init, stats_};
        auto p = init.solver_literal(init.base().get(Clingo::Function(lib_, "p", {})).value().literal());
        auto x = solver_.add_variable(0, 3);
        auto y = solver_.add_variable(0, 2);
        REQUIRE(solver_.add_simple(cc, p, 1, x, 1, true));
        REQUIRE(solver_.add_simple(cc, p, co_, y, rhs_, true));
        REQUIRE(solver_.simplify(cc, true));
        REQUIRE(cc.commit());
    }

    void do_propagate(Clingo::Assignment assignment, Clingo::PropagateControl control,
                      Clingo::SolverLiteralSpan changes) override {
        auto cc = ControlClauseCreator{assignment, control, solver_.statistics()};
        static_cast<void>(solver_.propagate(cc, changes));
    }

    void do_check(Clingo::Assignment assignment, Clingo::PropagateControl control) override {
        auto cc = ControlClauseCreator{assignment, control, solver_.statistics()};
        auto size = assignment.size();
        if (solver_.check(cc, true) && size == assignment.size() && assignment.is_total()) {
            solver_.check_full(cc, true);
        }
    }

    void do_undo([[maybe_unused]] Clingo::Assignment assignment,
                 [[maybe_unused]] Clingo::ProgramLiteralSpan changes) noexcept override {
        solver_.undo();
    }

    Clingo::Library lib_;
    val_t co_;
    val_t rhs_;
    Config config_;
    Statistics stats_;
    Solver solver_{SolverConfig{config_, 0}, stats_.solver_stats(0)};
};

} // namespace

TEST_CASE_METHOD(Fixture, "weight constraints", "[solving]") {
    for (auto type :
         {Clingo::WeightConstraintType::implication_left, Clingo::WeightConstraintType::implication_right}) {
        auto ctl = Clingo::Control{lib, {"0"}};
        ctl.register_propagator(std::make_unique<WeightConstraints>(lib, type));
        ctl.parse_string("{ p; x }.");
        ctl.ground();
        REQUIRE(ctl.solve().satisfiable());
    }
}

TEST_CASE_METHOD(Fixture, "shared constraint literal", "[solving]") {
    using Result = std::vector<std::tuple<bool, val_t, val_t>>;
    auto run = [this](val_t co, val_t rhs) -> Result {
        auto ctl = Clingo::Control{lib, {"0"}};
        auto &prp = ctl.register_propagator(std::make_unique<SharedLiteral>(lib, co, rhs));
        ctl.parse_string("{ p }.");
        ctl.ground();
        Result res;
        for (auto const &model : ctl.start_solve({}, Clingo::SolveFlags::yield)) {
            res.emplace_back(!model.symbols().empty(), prp.value(0), prp.value(1));
        }
        std::ranges::sort(res);
        return res;
    };
    // p <=> y <= 0
    REQUIRE(run(1, 0) ==
            Result{{false, 2, 1}, {false, 2, 2}, {false, 3, 1}, {false, 3, 2}, {true, 0, 0}, {true, 1, 0}});
    // p <=> -y <= -1
    REQUIRE(run(-1, -1) ==
            Result{{false, 2, 0}, {false, 3, 0}, {true, 0, 1}, {true, 0, 2}, {true, 1, 1}, {true, 1, 2}});
}

TEST_CASE_METHOD(Fixture, "disjoint", "[solving]") {
    REQUIRE(solve("&dom{1..2}=x. &dom{1..1}=y. {a}. &disjoint{x@1;y@1} :- a.") ==
            S({"a x=2 y=1", "x=1 y=1", "x=2 y=1"}));
    REQUIRE(solve("&dom{1..2}=x. &dom{1..1}=y. &dom{1..1}=z. {a}. &disjoint{x@1;y@1;z@1} :- a.") ==
            S({"x=1 y=1 z=1", "x=2 y=1 z=1"}));
    REQUIRE(solve("&dom{1..2}=x. &dom{1..1}=y. &dom{3..3}=z. {a}. &disjoint{x@1;y@1;z@1} :- a.") ==
            S({"a x=2 y=1 z=3", "x=1 y=1 z=3", "x=2 y=1 z=3"}));
    // the sum of the durations exceeds the range of 32-bit integers
    REQUIRE(solve("&disjoint{ x(X)@1000000000 : X=1..4 }.") == S({}));
    // binary constraints are translated without duplicating solutions
    REQUIRE(solve("&dom{0..3}=x. &dom{0..3}=y. {a}. &disjoint{x@3;y@2} :- a. &sum{x;y} = 3.") ==
            S({"a x=0 y=3", "a x=3 y=0", "x=0 y=3", "x=1 y=2", "x=2 y=1", "x=3 y=0"}));
    REQUIRE(solve("&dom{0..1}=x. {a}. &disjoint{x@3;x@2} :- a.") == S({"x=0", "x=1"}));
    REQUIRE(solve("&dom{0..1}=x. {a}. &disjoint{x@3;x@0} :- a.") == S({"a x=0", "a x=1", "x=0", "x=1"}));
    REQUIRE(solve("&dom{1..4}=x. &dom{1..4}=y. &disjoint{x@3;y@3}.") == S({"x=1 y=4", "x=4 y=1"}));
    REQUIRE(solve("&dom{1..5}=x. &dom{1..5}=y. &dom{1..5}=z. &disjoint{x@2; y@2; z@2}.") ==
            S({"x=1 y=3 z=5", "x=1 y=5 z=3", "x=3 y=1 z=5", "x=3 y=5 z=1", "x=5 y=1 z=3", "x=5 y=3 z=1"}));
    REQUIRE(solve("#const n = 6. "
                  "#show. "
                  "&show { q/1 }. "
                  "p(1..n). "
                  "&dom { 1..n } = q(N) :- p(N). "
                  "&sum { r(N) } = q(N)-N :- p(N). "
                  "&sum { s(N) } = q(N)+N :- p(N). "
                  "&disjoint { q(N)@1 : p(N) }. "
                  "&disjoint { r(N)@1 : p(N) }. "
                  "&disjoint { s(N)@1 : p(N) }. ") ==
            S({"q(1)=2 q(2)=4 q(3)=6 q(4)=1 q(5)=3 q(6)=5", "q(1)=3 q(2)=6 q(3)=2 q(4)=5 q(5)=1 q(6)=4",
               "q(1)=4 q(2)=1 q(3)=5 q(4)=2 q(5)=6 q(6)=3", "q(1)=5 q(2)=3 q(3)=1 q(4)=6 q(5)=4 q(6)=2"}));
    // offsets and fixed starts
    REQUIRE(solve("&dom{0..5}=x. &disjoint{x@2; 2@2}.") == S({"x=0", "x=4", "x=5"}));
    REQUIRE(solve("&dom{0..5}=x. &disjoint{x@2; 2@1; 5@3}.") == S({"x=0", "x=3"}));
    REQUIRE(solve("&dom{0..5}=x. &disjoint{x-3@2; -1@1; 2@3}.") == S({"x=0", "x=3"}));
    REQUIRE(solve("&dom{0..2}=x. &dom{0..2}=y. &disjoint{x+1@1; y@1}.") ==
            S({"x=0 y=0", "x=0 y=2", "x=1 y=0", "x=1 y=1", "x=2 y=0", "x=2 y=1", "x=2 y=2"}));
    REQUIRE(solve("&dom{0..2}=x. &dom{0..2}=y. &disjoint{x+1@1; y@1; 2@2}.") == S({"x=0 y=0"}));
    REQUIRE(solve("&dom{0..3}=x. {a}. &disjoint{x@1; x+1@1; x+2@1; 3@1} :- a.") ==
            S({"a x=0", "x=0", "x=1", "x=2", "x=3"}));
    // only fixed starts
    REQUIRE(solve("{a}. &disjoint{0@2; 2@1; 4@1} :- a.") == S({"", "a"}));
    REQUIRE(solve("{a}. &disjoint{0@2; 2@1; 1@1} :- a.") == S({""}));
    REQUIRE(solve("{a}. &disjoint{0@2; 2@1} :- a.") == S({"", "a"}));
    REQUIRE(solve("{a}. &disjoint{0@2; 1@1} :- a.") == S({""}));
    REQUIRE(solve("&disjoint{0@2; 2@1; 1@1}.") == S({}));
    // the difference of the offsets cannot be represented
    REQUIRE(solve("&dom{0..1}=x. &dom{0..0}=y. &disjoint{x+1000000000@1; y-1000000000@1}.") ==
            S({"x=0 y=0", "x=1 y=0"}));
    REQUIRE(solve("&dom{0..1}=x. &dom{0..0}=y. {a}. &disjoint{x-1000000000@1000000000; y+1000000000@1} :- a.") ==
            S({"a x=0 y=0", "a x=1 y=0", "x=0 y=0", "x=1 y=0"}));
    REQUIRE(solve("&dom{-1000000000.. -999999999}=x. &dom{1000000000}=y. &disjoint{x+1000000000@1; y-1000000000@1}.") ==
            S({"x=-999999999 y=1000000000"}));
    REQUIRE(solve("&disjoint{1000000000@1; -1000000000@1}.") == S({""}));
    // large values
    REQUIRE(solve("&dom{1000000000..1000000001}=x. "
                  "&disjoint{x+1000000000@1000000000; 2000000000/2@1000000000; 0@1000000000}.") ==
            S({"x=1000000000", "x=1000000001"}));
}

TEST_CASE_METHOD(Fixture, "distinct", "[solving]") {
    SECTION("simple") {
        REQUIRE(solve("&distinct { 1; 3; x }.", 2, 3) == S({"x=2"}));
        REQUIRE(solve("&distinct { x; y }.", 0, 1) == S({"x=0 y=1", "x=1 y=0"}));
        REQUIRE(solve("&distinct { 2*x; 3*y }.", 2, 3) == S({"x=2 y=2", "x=2 y=3", "x=3 y=3"}));
        REQUIRE(solve("&distinct { 0*x; 0*y }.", 0, 1) == S({}));
        REQUIRE(solve("&distinct { x; -x }.", 0, 1) == S({"x=1"}));
        REQUIRE(solve("&distinct { x; x+1 }.", 0, 1) == S({"x=0", "x=1"}));
        REQUIRE(solve("&distinct { 0 }.", 0, 1) == S({""}));
        REQUIRE(solve("&distinct { 0; 0 }.", 0, 1) == S({}));
        REQUIRE(solve("&distinct { 0; 0+0 }.", 0, 1) == S({}));
        REQUIRE(solve("&distinct { 0; 1 }.", 0, 1) == S({""}));
        REQUIRE(solve("&distinct { 2*x; (1+1)*x }.", 0, 1) == S({}));
        REQUIRE(solve("&distinct { y-x; x-y }.", 0, 1) == S({"x=0 y=1", "x=1 y=0"}));
        // the difference of the constants cannot be represented
        REQUIRE(solve("&distinct { x+1000000000; x-1000000000 }.", 0, 1) == S({"x=0", "x=1"}));
        REQUIRE(solve("&distinct { 1000000000; -1000000000 }.", 0, 1) == S({""}));
        REQUIRE(solve("&distinct { 2*x-1000000000; 1000000000-3*x }.", 0, 1) == S({"x=0", "x=1"}));
        REQUIRE(solve("&distinct { x; y } :- c. &sum { x } = y :- not c. {c}.", 0, 1) ==
                S({"c x=0 y=1", "c x=1 y=0", "x=0 y=0", "x=1 y=1"}));
    }
    SECTION("complex") {
        REQUIRE(solve("&dom{1..2}=x. &dom{1..1}=y. {a}. &distinct{x;y} :- a.") ==
                S({"a x=2 y=1", "x=1 y=1", "x=2 y=1"}));
        REQUIRE(solve("&dom{1..2}=x. &dom{1..1}=y. &dom{1..1}=z. {a}. &distinct{x;y;z} :- a.") ==
                S({"x=1 y=1 z=1", "x=2 y=1 z=1"}));
        REQUIRE(solve("&dom{1..2}=x. &dom{1..1}=y. &dom{3..3}=z. {a}. &distinct{x;y;z} :- a.") ==
                S({"a x=2 y=1 z=3", "x=1 y=1 z=3", "x=2 y=1 z=3"}));
        REQUIRE(solve("&dom{1..1}=x. &dom{1..2}=y. &dom{1..3}=z. &distinct{x;y;z}.") == S({"x=1 y=2 z=3"}));
        REQUIRE(solve("&dom{1..3}=x. &dom{2..3}=y. &dom{3..3}=z. &distinct{x;y;z}.") == S({"x=1 y=2 z=3"}));
        REQUIRE(solve("&dom { 1..2 } = x. &dom { 1..2 } = y. &dom { 1..2 } = z. "
                      "&distinct { 2*x+3*y+5*z; 5*x+2*y+3*z; 3*x+5*y+2*z }.") ==
                solve("&dom { 1..2 } = x. &dom { 1..2 } = y. &dom { 1..2 } = z. "
                      "&sum { 2*x+3*y+5*z } != 5*x+2*y+3*z. "
                      "&sum { 2*x+3*y+5*z } != 3*x+5*y+2*z. "
                      "&sum { 5*x+2*y+3*z } != 3*x+5*y+2*z. "));
        REQUIRE(solve("&dom { 1..2 } = x. &dom { 1..2 } = y. &dom { 1..2 } = z. "
                      "&distinct { 2*x+3*y+5*z+1; 5*x+2*y+3*z; 3*x+5*y+2*z-1 }.") ==
                solve("&dom { 1..2 } = x. &dom { 1..2 } = y. &dom { 1..2 } = z. "
                      "&sum { 2*x+3*y+5*z+1 } != 5*x+2*y+3*z+0. "
                      "&sum { 2*x+3*y+5*z+1 } != 3*x+5*y+2*z-1. "
                      "&sum { 5*x+2*y+3*z+0 } != 3*x+5*y+2*z-1. "));
        REQUIRE(solve("&dom{1..2}=x. &dom{1..3}=y. &dom{1..4}=z. &distinct{1;x;y;z}.") == S({"x=2 y=3 z=4"}));
        REQUIRE(solve("&dom{1..2}=x. &dom{1..4}=y. &dom{1..5}=z. &distinct{1;3;x;y;z}.") == S({"x=2 y=4 z=5"}));
        REQUIRE(solve("#const l = 17. "
                      "#const o = 6. "
                      "&dom { 1..l } = p(P) :- P=1..o. "
                      "&sum { p(1) } = 1. "
                      "&sum { p(P) } < p(P+1) :- P=1..o-1. "
                      "&distinct{ p(Q) - p(P) : P < Q, P=1..o-1, Q=P+1..o }. ")
                    .empty());
        // Note: We get twice a much as on wikipedia because we get them the
        // other way round too.
        REQUIRE(solve("#const l = 18. "
                      "#const o = 6. "
                      "&dom { 1..l } = p(P) :- P=1..o. "
                      "&sum { p(1) } = 1. "
                      "&sum { p(P) } < p(P+1) :- P=1..o-1. "
                      "&distinct{ p(Q) - p(P) : P < Q, P=1..o-1, Q=P+1..o }. ") ==
                S({"p(1)=1 p(2)=2 p(3)=5 p(4)=11 p(5)=13 p(6)=18", "p(1)=1 p(2)=2 p(3)=5 p(4)=11 p(5)=16 p(6)=18",
                   "p(1)=1 p(2)=2 p(3)=9 p(4)=12 p(5)=14 p(6)=18", "p(1)=1 p(2)=2 p(3)=9 p(4)=13 p(5)=15 p(6)=18",
                   "p(1)=1 p(2)=3 p(3)=8 p(4)=14 p(5)=17 p(6)=18", "p(1)=1 p(2)=4 p(3)=6 p(4)=10 p(5)=17 p(6)=18",
                   "p(1)=1 p(2)=5 p(3)=7 p(4)=10 p(5)=17 p(6)=18", "p(1)=1 p(2)=6 p(3)=8 p(4)=14 p(5)=17 p(6)=18"}));
        REQUIRE(solve("#const n = 6. "
                      "#show."
                      "p(1..n). "
                      "&dom { 1..n } = q(N) :- p(N). "
                      "&distinct { q(N)+0 : p(N) }. "
                      "&distinct { q(N)-N : p(N) }. "
                      "&distinct { q(N)+N : p(N) }. ") ==
                S({"q(1)=2 q(2)=4 q(3)=6 q(4)=1 q(5)=3 q(6)=5", "q(1)=3 q(2)=6 q(3)=2 q(4)=5 q(5)=1 q(6)=4",
                   "q(1)=4 q(2)=1 q(3)=5 q(4)=2 q(5)=6 q(6)=3", "q(1)=5 q(2)=3 q(3)=1 q(4)=6 q(5)=4 q(6)=2"}));
        REQUIRE(solve("&distinct { 2*x+7; 3*y+2; 5*z+3}.", 2, 3) ==
                S({{"x=2 y=2 z=2", "x=2 y=2 z=3", "x=3 y=2 z=3", "x=3 y=3 z=3"}}));
    }
    SECTION("fixed elements") {
        REQUIRE(solve("&distinct { x; 2; 2 }.", 0, 1) == S({}));
        REQUIRE(solve("&distinct { x; y; z }. &sum { y } = 2. &sum { z } = 2.", 0, 2) == S({}));
        REQUIRE(solve("{a}. &distinct { x; 1; 0; 0 } :- a.", 0, 1) == S({"x=0", "x=1"}));
        REQUIRE(solve("{a}. &distinct { x; 1; 1; 0 } :- a.", 0, 1) == S({"x=0", "x=1"}));
        REQUIRE(solve("{a}. &distinct { x; 2; 0 } :- a.", 0, 1) == S({"a x=1", "x=0", "x=1"}));
    }
    SECTION("multishot") {
        // the translation is decided anew in each step; with one thread, the
        // last search always leaves its traces in the state of the constraint
        for (uint32_t limit = 0; limit <= 4; ++limit) {
            CAPTURE(limit);
            auto config = make_config(0, 0, 0, limit, 0, 0, 1, true, false, false);
            REQUIRE(solve_multi(config,
                                "&distinct { 1; x; y }.\n"
                                "#program step(t).\n",
                                {{"base", {}}, {"step", {Clingo::Number(1)}}}, "-t1") == S({"---"}));
            REQUIRE(
                solve_multi(config,
                            "&distinct { x; y+1; z-1 }.\n"
                            "#program step(t).\n",
                            {{"base", {}}, {"step", {Clingo::Number(1)}}, {"step", {Clingo::Number(2)}}}, "-t1") ==
                S({"x=0 y=0 z=0", "x=0 y=1 z=0", "x=1 y=1 z=0", "x=1 y=1 z=1", "---", "x=0 y=0 z=0", "x=0 y=1 z=0",
                   "x=1 y=1 z=0", "x=1 y=1 z=1", "---", "x=0 y=0 z=0", "x=0 y=1 z=0", "x=1 y=1 z=0", "x=1 y=1 z=1"}));
        }
    }
}

TEST_CASE_METHOD(Fixture, "optimize", "[solving]") {
    SECTION("minimize") {
        REQUIRE(solve("&minimize { x }.", -3, 3) == S({"x=-3"}));
        REQUIRE(solve("&minimize { x+6 }.", -3, 3) == S({"x=-3"}));
        REQUIRE(solve("&minimize { 2*x }.", -3, 3) == S({"x=-3"}));
        REQUIRE(solve("&minimize { x+y }.", -3, 3) == S({"x=-3 y=-3"}));
        REQUIRE(solve("&minimize { x+y }. &sum{ x + y } >= 2.", -3, 3) ==
                S({"x=-1 y=3", "x=0 y=2", "x=1 y=1", "x=2 y=0", "x=3 y=-1"}));
        REQUIRE(solve("&minimize { x }. &sum{ x } >= 0 :- a. {a}.", -3, 3) == S({"x=-3"}));
        REQUIRE(solve("&minimize { x }. a :- &sum{ x } <= 0.", -3, 3) == S({"a x=-3"}));
    }
    SECTION("maximize") {
        REQUIRE(solve("&maximize { x }.", -3, 3) == S({"x=3"}));
        REQUIRE(solve("&maximize { x+6 }.", -3, 3) == S({"x=3"}));
        REQUIRE(solve("&maximize { 2*x }.", -3, 3) == S({"x=3"}));
        REQUIRE(solve("&maximize { x+y }.", -3, 3) == S({"x=3 y=3"}));
        REQUIRE(solve("&maximize { x+y }. &sum{ x + y } <= 5.", -3, 3) == S({"x=2 y=3", "x=3 y=2"}));
        REQUIRE(solve("&maximize { x }. &sum{ x } <= 0 :- a. {a}.", -3, 3) == S({"x=3"}));
        REQUIRE(solve("&maximize { x }. a :- &sum{ x } >= 0.", -3, 3) == S({"a x=3"}));
    }
}

TEST_CASE_METHOD(Fixture, "dom", "[solving]") {
    SECTION("dom") {
        REQUIRE(solve("&dom { 0;1..2;2..3;5 } = x.") == S({"x=0", "x=1", "x=2", "x=3", "x=5"}));
        REQUIRE(solve("1 {a; b} 1. &dom { 0;2;4 } = x :- a. &dom { 1;3;5 } = x :- b.") ==
                S({"a x=0", "a x=2", "a x=4", "b x=1", "b x=3", "b x=5"}));
        REQUIRE(solve("&dom { 0-1..0+1 } = x.") == S({"x=-1", "x=0", "x=1"}));
    }
    SECTION("empty") {
        REQUIRE(solve("&dom { 2..1 } = x.", 0, 1) == S({}));
        REQUIRE(solve("&dom { } = x.", 0, 1) == S({}));
        REQUIRE(solve("{a}. &dom { 2..1 } = x :- a.", 0, 1) == S({"x=0", "x=1"}));
    }
}

TEST_CASE_METHOD(Fixture, "sum", "[solving]") {
    SECTION("simple") {
        REQUIRE(solve("&sum{ x } > 0. &sum{ x } < 3. &sum { x } = y.") == S({"x=1 y=1", "x=2 y=2"}));
        REQUIRE(solve("&sum {   1 *y + (-5)*x } <= 0. "
                      "&sum { (-1)*y +   5 *x } <= 0. "
                      "&sum { 15*x } <= 15. "
                      "&sum { 10*x } <= 7.",
                      -20, 20) == S({"x=-1 y=-5", "x=-2 y=-10", "x=-3 y=-15", "x=-4 y=-20", "x=0 y=0"}));
        REQUIRE(solve("&show { even; odd }. "
                      "&sum {   1 *even + (-2)*i } <= 0. "
                      "&sum { (-1)*even +   2 *i } <= 0. "
                      "&sum {   1 *odd + (-2)*i } <=  1. "
                      "&sum { (-1)*odd +   2 *i } <= -1.",
                      -2, 2) == S({"even=-2 odd=-1", "even=0 odd=1"}));
        REQUIRE(solve("a :- &sum{-1*x} <= 0. "
                      "b :- &sum{1*x} <= 5. "
                      ":- not a. "
                      ":- not b.") == S({"a b x=0", "a b x=1", "a b x=2", "a b x=3", "a b x=4", "a b x=5"}));
        REQUIRE(solve("&sum { 1 * x + (-1) * y } <= -1. "
                      "&sum { 1 * y + (-1) * x } <= -1.",
                      -20, 20) == S({}));
        REQUIRE(solve("&sum { 1 } <= 2. ") == S({""}));
        REQUIRE(solve("&sum { 2 } <= 1. ").empty());
        REQUIRE(solve("{a}. "
                      "&sum {   1 *x } <= -5 :- a. "
                      "&sum { (-1)*x } <= -5 :- not a.",
                      -6, 6) == S({"a x=-5", "a x=-6", "x=5", "x=6"}));
        REQUIRE(solve("{a}. &sum { x } >= 3 :- a. &sum { x } <= 0 :- not a.", 0, 3) == S({"a x=3", "x=0"}));
        REQUIRE(solve("{a}. &sum { x } != 5 :- not a. &dom {5; 10} = x.", 0, 10) == S({"a x=10", "a x=5", "x=10"}));
    }
    SECTION("parse") {
        REQUIRE(solve("&sum { x(f(1+2)) } <= 0.", 0, 0) == S({"x(f(3))=0"}));
        REQUIRE(solve("&sum { x(f(1-2)) } <= 0.", 0, 0) == S({"x(f(-1))=0"}));
        REQUIRE(solve("&sum { x(f(-2)) } <= 0.", 0, 0) == S({"x(f(-2))=0"}));
        REQUIRE(solve("&sum { x(f(2*2)) } <= 0.", 0, 0) == S({"x(f(4))=0"}));
        REQUIRE(solve("&sum { x(f(4/2)) } <= 0.", 0, 0) == S({"x(f(2))=0"}));
        REQUIRE(solve("&sum { x(f(9\\2)) } <= 0.", 0, 0) == S({"x(f(1))=0"}));
        REQUIRE(solve("&sum { (a,b) } <= 0.", 0, 0) == S({"(a,b)=0"}));
        REQUIRE(solve("&sum { x } != 5.", 0, 0) == S({"x=0"}));
        REQUIRE(solve("&sum { x } = 5.") == S({"x=5"}));
        REQUIRE(solve("&sum { x } != 0.", -1, 1) == S({"x=-1", "x=1"}));
        REQUIRE(solve("&sum { x } < 2.", 0, 3) == S({"x=0", "x=1"}));
        REQUIRE(solve("&sum { x } <= 2.", 0, 3) == S({"x=0", "x=1", "x=2"}));
        REQUIRE(solve("&sum { x } > 1.", 0, 3) == S({"x=2", "x=3"}));
        REQUIRE(solve("&sum { x } >= 1.", 0, 3) == S({"x=1", "x=2", "x=3"}));
        REQUIRE(solve("&sum { 2*(x+x) } <= 4.", 0, 3) == S({"x=0", "x=1"}));
        REQUIRE(solve("&sum { (x+x)*2 } <= 4.", 0, 3) == S({"x=0", "x=1"}));
        REQUIRE(solve("a :- &sum { x } >= 1.", -3, 3) == S({"a x=1", "a x=2", "a x=3", "x=-1", "x=-2", "x=-3", "x=0"}));
        REQUIRE(solve("a :- &sum { x } = 1.", -3, 3) == S({"a x=1", "x=-1", "x=-2", "x=-3", "x=0", "x=2", "x=3"}));
        REQUIRE(solve("&sum { 5*x + 10*y } = 20.", -3, 3) == S({"x=-2 y=3", "x=0 y=2", "x=2 y=1"}));
        REQUIRE(solve("&sum { -5*x + 10*y } = 20.", -3, 3) == S({"x=-2 y=1", "x=0 y=2", "x=2 y=3"}));
    }
    SECTION("singleton") {
        REQUIRE(solve("&sum { x } <= 1.", 0, 2) == S({"x=0", "x=1"}));
        REQUIRE(solve("&sum { x } >= 1.", 0, 2) == S({"x=1", "x=2"}));
        REQUIRE(solve("a :- &sum { x } <= 1.", 0, 2) == S({"a x=0", "a x=1", "x=2"}));
        REQUIRE(solve(":- &sum { x } <= 1.", 0, 2) == S({"x=2"}));
        REQUIRE(solve(":- not &sum { x } <= 1.", 0, 2) == S({"x=0", "x=1"}));
        REQUIRE(solve("a :- &sum { x } <= 1. b :- not &sum { x } > 1.", 0, 2) == S({"a b x=0", "a b x=1", "x=2"}));
        REQUIRE(solve(" :- &sum { x } <= 1. :- not &sum { x } > 1.", 0, 2) == S({"x=2"}));
    }
    SECTION("shift") {
        REQUIRE(solve("{a}. :- a, &sum { x } < 3. :- not a, &sum { x } > 0.", 0, 3) == S({"a x=3", "x=0"}));
    }
    SECTION("bug shift") {
        REQUIRE(solve("{a}. b. c :- a: b.", 0, 3) == S({"a b c", "b"}));
    }
    SECTION("show") {
        REQUIRE(solve("&sum { p(X) } = 0 :- X=1..3. &sum { q(X) } = 0 :- X=1..3. &show { }.") == S({""}));
        REQUIRE(solve("&sum { p(X) } = 0 :- X=1..3. &sum { q(X) } = 0 :- X=1..3. &show { p/1 }.") ==
                S({"p(1)=0 p(2)=0 p(3)=0"}));
        REQUIRE(solve("&sum { p(X) } = 0 :- X=1..3. &sum { q(X) } = 0 :- X=1..3. &show { p(1); p(2); q(1) }.") ==
                S({"p(1)=0 p(2)=0 q(1)=0"}));
        REQUIRE(solve("&sum { p(X) } = 0 :- X=1..3. &sum { q(X) } = 0 :- X=1..3. &show { p/1; q(1) }.") ==
                S({"p(1)=0 p(2)=0 p(3)=0 q(1)=0"}));
    }
    SECTION("set") {
        REQUIRE(solve("&sum { 1;1 } = x.") == S({"x=2"}));
        REQUIRE(solve("&sum { 1 : X=1..3 } = x.") == S({"x=3"}));
        REQUIRE(solve("&sum { 1 : X=(1;2;3) } = x.") == S({"x=3"}));
        REQUIRE(solve("&sum { 1 : 1=(X;Y;Z) } = x.") == S({"x=3"}));
        REQUIRE(solve("&sum { v(X) } = X :- X=1..3. &sum { v(X) : X=1..2; v(X) : X=2..3 } = x.") ==
                S({"x=8 v(1)=1 v(2)=2 v(3)=3"}));
    }
    SECTION("string") {
        auto ctl = Clingo::Control{lib, {"100"}};
        auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
        auto seh = SolveEventHandler{prp};
        ctl.parse_string(THEORY);
        auto prg = Clingo::AST::Program{lib};
        auto state = Clingcon::RewriteState{};
        Clingo::AST::parse(lib, R"(&sum { ("a\"b\\c",0) } = 2.)", [&](auto const &stm) -> auto {
            Clingcon::transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> void { prg.add(stm); }, true);
        });
        ctl.join(prg);
        ctl.ground();
        {
            auto hnd = ctl.start_solve({}, Clingo::SolveFlags::yield, std::ref(seh));
            for (auto &&mdl : hnd) {
                auto syms = mdl.symbols(Clingo::ShowFlags::theory);
                REQUIRE(syms.size() == 1);
                REQUIRE(syms.front() ==
                        Clingo::Function(lib, "__csp",
                                         {Clingo::Tuple(lib, {Clingo::String(lib, R"(a"b\c)"), Clingo::Number(0)}),
                                          Clingo::Number(2)}));
            }
        }
    }
}

TEST_CASE_METHOD(Fixture, "nsum") {
    REQUIRE(solve("&dom { 1..2 } = a.\n"
                  "&dom { 1..2 } = b.\n"
                  "&dom { -5..5 } = c.\n"
                  "&nsum { a*b } = c.\n") == S({"a=1 b=1 c=1", "a=1 b=2 c=2", "a=2 b=1 c=2", "a=2 b=2 c=4"}));
    REQUIRE(solve("&dom { -2..2 } = a.\n"
                  "&dom { -2..2 } = b.\n"
                  "&dom { -5..5 } = c.\n"
                  "&nsum { a*b } = c.\n") ==
            S({"a=-1 b=-1 c=1", "a=-1 b=-2 c=2", "a=-1 b=0 c=0", "a=-1 b=1 c=-1", "a=-1 b=2 c=-2",
               "a=-2 b=-1 c=2", "a=-2 b=-2 c=4", "a=-2 b=0 c=0", "a=-2 b=1 c=-2", "a=-2 b=2 c=-4",
               "a=0 b=-1 c=0",  "a=0 b=-2 c=0",  "a=0 b=0 c=0",  "a=0 b=1 c=0",   "a=0 b=2 c=0",
               "a=1 b=-1 c=-1", "a=1 b=-2 c=-2", "a=1 b=0 c=0",  "a=1 b=1 c=1",   "a=1 b=2 c=2",
               "a=2 b=-1 c=-2", "a=2 b=-2 c=-4", "a=2 b=0 c=0",  "a=2 b=1 c=2",   "a=2 b=2 c=4"}));
    SECTION("large values") {
        // the nonlinear term does not fit into 64 bits
        auto const *dom = "&dom { 1073741822..1073741823 } = x.\n"
                          "&dom { 1073741823 } = y.\n";
        REQUIRE(solve(std::string{dom} + "&nsum { 1073741823*x*y } >= 1073741823.\n") ==
                S({"x=1073741822 y=1073741823", "x=1073741823 y=1073741823"}));
        REQUIRE(solve(std::string{dom} + "&nsum { -1073741823*x*y } >= -1073741823.\n") == S({}));
        // 32768*32768 exceeds the largest value of a variable by one
        REQUIRE(solve("&dom { 32767..32768 } = x.\n"
                      "&dom { 32768 } = y.\n"
                      "&nsum { 1073741823*x*y; -1073741823*z } = 0.\n") == S({"x=32767 y=32768 z=1073709056"}));
    }
}

TEST_CASE_METHOD(Fixture, "propagation strength", "[solving]") {
    // solve without translation and return the number of choices
    auto choices = [this](std::string const &str, bool satisfiable = true, bool hall = false) -> double {
        auto ctl = Clingo::Control{lib, {"0"}};
        auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
        prp.config() = make_config(0, 0, 0, 0, 0, DEFAULT_MIN_INT, DEFAULT_MAX_INT, true, false, false);
        prp.config().propagate_hall = hall;
        ctl.parse_string(THEORY);

        auto prg = Clingo::AST::Program{lib};
        auto state = RewriteState{};
        Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
            transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
        });
        ctl.join(prg);
        ctl.ground();
        REQUIRE(ctl.solve().satisfiable() == satisfiable);
        return ctl.stats()["solving"]["solvers"]["choices"].value();
    };
    SECTION("sum") {
        REQUIRE(choices("&dom{0..1}=x. &dom{0..1}=y. &sum{ x; y } <= 0.") == 0);
        REQUIRE(choices("&dom{0..1}=x. &dom{0..1}=y. &sum{ -1*x; -1*y } <= -2.") == 0);
    }
    SECTION("nsum") {
        // the only solution follows from the bounds of the other factor
        REQUIRE(choices("&dom{4..9}=x. &dom{3..9}=y. &nsum{ x*y } <= 14.") == 0);
        REQUIRE(choices("&dom{4..9}=x. &dom{-9.. -3}=y. &nsum{ x*y } >= -14.") == 0);
        REQUIRE(choices("&dom{-9.. -4}=x. &dom{-9.. -3}=y. &nsum{ 2*x*y } <= 29.") == 0);
        REQUIRE(choices("&dom{-3..3}=x. &dom{0..3}=y. &nsum{ x*y } <= -9.") == 0);
        REQUIRE(choices("&dom{-3..3}=x. &dom{0..3}=y. &nsum{ x*y } >= 9.") == 0);
        REQUIRE(choices("&dom{2..9}=x. &dom{3..9}=y. &dom{-9..0}=z. &nsum{ x*y; -1*z } <= 6.") == 0);
    }
    SECTION("distinct") {
        // the bound of x becomes equal to the value of y only after the value
        // of z has been propagated
        for (auto const *distinct : {"&distinct{ x; y; z }.", "&distinct{ 0-x; 0-y; 0-z }."}) {
            REQUIRE(choices("&dom{0..2}=x. &dom{1..1}=y. &dom{2..6}=z. &sum{ y; z } <= 3. " + std::string{distinct}) ==
                    0);
            REQUIRE(choices("&dom{4..6}=x. &dom{5..5}=y. &dom{0..4}=z. &sum{ y; z } >= 9. " + std::string{distinct}) ==
                    0);
        }
    }
    SECTION("distinct with Hall intervals") {
        // there are fewer values than elements
        REQUIRE(choices("&dom{1..4}=x(I) :- I=1..5. &distinct{ x(I) : I=1..5 }.", false, true) == 0);
        REQUIRE(choices("&dom{1..4}=x(I) :- I=1..5. &distinct{ x(I) : I=1..5 }.", false) > 0);
        // the first two elements occupy the values 1 and 2
        for (auto const *distinct : {"&distinct{ x; y; z }.", "&distinct{ x+2; y+2; z+2 }.", "&distinct{ -x; -y; -z }.",
                                     "&distinct{ 2*x; 2*y; 2*z }.", "&distinct{ x+x-x; y+z-z; z }."}) {
            REQUIRE(choices("&dom{1..2}=x. &dom{1..2}=y. &dom{1..3}=z. &sum{ x } < y. " + std::string{distinct}, true,
                            true) == 0);
        }
    }
    SECTION("disjoint") {
        // the upper bound of x has to be propagated after y has been assigned,
        // which is only possible after b has been propagated
        REQUIRE(choices("&dom{1..1}=a. &dom{1..2}=b. &dom{4..5}=x. &dom{0..5}=y. &sum{ y; -1*b } >= 3. "
                        "&disjoint{ a@1; b@1; x@1; y@1 }.") == 0);
        // intervals that do not fit into a window with others are pushed
        REQUIRE(choices("&dom{0..1}=a. &dom{0..2}=x. &disjoint{ a@2; x@2 }.") == 0);
        REQUIRE(choices("&dom{1..2}=a. &dom{0..2}=x. &disjoint{ a@2; x@2 }.") == 0);
        // the loose interval x is pushed past two components
        REQUIRE(choices("&dom{0..0}=a. &dom{3..3}=b. &dom{0..5}=x. &disjoint{ a@2; b@2; x@4 }.") == 0);
        REQUIRE(choices("&dom{-1.. -1}=a. &dom{-4.. -4}=b. &dom{-8.. -3}=x. &disjoint{ a@2; b@2; x@4 }.") == 0);
        // the interval starts before the ones in the window, which have equal bounds
        REQUIRE(choices("&dom{5..6}=a. &dom{5..6}=b. &dom{4..6}=x. &disjoint{ a@1; b@1; x@2 }.", false) == 0);
        REQUIRE(choices("&dom{-6.. -5}=a. &dom{-6.. -5}=b. &dom{-7.. -5}=x. &disjoint{ a@1; b@1; x@2 }.", false) == 0);
    }
}

TEST_CASE_METHOD(Fixture, "prefer clauses", "[solving]") {
    // solve and return the number of weight constraints and clauses
    auto translate = [this](uint32_t limit, uint32_t clause_limit, bool literals_only) -> std::pair<double, double> {
        auto ctl = Clingo::Control{lib, {"0"}};
        auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
        prp.config() = make_config(1, 1000, clause_limit, 0, 0, 0, 1, true, literals_only, false);
        prp.config().set_prefer_clause_limit(limit);
        ctl.parse_string(THEORY);
        auto prg = Clingo::AST::Program{lib};
        auto state = RewriteState{};
        // at most two of the four variables can be one
        Clingo::AST::parse(lib, "&sum { w; x; y; z } <= 2.", [&](auto const &stm) -> auto {
            transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
        });
        ctl.join(prg);
        ctl.ground();
        auto hnd = SolveEventHandler{prp};
        REQUIRE(ctl.solve({}, std::ref(hnd)).satisfiable());
        REQUIRE(hnd.models.size() == 11);
        auto stats = ctl.stats()["user_step"]["Clingcon"]["Translate"];
        return {stats["Weight constraints"].value(), stats["Clauses"].value()};
    };
    REQUIRE(translate(0, 1000, false) == std::pair{1.0, 0.0});
    REQUIRE(translate(20, 1000, false) == std::pair{0.0, 4.0});
    REQUIRE(translate(2, 1000, false) == std::pair{1.0, 0.0});
    // the limit for clauses is respected
    REQUIRE(translate(20, 2, false) == std::pair{1.0, 0.0});
    // there are no clauses
    REQUIRE(translate(20, 1000, true) == std::pair{1.0, 0.0});
}

TEST_CASE_METHOD(Fixture, "statistics", "[solving]") {
    auto ctl = Clingo::Control{lib, {"0"}};
    auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
    prp.config() = make_config(0, 0, 0, 0, 0, 0, 3, true, false, false);
    ctl.parse_string(THEORY);

    auto prg = Clingo::AST::Program{lib};
    auto state = RewriteState{};
    auto const *str = "&minimize{ x; y }. #program ext. #program unsat. &sum{ x } >= 4.";
    Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
        transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
    });
    ctl.join(prg);

    // the objective is counted once in the step it has been added
    auto count = [&](char const *part) -> std::pair<double, double> {
        ctl.ground({{part, {}}});
        auto hnd = SolveEventHandler{prp};
        static_cast<void>(ctl.solve({}, std::ref(hnd)).satisfiable());
        auto get = [&](char const *key) -> double {
            return ctl.stats()[key]["Clingcon"]["Problem"]["Constraints"].value();
        };
        return {get("user_step"), get("user_accu")};
    };
    REQUIRE(count("base") == std::pair{1.0, 1.0});
    REQUIRE(count("ext") == std::pair{0.0, 1.0});
    REQUIRE(count("unsat") == std::pair{0.0, 1.0});
}

TEST_CASE_METHOD(Fixture, "statistics about removed constraints", "[solving]") {
    auto ctl = Clingo::Control{lib, {"1"}};
    auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
    prp.config() = make_config(0, 0, 0, 0, 0, 0, 3, true, false, false);
    ctl.parse_string(THEORY);

    auto prg = Clingo::AST::Program{lib};
    auto state = RewriteState{};
    // the constraint is implied by the bounds added in the second step
    auto const *str = "&sum{ x; y } <= 4. #program ext. &sum{ x } <= 1. &sum{ y } <= 1.";
    Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
        transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
    });
    ctl.join(prg);

    auto count = [&](char const *part) -> std::pair<double, double> {
        ctl.ground({{part, {}}});
        auto hnd = SolveEventHandler{prp};
        REQUIRE(ctl.solve({}, std::ref(hnd)).satisfiable());
        auto get = [&](char const *key) -> double {
            return ctl.stats()[key]["Clingcon"]["Problem"]["Constraints"].value();
        };
        return {get("user_step"), get("user_accu")};
    };
    REQUIRE(count("base") == std::pair{1.0, 1.0});
    REQUIRE(count("ext") == std::pair{-1.0, 0.0});
}

TEST_CASE_METHOD(Fixture, "unbounded variables", "[solving]") {
    // Get the number for each step together with the accumulated one.
    auto unbounded = [&](std::string const &str, std::vector<char const *> const &parts = {"base"}) {
        auto ctl = Clingo::Control{lib, {"1"}};
        auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
        ctl.parse_string(THEORY);
        auto prg = Clingo::AST::Program{lib};
        auto state = RewriteState{};
        Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
            transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
        });
        ctl.join(prg);
        std::vector<std::pair<double, double>> res;
        for (auto const *part : parts) {
            ctl.ground({{part, {}}});
            auto hnd = SolveEventHandler{prp};
            REQUIRE(ctl.solve({}, std::ref(hnd)).satisfiable());
            auto get = [&](char const *key) -> double {
                return ctl.stats()[key]["Clingcon"]["Problem"]["Unbounded"].value();
            };
            res.emplace_back(get("user_step"), get("user_accu"));
        }
        return res;
    };
    using Counts = std::vector<std::pair<double, double>>;
    // constraints in heads and bodies are treated alike
    REQUIRE(unbounded("a :- &sum{ x } > 3.") == Counts{{1, 1}});
    REQUIRE(unbounded("{ a }. &sum{ x } > 3 :- a.") == Counts{{1, 1}});
    REQUIRE(unbounded("&diff{ x - y } <= 5.") == Counts{{2, 2}});
    // one bound is enough
    REQUIRE(unbounded("&sum{ x } > 3.") == Counts{{0, 0}});
    REQUIRE(unbounded(":- &sum{ x } > 3.") == Counts{{0, 0}});
    REQUIRE(unbounded("&dom{ 0..5 } = x. &sum{ x; 3 } <= y.") == Counts{{0, 0}});
    // auxiliary variables are not counted
    REQUIRE(unbounded("{ a }. &dom{ 0..5 } = x. &sum{ x; y : a } <= 3.") == Counts{{1, 1}});
    // the number is not summed up over steps
    REQUIRE(unbounded("a :- &sum{ x } > 3. "
                      "#program more. b :- &sum{ y } > 3. "
                      "#program none. "
                      "#program dom. &dom{ 0..5 } = x.",
                      {"base", "more", "none", "dom"}) == Counts{{1, 1}, {2, 2}, {2, 2}, {1, 1}});
}

TEST_CASE_METHOD(Fixture, "short reasons", "[solving]") {
    // Note: The bound of y implies that z is zero. The one of x, which is set
    // first, is not needed because there is enough slack.
    std::string const str = "{ a; b }. #heuristic a. [2,true] #heuristic b. [1,true] "
                            "&dom{ 0..1 } = x. &dom{ 0..1 } = y. &dom{ 0..1 } = z. "
                            "&sum{ x } >= 1 :- a. &sum{ y } >= 1 :- b. ";
    auto refined = [&](std::string const &sum, bool refine) -> double {
        auto ctl = Clingo::Control{lib, {"1", "--heuristic=Domain", "--rand-freq=0"}};
        auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
        prp.config() = make_config(0, 0, 0, 0, 0, 0, 1, true, false, false);
        prp.config().set_refine_reasons(refine);
        ctl.parse_string(THEORY);
        auto prg = Clingo::AST::Program{lib};
        auto state = RewriteState{};
        Clingo::AST::parse(lib, str + sum, [&](auto const &stm) -> auto {
            transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
        });
        ctl.join(prg);
        ctl.ground();
        auto hnd = SolveEventHandler{prp};
        REQUIRE(ctl.solve({}, std::ref(hnd)).satisfiable());
        REQUIRE(hnd.models == S({"a b x=1 y=1 z=0"}));
        return ctl.stats()["user_step"]["Clingcon"]["Thread"][0]["Refined reason"].value();
    };
    REQUIRE(refined("&sum{ x; 5*y; 5*z } <= 7.", true) == 1);
    REQUIRE(refined("&sum{ -x; -5*y; -5*z } >= -7.", true) == 1);
    REQUIRE(refined("&sum{ x; 5*y; 5*z } <= 7.", false) == 0);
    // there is not enough slack
    REQUIRE(refined("&sum{ x; 5*y; 5*z } <= 10. &sum{ x; y; z } <= 2.", true) == 0);
}

TEST_CASE_METHOD(Fixture, "priorities", "[solving]") {
    // Note: The fixture compares translated and untranslated objectives.
    std::string const base = "&dom{0..5} = x. &dom{0..5} = y. &sum{ x; y } >= 4. ";
    REQUIRE(solve(base + "&minimize{ x@2; y@1 }.") == S({"x=0 y=4"}));
    REQUIRE(solve(base + "&minimize{ x@1; y@2 }.") == S({"x=4 y=0"}));
    REQUIRE(solve(base + "&maximize{ x@2 }. &minimize{ y@1 }.") == S({"x=5 y=0"}));
    // levels can be negative and there can be levels without variables
    REQUIRE(solve(base + "&minimize{ x@ -1; y@ -2; 3@1 }.") == S({"x=0 y=4"}));
    // variables can occur on several levels
    REQUIRE(solve(base + "&minimize{ x@3; y@3; x@2; -1*y@1 }.") == S({"x=0 y=4"}));
    REQUIRE(solve(base + "&minimize{ x@3; y@3; -1*x@2; y@1 }.") == S({"x=4 y=0"}));
    REQUIRE(solve(base + "&dom{0..2} = z. &sum{ x; z } >= 3. &minimize{ x@3; y@3; -1*z@2; 2*x@2; z@1; -3*y@1 }.") ==
            S({"x=1 y=3 z=2"}));
    // all optimal solutions are found if a level does not decide between them
    REQUIRE(solve(base + "&dom{0..1} = z. &minimize{ x@3; y@1 }.") == S({"x=0 y=4 z=0", "x=0 y=4 z=1"}));
    REQUIRE(solve(base + "&minimize{ x@1; y@1 }.") == S({"x=0 y=4", "x=1 y=3", "x=2 y=2", "x=3 y=1", "x=4 y=0"}));
    // conditions
    REQUIRE(solve(base + "{a}. &minimize{ x@2 : a; 1@1 : not a; y@0 }.") == S({"a x=0 y=4"}));
    REQUIRE(solve(base + "{a}. &minimize{ x@1 : a; 1@2 : a; y@0 }.") == S({"x=4 y=0", "x=5 y=0"}));
    // elements with false conditions
    REQUIRE(solve(base + "{a}. :- a. &minimize{ x@1 : a; y@0 }.") == S({"x=4 y=0", "x=5 y=0"}));
    // the values of the first level would leave no room for the others if the
    // levels were combined into one sum
    REQUIRE(solve("&dom{0..3} = x. &dom{0..3} = y. &dom{0..3} = z. &sum{ x; y; z } >= 5. "
                  "&minimize{ 300000000*x@3; 300000000*y@2; 300000000*z@1 }.") == S({"x=0 y=2 z=3"}));
}

TEST_CASE_METHOD(Fixture, "prefer small costs", "[solving]") {
    // return the first solution
    auto solve = [this](std::string const &str, SignMinimize sign_minimize = SignMinimize::Direct) -> std::string {
        auto ctl = Clingo::Control{lib, {"1", "--rand-freq=0"}};
        auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
        prp.config() = make_config(0, 0, 0, 0, 0, -9, 9, true, false, false);
        prp.config().sign_minimize = sign_minimize;
        ctl.parse_string(THEORY);
        auto prg = Clingo::AST::Program{lib};
        auto state = RewriteState{};
        Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
            transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
        });
        ctl.join(prg);
        ctl.ground();
        auto hnd = SolveEventHandler{prp};
        REQUIRE(ctl.solve({}, std::ref(hnd)).satisfiable());
        return hnd.models.at(0);
    };
    std::string const base = "&dom{ -9..9 } = x. &dom{ -9..9 } = y. ";
    REQUIRE(solve(base + "&minimize{ x; -2*y }.", SignMinimize::None) == "x=0 y=0");
    REQUIRE(solve(base + "&minimize{ x; -2*y }.") == "x=-9 y=9");
    REQUIRE(solve(base + "&maximize{ x }.") == "x=9 y=0");
    // the highest priority counts
    REQUIRE(solve(base + "&minimize{ x@1; y@1; -1*x@2 }.") == "x=9 y=-9");
    // the preferences are based on the simplified objective
    REQUIRE(solve(base + "&minimize{ x; -2*x }.") == "x=9 y=0");
    REQUIRE(solve(base + "&minimize{ x@2; -1*x@2; -1*x@1 }.") == "x=9 y=0");
    // literals for thresholds in the program are considered too
    REQUIRE(solve(base + "{ b }. &sum{ x } <= 5 :- b. &maximize{ x }.") == "x=9 y=0");
    // follow constraints
    auto const *total = "&dom{ -9..9 } = z. &sum{ x; -1*y } >= z. &maximize{ z }.";
    REQUIRE(solve(base + total, SignMinimize::Follow) == "x=9 y=-9 z=9");
}

TEST_CASE_METHOD(Fixture, "separate levels", "[solving]") {
    auto ctl = Clingo::Control{lib, {"0", "--rand-freq=0", "--enum-mode=user"}};
    auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
    prp.config() = make_config(0, 0, 0, 0, 0, 0, 9, true, false, false);
    prp.config().opt_scheme = OptScheme::Levels;
    // start with large values
    prp.config().sign_minimize = SignMinimize::None;
    prp.config().set_sign_value(10);
    ctl.parse_string(THEORY);
    auto prg = Clingo::AST::Program{lib};
    auto state = RewriteState{};
    auto const *str = "&sum{ x; y } >= 7. &sum{ x; z } >= 9. &sum{ y; -1*z } >= -5. &sum{ x } >= 2. "
                      "&minimize{ x@3; y@2; z@1 }.";
    Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
        transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
    });
    ctl.join(prg);
    ctl.ground();

    // Note: Levels are also optimized one after the other in later solve calls.
    for (int call = 0; call != 2; ++call) {
        CAPTURE(call);
        auto hnd = SolveEventHandler{prp};
        auto res = ctl.solve({}, std::ref(hnd));
        REQUIRE(res.satisfiable());
        REQUIRE(res.exhausted());
        REQUIRE(hnd.models.back() == "x=2 y=5 z=7");
        // a level only changes if the ones with higher priorities are optimal
        auto value = [](std::string const &model, size_t level) -> char { return model.at((4 * level) + 2); };
        size_t level = 0;
        for (size_t i = 1; i < hnd.models.size(); ++i) {
            auto const &a = hnd.models[i - 1];
            auto const &b = hnd.models[i];
            CAPTURE(a, b);
            while (level < 3 && value(a, level) == value(b, level)) {
                REQUIRE(value(a, level) == value(hnd.models.back(), level));
                ++level;
            }
            REQUIRE(level < 3);
            REQUIRE(value(b, level) < value(a, level));
        }
        REQUIRE(hnd.models.size() > 3);
    }
}

TEST_CASE_METHOD(Fixture, "bisect costs", "[solving]") {
    // the lower bound is only found by search
    auto const *str =
        "{ a }. &dom{ 0..1000 } = x. &dom{ 0..1000 } = y. &sum{ x } >= 137 :- a. &sum{ x } >= 137 :- not a. "
        "&sum{ x; y } >= 1000. &minimize{ x@2; y@1 }.";
    auto solve = [&](char const *threads, TargetLimit const &limit = DEFAULT_TARGET_LIMIT) -> size_t {
        auto ctl =
            Clingo::Control{lib, {"0", thread_option(threads), OPT_STRATEGY, LEARN_EXPLICIT, "--enum-mode=user"}};
        auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
        prp.config() = make_config(0, 0, 0, 0, 0, 0, 1000, true, false, false);
        prp.config().opt_scheme = OptScheme::Bisect;
        prp.config().target_limit = limit;
        // start with large values
        prp.config().sign_minimize = SignMinimize::None;
        prp.config().set_sign_value(1001);
        ctl.parse_string(THEORY);
        auto prg = Clingo::AST::Program{lib};
        auto state = RewriteState{};
        Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
            transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
        });
        ctl.join(prg);
        ctl.ground();
        size_t num = 0;
        for (int call = 0; call != 2; ++call) {
            CAPTURE(threads, limit.min_effort, call);
            auto hnd = SolveEventHandler{prp};
            auto res = ctl.solve({}, std::ref(hnd));
            REQUIRE(res.satisfiable());
            REQUIRE(res.exhausted());
            auto stats = ctl.stats()["user_step"]["Clingcon"];
            REQUIRE(stats["Costs"][0].value() == 137);
            REQUIRE(stats["Costs"][1].value() == 863);
            for (size_t level = 0; level != 2; ++level) {
                CAPTURE(level);
                auto targets = stats["Targets"][level];
                // Note: The lower bound is already known in the second call.
                if (call == 0 && limit.min_effort == DEFAULT_TARGET_LIMIT.min_effort) {
                    REQUIRE(targets["Given up"].value() == 0);
                    REQUIRE((level > 0 || targets["Reached"].value() > 0));
                    REQUIRE((level > 0 || targets["Refuted"].value() > 0));
                }
            }
            num = std::max(num, hnd.models.size());
        }
        return num;
    };
    // the steps are doubled and then the range is halved
    REQUIRE(solve("-t1") < 40);
    solve("-t4");
    // give up on targets whenever possible
    //
    // Note: Applications do not use guards when splitting. Here, it covers
    // guards that depend on guiding paths.
    for (auto const *threads : {"-t1", "-t4", "-t4,split"}) {
        for (uint32_t effort : {0, 1, 10}) {
            solve(threads, {.min_effort = effort});
        }
    }
}

TEST_CASE_METHOD(Fixture, "bisect after constant objective", "[solving]") {
    // the constant objective must not be translated
    auto ctl = Clingo::Control{lib, {"0", OPT_STRATEGY}};
    auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
    prp.config() = make_config(0, 0, 0, 0, 1000, 0, 5, true, false, false);
    prp.config().opt_scheme = OptScheme::Bisect;
    ctl.parse_string(THEORY);
    auto prg = Clingo::AST::Program{lib};
    auto state = RewriteState{};
    auto const *str = "&sum{ x; y } >= 7. &minimize{ x-x@1 }. #program extend. &minimize{ x@2; y@1 }.";
    Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
        transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
    });
    ctl.join(prg);
    for (auto const *part : {"base", "extend"}) {
        ctl.ground({{part, {}}});
        auto hnd = SolveEventHandler{prp};
        REQUIRE(ctl.solve({}, std::ref(hnd)).satisfiable());
        REQUIRE(prp.has_minimize());
    }
    auto stats = ctl.stats()["user_step"]["Clingcon"];
    REQUIRE(stats["Costs"][0].value() == 2);
    REQUIRE(stats["Costs"][1].value() == 5);
}

TEST_CASE_METHOD(Fixture, "priorities multi-shot", "[solving]") {
    for (auto [translate, separate] : {std::pair{0U, false}, {0U, true}, {1000U, false}}) {
        for (auto const *threads : {"-t1", "-t4"}) {
            CAPTURE(translate, separate, threads);
            auto ctl = Clingo::Control{lib, {"0", thread_option(threads), OPT_STRATEGY, LEARN_EXPLICIT}};
            auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
            prp.config() = make_config(0, 0, 0, 0, translate, 0, 5, true, false, false);
            prp.config().opt_scheme = separate ? OptScheme::Levels : OptScheme::Joint;
            ctl.parse_string(THEORY);

            auto prg = Clingo::AST::Program{lib};
            auto state = RewriteState{};
            auto const *str = "&sum{ x; y; z } >= 7. &minimize{ x@2 }. "
                              "#program low. &minimize{ y@1 }. "
                              "#program high. &minimize{ y@3 }. "
                              "#program extend. &minimize{ -2*x@2; 7@2 }. "
                              "#program same.";
            Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
                transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
            });
            ctl.join(prg);

            // solve and return the costs of the last model
            auto solve = [&](char const *part) -> std::vector<double> {
                ctl.ground({{part, {}}});
                auto hnd = SolveEventHandler{prp};
                REQUIRE(ctl.solve({}, std::ref(hnd)).satisfiable());
                auto res = std::vector<double>{};
                if (translate > 0) {
                    REQUIRE(!prp.has_minimize());
                    auto costs = ctl.stats()["summary"]["costs"];
                    for (size_t i = 0; i != costs.array().size(); ++i) {
                        res.emplace_back(costs[i].value());
                    }
                } else {
                    auto num = prp.get_minimize().levels().size();
                    auto stats = ctl.stats()["user_step"]["Clingcon"];
                    for (size_t i = 0; i != num; ++i) {
                        res.emplace_back(stats["Costs"][i].value());
                    }
                }
                return res;
            };
            using V = std::vector<double>;
            REQUIRE(solve("base") == V({0}));
            // x=0 y=2 z=5
            REQUIRE(solve("low") == V({0, 2}));
            // y=0 x=2 z=5
            REQUIRE(solve("high") == V({0, 2, 0}));
            // y=0 x=5 z=2
            REQUIRE(solve("extend") == V({0, 2, 0}));
            REQUIRE(solve("same") == V({0, 2, 0}));
        }
    }
}

TEST_CASE_METHOD(Fixture, "mixed objectives", "[solving]") {
    // solve and return the number of warnings
    auto warnings = [this](std::string const &str, uint32_t translate_minimize) -> int {
        auto num = 0;
        auto logger = Clingo::Logger{[&num](Clingo::Message const &msg) -> void {
            if (msg.code == Clingo::MessageCode::warn && msg.text.find("&minimize") != std::string_view::npos) {
                ++num;
            }
        }};
        auto ctl = Clingo::Control{lib, {"0"}, &logger};
        auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
        prp.config() = make_config(0, 0, 0, 0, translate_minimize, 0, 2, true, false, false);
        ctl.parse_string(THEORY);

        auto prg = Clingo::AST::Program{lib};
        auto state = RewriteState{};
        Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
            transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
        });
        ctl.join(prg);
        ctl.ground();
        auto hnd = SolveEventHandler{prp};
        REQUIRE(ctl.solve({}, std::ref(hnd)).satisfiable());
        return num;
    };
    REQUIRE(warnings("{a}. &minimize{ x }. #minimize{ 1: a }.", 0) == 1);
    REQUIRE(warnings("{a}. &minimize{ x }. :~ a. [1@2]", 0) == 1);
    REQUIRE(warnings("{a}. &minimize{ x }. #minimize{ 1: a }.", 100) == 0);
    REQUIRE(warnings("{a}. &minimize{ x }.", 0) == 0);
    REQUIRE(warnings("{a}. #minimize{ 1: a }.", 0) == 0);
}

TEST_CASE_METHOD(Fixture, "large values", "[solving]") {
    // solve a program and return the number of models and the best cost
    auto run = [this](std::string const &str, double weight_constraint_ratio,
                      uint32_t translate_minimize) -> std::pair<int, double> {
        auto ctl = Clingo::Control{lib, {"0"}};
        auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
        prp.config() = make_config(weight_constraint_ratio, 0, 0, 0, translate_minimize, DEFAULT_MIN_INT,
                                   DEFAULT_MAX_INT, true, false, false);
        ctl.parse_string(THEORY);

        auto prg = Clingo::AST::Program{lib};
        auto state = RewriteState{};
        Clingo::AST::parse(lib, str, [&](auto const &stm) -> auto {
            transform(lib, stm, state, [&](Clingo::AST::Node const &stm) -> auto { prg.add(stm); }, true);
        });
        ctl.join(prg);
        ctl.ground();

        auto hnd = SolveEventHandler{prp};
        auto res = ctl.solve({}, std::ref(hnd));
        REQUIRE(res.satisfiable());
        auto num = static_cast<int>(hnd.models.size());
        if (str.find("&minimize") == std::string::npos) {
            return {num, 0};
        }
        return {num, prp.has_minimize() ? ctl.stats()["user_step"]["Clingcon"]["Costs"][static_cast<size_t>(0)].value()
                                        : ctl.stats()["summary"]["costs"][static_cast<size_t>(0)].value()};
    };
    SECTION("weight constraints") {
        // the sum of weights exceeds the range supported by clasp
        auto const *prg = "&dom{0..1} = x(X) :- X=1..5. &sum{ (900000000+X)*x(X) : X=1..5 } <= 1000000000.";
        REQUIRE(run(prg, 0, 0).first == 6);
        REQUIRE(run(prg, 100, 0).first == 6);
    }
    SECTION("objectives") {
        constexpr auto max = std::numeric_limits<uint32_t>::max();
        // the cost exceeds the range of variables
        auto const *prg = "&dom{0..3} = x. &dom{0..3} = y. &sum{ x; y } >= 3. "
                          "&minimize{ 1000000000*x; 900000000*y }.";
        REQUIRE(run(prg, 0, 0).second == 2700000000.0);
        REQUIRE(run(prg, 0, max).second == 2700000000.0);
        // the constant part of the translated objective exceeds the range
        // supported by clasp
        prg = "&dom{100000..100002} = x. &minimize{ 100000*x }.";
        REQUIRE(run(prg, 0, 0).second == 10000000000.0);
        REQUIRE(run(prg, 0, max).second == 10000000000.0);
    }
    SECTION("range of objectives") {
        // the difference between the smallest and largest cost has to be
        // representable
        std::string const dom = "&dom{0..1} = x(X) :- X=1..5. ";
        REQUIRE(run(dom + "&minimize{ 1073741823*x(X) : X=1..4 }.", 0, 0).second == 0.0);
        REQUIRE_THROWS_AS(run(dom + "&minimize{ 1073741823*x(X) : X=1..5 }.", 0, 0), std::exception);
        // each level has its own range
        REQUIRE(run(dom + "&minimize{ 1073741823*x(X)@X : X=1..5 }.", 0, 0).second == 0.0);
    }
    SECTION("translate fixed objectives") {
        auto check = [this](uint32_t translate_minimize) -> bool {
            auto ctl = Clingo::Control{lib, {"0"}};
            auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
            prp.config().set_translate_minimize(translate_minimize);
            ctl.parse_string(THEORY);
            ctl.parse_string("&dom{1..1} = x. &minimize{ x }.");
            ctl.ground();
            REQUIRE(ctl.solve().satisfiable());
            return prp.has_minimize();
        };
        REQUIRE(check(0));
        REQUIRE(!check(1));
    }
    SECTION("extend translated objectives") {
        // once translated, objectives cannot be extended with constants
        // exceeding the range supported by clasp
        auto ctl = Clingo::Control{lib, {"0"}};
        auto &prp = ctl.register_propagator(std::make_unique<Propagator>(lib));
        prp.config().set_translate_minimize(std::numeric_limits<uint32_t>::max());
        ctl.parse_string(THEORY);
        ctl.parse_string("&dom{0..2} = x. &minimize{ x }."
                         "#program step. &dom{100000..100002} = y. &minimize{ 100000*y }.");
        ctl.ground();
        REQUIRE(ctl.solve().satisfiable());
        REQUIRE(!prp.has_minimize());
        std::string message;
        try {
            ctl.ground({{"step", {}}});
            static_cast<void>(ctl.solve().satisfiable());
        } catch (std::exception const &e) {
            message = e.what();
        }
        REQUIRE(message.find("values too large to extend translated objective") != std::string::npos);
    }
}

TEST_CASE_METHOD(Fixture, "conditional sum", "[solving]") {
    // Note: this example is only fast if the domains of the auxiliary variables
    // are considered before propagating constraints
    REQUIRE(solve("{p; q}. &dom{-2..0} = x. &dom{-6..2} = y. &sum{ -2*x : p; -2*y : not q } = 3.") == S({}));
    SECTION("basic") {
        REQUIRE(solve("a. &sum{ x : a } = 5.") == S({"a x=5"}));
        REQUIRE(solve("{a}. &sum{ x : a } = 5.") == S({"a x=5"}));
        REQUIRE(solve("{a}. &dom{7..7}=x. &sum{ x : a } = 0. :- a.") == S({"x=7"}));
        REQUIRE(solve("{a}. &dom{0..3}=x. &sum{ x : a } <= 2.") ==
                S({"a x=0", "a x=1", "a x=2", "x=0", "x=1", "x=2", "x=3"}));
        REQUIRE(solve("{a}. &sum{ x : a } = -3.", -5, 5) == S({"a x=-3"}));
    }
    SECTION("negative bounds") {
        REQUIRE(solve("{a}. &dom{-2..2}=x. &sum{ x : a } <= 1.") ==
                S({"a x=-1", "a x=-2", "a x=0", "a x=1", "x=-1", "x=-2", "x=0", "x=1", "x=2"}));
        REQUIRE(solve("{a}. &dom{-2..2}=x. &minimize{ x : a }.") == S({"a x=-2"}));
    }
    SECTION("multiple elements") {
        REQUIRE(solve("{a}. {b}. &dom{0..5}=x. &dom{0..5}=y. "
                      "&sum{ x:a; y:b } = 5. :- not a. :- not b.") ==
                S({"a b x=0 y=5", "a b x=1 y=4", "a b x=2 y=3", "a b x=3 y=2", "a b x=4 y=1", "a b x=5 y=0"}));
        REQUIRE(solve("{a}. {b}. &dom{5..5}=x. &dom{0..0}=y. "
                      "&sum{ x:a; y:b } = 5. :- not a. :- b.") == S({"a x=5 y=0"}));
        REQUIRE(solve("{a}. {b}. &sum{ x:a; y:b } = 5. :- a. :- b.", 0, 0) == S({}));
    }
    SECTION("coefficients and constants") {
        REQUIRE(solve("{a}. &sum{ 2*x : a } = 10. :- not a.") == S({"a x=5"}));
        REQUIRE(solve("{a}. &sum{ -1*x : a } = -5. :- not a.") == S({"a x=5"}));
        REQUIRE(solve("{a}. &sum{ 3 : a } = 3. :- not a.") == S({"a"}));
        REQUIRE(solve("{a}. &sum{ 0 : a } = 0.") == S({"", "a"}));
    }
    SECTION("naf condition") {
        REQUIRE(solve("{a}. &sum{ x : not a } = 5. :- a.") == S({"x=5"}));
        REQUIRE(solve("{a}. &dom{0..0}=x. &sum{ x : not a } = 0. :- not a.") == S({"a x=0"}));
    }
    SECTION("mixed conditional and unconditional") {
        REQUIRE(solve("{a}. &dom{2..2}=x. &sum{ x; y:a } = 5. :- not a.") == S({"a x=2 y=3"}));
        REQUIRE(solve("{a}. &dom{2..2}=x. &dom{0..0}=y. &sum{ x; y:a } = 2. :- a.") == S({"x=2 y=0"}));
    }
    SECTION("conjunction of conditions") {
        REQUIRE(solve("{a}. {b}. &sum{ x : a,b } = 5. :- not a. :- not b.") == S({"a b x=5"}));
        REQUIRE(solve("{a}. {b}. &dom{0..0}=x. &sum{ x : a,b } = 0. :- not a. :- b.") == S({"a x=0"}));
    }
    SECTION("grounding") {
        REQUIRE(solve("p(1..3). {a(N) : p(N)}. #show a/1. &sum{ N : a(N), p(N) } = 6.") == S({"a(1) a(2) a(3)"}));
        REQUIRE(solve("p(1..3). {a(N) : p(N)}. #show a/1. &sum{ N : a(N), p(N) } = 3.") == S({"a(1) a(2)", "a(3)"}));
    }
}

TEST_CASE_METHOD(Fixture, "domains with gaps", "[solving]") {
    SECTION("sums") {
        REQUIRE(solve("&dom{0;457}=x. &dom{0;5;6;100}=y. &sum{x; -5*y} <= -20.") ==
                S({"x=0 y=100", "x=0 y=5", "x=0 y=6", "x=457 y=100"}));
        REQUIRE(solve("&dom{-9; -3;0;4}=x. &dom{-7.. -6;2}=y. &sum{x; -1*y} = 3.") == S({"x=-3 y=-6"}));
        REQUIRE(solve("&dom{0;3;9}=x. &dom{0;4}=y. {a}. a :- &sum{x;y} >= 7. :- a, &sum{x;y} < 7.") ==
                S({"a x=3 y=4", "a x=9 y=0", "a x=9 y=4", "x=0 y=0", "x=0 y=4", "x=3 y=0"}));
        REQUIRE(solve("&dom{0;5}=x. {a}. &sum{x:a} >= 1.") == S({"a x=5"}));
        REQUIRE(solve("&dom{-4;0;3}=x. &dom{-4;0;3}=y. &nsum{x*y} >= 9.") == S({"x=-4 y=-4", "x=3 y=3"}));
    }
    SECTION("distinct and disjoint") {
        REQUIRE(solve("&dom{1;5}=x. &dom{1;5}=y. &dom{1;3;5}=z. &distinct{x;y;z}.") ==
                S({"x=1 y=5 z=3", "x=5 y=1 z=3"}));
        REQUIRE(solve("&dom{0;4}=x. &dom{0;2}=y. &dom{2;6}=z. &disjoint{x@2;y@2;z@2}.") ==
                S({"x=0 y=2 z=6", "x=4 y=0 z=2", "x=4 y=0 z=6", "x=4 y=2 z=6"}));
    }
    SECTION("excluded values") {
        REQUIRE(solve("&dom{0..4}=x. &sum{x} != 2. :- &sum{2*x} = 6. &sum{3*x} != 4.") == S({"x=0", "x=1", "x=4"}));
        REQUIRE(solve("&dom{0..2}=x. &sum{x} != 0. &sum{x} != 2.") == S({"x=1"}));
        REQUIRE(solve("&dom{0..1}=x. &sum{x} != 0. &sum{x} != 1.") == S({}));
    }
    SECTION("large values") {
        // Note: Clasp cannot handle weight constraints with such large weights.
        REQUIRE(solve("&dom{0;1000000000}=x. &dom{5;1000000000}=y. &sum{x; -1*y} != 0.") ==
                S({"x=0 y=1000000000", "x=0 y=5", "x=1000000000 y=5"}));
        REQUIRE(solve("&dom{0..1}=x. &dom{0..1}=y. &sum{1000000000*x; 1000000001*y} <= 800000000.") == S({"x=0 y=0"}));
        REQUIRE(solve("&dom{0;700000000}=x. &dom{0;700000000}=y. &sum{x;y} <= 700000000.") ==
                S({"x=0 y=0", "x=0 y=700000000", "x=700000000 y=0"}));
    }
    SECTION("values") {
        REQUIRE(solve("&dom{0;5;9}=x. a :- &sum{x} = 3. b :- &sum{x} = 5.") == S({"b x=5", "x=0", "x=9"}));
        REQUIRE(solve("&dom{0;5;9}=x. a :- &sum{x} = 0. b :- &sum{2*x} = 18. c :- &sum{x} = 10.") ==
                S({"a x=0", "b x=9", "x=5"}));
        REQUIRE(solve("&dom{4}=x. a :- &sum{x} = 4. b :- &sum{x} = 3. c :- &sum{x} != 4.") == S({"a x=4"}));
        REQUIRE(solve("&dom{0..2}=x. {a}. &sum{x} = 1 :- a. b :- &sum{x} = 1.") ==
                S({"a b x=1", "b x=1", "x=0", "x=2"}));
    }
    SECTION("equalities") {
        REQUIRE(solve("&dom{0..1}=b. &sum{x} = 457*b.") == S({"b=0 x=0", "b=1 x=457"}));
        REQUIRE(solve("&dom{0;457}=x. &dom{0;457}=y. &sum{x;y} = z. &sum{z} = v + 1.") ==
                S({"v=-1 x=0 y=0 z=0", "v=456 x=0 y=457 z=457", "v=456 x=457 y=0 z=457", "v=913 x=457 y=457 z=914"}));
        REQUIRE(solve("&dom{0;5}=x. &dom{1;6}=y. &sum{x} = y.") == S({}));
        // tightens bounds step by step until the budget is used
        REQUIRE(solve("&dom{0..100}=x. &dom{0..100}=y. &sum{x} = y. &sum{2*x} = y + 1.") == S({"x=1 y=1"}));
    }
    SECTION("several domains") {
        REQUIRE(solve("&dom{0;2;4;6}=x. &dom{1..2;5..9}=x.") == S({"x=2", "x=6"}));
        REQUIRE(solve("&dom{0;2;4}=x. &dom{1;3}=x.") == S({}));
        REQUIRE(solve("&dom{0;2;4;6}=x. {a}. &dom{1..2;6}=x :- a. :- not a, &sum{x} <= 3.") ==
                S({"a x=2", "a x=6", "x=4", "x=6"}));
    }
    SECTION("multi-shot") {
        // the domain is restricted before and after introducing literals
        REQUIRE(solve_multi("#program a.\n"
                            "&dom{0;3;5..7;20}=x. {a}. :- a, &sum{x} <= 4."
                            "#program b.\n"
                            "&dom{3..6}=x. &dom{0;9}=y. &sum{x;y} >= 6.",
                            {{"a", {}}, {"b", {}}}) ==
                S({"a x=20", "a x=5", "a x=6", "a x=7", "x=0", "x=20", "x=3", "x=5", "x=6", "x=7", "---", "a x=5 y=9",
                   "a x=6 y=0", "a x=6 y=9", "x=3 y=9", "x=5 y=9", "x=6 y=0", "x=6 y=9"}));
    }
}

TEST_CASE_METHOD(Fixture, "multishot", "[solving]") {
    REQUIRE(solve_multi("#program a.\n"
                        "&dom{ 1..2 } = a.\n"
                        "#program b.\n"
                        "{ b }.\n"
                        "&dom{ 1..1 } = b.\n",
                        {{"a", {}}, {"b", {}}}) ==
            S{{"a=1", "a=2", "---", "a=1 b=1", "a=2 b=1", "b a=1 b=1", "b a=2 b=1"}});
}

TEST_CASE_METHOD(Fixture, "enumerate") {
    REQUIRE(solve_multi("#program prog(id).\n"
                        "{selected(id)}.\n"
                        "&dom{ 1..2 } = val(id).\n",
                        {{"prog", {Clingo::Function(lib, "a", {})}}, {"prog", {Clingo::Function(lib, "b", {})}}}) ==
            S{{"selected(a) val(a)=1",
               "selected(a) val(a)=2",
               "val(a)=1",
               "val(a)=2",
               "---",
               "selected(a) selected(b) val(a)=1 val(b)=1",
               "selected(a) selected(b) val(a)=1 val(b)=2",
               "selected(a) selected(b) val(a)=2 val(b)=1",
               "selected(a) selected(b) val(a)=2 val(b)=2",
               "selected(a) val(a)=1 val(b)=1",
               "selected(a) val(a)=1 val(b)=2",
               "selected(a) val(a)=2 val(b)=1",
               "selected(a) val(a)=2 val(b)=2",
               "selected(b) val(a)=1 val(b)=1",
               "selected(b) val(a)=1 val(b)=2",
               "selected(b) val(a)=2 val(b)=1",
               "selected(b) val(a)=2 val(b)=2",
               "val(a)=1 val(b)=1",
               "val(a)=1 val(b)=2",
               "val(a)=2 val(b)=1",
               "val(a)=2 val(b)=2"}});
}

TEST_CASE_METHOD(Fixture, "optimize") {
    REQUIRE(solve_opt("#program base. "
                      "&dom {-3..9} = x. "
                      "&minimize { x }. "
                      "#program next. "
                      "&sum { x } >= 5.",
                      {{"base", {}}, {"next", {}}}) == O({-3, 5}));
    // constants are kept in later steps
    REQUIRE(solve_opt("#program base. "
                      "&dom {0..3} = x. "
                      "&minimize { x+2 }. "
                      "#program step(t). "
                      "&sum { x } >= t. "
                      "&minimize { 10 }. ",
                      {{"base", {}}, {"step", {Clingo::Number(1)}}, {"step", {Clingo::Number(2)}}}) == O({2, 13, 24}));
}
