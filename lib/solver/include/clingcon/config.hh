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

#ifndef CLINGCON_CONFIG_H
#define CLINGCON_CONFIG_H

#include <clingcon/types.hh>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

//! @file clingcon/config.hh
//! Configuration of the propagator and its solvers.
//!
//! @author Roland Kaminski

namespace Clingcon {

// NOLINTNEXTLINE
enum class Heuristic : val_t {
    None,       //!< use clasp's heuristic
    MaxChain,   //!< assign chains of order literals
    Directives, //!< follow heuristic directives
};

//! Schemes to optimize objectives that are not translated.
enum class OptScheme : uint8_t {
    Joint,  //!< optimize all priorities together
    Levels, //!< optimize priorities one after the other
    Bisect, //!< additionally select targets to bisect costs
};

//! How to choose the signs of order literals to obtain small costs.
enum class SignMinimize : uint8_t {
    None,   //!< do not consider objectives
    Direct, //!< prefer small costs for variables in objectives
    Follow, //!< additionally follow constraints to other variables
};

//! Limit for the effort to reach or refute a target when bisecting costs.
//!
//! The effort is the number of checks. The limit is relative to the average
//! effort to reach previous targets and grows with each target that is given up
//! in a row.
struct TargetLimit {
    uint32_t min_effort{1000}; //!< minimum effort before giving up
    double factor{3};          //!< the limit relative to the average effort
    double growth{1.5};        //!< growth of the limit for targets given up in a row
};

// defaults for solver config
constexpr val_t DEFAULT_SIGN_VALUE{0};
constexpr bool DEFAULT_SPLIT_ALL{false};
constexpr bool DEFAULT_PROPAGATE_CHAIN{true};
constexpr bool DEFAULT_REFINE_REASONS{true};
constexpr bool DEFAULT_REFINE_INTRODUCE{true};

// defaults for global config
constexpr val_t DEFAULT_MAX_INT{MAX_VAL};
constexpr val_t DEFAULT_MIN_INT{MIN_VAL};
constexpr bool DEFAULT_SORT_CONSTRAINTS{true};
constexpr uint64_t DEFAULT_CLAUSE_LIMIT_TOTAL{1000000};
constexpr uint32_t DEFAULT_CLAUSE_LIMIT{1000};
constexpr bool DEFAULT_LITERALS_ONLY{false};
constexpr double DEFAULT_WEIGHT_CONSTRAINT_RATIO{1.0};
constexpr uint32_t DEFAULT_PREFER_CLAUSE_LIMIT{20};
constexpr uint32_t DEFAULT_DISTINCT_LIMIT{1000};
constexpr uint32_t DEFAULT_TRANSLATE_MINIMIZE{10000};
constexpr uint32_t DEFAULT_CYCLE_LIMIT{8};
constexpr uint32_t DEFAULT_DOMAIN_LIMIT{1000};
constexpr uint32_t DEFAULT_SPLIT_LIMIT{0};
constexpr OptScheme DEFAULT_OPT_SCHEME{OptScheme::Joint};
constexpr double DEFAULT_TARGET_FACTOR{2};
constexpr TargetLimit DEFAULT_TARGET_LIMIT{};
constexpr SignMinimize DEFAULT_SIGN_MINIMIZE{SignMinimize::Direct};
constexpr bool DEFAULT_CHECK_SOLUTION{true};
constexpr bool DEFAULT_CHECK_STATE{false};
constexpr bool DEFAULT_ADD_ORDER_CLAUSES{false};
constexpr bool DEFAULT_PROPAGATE_HALL{false};

#define CLINGCON_THREAD_CONFIG(type, name, default_value)                                                              \
  private:                                                                                                             \
    type name##_{default_value};                                                                                       \
                                                                                                                       \
  public:                                                                                                              \
    [[nodiscard]] auto name(std::optional<clingo_id_t> thread_id = std::nullopt) const -> type {                       \
        if (thread_id && *thread_id < solver_configs_.size() && solver_configs_[*thread_id].name) {                    \
            return *solver_configs_[*thread_id].name; /* NOLINT */                                                     \
        }                                                                                                              \
        return name##_;                                                                                                \
    }                                                                                                                  \
    void set_##name(type value, std::optional<clingo_id_t> thread_id = std::nullopt) {                                 \
        if (thread_id) {                                                                                               \
            ensure_solver_config(*thread_id);                                                                          \
            solver_configs_[*thread_id].name = value;                                                                  \
        } else {                                                                                                       \
            name##_ = value;                                                                                           \
        }                                                                                                              \
    }

#define CLINGCON_CONFIG(type, name, default_value)                                                                     \
  private:                                                                                                             \
    type name##_{default_value};                                                                                       \
                                                                                                                       \
  public:                                                                                                              \
    [[nodiscard]] auto name() const -> type {                                                                          \
        return name##_;                                                                                                \
    }                                                                                                                  \
    void set_##name(type value) {                                                                                      \
        name##_ = value;                                                                                               \
    }

