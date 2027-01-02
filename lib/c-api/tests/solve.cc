// {{{ MIT License
//
// Copyright Roland Kaminski, Philipp Wanko, and Max Ostrowski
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

#include <clingcon.h>
#include <clingcon/propagator.hh>

#include <clingo/theory.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <iostream>

namespace Clingcon {

using namespace std::string_view_literals;

namespace {

struct Fixture {
    //! A DL assignment.
    using A = std::pair<Clingo::Symbol, double>;
    //! A vector of DL assignments.
    using AV = std::vector<A>;
    //! A vector of symbols.
    using SV = std::vector<Clingo::Symbol>;
    //! A solution in form of a pair of DL assignments and symbols.
    using SP = std::pair<AV, SV>;
    //! A vector solutions.
    using RV = std::vector<SP>;

    //! Encoding for the job shop problem.
    static constexpr char const *ENC = R"(
#const bound=16.

&minimize { bound }.

            machine(1).      machine(2).
task(a). duration(a,1,3). duration(a,2,4).
task(b). duration(b,1,1). duration(b,2,6).
task(c). duration(c,1,5). duration(c,2,5).

1 { cycle(T,U) : task(U), U != T } 1 :- task(T).
1 { cycle(T,U) : task(T), U != T } 1 :- task(U).

reach(M) :- M = #min { T : task(T) }.
reach(U) :- reach(T), cycle(T,U).
:- task(T), not reach(T).

1 { start(T) : task(T) } 1.

permutation(T,U) :- cycle(T,U), not start(U).

seq((T,M),(T,M+1),D) :- task(T), duration(T,M,D), machine(M+1).
seq((T1,M),(T2,M),D) :- permutation(T1,T2), duration(T1,M,D).

&sum {  1*T1 + -1*T2 } <= -D :- seq(T1,T2,D).
&sum { -1*(T,M) } <= 0       :- duration(T,M,D).
&sum {  1*(T,M) } <= bound-D :- duration(T,M,D).

#show permutation/2.
)";

    Fixture() { theory.register_theory(ctl); }

    //! Create a symbol for sequence atoms of task/machine pairs.
    [[nodiscard]] auto seq(Clingo::Symbol const &a, Clingo::Symbol const &b, Clingo::Symbol const &c) const
        -> std::vector<Clingo::Symbol> {
        auto x = Clingo::Function(lib, "permutation", {a, b});
        auto y = Clingo::Function(lib, "permutation", {b, c});
        if (x < y) {
            return {x, y};
        }
        return {y, x};
    }

    //! A DL assignment for task/machine pairs.
    [[nodiscard]] auto ass(Clingo::Symbol const &a, int b, int c) const -> A {
        return A(Clingo::Tuple(lib, {a, Clingo::Number(b)}), c);
    }

    [[nodiscard]] auto ass(int a1, int a2, int b1, int b2, int c1, int c2) const -> std::vector<A> {
        auto a = Clingo::Function(lib, "a", {});
        auto b = Clingo::Function(lib, "b", {});
        auto c = Clingo::Function(lib, "c", {});
        return {
            ass(a, 1, a1), ass(a, 2, a2), ass(b, 1, b1), ass(b, 2, b2), ass(c, 1, c1), ass(c, 2, c2),
        };
    }

