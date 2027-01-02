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

#include "clingcon/propagator.hh"
#include "clingcon/parsing.hh"

#include <algorithm>
#include <array>
#include <deque>
#include <functional>
#include <map>
#include <numeric>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace Clingcon {

namespace {

//! Get the bounds of an auxiliary variable for a conditional term.
//!
//! Such a variable is either equal to the given one or zero.
auto cond_bounds(VarState const &vs) -> std::pair<val_t, val_t> {
    return {std::min(val_t{0}, vs.lower_bound()), std::max(val_t{0}, vs.upper_bound())};
}

//! CSP builder to use with the parse_theory function.
class ConstraintBuilder final : public AbstractConstraintBuilder {
  public:
    ConstraintBuilder(Propagator &propagator, InitClauseCreator &cc, UniqueMinimizeConstraint minimize)
        : propagator_{propagator}, cc_{cc}, minimize_{std::move(minimize)} {}
    ConstraintBuilder(ConstraintBuilder &&) noexcept = delete;

    [[nodiscard]] auto solver_literal(std::optional<lit_t> literal) -> lit_t override {
        return cc_.solver_literal(literal);
    }
    [[nodiscard]] auto add_literal() -> lit_t override { return cc_.add_literal(); }
    [[nodiscard]] auto is_true(lit_t literal) -> bool override { return cc_.assignment().is_true(literal); }
    [[nodiscard]] auto value(lit_t literal) -> std::optional<bool> override { return cc_.assignment().value(literal); }
    [[nodiscard]] auto add_clause(Clingo::SolverLiteralSpan clause) -> bool override { return cc_.add_clause(clause); }
    void add_show() override { propagator_.show(); }
    void show_signature(std::string_view name, size_t arity) override { propagator_.show_signature(name, arity); }
    void show_variable(Clingo::Symbol name) override { propagator_.show_variable(std::move(name)); }
    [[nodiscard]] auto add_variable(Clingo::Symbol sym) -> var_t override { return propagator_.add_variable(sym); }

    //! Add a sum constraint.
    //!
    //! The coefficients are divided by their greatest common divisor rounding
    //! the right-hand side.
    [[nodiscard]] auto add_constraint(lit_t lit, CoVarVec const &in_elems, val_t rhs, bool strict) -> bool override {
        if (!strict && cc_.assignment().is_false(lit)) {
            return true;
        }

        if (in_elems.size() == 1) {
            auto [co, var] = in_elems.front();
            (cc_.assignment().is_true(lit) ? fact_simple_ : simple_).emplace_back(lit, co, var, rhs, strict);
            return true;
        }

        // Note: The negated constraint is rounded correctly, too.
        auto elems = in_elems;
        rhs = floordiv(rhs, divide_by_gcd(elems));

        propagator_.add_constraint(SumConstraint::create(lit, rhs, elems, propagator_.config().sort_constraints));
        if (strict) {
            CoVarVec ielems;
            ielems.reserve(elems.size());
            for (auto const &elem : elems) {
                ielems.emplace_back(safe_inv(elem.first), elem.second);
            }
            propagator_.add_constraint(
                SumConstraint::create(-lit, safe_inv(safe_add(rhs, 1)), ielems, propagator_.config().sort_constraints));
        }
        return true;
    }

    [[nodiscard]] auto add_value(lit_t lit, var_t var, val_t value) -> bool override {
        values_.emplace_back(lit, var, value);
        return true;
    }

    void add_equality(CoVarVec const &elems, val_t rhs) override {
        auto &[divided, value] = equalities_.emplace_back(elems, rhs);
        auto divisor = divide_by_gcd(divided);
        assert(rhs % divisor == 0);
        value = rhs / divisor;
    }

    [[nodiscard]] auto add_nonlinear(lit_t lit, val_t co_ab, var_t var_a, var_t var_b, val_t co_c, var_t var_c,
                                     val_t rhs, bool strict) -> bool override {
        if (co_ab == 0) {
            CoVarVec vars;
            if (co_c != 0) {
                vars.emplace_back(co_c, var_c);
            }
            return add_constraint(lit, vars, rhs, strict);
        }
        // Note: See add_constraint().
        auto divisor = std::gcd(co_ab, co_c);
        co_ab /= divisor;
        co_c /= divisor;
        rhs = floordiv(rhs, divisor);
        propagator_.add_constraint(
            UniqueConstraint{new NonlinearConstraint{lit, co_ab, var_a, var_b, co_c, var_c, rhs}});
        if (strict) {
            propagator_.add_constraint(UniqueConstraint{new NonlinearConstraint{
                -lit, safe_inv(co_ab), var_a, var_b, safe_inv(co_c), var_c, safe_inv(safe_add(rhs, 1))}});
        }
        return true;
    }

    void add_directive(Directive directive) override { propagator_.add_directive(std::move(directive)); }