//! Global configuration.
class Config {
  public:
    CLINGCON_THREAD_CONFIG(Heuristic, heuristic, Heuristic::None)
    CLINGCON_THREAD_CONFIG(val_t, sign_value, DEFAULT_SIGN_VALUE)
    CLINGCON_THREAD_CONFIG(bool, split_all, DEFAULT_SPLIT_ALL)
    CLINGCON_THREAD_CONFIG(bool, propagate_chain, DEFAULT_PROPAGATE_CHAIN)
    CLINGCON_THREAD_CONFIG(bool, refine_reasons, DEFAULT_REFINE_REASONS)
    CLINGCON_THREAD_CONFIG(bool, refine_introduce, DEFAULT_REFINE_INTRODUCE)
    CLINGCON_CONFIG(double, weight_constraint_ratio, DEFAULT_WEIGHT_CONSTRAINT_RATIO)
    CLINGCON_CONFIG(uint32_t, prefer_clause_limit, DEFAULT_PREFER_CLAUSE_LIMIT)
    CLINGCON_CONFIG(uint64_t, clause_limit_total, DEFAULT_CLAUSE_LIMIT_TOTAL)
    CLINGCON_CONFIG(uint64_t, clause_limit, DEFAULT_CLAUSE_LIMIT)
    CLINGCON_CONFIG(uint32_t, distinct_limit, DEFAULT_DISTINCT_LIMIT)
    CLINGCON_CONFIG(uint32_t, translate_minimize, DEFAULT_TRANSLATE_MINIMIZE)
    CLINGCON_CONFIG(uint32_t, cycle_limit, DEFAULT_CYCLE_LIMIT)
    CLINGCON_CONFIG(uint32_t, domain_limit, DEFAULT_DOMAIN_LIMIT)
    CLINGCON_CONFIG(uint32_t, split_limit, DEFAULT_SPLIT_LIMIT)
    CLINGCON_CONFIG(val_t, min_int, DEFAULT_MIN_INT)
    CLINGCON_CONFIG(val_t, max_int, DEFAULT_MAX_INT)

    // NOLINTBEGIN(cppcoreguidelines-non-private-member-variables-in-classes)
    bool sort_constraints{DEFAULT_SORT_CONSTRAINTS};
    bool literals_only{DEFAULT_LITERALS_ONLY};
    bool add_order_clauses{DEFAULT_ADD_ORDER_CLAUSES};
    //! Whether to consider the elements of distinct constraints together.
    bool propagate_hall{DEFAULT_PROPAGATE_HALL};
    //! The scheme to optimize objectives that are not translated.
    OptScheme opt_scheme{DEFAULT_OPT_SCHEME};
    //! The number of targets relative to the steps needed to bisect the costs.
    //!
    //! More than one target per step is useful because targets can be given up.
    double target_factor{DEFAULT_TARGET_FACTOR};
    //! The limit when to give up on targets.
    TargetLimit target_limit{DEFAULT_TARGET_LIMIT};
    //! Prefer small costs when choosing the signs of order literals.
    SignMinimize sign_minimize{DEFAULT_SIGN_MINIMIZE};
    bool check_solution{DEFAULT_CHECK_SOLUTION};
    bool check_state{DEFAULT_CHECK_STATE};
    // NOLINTEND(cppcoreguidelines-non-private-member-variables-in-classes)

    [[nodiscard]] auto size() const -> size_t { return solver_configs_.size(); }

    //! Check if the levels of objectives are optimized one after the other.
    [[nodiscard]] auto guard_levels() const -> bool { return opt_scheme != OptScheme::Joint; }

    //! Check if the propagator has to take part in decisions.
    [[nodiscard]] auto has_heuristic() const -> bool {
        return guard_levels() || heuristic_ != Heuristic::None ||
               std::ranges::any_of(solver_configs_, [](auto const &cfg) -> auto {
                   return cfg.heuristic && cfg.heuristic != Heuristic::None;
               });
    }

    //! Check if there is a solver that follows heuristic directives.
    [[nodiscard]] auto has_directives() const -> bool {
        return heuristic_ == Heuristic::Directives || std::ranges::any_of(solver_configs_, [](auto const &cfg) -> auto {
                   return cfg.heuristic == Heuristic::Directives;
               });
    }

  private:
    void ensure_solver_config(clingo_id_t thread_id) {
        while (thread_id >= solver_configs_.size()) {
            solver_configs_.emplace_back();
        }
    }

    //! Per solver configuration.
    struct SolverConfig {
        std::optional<Heuristic> heuristic;
        std::optional<val_t> sign_value;
        std::optional<bool> split_all;
        std::optional<bool> propagate_chain;
        std::optional<bool> refine_reasons;
        std::optional<bool> refine_introduce;
    };

    std::vector<SolverConfig> solver_configs_;
};

#undef CLINGCON_CONFIG
#undef CLINGCON_THREAD_CONFIG

//! Per solver configuration.
class SolverConfig {
  public:
    SolverConfig(Config const &config, clingo_id_t thread_id) : config_{&config}, thread_id_{thread_id} {}
    [[nodiscard]] auto heuristic() const -> Heuristic { return config_->heuristic(thread_id_); }
    [[nodiscard]] auto sign_value() const -> val_t { return config_->sign_value(thread_id_); }
    [[nodiscard]] auto split_all() const -> bool { return config_->split_all(thread_id_); }
    [[nodiscard]] auto propagate_chain() const -> bool { return config_->propagate_chain(thread_id_); }
    [[nodiscard]] auto refine_reasons() const -> bool { return config_->refine_reasons(thread_id_); }
    [[nodiscard]] auto refine_introduce() const -> bool { return config_->refine_introduce(thread_id_); }
    //! How often a bound has to be tightened before looking for a cycle.
    //!
    //! The search for cycles is disabled if the limit is zero.
    [[nodiscard]] auto cycle_limit() const -> uint32_t { return config_->cycle_limit(); }

  private:
    Config const *config_;
    clingo_id_t thread_id_;
};

} // namespace Clingcon

#endif // CLINGCON_CONFIG_H