    [[nodiscard]] auto sols() const -> RV {
        auto a = Clingo::Function(lib, "a", {});
        auto b = Clingo::Function(lib, "b", {});
        auto c = Clingo::Function(lib, "c", {});
        return {
            SP{ass(1, 7, 0, 1, 4, 11), {seq(b, a, c)}}, // NOLINT
            SP{ass(1, 7, 0, 1, 5, 11), {seq(b, a, c)}}, // NOLINT
            SP{ass(1, 7, 0, 1, 6, 11), {seq(b, a, c)}}, // NOLINT
            SP{ass(2, 7, 0, 1, 5, 11), {seq(b, a, c)}}, // NOLINT
            SP{ass(2, 7, 0, 1, 6, 11), {seq(b, a, c)}}, // NOLINT
            SP{ass(3, 7, 0, 1, 6, 11), {seq(b, a, c)}}, // NOLINT
            SP{ass(6, 12, 0, 1, 1, 7), {seq(b, c, a)}}, // NOLINT
            SP{ass(7, 12, 0, 1, 1, 7), {seq(b, c, a)}}, // NOLINT
            SP{ass(7, 12, 0, 1, 2, 7), {seq(b, c, a)}}, // NOLINT
            SP{ass(8, 12, 0, 1, 1, 7), {seq(b, c, a)}}, // NOLINT
            SP{ass(8, 12, 0, 1, 2, 7), {seq(b, c, a)}}, // NOLINT
            SP{ass(9, 12, 0, 1, 1, 7), {seq(b, c, a)}}, // NOLINT
            SP{ass(9, 12, 0, 1, 2, 7), {seq(b, c, a)}}, // NOLINT
        };
    }
    //! Solutions to the task assignment problem.
    //! A handler to gather statistics in a DL theory.
    class Handler : public Clingo::SolveEventHandler {
      public:
        explicit Handler(Clingo::Theory &theory, bool forward = false) : theory_{&theory}, forward_{forward} {}
        //! Add theory specific statistics.
        void do_stats(Clingo::Stats step, Clingo::Stats accu) override { theory_->stats(step, accu); }
        //! Optionally pass models to the theory, which is needed for optimization.
        auto do_model(Clingo::Model model) -> bool override {
            if (forward_) {
                theory_->model(model);
            }
            return true;
        }

      private:
        Clingo::Theory *theory_; //!< The DL theory.
        bool forward_;           //!< Whether to pass models to the theory.
    };

    //! Solve a given problem returning all models or only the last one.
    //!
    //! In the latter case, models are passed to the theory to enable
    //! optimization and the last model of an optimization run is optimal.
    auto solve(Clingo::Control &ctl, bool last = false, Clingo::ProgramLiteralVector const &assumptions = {}) -> RV {
        using namespace Clingo;
        RV result;
        for (auto &&m : ctl.start_solve(assumptions, SolveFlags::yield, Handler{theory, last})) {
            if (last) {
                result.clear();
            }
            result.emplace_back();
            auto &sol = result.back().first;
            auto &sol_bool = result.back().second;
            for (auto &[key, value] : theory.assignment(m.thread_id())) {
                if (auto *num = std::get_if<int>(&value)) {
                    sol.emplace_back(key, *num);
                } else if (auto *num = std::get_if<double>(&value)) {
                    sol.emplace_back(key, *num);
                } else {
                    REQUIRE(false);
                }
            }
            std::ranges::sort(sol);
            for (auto const &s : m.symbols()) {
                sol_bool.emplace_back(s);
            }
            std::ranges::sort(sol_bool);
        }
        std::ranges::sort(result);
        return result;
    }

    [[maybe_unused]] static void print(RV const &result) {
        for (auto const &[ass, syms] : result) {
            std::cerr << "solution:";
            std::cerr << "\n  symbols:";
            for (auto const &sym : syms) {
                std::cerr << " " << sym;
            }
            std::cerr << "\n  assignment:";
            for (auto const &[sym, val] : ass) {
                std::cerr << " " << sym << "=" << val;
            }
            std::cerr << "\n";
            std::cerr.flush();
        }
    }

    Clingo::Library lib;
    Clingo::Theory theory{lib, clingcon_create};
    Clingo::Control ctl{lib, {"0"}};
    Clingo::Config cfg{ctl.config()};
    Clingo::Symbol sym_a = Function(lib, "a");
    Clingo::Symbol sym_b = Function(lib, "b");
    Clingo::Symbol sym_c = Function(lib, "c");
    Clingo::Symbol sym_d = Function(lib, "d");
    Clingo::Symbol sym_e = Function(lib, "e");
    Clingo::Symbol sym_f = Tuple(lib, {Function(lib, "f"), Function(lib, "f")});
};

} // namespace