    void add_minimize(val_t co, var_t var, int priority) override { minimize_elems_[priority].emplace_back(co, var); }

    //! Add a distinct constraint.
    //!
    //! Binary distinct constraints will be represented with sum constraints if
    //! possible.
    [[nodiscard]] auto add_distinct(lit_t lit, std::vector<std::pair<CoVarVec, val_t>> const &elems) -> bool override {
        if (cc_.assignment().is_false(lit)) {
            return true;
        }

        if (elems.size() < 2) {
            return true;
        }

        auto add = [&]() -> bool {
            propagator_.add_constraint(DistinctConstraint::create(lit, elems, propagator_.config().sort_constraints));
            return true;
        };
        if (elems.size() > 2) {
            return add();
        }

        // Note: even though translation is also handled in constraints, it is
        // easier to do it here right away because at this point we can also
        // add trivial constraints that will be simplified further later on.
        // The only advantage of doing it in the constraint would be that we
        // potentially have to introduce fewer literals.
        auto const &[elems_a, fixed_a] = elems.front();
        auto const &[elems_b, fixed_b] = elems.back();
        auto celems = elems_a;
        for (auto [co, var] : elems_b) {
            celems.emplace_back(-co, var);
        }
        auto rhs = sum_t{fixed_b} - fixed_a + simplify(celems, true);
        return fits_either_(rhs - 1, -rhs - 1) ? add_either_(lit, celems, rhs - 1, -rhs - 1) : add();
    }

    //! Add a disjoint constraint.
    //!
    //! Binary disjoint constraints will be represented with sum constraints if
    //! possible.
    [[nodiscard]] auto add_disjoint(lit_t lit, DisjointElementVec const &elems) -> bool override {
        if (cc_.assignment().is_false(lit)) {
            return true;
        }

        if (elems.size() < 2) {
            return true;
        }

        auto add = [&]() -> bool {
            propagator_.add_constraint(DisjointConstraint::create(lit, elems));
            return true;
        };
        if (elems.size() > 2) {
            return add();
        }

        // Note: Either the first interval ends before the second one starts or
        // the other way round. Both cannot happen because lengths are positive.
        auto const &a = elems.front();
        auto const &b = elems.back();
        assert(a.weight > 0 && b.weight > 0);
        auto celems = CoVarVec{};
        if (a.var != INVALID_VAR) {
            celems.emplace_back(1, a.var);
        }
        if (b.var != INVALID_VAR) {
            celems.emplace_back(-1, b.var);
        }
        static_cast<void>(simplify(celems, true));
        auto diff = sum_t{b.offset} - a.offset;
        auto rhs_a = diff - a.weight;
        auto rhs_b = -diff - b.weight;
        return fits_either_(rhs_a, rhs_b) ? add_either_(lit, celems, rhs_a, rhs_b) : add();
    }

    [[nodiscard]] auto add_dom(lit_t lit, var_t var, IntervalSet<val_t> const &elems) -> bool override {
        if (cc_.assignment().is_true(lit)) {
            auto [it, inserted] = fact_doms_.try_emplace(var, elems);
            if (!inserted) {
                it->second.intersect(elems);
            }
        } else if (!cc_.assignment().is_false(lit)) {
            doms_.emplace_back(lit, var, elems);
        }
        return true;
    }

    [[nodiscard]] auto add_cond_var(var_t var, lit_t lit) -> std::pair<var_t, bool> override {
        return propagator_.add_cond_var(var, lit);
    }

    //! Finish parsing by adding domains and all constraints that can be
    //! represented by order literals.
    //!
    //! The signs of the literals depend on the objective. Hence, this has to
    //! happen after all elements of the objective have been added.
    [[nodiscard]] auto finish() -> bool {
        simplify_minimize_();
        if (propagator_.config().sign_minimize != SignMinimize::None) {
            prefer_small_costs_();
        }
        return add_facts_() && add_literals_();
    }

    //! Prepare the minimize constraint.
    //!
    //! This has to be called after finishing.
    auto prepare_minimize() -> UniqueMinimizeConstraint {
        if (levels_.empty()) {
            return nullptr;
        }
        auto separate = propagator_.prepare_objective(levels_);
        return MinimizeConstraint::create(std::move(levels_), propagator_.config().sort_constraints, separate);
    }

  private:
    //! A constraint that can be represented by an order literal.
    struct Simple {
        lit_t lit;
        val_t co;
        var_t var;
        val_t rhs;
        bool strict;
    };

    //! A literal representing that a variable has a value.
    struct Value {
        lit_t lit;
        var_t var;
        val_t value;
    };

    //! A domain for a variable.
    struct Domain {
        lit_t lit;
        var_t var;
        IntervalSet<val_t> elems;
    };