TEST_CASE_METHOD(Fixture, "solving base", "[clingo]") { // NOLINT
    theory.rewrite(lib, ctl,
                   "1 { a; b } 1. &diff { a - b } = 3.\n"
                   "&diff { 0 - a } = -5 :- a.\n"
                   "&diff { 0 - b } = -7 :- b.\n");
    ctl.ground();
    theory.prepare(ctl);
    auto result = solve(ctl);
    REQUIRE(result == (RV{{{{sym_a, 5}, {sym_b, 2}}, {sym_a}}, {{{sym_a, 10}, {sym_b, 7}}, {sym_b}}}));

    theory.rewrite(lib, ctl,
                   "#program ext.\n"
                   "&diff { a - 0 } <= 6.\n");
    ctl.ground({{"ext", {}}});
    theory.prepare(ctl);
    result = solve(ctl);
    REQUIRE(result == (RV{{{{sym_a, 5}, {sym_b, 2}}, {sym_a}}}));
}

TEST_CASE("enum mode warning", "[clingo]") {
    // prepare twice and return the number of warnings
    auto warnings = [](Clingo::StringList options, std::string_view program) -> int {
        auto num = 0;
        auto lib = Clingo::Library{};
        auto theory = Clingo::Theory{lib, clingcon_create};
        auto logger = Clingo::Logger{[&num](Clingo::Message const &msg) -> void {
            if (msg.code == Clingo::MessageCode::warn &&
                msg.text.find("--enum-mode=record") != std::string_view::npos) {
                ++num;
            }
        }};
        auto ctl = Clingo::Control{lib, options, &logger};
        theory.register_theory(ctl);
        theory.rewrite(lib, ctl, program);
        ctl.ground();
        theory.prepare(ctl);
        theory.prepare(ctl);
        return num;
    };
    REQUIRE(warnings({"0", "--enum-mode=record"}, "&dom { 0..3 } = x.") == 1);
    REQUIRE(warnings({"--enum-mode=record"}, "&minimize { x }.") == 1);
    REQUIRE(warnings({"1", "--enum-mode=record"}, "&dom { 0..3 } = x.") == 0);
    REQUIRE(warnings({"--enum-mode=record"}, "&dom { 0..3 } = x.") == 0);
    REQUIRE(warnings({"0", "--enum-mode=bt"}, "&dom { 0..3 } = x.") == 0);
    REQUIRE(warnings({"0"}, "&dom { 0..3 } = x.") == 0);
    REQUIRE(warnings({"0", "--enum-mode=record"}, "{a; b}.") == 0);
}

TEST_CASE("opt mode warning", "[clingo]") {
    // solve twice and return the number of warnings
    auto warnings = [](Clingo::StringList options, char const *translate, std::string_view program) -> int {
        auto num = 0;
        auto lib = Clingo::Library{};
        auto theory = Clingo::Theory{lib, clingcon_create};
        auto logger = Clingo::Logger{[&num](Clingo::Message const &msg) -> void {
            if (msg.code == Clingo::MessageCode::warn && msg.text.find("opt-mode") != std::string_view::npos) {
                ++num;
            }
        }};
        auto ctl = Clingo::Control{lib, options, &logger};
        theory.register_theory(ctl);
        ctl.config()["clingcon.translate_opt"] = translate;
        theory.rewrite(lib, ctl, program);
        ctl.ground();
        for (auto i = 0; i != 2; ++i) {
            theory.prepare(ctl);
            static_cast<void>(ctl.solve());
        }
        return num;
    };
    auto const *csp = "&dom { 0..3 } = x. &minimize { x }.";
    REQUIRE(warnings({"--opt-mode=optN"}, "0", csp) == 1);
    REQUIRE(warnings({"--opt-mode=ignore"}, "0", csp) == 1);
    REQUIRE(warnings({"--opt-mode=enum,2"}, "0", csp) == 1);
    REQUIRE(warnings({"--opt-mode=opt,2"}, "0", csp) == 1);
    REQUIRE(warnings({"--opt-mode=opt"}, "0", csp) == 0);
    REQUIRE(warnings({}, "0", csp) == 0);
    REQUIRE(warnings({"--opt-mode=optN"}, "max", csp) == 0);
    REQUIRE(warnings({"--opt-mode=optN"}, "0", "&dom { 0..3 } = x. {a}. #minimize { 1: a }.") == 0);
}

TEST_CASE("heuristic warning", "[clingo]") {
    auto [key, value, before, expected] = GENERATE(Catch::Generators::table<char const *, char const *, bool, int>({
        {"clingcon.order_heuristic", "max-chain", false, 1},
        {"clingcon.order_heuristic", "max-chain", true, 0},
        {"clingcon.opt_scheme", "levels", false, 1},
        {"clingcon.opt_scheme", "levels", true, 0},
        {"clingcon.split_all", "yes", false, 0},
    }));
    CAPTURE(key, value, before);
    auto num = 0;
    auto lib = Clingo::Library{};
    auto theory = Clingo::Theory{lib, clingcon_create};
    auto logger = Clingo::Logger{[&num](Clingo::Message const &msg) -> void {
        if (msg.code == Clingo::MessageCode::warn && msg.text.find("order-heuristic") != std::string_view::npos) {
            ++num;
        }
    }};
    auto ctl = Clingo::Control{lib, {}, &logger};
    theory.register_theory(ctl);
    auto cfg = ctl.config();
    if (before) {
        cfg[key] = value;
    }
    theory.prepare(ctl);
    cfg[key] = value;
    theory.prepare(ctl);
    theory.prepare(ctl);
    REQUIRE(num == expected);
}

TEST_CASE_METHOD(Fixture, "solving not_equal", "[clingo]") {
    theory.rewrite(lib, ctl, "&dom { 5..6 } = b. { a }. &diff { b - 0 } != 5 :- not a.\n");
    ctl.ground();
    theory.prepare(ctl);
    auto result = solve(ctl);
    REQUIRE(result == (RV{{{{sym_b, 5}}, {sym_a}}, {{{sym_b, 6}}, {}}, {{{sym_b, 6}}, {sym_a}}}));
}

TEST_CASE_METHOD(Fixture, "solving configure", "[clingo]") {
    cfg["clingcon.shift_constraints"] = "yes";
    theory.rewrite(lib, ctl, " :- &sum { a } != 5.\n");
    ctl.ground();
    theory.prepare(ctl);
    auto result = solve(ctl);
    REQUIRE(result == (RV{{{{sym_a, 5}}, {}}}));
}

TEST_CASE_METHOD(Fixture, "solving normalize", "[clingo]") {
    theory.rewrite(lib, ctl,
                   "&sum { a } >= 6.\n"
                   "&sum { a } = b.\n"
                   "&sum { 5 } >= 0.\n"
                   "&sum { c } > b.\n"
                   "&sum { c } <= d + 1.\n"
                   "&sum { d } <= 6.\n"
                   "&sum { e } != (f,f).\n"
                   "&sum { e } = 5.\n"
                   "&dom { 5..6 } = (f,f).\n");
    ctl.ground();
    theory.prepare(ctl);
    auto result = solve(ctl);
    REQUIRE(result == RV{{{{sym_a, 6}, {sym_b, 6}, {sym_c, 7}, {sym_d, 6}, {sym_e, 5}, {sym_f, 6}}, {}}});
}

TEST_CASE_METHOD(Fixture, "solving empty", "[clingo]") {
    theory.rewrite(lib, ctl,
                   "{ b }.\n"
                   "&sum { 0 } < -4 :- b.\n");
    ctl.ground();
    theory.prepare(ctl);
    auto result = solve(ctl);
    REQUIRE(result == (RV{{{}, {}}}));
    REQUIRE(ctl.stats()["solving"]["solvers"]["choices"].value() == 0);
}

TEST_CASE_METHOD(Fixture, "solving order heuristic", "[clingo]") {
    // the constraint with head b introduces an order literal below the lower
    // bound of a that is not assigned when the heuristic is called
    cfg["clingcon.order_heuristic"] = GENERATE("none", "max-chain");
    theory.rewrite(lib, ctl,
                   "&dom { 2..5 } = a.\n"
                   "&sum { -3*a } >= -1 :- b.\n"
                   "b :- &sum { -3*a; 3*a : b } >= -2.\n");
    ctl.ground();
    theory.prepare(ctl);
    auto result = solve(ctl);
    REQUIRE(result == (RV{{{{sym_a, 2}}, {}}, {{{sym_a, 3}}, {}}, {{{sym_a, 4}}, {}}, {{{sym_a, 5}}, {}}}));
}