    //! Restrict the bounds and domains of variables using facts.
    //!
    //! This does not introduce order literals. It has to happen first because
    //! values can only be removed from the domains of variables without them.
    [[nodiscard]] auto add_facts_() -> bool {
        // Note: Auxiliary variables can both be part of equalities and depend on
        // variables whose domains are restricted by them.
        return std::ranges::all_of(fact_doms_,
                                   [this](auto const &dom) -> bool {
                                       return propagator_.add_dom(cc_, TRUE_LIT, dom.first, dom.second);
                                   }) &&
               add_simple_(fact_simple_) && propagator_.restrict_aux_domains(cc_) &&
               propagator_.restrict_domains(cc_, equalities_) && propagator_.restrict_aux_domains(cc_);
    }

    //! Add the remaining constraints, which introduce order literals.
    [[nodiscard]] auto add_literals_() -> bool {
        return std::ranges::all_of(
                   doms_,
                   [this](auto const &dom) -> bool { return propagator_.add_dom(cc_, dom.lit, dom.var, dom.elems); }) &&
               add_simple_(simple_) && std::ranges::all_of(values_, [this](auto const &val) -> bool {
                   return propagator_.add_value(cc_, val.lit, val.var, val.value);
               });
    }

    //! Add the given constraints with one variable.
    [[nodiscard]] auto add_simple_(std::vector<Simple> const &constraints) -> bool {
        return std::ranges::all_of(constraints, [this](auto const &con) -> bool {
            return propagator_.add_simple(cc_, con.lit, con.co, con.var, con.rhs, con.strict);
        });
    }

    //! Combine the objective from previous steps with the added elements.
    void simplify_minimize_() {
        if (minimize_ != nullptr) {
            for (auto const &[priority, adjust, co_vars] : minimize_->levels()) {
                auto &elems = minimize_elems_[priority];
                elems.insert(elems.end(), co_vars.begin(), co_vars.end());
                // Note: The adjustment is the negated constant of the level.
                elems.emplace_back(safe_inv(adjust), INVALID_VAR);
            }
            minimize_ = nullptr;
        }
        for (auto &[priority, elems] : minimize_elems_) {
            try {
                auto adjust = simplify(elems, true);
                check_range_(elems);
                levels_.push_back({priority, adjust, std::move(elems)});
            } catch (std::runtime_error const &e) {
                throw std::runtime_error(std::string{e.what()} + "\n  in objective with priority " +
                                         std::to_string(priority));
            }
        }
    }

    //! Prefer values with small costs for variables in objectives.
    //!
    //! Variables on multiple levels follow the one with the highest priority.
    void prefer_small_costs_() {
        PreferenceVec preferences;
        for (auto const &level : levels_ | std::views::reverse) {
            for (auto [co, var] : level.co_vars) {
                if (var >= preferences.size()) {
                    preferences.resize(var + 1, Preference::None);
                }
                preferences[var] = co > 0 ? Preference::Small : Preference::Large;
            }
        }
        propagator_.set_preferences(std::move(preferences));
    }

    //! Check that differences between values of the sum are representable.
    //!
    //! This is necessary for objectives because their bounds are previous
    //! values of the sum.
    static void check_range_(CoVarVec const &elems) {
        sum_t range = 0;
        for (auto const &co_var : elems) {
            auto co = std::abs(static_cast<sum_t>(co_var.first));
            range = safe_add<sum_t>(range, safe_mul<sum_t>(co, MAX_VAL - MIN_VAL));
        }
    }

    //! Check if the right-hand sides passed to `add_either_` can be represented.
    [[nodiscard]] static auto fits_either_(sum_t rhs_a, sum_t rhs_b) -> bool {
        auto fits = [](sum_t rhs) -> bool { return MIN_VAL <= rhs && rhs <= MAX_VAL; };
        return fits(rhs_a) && fits(rhs_b);
    }

    //! Add constraint `lit -> elems <= rhs_a || -elems <= rhs_b`.
    //!
    //! The two inequalities must exclude each other. This ensures that the
    //! literals introduced for them are determined by the values of the
    //! variables and solutions are not duplicated.
    [[nodiscard]] auto add_either_(lit_t lit, CoVarVec elems, sum_t rhs_a, sum_t rhs_b) -> bool {
        assert(rhs_a + rhs_b < 0);
        if (elems.empty()) {
            return rhs_a >= 0 || rhs_b >= 0 || cc_.add_clause(std::to_array({-lit}));
        }

        auto a = cc_.add_literal();
        auto b = -a;
        if (!cc_.assignment().is_true(lit)) {
            b = cc_.add_literal();
            if (!cc_.add_clause(std::to_array({a, b, -lit})) || !cc_.add_clause(std::to_array({-a, -b})) ||
                !cc_.add_clause(std::to_array({lit, -a})) || !cc_.add_clause(std::to_array({lit, -b}))) {
                return false;
            }
        }

        if (!add_constraint(a, elems, check_valid_value(rhs_a), false)) {
            return false;
        }
        for (auto &co_var : elems) {
            co_var.first = -co_var.first;
        }
        return add_constraint(b, elems, check_valid_value(rhs_b), false);
    }