TEST_CASE_METHOD(Fixture, "solving nonlinear", "[clingo]") {
    // a and b range over 9 pairs with products 0 (5 times), 1, 2 (2 times),
    // and 4, and c over 11 values
    auto [prg, n] = GENERATE(Catch::Generators::table<char const *, size_t>({
        {"&nsum { a*b; -c } = 0.", 9},
        {"&nsum { a*b; -c } <= 0.", 45},
        {"&nsum { a*b; -c } != 0.", 90},
        {"&nsum { -c; a*b } != 0.", 90},
        {"&nsum { a*b; a*b } != 0.", 44},
        {"{ d }. &nsum { a*b; -c } > 0 :- d.", 99 + 54},
        {"{ d }. &nsum { a*b; -c } != 0 :- d.", 99 + 90},
        {"{ d }. :- &nsum { a*b; -c } <= 0, d.", 99 + 54},
        {"{ d }. :- &nsum { a*b; -c } = 0, d.", 99 + 90},
        {"{ d }. d :- &nsum { a*b; -c } >= 1.", 99 + 45},
        // strict constraints with a single term
        {"{ d }. d :- &nsum { a*b } >= 1.", 99 + 55},
        {"{ d }. d :- &nsum { a*b } <= 1.", 99 + 33},
        // the linear bound of c is computed with a negative coefficient
        {"&nsum { -3*c; a*c } < 1.", 54},
    }));
    CAPTURE(prg);
    cfg["clingcon.check_solution"] = "1";
    theory.rewrite(lib, ctl, std::string{"&dom { -2..0 } = a. &dom { -2..0 } = b. &dom { -5..5 } = c.\n"} + prg + "\n");
    ctl.ground();
    theory.prepare(ctl);
    REQUIRE(solve(ctl).size() == n);
}

TEST_CASE_METHOD(Fixture, "solving multiset", "[clingo]") {
    auto x = Function(lib, "x");
    // every element and each of its ground instances counts
    auto const *prg = GENERATE("&sum { x; x } = 2.",              // duplicate elements
                               "p(1..2). &sum { x : p(X) } = 2.", // fact conditions
                               "{ p(1..2) }. :- not p(1). :- not p(2). &sum { x : p(X) } = 2.",
                               "p(1..2). &sum { x : p(1;2) } = 2.",          // pools
                               "p(1..2). &sum { x : p(1..2) } = 2.",         // intervals
                               "p(1,1). p(2,1). &sum { Y*x : p(_,Y) } = 2.", // anonymous variables
                               "p(1..2). a. &sum { x : p(X) } = 2 :- a.",
                               "#const n=1. p(1..2). &sum { x : p(n); x : p(2) } = 2.", // constants
                               "p(\"a1\";\"a2\"). &sum { x : p(f\"a{(1;2)}\") } = 2.",  // format strings
                               "p(\"a1\"). &sum { x : p(f\"a{1}\"); x } = 2.", "&nsum { x; x } = 2.");
    CAPTURE(prg);
    theory.rewrite(lib, ctl, std::string{prg} + "\n");
    ctl.ground();
    theory.prepare(ctl);
    auto result = solve(ctl);
    REQUIRE(result.size() == 1);
    REQUIRE(result.front().first == AV{{x, 1}});
}

TEST_CASE_METHOD(Fixture, "solving multiset distinct", "[clingo]") {
    // identical elements of distinct and disjoint constraints conflict
    auto [prg, n] = GENERATE(Catch::Generators::table<char const *, size_t>({
        {"&distinct { x; y }.", 6},
        {"&distinct { x; x; y }.", 0},
        {"&distinct { x : p(1..2); y }.", 0},
        {"&disjoint { x@1; y@1 }.", 6},
        {"&disjoint { x@1; x@1; y@1 }.", 0},
        {"&disjoint { x@1 : p(1;2); y@1 }.", 0},
    }));
    CAPTURE(prg);
    theory.rewrite(lib, ctl, std::string{"p(1..2). &dom { 0..2 } = x. &dom { 0..2 } = y.\n"} + prg + "\n");
    ctl.ground();
    theory.prepare(ctl);
    REQUIRE(solve(ctl).size() == n);
}