    Propagator &propagator_;
    InitClauseCreator &cc_;
    UniqueMinimizeConstraint minimize_;
    std::map<int, CoVarVec, std::greater<>> minimize_elems_;
    MinimizeConstraint::Levels levels_;
    std::vector<Simple> simple_;
    std::map<var_t, IntervalSet<val_t>> fact_doms_;
    std::vector<Domain> doms_;
    std::vector<Simple> fact_simple_;
    std::vector<Value> values_;
    EqualityVec equalities_;
};

} // namespace

void Propagator::on_model(Clingo::Model &model) {
    std::vector<Clingo::Symbol> symbols;
    for (auto const &[var, sym] : var_map_) {
        if (shown_(sym)) {
            auto value = Clingo::Number(get_value(var, model.thread_id()));
            symbols.emplace_back(Clingo::Function(lib_, "__csp", {sym, value}));
        }
    }

    if (has_minimize()) {
        if (logger_.has_value() && !model.cost().empty()) {
            logger_->log(Clingo::MessageCode::warn, "the program mixes &minimize with #minimize constraints: "
                                                    "the optima found depend on the search; "
                                                    "use --translate-opt to combine the objectives");
            logger_.reset();
        }
        // Note: Costs are compared without adjustments.
        auto &solver = solver_(model.thread_id());
        auto effort = solver.objective_state().effort();
        auto const &levels = minimize_->levels();
        // Note: Like in clasp, priorities are not shown if there is just one
        // or if they are consecutive and end with zero.
        auto show_priorities = levels.size() > 1 && (levels.back().priority != 0 ||
                                                     std::cmp_not_equal(levels.front().priority, levels.size() - 1));
        CostVec sums;
        CostVec cost;
        std::ostringstream oss;
        for (auto const &[priority, adjust, co_vars] : levels) {
            sum_t sum = 0;
            for (auto [co, var] : co_vars) {
                sum += static_cast<sum_t>(co) * solver.get_value(var);
            }
            sums.emplace_back(sum);
            cost.emplace_back(sum - adjust);
            oss << (cost.size() > 1 ? " " : "") << cost.back();
            if (show_priorities) {
                oss << "@" << priority;
            }
        }
        symbols.emplace_back(Clingo::Function(lib_, "__csp_cost", {Clingo::String(lib_, oss.str())}));
        if (objective_.improve(std::move(sums), effort)) {
            stats_step_.cost = std::move(cost);
        }
    }

    model.extend(symbols);
}

void Propagator::on_statistics(Clingo::Stats step, Clingo::Stats accu) {
    if (minimize_ != nullptr) {
        stats_step_.targets = objective_.statistics();
    }
    stats_accu_.accu(stats_step_);
    add_statistics_(step, stats_step_);
    add_statistics_(accu, stats_accu_);
    stats_step_.reset();
}

void Propagator::add_statistics_(Clingo::Stats root, Statistics &stats) {
    using namespace Clingo;

    auto clingcon = root.map().insert("Clingcon", StatsType::map).map();

    if (!stats.cost.empty()) {
        // Note: This always is an array because the number of levels can change
        // between solve calls and existing keys cannot be removed.
        auto costs = clingcon.insert("Costs", StatsType::array).array();
        for (size_t i = 0; i != stats.cost.size(); ++i) {
            costs.ensure(i, StatsType::value) = static_cast<double>(stats.cost[i]);
        }
    }

    // Note: Targets from previous solve calls have to be overwritten.
    if (!stats.targets.empty() || clingcon.contains("Targets")) {
        auto levels = clingcon.insert("Targets", StatsType::array).array();
        for (size_t i = 0, n = std::max(stats.targets.size(), levels.size()); i != n; ++i) {
            auto const target = i < stats.targets.size() ? stats.targets[i] : TargetStatistics{};
            auto level = levels.ensure(i, StatsType::map).map();
            level.insert("Reached", StatsType::value) = static_cast<double>(target.reached);
            level.insert("Refuted", StatsType::value) = static_cast<double>(target.refuted);
            level.insert("Given up", StatsType::value) = static_cast<double>(target.given_up);
        }
    }

    auto init_time = clingcon.insert("Init time in seconds", StatsType::map).map();
    init_time.insert("Total", StatsType::value) = stats.time_init;
    init_time.insert("Simplify", StatsType::value) = stats.time_simplify;
    init_time.insert("Translate", StatsType::value) = stats.time_translate;

    auto problem = clingcon.insert("Problem", StatsType::map).map();
    problem.insert("Constraints", StatsType::value) = static_cast<double>(stats.num_constraints);
    problem.insert("Variables", StatsType::value) = static_cast<double>(stats.num_variables);
    problem.insert("Unbounded", StatsType::value) = static_cast<double>(stats.num_unbounded);
    problem.insert("Clauses", StatsType::value) = static_cast<double>(stats.num_clauses);
    problem.insert("Literals", StatsType::value) = static_cast<double>(stats.num_literals);

    auto translate = clingcon.insert("Translate", StatsType::map).map();
    translate.insert("Constraints removed", StatsType::value) = static_cast<double>(stats.translate_removed);
    translate.insert("Constraints added", StatsType::value) = static_cast<double>(stats.translate_added);
    translate.insert("Variables added", StatsType::value) = static_cast<double>(stats.translate_variables);
    translate.insert("Clauses", StatsType::value) = static_cast<double>(stats.translate_clauses);
    translate.insert("Weight constraints", StatsType::value) = static_cast<double>(stats.translate_wcs);
    translate.insert("Literals", StatsType::value) = static_cast<double>(stats.translate_literals);

    auto threads = clingcon.insert("Thread", StatsType::array).array();
    size_t i = 0;
    for (auto &solver_stat : stats.solver_statistics) {
        auto thread = threads.ensure(i++, StatsType::map).map();

        auto time = thread.insert("Time in seconds", StatsType::map).map();
        auto total = solver_stat.time_propagate + solver_stat.time_check + solver_stat.time_undo;
        time.insert("Total", StatsType::value) = total;
        time.insert("Propagation", StatsType::value) = solver_stat.time_propagate;
        time.insert("Check", StatsType::value) = solver_stat.time_check;
        time.insert("Undo", StatsType::value) = solver_stat.time_undo;

        thread.insert("Refined reason", StatsType::value) = static_cast<double>(solver_stat.refined_reason);
        thread.insert("Introduced reason", StatsType::value) = static_cast<double>(solver_stat.introduced_reason);
        thread.insert("Literals introduced", StatsType::value) = static_cast<double>(solver_stat.literals);
        thread.insert("Cycles", StatsType::value) = static_cast<double>(solver_stat.cycles);
    }
}

auto Propagator::add_variable(Clingo::Symbol const &sym) -> var_t {
    auto [it, ret] = sym_map_.emplace(sym, 0);

    if (ret) {
        it->second = master_().add_variable(config_.min_int(), config_.max_int());
        var_map_.emplace(it->second, sym);
        ++stats_step_.num_variables;
    }

    return it->second;
}

auto Propagator::add_cond_var(var_t var, lit_t lit) -> std::pair<var_t, bool> {
    auto [it, inserted] = aux_map_.try_emplace({var, lit});
    if (inserted) {
        auto [lo, hi] = var != INVALID_VAR ? cond_bounds(master_().var_state(var)) : std::pair<val_t, val_t>{0, 1};
        ++stats_step_.num_variables;
        it->second = master_().add_variable(lo, hi);
    }
    return {it->second, inserted};
}

void Propagator::show_variable(Clingo::Symbol name) {
    show_variable_.emplace(std::move(name));
}

void Propagator::show_signature(std::string_view name, size_t arity) {
    show_signature_.emplace(name, arity);
}

void Propagator::add_directive(Directive directive) {
    if (config_.has_directives()) {
        directives_.add(std::move(directive));
    } else {
        ignored_directives_ = true;
    }
}

auto Propagator::add_dom(AbstractClauseCreator &cc, lit_t lit, var_t var, IntervalSet<val_t> const &domain) -> bool {
    return master_().add_dom(cc, lit, var, domain);
}

auto Propagator::add_value(AbstractClauseCreator &cc, lit_t lit, var_t var, val_t value) -> bool {
    return master_().add_value(cc, lit, var, value);
}