TEST_CASE_METHOD(Fixture, "solving multiset objective", "[clingo]") {
    auto x = Function(lib, "x");
    auto y = Function(lib, "y");
    // identical objective directives count separately, so the cost is 4*x+3*y
    // (and not 2*x+3*y)
    auto opt = GENERATE("0", "1");
    CAPTURE(opt);
    cfg["clingcon.translate_opt"] = opt;
    theory.rewrite(lib, ctl,
                   "&dom { 0..1 } = x. &dom { 0..1 } = y. &sum { x; y } >= 1.\n"
                   "&minimize { 3*y }.\n"
                   "#program p(k).\n"
                   "&minimize { 2*x }.\n");
    SECTION("directives") {
        theory.rewrite(lib, ctl, "#program base. &minimize { 2*x }.\n");
        ctl.ground({{"base", {}}, {"p", {Clingo::Number(1)}}});
    }
    SECTION("program parts") {
        ctl.ground({{"base", {}}, {"p", {Clingo::Number(1)}}, {"p", {Clingo::Number(2)}}});
    }
    theory.prepare(ctl);
    // the last model of an optimization run is optimal
    auto result = solve(ctl, true);
    REQUIRE(result.size() == 1);
    REQUIRE(result.front().first == AV{{x, 0}, {y, 1}});
}

TEST_CASE_METHOD(Fixture, "solving symbols", "[clingo]") {
    theory.rewrite(lib, ctl, "&diff{ (\"foo\\\\\\nbar\\\"foo\",123) - 0 } = 17.\n");
    ctl.ground();
    theory.prepare(ctl);
    auto result = solve(ctl);
    REQUIRE(result == (RV{{{{Tuple(lib, {String(lib, "foo\\\nbar\"foo"), Clingo::Number(123)}), 17}}, {}}}));
}

TEST_CASE_METHOD(Fixture, "solving task-assignment", "[clingo]") {
    const auto *on_off = GENERATE("0", "1");
    cfg["clingcon.translate_clauses"] = GENERATE("1", "1000");
    cfg["clingcon.sign_value"] = GENERATE("0", "+", "-");
    cfg["clingcon.shift_constraints"] = on_off;
    cfg["clingcon.sort_constraints"] = on_off;
    cfg["clingcon.literals_only"] = on_off;
    cfg["clingcon.translate_pb"] = "1.5";
    cfg["clingcon.translate_distinct"] = "2";
    cfg["clingcon.translate_opt"] = "0";
    cfg["clingcon.opt_scheme"] = GENERATE("joint", "bisect");
    cfg["clingcon.add_order_clauses"] = on_off;
    cfg["clingcon.propagate_hall"] = on_off;
    cfg["clingcon.min_int"] = "-1000";
    cfg["clingcon.max_int"] = "1000";
    cfg["clingcon.check_solution"] = "1";
    cfg["clingcon.check_state"] = "1";
    cfg["clingcon.order_heuristic"] = "max-chain";
    cfg["clingcon.refine_reasons"] = on_off;
    cfg["clingcon.refine_introduce"] = on_off;
    cfg["clingcon.propagate_chain"] = "1";
    cfg["clingcon.split_all"] = on_off;
    theory.rewrite(lib, ctl, ENC);
    ctl.ground();
    theory.prepare(ctl);
    auto result = solve(ctl);
    REQUIRE(solve(ctl) == sols());
}