auto Propagator::restrict_domains(AbstractClauseCreator &cc, EqualityVec const &equalities) -> bool {
    auto &master = master_();
    if (equalities.empty() || config_.domain_limit() == 0) {
        return true;
    }
    // Note: Pending facts are integrated first because they are order literals.
    if (!master.propagate_facts(cc)) {
        return false;
    }

    std::unordered_map<var_t, std::vector<size_t>> occurrences;
    for (size_t i = 0; i != equalities.size(); ++i) {
        for (auto const &co_var : equalities[i].first) {
            occurrences[co_var.second].emplace_back(i);
        }
    }

    // Note: This terminates because considering an equality reduces its budget.
    std::vector<uint64_t> budgets(equalities.size(), config_.domain_limit());
    std::vector<bool> enqueued(equalities.size(), true);
    std::deque<size_t> todo(equalities.size());
    std::iota(todo.begin(), todo.end(), size_t{0});
    std::vector<ValueTerm> terms;
    while (!todo.empty()) {
        auto i = todo.front();
        todo.pop_front();
        enqueued[i] = false;

        auto const &[elems, rhs] = equalities[i];
        terms.clear();
        // Note: Each range is considered at least once. This check avoids copying
        // large domains.
        uint64_t effort = 0;
        for (auto const &co_var : elems) {
            effort += master.var_state(co_var.second).domain().num_ranges();
        }
        if (budgets[i] < effort) {
            budgets[i] = 0;
            continue;
        }
        for (auto [co, var] : elems) {
            terms.emplace_back(co, master.var_state(var).values());
        }
        auto domains = restrict_sum(terms, rhs, budgets[i]);
        if (!domains.has_value()) {
            budgets[i] = 0;
            continue;
        }
        for (size_t j = 0; j != elems.size(); ++j) {
            auto var = elems[j].second;
            auto &vs = master.var_state(var);
            // Note: Variables from previous steps can have order literals. They
            // are left to the propagation of the constraints.
            if (std::ranges::equal((*domains)[j], terms[j].values) || vs.has_literals()) {
                continue;
            }
            if (!master.restrict_domain(cc, vs, std::move((*domains)[j]))) {
                return false;
            }
            auto const &enqueue = occurrences[var];
            budgets[i] -= std::min<uint64_t>(budgets[i], enqueue.size());
            for (auto k : enqueue) {
                if (k != i && budgets[k] > 0 && !enqueued[k]) {
                    enqueued[k] = true;
                    todo.emplace_back(k);
                }
            }
        }
    }
    return true;
}

auto Propagator::restrict_aux_domains(AbstractClauseCreator &cc) -> bool {
    auto &master = master_();
    // Note: Pending facts are integrated first because they are order literals.
    if (!master.propagate_facts(cc)) {
        return false;
    }
    // Note: There can be many auxiliary variables for the same variable. They
    // share one domain.
    std::unordered_map<var_t, Domain> domains;
    return std::ranges::all_of(aux_map_, [&](auto const &entry) -> bool {
        auto [var_lit, aux] = entry;
        auto var = var_lit.first;
        auto &vs_aux = master.var_state(aux);
        if (var == INVALID_VAR || vs_aux.has_literals()) {
            return true;
        }
        auto const &vs_var = master.var_state(var);
        auto [it, inserted] = domains.try_emplace(var);
        if (inserted) {
            auto values = vs_var.values();
            values.add(0, 1);
            it->second = Domain{values};
        }
        auto [lower, upper] = cond_bounds(vs_var);
        return master.share_domain(cc, vs_aux, it->second, lower, upper);
    });
}

auto Propagator::add_simple(AbstractClauseCreator &cc, lit_t clit, val_t co, var_t var, val_t rhs, bool strict)
    -> bool {
    return master_().add_simple(cc, clit, co, var, rhs, strict);
}

void Propagator::set_preferences(PreferenceVec preferences) {
    if (config_.sign_minimize == SignMinimize::Follow && !preferences.empty()) {
        follow_constraints(constraints_, preferences);
    }
    for (var_t var = 0; var != preferences.size(); ++var) {
        // Note: Preferences from previous steps are kept because constraints
        // that have been translated cannot be followed anymore.
        if (preferences[var] != Preference::None) {
            master_().var_state(var).set_preference(preferences[var]);
        }
    }
}

void Propagator::add_constraint_(UniqueConstraint constraint) {
    constraints_.emplace_back(std::move(constraint));
}

void Propagator::add_constraint(UniqueConstraint constraint) {
    ++stats_step_.num_constraints;
    master_().add_constraint(*constraint);
    add_constraint_(std::move(constraint));
}

void Propagator::do_init(Clingo::Assignment assignment, Clingo::PropagateInit init) {
    init.check_mode(Clingo::PropagatorCheckMode::fixpoint);

    Timer timer{stats_step_.time_init};
    InitClauseCreator cc{assignment, init, stats_step_};

    // remove minimize constraint
    UniqueMinimizeConstraint minimize{remove_minimize()};
    auto had_minimize = minimize != nullptr;

    // remove solve step local bounds, solve step local literals, and fixed literals
    objective_.reset();
    for (auto &solver : solvers_) {
        solver.update();
    }

    // add constraints
    ignored_directives_ = false;
    ConstraintBuilder builder{*this, cc, std::move(minimize)};
    if (!parse(lib_, builder, init.base().theory()) || !builder.finish()) {
        return;
    }
    if (ignored_directives_) {
        init.logger().log(Clingo::MessageCode::info, "&heuristic directives are ignored: "
                                                     "use --order-heuristic=directives to follow them");
    }

    // get the master solver and make sure it stays valid
    solvers_.reserve(init.number_of_threads());
    auto &master = master_();

    // gather bounds of states in master
    for (auto it = solvers_.begin() + 1, ie = solvers_.end(); it != ie; ++it) {
        if (!master.update_bounds(cc, *it, config_.check_state)) {
            return;
        }
    }

    // propagate the newly added constraints
    if (!simplify_(cc)) {
        return;
    }

    stats_step_.num_unbounded = count_unbounded_();

    // Note: A minimize constraint from a previous step has already been counted.
    minimize = builder.prepare_minimize();
    if (minimize != nullptr && !had_minimize) {
        ++stats_step_.num_constraints;
    }

    // translate (simple enough) constraints
    if (!translate_(cc, std::move(minimize))) {
        return;
    }

    // watch all the remaining constraints
    for (auto &constraint : constraints_) {
        cc.add_watch(constraint->literal());
    }
    directives_.prepare([this](Clingo::Symbol const &sym) -> std::optional<var_t> { return get_index(sym); },
                        cc.assignment());
    for (auto const &directive : directives_.elements()) {
        for (auto lit : directive.condition) {
            cc.add_watch(lit);
        }
    }
    if (!cc.commit()) {
        return;
    }

    // copy order literals from master to other states
    auto n = static_cast<size_t>(init.number_of_threads());
    for (size_t i = solvers_.size(); i < n; ++i) {
        solvers_.emplace_back(SolverConfig(config_, i), stats_step_.solver_stats(i));
    }
    while (solvers_.size() > n) {
        solvers_.pop_back();
    }
    master.shrink_to_fit();
    for (auto it = solvers_.begin() + 1, ie = solvers_.end(); it != ie; ++it) {
        it->copy_state(master);
    }

    // If there is a minimize constraint we have to enable total checks subject
    // to the model lock too.
    if (has_minimize()) {
        init.check_mode(Clingo::PropagatorCheckMode::both);
        logger_ = init.logger();
        if (opt_mode_ && !std::exchange(warned_opt_mode_, true)) {
            logger_->log(Clingo::MessageCode::warn,
                         "opt-mode is ignored because the objective has not been translated: "
                         "see options --translate-opt and --opt-scheme");
        }
    }

    auto max_var = static_cast<var_t>(cc.assignment().size());
    for (auto &solver : solvers_) {
        solver.mark_variables(max_var);
        solver.set_directives(directives_.elements(), cc.assignment());
    }
}

auto Propagator::simplify_(AbstractClauseCreator &cc) -> bool {
    Timer timer{stats_step_.time_simplify};
    auto &master = master_();
    struct Reset { // NOLINT
        ~Reset() {
            master.statistics().time_propagate = 0;
            master.statistics().time_check = 0;
        }
        Solver &master; // NOLINT
    } reset{master};

    // Restrict auxiliary variables using the bounds of the variables they depend
    // on. Returns whether the bounds of some auxiliary variable changed or
    // nothing in case of a conflict.
    auto restrict_aux = [&]() -> std::optional<bool> {
        auto changed = false;
        for (auto [var_lit, aux] : aux_map_) {
            if (var_lit.first != INVALID_VAR) {
                auto const &vs_var = master.var_state(var_lit.first);
                auto &vs_aux = master.var_state(aux);
                auto [lower, upper] = cond_bounds(vs_var);
                changed = changed || lower > vs_aux.lower_bound() || upper < vs_aux.upper_bound();
                if (!master.restrict_bounds(cc, vs_aux, lower, upper)) {
                    return std::nullopt;
                }
            }
        }
        return changed;
    };

    // Note: Domains are integrated before propagating constraints for the first
    // time. Otherwise, auxiliary variables would start with the largest possible
    // domain, for which propagation can be very slow.
    if (!master.propagate_facts(cc) || !restrict_aux().has_value()) {
        return false;
    }
    while (master.simplify(cc, config_.check_state)) {
        // NOTE: this loop is somewhat dangerous because it might be possible
        // to construct examples that require many iterations.
        auto changed = restrict_aux();
        if (!changed.has_value() || !*changed) {
            return changed.has_value();
        }
    }
    return false;
}

auto Propagator::count_unbounded_() const -> uint64_t {
    auto const &master = solver_(0);
    return static_cast<uint64_t>(std::ranges::count_if(var_map_, [&](auto const &entry) -> bool {
        auto const &vs = master.var_state(entry.first);
        return vs.lower_bound() == config_.min_int() && vs.upper_bound() == config_.max_int();
    }));
}

auto Propagator::translate_(InitClauseCreator &cc, UniqueMinimizeConstraint minimize) -> bool {
    Timer timer{stats_step_.time_translate};

    // add minimize constraint
    // Note: the minimize constraint is added after simplification to avoid
    // propagating tagged clauses, which is not supported at the moment.
    if (minimize != nullptr) {
        add_minimize_(std::move(minimize));
    }

    // translate (simple enough) constraints
    cc.set_state(InitState::Translate);
    bool ret = master_().translate(cc, stats_step_, config_, constraints_);
    if (!ret) {
        return false;
    }
    cc.set_state(InitState::Init);

    // mark minimize constraint as translated if necessary
    if (minimize_ != nullptr && master_().translate_minimize()) {
        minimize_ = nullptr;
    }

    return true;
}