TEST_CASE_METHOD(Fixture, "refute targets with assumptions", "[clingo]") {
    // without user mode, the root level might not just consist of assumptions
    auto [mode, expected] = GENERATE(Catch::Generators::table<char const *, bool>({{"user", true}, {"bt", false}}));
    CAPTURE(mode);
    ctl.config()["solve"]["enum_mode"] = mode;
    cfg["clingcon.opt_scheme"] = "bisect";
    cfg["clingcon.sign_opt"] = "no";
    cfg["clingcon.sign_value"] = "+";
    theory.rewrite(lib, ctl, "{ a; b }. &dom { 0..1000 } = x. &sum { x } >= 137 :- a. &minimize { x }.");
    ctl.ground();
    auto lit_a = ctl.base().get(sym_a).value().literal(); // NOLINT
    auto lit_b = ctl.base().get(sym_b).value().literal(); // NOLINT
    auto optimize = [&](Clingo::ProgramLiteralVector const &assumptions) -> double {
        theory.prepare(ctl);
        auto result = solve(ctl, true, assumptions);
        REQUIRE(result.size() == 1);
        return result.front().first.front().second;
    };
    auto refuted = [&]() -> bool { return ctl.stats()["user_step"]["Clingcon"]["Targets"][0]["Refuted"].value() > 0; };
    REQUIRE(optimize({lit_b, lit_a}) == 137);
    REQUIRE(refuted() == expected);
    // refuted targets do not affect later calls
    REQUIRE(optimize({lit_b, -lit_a}) == 0);
    REQUIRE(optimize({lit_a}) == 137);
}

#ifndef __EMSCRIPTEN__
TEST_CASE_METHOD(Fixture, "bisect costs with threads", "[clingo]") {
    // costs are not bisected if the search space is split among threads
    auto [mode, expected] = GENERATE(Catch::Generators::table<char const *, bool>(
        {{"1", true}, {"1,split", true}, {"2,compete", true}, {"2,split", false}, {"16,split", false}}));
    CAPTURE(mode);
    ctl.config()["solve"]["parallel_mode"] = mode;
    cfg["clingcon.opt_scheme"] = "bisect";
    theory.rewrite(lib, ctl, "&dom { 1..9 } = x. &minimize { x }.");
    ctl.ground();
    theory.prepare(ctl);
    auto result = solve(ctl, true);
    REQUIRE(result.size() == 1);
    REQUIRE(result.front().first == AV{{Function(lib, "x"), 1}});
    REQUIRE(ctl.stats()["user_step"]["Clingcon"].map().contains("Targets") == expected);
}
#endif

TEST_CASE_METHOD(Fixture, "configuration values", "[clingo]") {
    auto check = [this](char const *key, std::string_view value, std::string_view expected) -> void {
        CAPTURE(key, value);
        cfg[key] = value;
        REQUIRE(cfg[key].value() == expected);
    };
    for (auto const *key :
         {"clingcon.shift_constraints", "clingcon.sort_constraints", "clingcon.literals_only",
          "clingcon.add_order_clauses", "clingcon.propagate_hall", "clingcon.check_solution", "clingcon.check_state",
          "clingcon.refine_reasons", "clingcon.refine_introduce", "clingcon.propagate_chain", "clingcon.split_all"}) {
        check(key, "no", "no");
        check(key, "yes", "yes");
        check(key, "false", "no");
        check(key, "true", "yes");
    }
    check("clingcon.translate_clauses", "10,20", "10,20");
    check("clingcon.translate_pb", "0.5,10", "0.5,10");
    check("clingcon.translate_pb", "0.25", "0.25,10");
    for (auto const *value : {"", "x", "-1", "-0.5,10", "1,", "1,-1", "-1,30"}) {
        CAPTURE(value);
        REQUIRE_THROWS(cfg["clingcon.translate_pb"] = value);
        REQUIRE(cfg["clingcon.translate_pb"].value() == "0.25,10");
    }
    check("clingcon.translate_distinct", "11", "11");
    check("clingcon.translate_opt", "12", "12");
    check("clingcon.opt_scheme", "levels", "levels");
    check("clingcon.opt_scheme", "bisect", "bisect");
    check("clingcon.opt_scheme", "joint", "joint");
    check("clingcon.opt_limit", "10,2.5,1", "10,2.5,1");
    check("clingcon.opt_limit", "10,2", "10,2,1.5");
    check("clingcon.opt_limit", "10", "10,3,1.5");
    for (auto const *value : {"levels,1", "bisect,1", "bisect,", "x"}) {
        REQUIRE_THROWS(cfg["clingcon.opt_scheme"] = value);
    }
    for (auto const *value : {"", "x", "1,", "1,-1", "1,1,0.5", "1,1,1,1", "1,1,1,"}) {
        CAPTURE(value);
        REQUIRE_THROWS(cfg["clingcon.opt_limit"] = value);
    }
    check("clingcon.min_int", "-13", "-13");
    check("clingcon.max_int", "14", "14");
    check("clingcon.order_heuristic", "max-chain", "max-chain");
    check("clingcon.order_heuristic", "no", "none");
    check("clingcon.propagate_domains", "0", "0");
    check("clingcon.propagate_domains", "50", "50");
    check("clingcon.split_sums", "0", "0");
    check("clingcon.split_sums", "30", "30");
    check("clingcon.detect_cycles", "0", "0");
    check("clingcon.detect_cycles", "5", "5");
    check("clingcon.sign_opt", "no", "no");
    check("clingcon.sign_opt", "direct", "direct");
    check("clingcon.sign_opt", "follow", "follow");
    check("clingcon.sign_value", "+", "+");
    check("clingcon.sign_value", "-", "-");
    check("clingcon.sign_value", "15", "15");
    REQUIRE_THROWS(cfg["clingcon.split_all"] = "maybe");
    REQUIRE_THROWS(cfg["clingcon.order_heuristic"] = "unknown");
    REQUIRE_THROWS(cfg["clingcon.max_int"] = "x");
}

TEST_CASE_METHOD(Fixture, "configured bounds", "[clingo]") {
    cfg["clingcon.min_int"] = "2";
    cfg["clingcon.max_int"] = "3";
    theory.rewrite(lib, ctl, "&dom { 0..5 } = a.\n");
    ctl.ground();
    theory.prepare(ctl);
    auto result = solve(ctl);
    REQUIRE(result == (RV{{{{sym_a, 2}}, {}}, {{{sym_a, 3}}, {}}}));
}

TEST_CASE_METHOD(Fixture, "invalid bounds", "[clingo]") {
    cfg["clingcon.min_int"] = "5";
    cfg["clingcon.max_int"] = "2";
    theory.rewrite(lib, ctl, "&sum { a } >= 0.\n");
    ctl.ground();
    REQUIRE_THROWS(theory.prepare(ctl));
}

TEST_CASE_METHOD(Fixture, "lookup symbols", "[clingo]") {
    theory.rewrite(lib, ctl, "&sum { -f(1) } = 5.\n&sum { a } = 6.\n");
    ctl.ground();
    theory.prepare(ctl);
    auto count = 0;
    for (auto &&m : ctl.start_solve({}, Clingo::SolveFlags::yield)) {
        ++count;
        auto ass = theory.assignment(m.thread_id());
        auto idx = ass.lookup(sym_a);
        REQUIRE(idx.has_value());
        auto [sym, val] = ass.at(*idx);
        REQUIRE(sym == sym_a);
        REQUIRE(std::get<int>(val) == 6);
        REQUIRE(!ass.lookup(sym_b).has_value());
    }
    REQUIRE(count == 1);
}

TEST_CASE_METHOD(Fixture, "assignment with auxiliary variables", "[clingo]") {
    // the first step introduces an auxiliary variable between a and b
    theory.rewrite(lib, ctl, "{ a }.\n&dom { 0..1 } = a.\n&sum { a : a } <= 1.\n");
    ctl.ground();
    theory.prepare(ctl);
    REQUIRE(solve(ctl).size() == 4);
    theory.rewrite(lib, ctl, "#program step.\n&dom { 3..3 } = b.\n");
    ctl.ground({{"step", {}}});
    theory.prepare(ctl);
    auto result = solve(ctl);
    REQUIRE(result.size() == 4);
    for (auto const &sol : result) {
        REQUIRE(sol.first.size() == 2);
        REQUIRE(sol.first.back() == std::pair{sym_b, 3.0});
    }
}

TEST_CASE_METHOD(Fixture, "multiple controls", "[clingo]") {
    auto other = Clingo::Control{lib};
    REQUIRE_THROWS(theory.register_theory(other));
}

} // namespace Clingcon