void Propagator::do_propagate(Clingo::Assignment assignment, Clingo::PropagateControl control,
                              Clingo::SolverLiteralSpan changes) {
    auto &solver = solver_(assignment.thread_id());
    ControlClauseCreator cc{assignment, control, solver.statistics()};
    static_cast<void>(solver.propagate(cc, changes));
}

void Propagator::do_check(Clingo::Assignment ass, Clingo::PropagateControl control) {
    auto size = ass.size();
    auto &solver = solver_(ass.thread_id());
    auto dl = ass.decision_level();
    ControlClauseCreator cc{ass, control, solver.statistics()};

    if (minimize_ != nullptr) {
        auto &state = solver.objective_state();
        if (!state.update(cc, objective_, fixed_root_)) {
            return;
        }
        solver.update_minimize(*minimize_, dl, state.changed());
    }

    if (!solver.check(cc, config_.check_state)) {
        return;
    }

    solver.prepare_decision(cc, config_.check_state);

    // Note: Makes sure that all variables are assigned in the end. But even if
    // the assignment is total, we do not have to introduce fresh variables if
    // variables have been introduced during check. In this case, there is a
    // guaranteed follow-up propagate call because all newly introduced
    // variables are watched.
    if (size == ass.size() && ass.is_total()) {
        solver.check_full(cc, config_.check_solution);
    }
}

void Propagator::do_undo(Clingo::Assignment assignment, [[maybe_unused]] Clingo::ProgramLiteralSpan changes) noexcept {
    solver_(assignment.thread_id()).undo();
}

auto Propagator::do_decide(Clingo::Assignment assign, lit_t fallback) -> lit_t {
    auto &solver = solver_(assign.thread_id());
    if (minimize_ != nullptr) {
        if (auto guard = solver.objective_state().decide(assign); guard != 0) {
            return guard;
        }
    }
    return solver.decide(assign, fallback);
}

auto Propagator::shown(var_t var) const -> bool {
    auto sym = get_symbol(var);
    return sym.has_value() && shown_(*sym);
}

auto Propagator::shown_(Clingo::Symbol const &sym) const -> bool {
    return !show_ || show_variable_.contains(sym) ||
           (sym.type() == Clingo::SymbolType::function &&
            show_signature_.contains(Sig(sym.name(), sym.arguments().size())));
}

auto Propagator::get_index(Clingo::Symbol const &sym) const -> std::optional<var_t> {
    auto it = sym_map_.find(sym);
    if (it != sym_map_.end()) {
        return it->second;
    }
    return std::nullopt;
}

auto Propagator::get_symbol(var_t var) const -> std::optional<Clingo::Symbol> {
    auto it = var_map_.find(var);
    if (it != var_map_.end()) {
        return it->second;
    }
    return std::nullopt;
}

auto Propagator::get_value(var_t var, uint32_t thread_id) const -> val_t {
    return solver_(thread_id).get_value(var);
}

void Propagator::add_minimize_(UniqueMinimizeConstraint minimize) {
    assert(minimize_ == nullptr);
    minimize_ = minimize.get();
    master_().add_constraint(*minimize);
    add_constraint_(std::move(minimize));
}

auto Propagator::prepare_objective(std::span<MinimizeConstraint::Level const> levels) -> bool {
    if (!config_.guard_levels() || split_search_ || master_().translate_minimize()) {
        return false;
    }
    CostVec costs;
    for (auto const &level : levels) {
        auto &lower = costs.emplace_back(0);
        for (auto [co, var] : level.co_vars) {
            auto const &vs = master_().var_state(var);
            lower += static_cast<sum_t>(co) * (co > 0 ? vs.lower_bound() : vs.upper_bound());
        }
    }
    auto scheme = config_.opt_scheme == OptScheme::Bisect ? TargetScheme::Bisect : TargetScheme::Linear;
    objective_.reset(scheme, config_.target_limit, std::move(costs));
    return true;
}

auto Propagator::remove_minimize() -> UniqueMinimizeConstraint {
    if (minimize_ == nullptr) {
        return nullptr;
    }

    auto it =
        std::ranges::find_if(constraints_, [this](UniqueConstraint const &x) -> bool { return x.get() == minimize_; });
    assert(it != constraints_.end());

    UniqueMinimizeConstraint minimize{(it->release(), minimize_)};
    for (auto &solver : solvers_) {
        solver.remove_constraint(*minimize_);
    }
    constraints_.erase(it);
    minimize_ = nullptr;
    return minimize;
}

} // namespace Clingcon
