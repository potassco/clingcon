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

#include "clingcon.h"
#include "clingcon/parsing.hh"
#include "clingcon/propagator.hh"
#include "clingcon/rewriting.hh"

#include "clingcon_git_hash.h"

#include <clingo/app.hh>
#include <clingo/control.h>
#include <clingo/control.hh>

#include <algorithm>
#include <array>
#include <cstring>
#include <locale>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

using Clingo::Detail::handle_error;

using namespace Clingcon;
using namespace std::string_view_literals;

namespace {

constexpr uint32_t MAX_THREADS = 64;

auto init(clingo_assignment_t const *assignment, clingo_propagate_init_t *c_init, void *data) -> bool {
    CLINGO_TRY {
        Clingo::PropagateInit init{c_init};
        static_cast<Propagator *>(data)->init(Clingo::Assignment{assignment}, init);
    }
    CLINGO_CATCH;
}

auto propagate(clingo_assignment_t const *assignment, clingo_propagate_control_t *c_ctl,
               clingo_literal_t const *changes, size_t size, void *data) -> bool {
    CLINGO_TRY {
        Clingo::PropagateControl ctl{c_ctl};
        static_cast<Propagator *>(data)->propagate(Clingo::Assignment{assignment}, ctl, {changes, size});
    }
    CLINGO_CATCH;
}

void undo(clingo_assignment_t const *assignment, clingo_literal_t const *changes, size_t size, void *data) {
    try {
        static_cast<Propagator *>(data)->undo(Clingo::Assignment{assignment}, {changes, size});
    } catch (std::exception const &e) {
        printf("panic: %s\n", e.what());
    }
}

auto check(clingo_assignment_t const *assignment, clingo_propagate_control_t *control, void *data) -> bool {
    CLINGO_TRY {
        static_cast<Propagator *>(data)->check(Clingo::Assignment{assignment}, Clingo::PropagateControl{control});
    }
    CLINGO_CATCH;
}

auto decide(clingo_assignment_t const *assignment, clingo_literal_t fallback, void *data, clingo_literal_t *result)
    -> bool {
    CLINGO_TRY {
        *result = static_cast<Propagator *>(data)->decide(Clingo::Assignment{assignment}, fallback);
    }
    CLINGO_CATCH;
}

auto flag_str(bool value) -> std::string_view {
    return value ? "yes" : "no";
}

template <typename... Args> [[nodiscard]] auto format(Args &&...args) -> std::string {
    std::ostringstream oss;
    (oss << ... << std::forward<Args>(args)); // NOLINT
    return oss.str();
}

template <class T> [[nodiscard]] auto strtonum(std::string_view str) -> T {
    std::istringstream iss{std::string{str}};
    iss.imbue(std::locale::classic());
    iss.unsetf(std::ios_base::skipws);
    T val{};
    // Note: Streams convert negative numbers to large unsigned ones.
    if ((std::is_unsigned_v<T> && str.starts_with('-')) || !(iss >> val) || !iss.eof()) {
        throw std::invalid_argument("number expected");
    }
    return val;
}

template <class T>
[[nodiscard]] auto parse_num(std::string_view str, T min = std::numeric_limits<T>::lowest(),
                             T max = std::numeric_limits<T>::max()) -> T {
    assert(min <= max);
    if (str == "min") {
        return min;
    }
    if (str == "max") {
        return max;
    }
    auto res = strtonum<T>(str);
    if (min <= res && res <= max) {
        return res;
    }
    throw std::invalid_argument("invalid argument");
}

inline auto to_lower(char c) -> char {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

//! Check if two strings are lower case equal.
auto iequals(std::string_view a, std::string_view b) -> bool {
    return a.size() == b.size() &&
           std::ranges::equal(a, b, [](char a, char b) -> bool { return to_lower(a) == to_lower(b); });
}

template <typename Enum, size_t N> class EnumStringMap {
  public:
    constexpr explicit EnumStringMap(const std::array<std::pair<std::string_view, Enum>, N> &map) : map_{map} {}

    [[nodiscard]] auto from_string(std::string_view value) const -> Enum {
        for (const auto &[name, mode] : map_) {
            if (iequals(value, name)) {
                return mode;
            }
        }
        throw std::invalid_argument("invalid enum string");
    }

    [[nodiscard]] auto to_string(Enum mode) const -> std::string_view {
        for (const auto &[name, m] : map_) {
            if (mode == m) {
                return name;
            }
        }
        throw std::invalid_argument("invalid enum value");
    }

  private:
    std::array<std::pair<std::string_view, Enum>, N> map_;
};

template <typename Enum, size_t N>
constexpr auto make_enum_string_map(std::pair<std::string_view, Enum> const (&map)[N]) { // NOLINT
    return EnumStringMap<Enum, N>(std::to_array(map));
}

class ConfigClause {
  public:
    explicit ConfigClause(Config &cfg) : cfg_{&cfg} {}

    void set(std::string_view value) {
        auto comma = value.find(',');
        if (comma != std::string_view::npos) {
            cfg_->set_clause_limit_total(parse_num<uint64_t>(value.substr(comma + 1)));
        }
        cfg_->set_clause_limit(parse_num<uint32_t>(value.substr(0, comma)));
    }

    [[nodiscard]] auto get() const -> std::optional<std::string> {
        std::ostringstream out;
        out << cfg_->clause_limit() << "," << cfg_->clause_limit_total();
        return std::move(out).str();
    }

    static auto desc() -> std::string {
        return format("Restrict translation to clauses [", DEFAULT_CLAUSE_LIMIT, ",", DEFAULT_CLAUSE_LIMIT_TOTAL, "]\n",
                      "      <n>: maximum clauses per constraint\n"
                      "      <m>: maximum clauses total");
    }

  private:
    Config *cfg_;
};

class ConfigBP {
  public:
    explicit ConfigBP(Config &cfg) : cfg_{&cfg} {}

    void set(std::string_view value) { cfg_->set_weight_constraint_ratio(parse_num<double>(value)); }

    [[nodiscard]] auto get() const -> std::optional<std::string> {
        std::ostringstream out;
        out << cfg_->weight_constraint_ratio();
        return std::move(out).str();
    }

    static auto desc() -> std::string {
        return format("Translate to weight constraints if ratio of variables and literals is less equal <r> [",
                      DEFAULT_WEIGHT_CONSTRAINT_RATIO, "]");
    }

  private:
    Config *cfg_;
};

class ConfigDistinct {
  public:
    explicit ConfigDistinct(Config &cfg) : cfg_{&cfg} {}

    void set(std::string_view value) { cfg_->set_distinct_limit(parse_num<uint32_t>(value)); }

    [[nodiscard]] auto get() const -> std::optional<std::string> {
        std::ostringstream out;
        out << cfg_->distinct_limit();
        return std::move(out).str();
    }

    static auto desc() -> std::string {
        return format("Restrict translation of distinct constraints to <n> pb constraints [", DEFAULT_DISTINCT_LIMIT,
                      "]");
    }

  private:
    Config *cfg_;
};

class ConfigOpt {
  public:
    explicit ConfigOpt(Config &cfg) : cfg_{&cfg} {}

    void set(std::string_view value) { cfg_->set_translate_minimize(parse_num<uint32_t>(value)); }

    [[nodiscard]] auto get() const -> std::optional<std::string> {
        std::ostringstream out;
        out << cfg_->translate_minimize();
        return std::move(out).str();
    }

    static auto desc() -> std::string {
        return format("Configure translation of minimize constraint [", DEFAULT_TRANSLATE_MINIMIZE,
                      "]\n"
                      "      <n>: translate if required literals less than <n>\n"
                      "        0  : never translate\n"
                      "        max: always translate");
    }

  private:
    Config *cfg_;
};

class ConfigOptScheme {
  public:
    explicit ConfigOptScheme(Config &cfg) : cfg_{&cfg} {}

    void set(std::string_view value) {
        auto comma = value.find(',');
        auto scheme = map_.from_string(value.substr(0, comma));
        auto factor = DEFAULT_TARGET_FACTOR;
        if (comma != std::string_view::npos) {
            if (scheme != OptScheme::Bisect) {
                throw std::invalid_argument("invalid argument");
            }
            factor = parse_num<double>(value.substr(comma + 1), 0, MAX_FACTOR);
        }
        cfg_->opt_scheme = scheme;
        cfg_->target_factor = factor;
    }

    [[nodiscard]] auto get() const -> std::optional<std::string> {
        std::ostringstream out;
        out << map_.to_string(cfg_->opt_scheme);
        if (cfg_->opt_scheme == OptScheme::Bisect) {
            out << "," << cfg_->target_factor;
        }
        return std::move(out).str();
    }

    static auto desc() -> std::string {
        return format("Configure how to optimize objectives [", map_.to_string(DEFAULT_OPT_SCHEME),
                      "]\n"
                      "      <arg>: {joint|levels|bisect[,<f>]}\n"
                      "        joint : optimize all priorities together\n"
                      "        levels: optimize priorities one after the other\n"
                      "        bisect: like levels but also bisect costs\n"
                      "          <f>: number of targets relative to steps to bisect costs [",
                      DEFAULT_TARGET_FACTOR,
                      "]\n"
                      "      Note: objectives are only translated with joint;\n"
                      "            levels and bisect must be selected before solving first");
    }

  private:
    //! Limit for the factor to not introduce too many literals.
    static constexpr double MAX_FACTOR = 1000;
    static constexpr auto map_ = make_enum_string_map<OptScheme>({
        {"joint", OptScheme::Joint},
        {"levels", OptScheme::Levels},
        {"bisect", OptScheme::Bisect},
    });

    Config *cfg_;
};

class ConfigOptLimit {
  public:
    explicit ConfigOptLimit(Config &cfg) : cfg_{&cfg} {}

    void set(std::string_view value) {
        auto limit = DEFAULT_TARGET_LIMIT;
        auto next = [&value]() -> std::optional<std::string_view> {
            if (value.data() == nullptr) {
                return std::nullopt;
            }
            auto comma = value.find(',');
            auto res = value.substr(0, comma);
            value = comma != std::string_view::npos ? value.substr(comma + 1) : std::string_view{};
            return res;
        };
        limit.min_effort = parse_num<uint32_t>(next().value_or(""));
        if (auto factor = next()) {
            limit.factor = parse_num<double>(*factor, 0);
        }
        if (auto growth = next()) {
            limit.growth = parse_num<double>(*growth, 1);
        }
        if (next()) {
            throw std::invalid_argument("invalid argument");
        }
        cfg_->target_limit = limit;
    }

    [[nodiscard]] auto get() const -> std::optional<std::string> { return to_string_(cfg_->target_limit); }

    static auto desc() -> std::string {
        return format("Limit the number of checks per target when bisecting costs [", to_string_(DEFAULT_TARGET_LIMIT),
                      "]\n"
                      "      <n>: minimum number of checks before giving up\n"
                      "      <f>: limit relative to the average to reach targets\n"
                      "      <g>: growth of the limit for targets given up in a row");
    }

  private:
    static auto to_string_(TargetLimit const &limit) -> std::string {
        std::ostringstream out;
        out << limit.min_effort << "," << limit.factor << "," << limit.growth;
        return std::move(out).str();
    }

    Config *cfg_;
};

class ConfigHeuristic {
  public:
    explicit ConfigHeuristic(Config &cfg) : cfg_{&cfg} {}

    void set(std::optional<size_t> index, std::string_view value) {
        cfg_->set_heuristic(map_.from_string(value), index);
    }

    [[nodiscard]] auto get(std::optional<size_t> index) const -> std::optional<std::string_view> {
        return map_.to_string(cfg_->heuristic(index));
    }

    [[nodiscard]] auto size() const -> size_t { return cfg_->size(); }

    static auto desc() {
        return format("Make the decision heuristic aware of order literals [", map_.to_string(Heuristic::None),
                      "]\n"
                      "      <arg>: {none,max-chain,directives}[,<i>]\n"
                      "        none      : use clasp's heuristic\n"
                      "        max-chain : assign chains of literals\n"
                      "        directives: follow &heuristic directives\n"
                      "      <i>  : Only enable for thread <i>");
    }

  private:
    static constexpr auto map_ = make_enum_string_map<Heuristic>({
        {"none", Heuristic::None},
        {"no", Heuristic::None},
        {"max-chain", Heuristic::MaxChain},
        {"directives", Heuristic::Directives},
    });

    Config *cfg_;
};

class ConfigSign {
  public:
    explicit ConfigSign(Config &cfg) : cfg_{&cfg} {}

    void set(std::optional<size_t> index, std::string_view value) {
        if (value == "+") {
            cfg_->set_sign_value(std::numeric_limits<val_t>::max(), index);
        } else if (value == "-") {
            cfg_->set_sign_value(std::numeric_limits<val_t>::min(), index);
        } else {
            cfg_->set_sign_value(parse_num<val_t>(value), index);
        }
    }

    [[nodiscard]] auto get(std::optional<size_t> index) const -> std::optional<std::string> {
        auto val = cfg_->sign_value(index);
        if (val == std::numeric_limits<val_t>::max()) {
            return "+";
        }
        if (val == std::numeric_limits<val_t>::min()) {
            return "-";
        }
        return std::to_string(val);
    }

    [[nodiscard]] auto size() const -> size_t { return cfg_->size(); }

    static auto desc() {
        return format("Configure the sign of order literals [", DEFAULT_SIGN_VALUE,
                      "]\n"
                      "      <arg>: {<n>|+|-}[,<i>]\n"
                      "        <n>: negative iff its value is greater or equal to <n>\n"
                      "        +  : always positive\n"
                      "        -  : always negative\n"
                      "      <i>  : Only enable for thread <i>");
    }

  private:
    Config *cfg_;
};

auto parse_bool(std::string_view value) -> bool {
    if (iequals(value, "no") || iequals(value, "false") || iequals(value, "off") || iequals(value, "0")) {
        return false;
    }
    if (iequals(value, "yes") || iequals(value, "true") || iequals(value, "on") || iequals(value, "1")) {
        return true;
    }
    throw std::invalid_argument("invalid boolean value");
}

class ConfigSignOpt {
  public:
    explicit ConfigSignOpt(Config &cfg) : cfg_{&cfg} {}

    void set(std::string_view value) { cfg_->sign_minimize = map_.from_string(value); }

    [[nodiscard]] auto get() const -> std::optional<std::string_view> { return map_.to_string(cfg_->sign_minimize); }

    static auto desc() {
        return format("Prefer signs of order literals leading to small costs [", map_.to_string(DEFAULT_SIGN_MINIMIZE),
                      "]\n"
                      "      <arg>: {no|direct|follow}\n"
                      "        no    : do not consider objectives\n"
                      "        direct: consider variables in objectives\n"
                      "        follow: also follow sum constraints to other variables\n"
                      "      Note: takes precedence over --sign-value");
    }

  private:
    static constexpr auto map_ = make_enum_string_map<SignMinimize>({
        {"no", SignMinimize::None},
        {"direct", SignMinimize::Direct},
        {"follow", SignMinimize::Follow},
    });

    Config *cfg_;
};

class ConfigReason {
  public:
    explicit ConfigReason(Config &cfg) : cfg_{&cfg} {}

    void set(std::optional<size_t> index, std::string_view value) {
        cfg_->set_refine_reasons(parse_bool(value), index);
    }

    [[nodiscard]] auto get(std::optional<size_t> index) const -> std::optional<std::string_view> {
        return flag_str(cfg_->refine_reasons(index));
    }

    [[nodiscard]] auto size() const -> size_t { return cfg_->size(); }

    static auto desc() {
        return format("Refine reasons during propagation [", flag_str(DEFAULT_REFINE_REASONS),
                      "]\n"
                      "      <arg>: {yes|no}[,<i>]\n"
                      "      <i>  : Only enable for thread <i>");
    }

  private:
    Config *cfg_;
};

class ConfigIntroduce {
  public:
    explicit ConfigIntroduce(Config &cfg) : cfg_{&cfg} {}

    void set(std::optional<size_t> index, std::string_view value) {
        cfg_->set_refine_introduce(parse_bool(value), index);
    }

    [[nodiscard]] auto get(std::optional<size_t> index) const -> std::optional<std::string_view> {
        return flag_str(cfg_->refine_introduce(index));
    }

    [[nodiscard]] auto size() const -> size_t { return cfg_->size(); }

    static auto desc() {
        return format("Introduce order literals when generating reasons [", flag_str(DEFAULT_REFINE_INTRODUCE),
                      "]\n"
                      "      <arg>: {yes|no}[,<i>]\n"
                      "      <i>  : Only enable for thread <i>");
    }

  private:
    Config *cfg_;
};

class ConfigChain {
  public:
    explicit ConfigChain(Config &cfg) : cfg_{&cfg} {}

    void set(std::optional<size_t> index, std::string_view value) {
        cfg_->set_propagate_chain(parse_bool(value), index);
    }

    [[nodiscard]] auto get(std::optional<size_t> index) const -> std::optional<std::string_view> {
        return flag_str(cfg_->propagate_chain(index));
    }

    [[nodiscard]] auto size() const -> size_t { return cfg_->size(); }

    static auto desc() {
        return format("Use closest order literal as reason [", flag_str(DEFAULT_PROPAGATE_CHAIN),
                      "]\n"
                      "      <arg>: {yes|no}[,<i>]\n"
                      "      <i>  : Only enable for thread <i>");
    }

  private:
    Config *cfg_;
};

class ConfigDomains {
  public:
    explicit ConfigDomains(Config &cfg) : cfg_{&cfg} {}

    void set(std::string_view value) { cfg_->set_domain_limit(parse_num<uint32_t>(value)); }

    [[nodiscard]] auto get() const -> std::optional<std::string> { return std::to_string(cfg_->domain_limit()); }

    static auto desc() {
        return format("Restrict domains using equalities that are facts [", DEFAULT_DOMAIN_LIMIT,
                      "]\n"
                      "      <n>: maximum number of intervals computed per equality (0 to disable)\n"
                      "      Note: The limit also applies to partial sums introduced by --split-sums");
    }

  private:
    Config *cfg_;
};

class ConfigSplitSums {
  public:
    explicit ConfigSplitSums(Config &cfg) : cfg_{&cfg} {}

    void set(std::string_view value) { cfg_->set_split_limit(parse_num<uint32_t>(value)); }

    [[nodiscard]] auto get() const -> std::optional<std::string> { return std::to_string(cfg_->split_limit()); }

    static auto desc() {
        return format("Split long sum constraints using variables for partial sums [", DEFAULT_SPLIT_LIMIT,
                      "]\n"
                      "      <n>: split constraints with more than <n> variables (0 to disable)");
    }

  private:
    Config *cfg_;
};

class ConfigCycles {
  public:
    explicit ConfigCycles(Config &cfg) : cfg_{&cfg} {}

    void set(std::string_view value) { cfg_->set_cycle_limit(parse_num<uint32_t>(value)); }

    [[nodiscard]] auto get() const -> std::optional<std::string> { return std::to_string(cfg_->cycle_limit()); }

    static auto desc() {
        return format("Detect cycles of sum constraints that keep tightening bounds [", DEFAULT_CYCLE_LIMIT,
                      "]\n"
                      "      <n>: first check after tightening a bound <n> times (0 to disable)");
    }

  private:
    Config *cfg_;
};

class ConfigSplit {
  public:
    explicit ConfigSplit(Config &cfg) : cfg_{&cfg} {}

    void set(std::optional<size_t> index, std::string_view value) { cfg_->set_split_all(parse_bool(value), index); }

    [[nodiscard]] auto get(std::optional<size_t> index) const -> std::optional<std::string_view> {
        return flag_str(cfg_->split_all(index));
    }

    [[nodiscard]] auto size() const -> size_t { return cfg_->size(); }

    static auto desc() {
        return format("Split all domains on total assignment [", flag_str(DEFAULT_SPLIT_ALL),
                      "]\n"
                      "      <arg>: {yes|no}[,<i>]\n"
                      "      <i>  : Only enable for thread <i>");
    }

  private:
    Config *cfg_;
};

class ConfigBool {
  public:
    explicit ConfigBool(bool &target) : target_{&target} {}

    void set(std::string_view value) { *target_ = parse_bool(value); }

    [[nodiscard]] auto get() const -> std::optional<std::string_view> { return flag_str(*target_); }

  private:
    bool *target_;
};

class ConfigMin {
  public:
    explicit ConfigMin(Config &cfg) : cfg_{&cfg} {}

    void set(std::string_view value) { cfg_->set_min_int(parse_num<val_t>(value, MIN_VAL, MAX_VAL)); }

    [[nodiscard]] auto get() const -> std::optional<std::string> {
        std::ostringstream out;
        out << cfg_->min_int();
        return std::move(out).str();
    }

    static auto desc() { return format("Set minimum integer [", DEFAULT_MIN_INT, "]"); }

  private:
    Config *cfg_;
};

class ConfigMax {
  public:
    explicit ConfigMax(Config &cfg) : cfg_{&cfg} {}

    void set(std::string_view value) { cfg_->set_max_int(parse_num<val_t>(value, MIN_VAL, MAX_VAL)); }

    [[nodiscard]] auto get() const -> std::optional<std::string> {
        std::ostringstream out;
        out << cfg_->max_int();
        return std::move(out).str();
    }

    static auto desc() { return format("Set maximum integer [", DEFAULT_MAX_INT, "]"); }

  private:
    Config *cfg_;
};

auto desc_literals() {
    return format("Only create literals during translation but no clauses [", flag_str(DEFAULT_LITERALS_ONLY), "]");
}

auto desc_shift() {
    return "Shift constraints into head of integrity constraints [true]";
}

auto desc_sort() {
    return format("Sort constraint elements [", flag_str(DEFAULT_SORT_CONSTRAINTS), "]");
}

auto desc_order() {
    return format("Add binary clauses for order literals after translation [", flag_str(DEFAULT_ADD_ORDER_CLAUSES),
                  "]");
}

auto desc_solution() {
    return format("Verify solutions [", flag_str(DEFAULT_CHECK_SOLUTION), "]");
}

auto desc_state() {
    return format("Check state invariants [", flag_str(DEFAULT_CHECK_STATE), "]");
}

template <class T> auto parser(Config &config) {
    return [&config](std::string_view value) -> auto { T{config}.set(value); };
}

//! Turn the comma separated suffix of value into a thread id.
//!
//! The function returns a nullopt if there is no comma in value.
auto parse_thread(std::string_view value) -> std::pair<std::optional<clingo_id_t>, std::string_view> {
    auto pos = value.find_last_of(',');
    if (pos != std::string_view::npos) {
        auto res = parse_num<clingo_id_t>(value.substr(pos + 1), 0, MAX_THREADS - 1); // NOLINT
        return {res, value.substr(0, pos)};
    }
    return {std::nullopt, value};
}

template <class T> auto parser_thread(Config &config) {
    return [&config](std::string_view value) -> auto {
        auto [index, span] = parse_thread(value);
        T{config}.set(index, span);
    };
}

struct clingcon_theory {
    static auto info([[maybe_unused]] void *self, clingo_string_t *name, int *major, int *minor, int *patch,
                     clingo_string_t *hash) -> bool {
        using namespace std::string_view_literals;
        CLINGO_TRY {
            if (name != nullptr) {
                constexpr auto str = "clingcon"sv;
                name->data = str.data();
                name->size = str.size();
            }
            if (major != nullptr) {
                *major = CLINGCON_VERSION_MAJOR;
            }
            if (minor != nullptr) {
                *minor = CLINGCON_VERSION_MINOR;
            }
            if (patch != nullptr) {
                *patch = CLINGCON_VERSION_REVISION;
            }
            if (hash != nullptr) {
#ifdef CLINGCON_GIT_HASH
                constexpr auto str = std::string_view{CLINGCON_GIT_HASH};
#else
                constexpr auto str = std::string_view{""};
#endif
                hash->data = str.data();
                hash->size = str.size();
            }
        }
        CLINGO_CATCH;
    }

    static auto register_(void *self, clingo_control_t *control) -> bool {
        CLINGO_TRY {
            auto *theory = static_cast<clingcon_theory *>(self);
            if (std::exchange(theory->registered, true)) {
                throw std::runtime_error("theory is already registered with a control object");
            }
            auto &theory_cfg = theory->propagator.config();
            auto ctl = Clingo::Control{control, true};
            auto cnf = ctl.config();
            cnf.add("clingcon", "CSP Options");
            cnf.add("clingcon.shift_constraints", desc_shift(), ConfigBool{theory->shift_constraints});
            cnf.add("clingcon.sort_constraints", desc_sort(), ConfigBool{theory_cfg.sort_constraints});
            cnf.add("clingcon.translate_clauses", ConfigClause::desc(), ConfigClause{theory_cfg});
            cnf.add("clingcon.literals_only", desc_literals(), ConfigBool{theory_cfg.literals_only});
            cnf.add("clingcon.translate_pb", ConfigBP::desc(), ConfigBP{theory_cfg});
            cnf.add("clingcon.translate_distinct", ConfigDistinct::desc(), ConfigDistinct{theory_cfg});
            cnf.add("clingcon.translate_opt", ConfigOpt::desc(), ConfigOpt{theory_cfg});
            cnf.add("clingcon.add_order_clauses", desc_order(), ConfigBool{theory_cfg.add_order_clauses});
            cnf.add("clingcon.opt_scheme", ConfigOptScheme::desc(), ConfigOptScheme{theory_cfg});
            cnf.add("clingcon.opt_limit", ConfigOptLimit::desc(), ConfigOptLimit{theory_cfg});
            cnf.add("clingcon.min_int", ConfigMin::desc(), ConfigMin{theory_cfg});
            cnf.add("clingcon.max_int", ConfigMax::desc(), ConfigMax{theory_cfg});
            cnf.add("clingcon.check_solution", desc_solution(), ConfigBool{theory_cfg.check_solution});
            cnf.add("clingcon.check_state", desc_state(), ConfigBool{theory_cfg.check_state});
            cnf.add("clingcon.order_heuristic", ConfigHeuristic::desc(), ConfigHeuristic{theory_cfg});
            cnf.add("clingcon.sign_value", ConfigSign::desc(), ConfigSign{theory_cfg});
            cnf.add("clingcon.sign_opt", ConfigSignOpt::desc(), ConfigSignOpt{theory_cfg});
            cnf.add("clingcon.refine_reasons", ConfigReason::desc(), ConfigReason{theory_cfg});
            cnf.add("clingcon.refine_introduce", ConfigIntroduce::desc(), ConfigIntroduce{theory_cfg});
            cnf.add("clingcon.propagate_chain", ConfigChain::desc(), ConfigChain{theory_cfg});
            cnf.add("clingcon.propagate_domains", ConfigDomains::desc(), ConfigDomains{theory_cfg});
            cnf.add("clingcon.split_sums", ConfigSplitSums::desc(), ConfigSplitSums{theory_cfg});
            cnf.add("clingcon.detect_cycles", ConfigCycles::desc(), ConfigCycles{theory_cfg});
            cnf.add("clingcon.split_all", ConfigSplit::desc(), ConfigSplit{theory_cfg});
            ctl.parse_string(Clingcon::THEORY);
        }
        CLINGO_CATCH;
    }

    static auto rewrite_ast(void *self, clingo_ast_t *ast, clingo_theory_ast_callback_t add, void *data) -> bool {
        auto *theory = static_cast<clingcon_theory *>(self);
        CLINGO_TRY {
            transform(
                theory->lib, Clingo::AST::Node{ast, true}, theory->rewrite_state,
                [add, data](Clingo::AST::Node const &ast) -> void { handle_error(add(c_cast(ast), data)); },
                theory->shift_constraints);
        }
        CLINGO_CATCH;
    }

    static auto prepare(void *self, clingo_control_t *control) -> bool {
        CLINGO_TRY {
            auto *theory = static_cast<clingcon_theory *>(self);
            theory->validate_config();
            if (!theory->initialized) {
                static constexpr clingo_propagator_t propagator = {
                    init, nullptr, propagate, undo, check, nullptr, nullptr,
                };
                static constexpr clingo_propagator_t heuristic = {
                    init, nullptr, propagate, undo, check, decide, nullptr,
                };
                theory->initialized = true;
                theory->can_decide = theory->propagator.config().has_heuristic();
                handle_error(clingo_control_register_propagator(control, theory->can_decide ? &heuristic : &propagator,
                                                                &theory->propagator));
            }
            Clingo::Control ctl{control, true};
            theory->warn_heuristic(ctl);
            theory->configure_enumeration(ctl);
            theory->warn_record(ctl);
        }
        CLINGO_CATCH;
    }

    //! Check if there is an objective among the current theory atoms.
    static auto find_objective(Clingo::Control const &ctl) -> bool {
        return std::ranges::any_of(ctl.base().theory(), [](auto const &atom) -> bool {
            auto term = atom.name();
            return (match(term, "minimize", 0) || match(term, "maximize", 0)) && !atom.elements().empty();
        });
    }

    //! Adjust the enumeration of solutions if there is an objective.
    //!
    //! By default, all solutions are enumerated to find an optimal one.
    //!
    //! Applications also let clingcon control the enumeration. Since each
    //! solution has to improve the cost, there is no need for clasp to exclude
    //! solutions, which would restrict the search to parts of the search space.
    //! This requires that solutions are passed to the theory and that just one
    //! optimal solution is computed. Otherwise, clasp could find the same
    //! solution over and over again.
    //!
    //! Note: Programs that register the options of the theory are considered
    //! applications. If they solve on their own, they have to pass solutions to
    //! the theory when optimizing.
    void configure_enumeration(Clingo::Control &ctl) {
        auto cnf = ctl.config()["solve"];
        // Note: Theory atoms are not available in later steps.
        has_objective = has_objective || find_objective(ctl);
        if (has_objective && cnf["models"].value() == "-1") {
            cnf["models"] = "0";
        }
        if (is_application && cnf["enum_mode"].value() == (control_enumeration ? "user" : "auto")) {
            control_enumeration = has_objective && cnf["opt_mode"].value() == "opt";
            cnf["enum_mode"] = control_enumeration ? "user" : "auto";
        }
    }

    //! Warn if options that affect decisions are selected too late.
    //!
    //! To not slow down the search, the propagator only takes part in decisions
    //! if this is necessary when it is registered.
    void warn_heuristic(Clingo::Control &ctl) {
        if (!warned_heuristic && !can_decide && propagator.config().has_heuristic()) {
            ctl.logger().log(Clingo::MessageCode::warn,
                             "order-heuristic and opt-scheme should be selected before solving first");
            warned_heuristic = true;
        }
    }

    //! Warn if solutions are enumerated by recording them.
    //!
    //! Note: The nogoods clasp adds for solutions do not contain literals
    //! introduced during search. Hence, they also exclude other solutions.
    //! Remove this once the problem is fixed in clasp.
    void warn_record(Clingo::Control &ctl) {
        auto cnf = ctl.config()["solve"];
        // Note: Theory atoms are not available in later steps.
        has_atoms = has_atoms || ctl.base().theory().size() > 0;
        if (!warned_record && has_atoms && cnf["enum_mode"].value() == "record" && cnf["models"].value() != "1" &&
            cnf["models"].value() != "-1") {
            ctl.logger().log(Clingo::MessageCode::warn, "solutions and optima might be missed with --enum-mode=record");
            warned_record = true;
        }
    }

    static void destroy(void *self) {
        auto *theory = static_cast<clingcon_theory *>(self);
        std::unique_ptr<clingcon_theory>{theory};
    }

    static auto register_options(void *self, clingo_options_t *options) -> bool {
        CLINGO_TRY {
            auto *theory = static_cast<clingcon_theory *>(self);
            theory->is_application = true;
            std::string_view group = "CSP Options";
            auto &config = theory->propagator.config();
            Clingo::Options opts{options, theory->parsers};

            // translation
            opts.add_flag(group, "shift-constraints", desc_shift(), theory->shift_constraints);
            opts.add_flag(group, "sort-constraints", desc_sort(), config.sort_constraints);
            opts.add(group, "translate-clauses", ConfigClause::desc(), parser<ConfigClause>(config), false,
                     "<n>[,<m>]");
            opts.add_flag(group, "literals-only", desc_literals(), config.literals_only);
            opts.add(group, "translate-pb", ConfigBP::desc(), parser<ConfigBP>(config), false, "<r>");
            opts.add(group, "translate-distinct", ConfigDistinct::desc(), parser<ConfigDistinct>(config), false, "<n>");
            opts.add(group, "translate-opt", ConfigOpt::desc(), parser<ConfigOpt>(config), false, "<n>");
            opts.add_flag(group, "add-order-clauses", desc_order(), config.add_order_clauses);

            // propagation
            opts.add(group, "opt-scheme", ConfigOptScheme::desc(), parser<ConfigOptScheme>(config));
            opts.add(group, "opt-limit", ConfigOptLimit::desc(), parser<ConfigOptLimit>(config), false,
                     "<n>[,<f>[,<g>]]");
            opts.add(group, "order-heuristic", ConfigHeuristic::desc(), parser_thread<ConfigHeuristic>(config), true);
            opts.add(group, "sign-value", ConfigSign::desc(), parser_thread<ConfigSign>(config), true);
            opts.add(group, "sign-opt", ConfigSignOpt::desc(), parser<ConfigSignOpt>(config));
            opts.add(group, "refine-reasons", ConfigReason::desc(), parser_thread<ConfigReason>(config), true);
            opts.add(group, "refine-introduce", ConfigIntroduce::desc(), parser_thread<ConfigIntroduce>(config), true);
            opts.add(group, "propagate-chain", ConfigChain::desc(), parser_thread<ConfigChain>(config), true);
            opts.add(group, "propagate-domains", ConfigDomains::desc(), parser<ConfigDomains>(config), false, "<n>");
            opts.add(group, "split-sums", ConfigSplitSums::desc(), parser<ConfigSplitSums>(config), false, "<n>");
            opts.add(group, "detect-cycles", ConfigCycles::desc(), parser<ConfigCycles>(config), false, "<n>");
            opts.add(group, "split-all", ConfigSplit::desc(), parser_thread<ConfigSplit>(config), true);

            // hidden/debug
            opts.add(group, "@2,min-int", ConfigMin::desc(), parser<ConfigMin>(config), false, "<i>");
            opts.add(group, "@2,max-int", ConfigMax::desc(), parser<ConfigMax>(config), false, "<i>");
            opts.add_flag(group, "@2,check-solution", desc_solution(), config.check_solution);
            opts.add_flag(group, "@2,check-state", desc_state(), config.check_state);

            opts.set_default_value("out-assign", "__csp/2");
            opts.set_default_value("out-cost", "__csp_cost/1:%0");
        }
        CLINGO_CATCH;
    }

    //! Check values of options that depend on each other.
    void validate_config() {
        auto const &config = propagator.config();
        if (config.min_int() > config.max_int()) {
            throw std::runtime_error("min-int must be smaller than or equal to max-int");
        }
    }

    static auto validate_options(void *self) -> bool {
        CLINGO_TRY {
            auto *theory = static_cast<clingcon_theory *>(self);
            theory->validate_config();
        }
        CLINGO_CATCH;
    }

    static auto on_model(void *self, clingo_model_t *model) -> bool {
        CLINGO_TRY {
            auto *theory = static_cast<clingcon_theory *>(self);
            Clingo::Model m{model};
            theory->propagator.on_model(m);
        }
        CLINGO_CATCH;
    }

    static auto lookup_symbol(void *self, clingo_symbol_t symbol, size_t *index, bool *found) -> bool {
        CLINGO_TRY {
            auto *theory = static_cast<clingcon_theory *>(self);
            auto res = theory->propagator.get_index(Clingo::Symbol{symbol, true});
            if (found != nullptr) {
                *found = res.has_value();
            }
            if (res && index != nullptr) {
                *index = *res + 1;
            }
        }
        CLINGO_CATCH;
    }

    static auto assignment_next(void *self, [[maybe_unused]] uint32_t thread_id, bool *init, size_t *index,
                                bool *has_value) -> bool {
        CLINGO_TRY {
            auto *theory = static_cast<clingcon_theory *>(self);
            if (std::exchange(*init, false)) {
                *index = 0;
            }
            auto const &map = theory->propagator.var_map();
            auto it = map.lower_bound(static_cast<var_t>(*index));
            *has_value = it != map.end();
            if (*has_value) {
                *index = static_cast<size_t>(it->first) + 1;
            }
        }
        CLINGO_CATCH;
    }

    static auto assignment_get_value(void *self, uint32_t thread_id, size_t index, clingo_symbol_t *symbol,
                                     clingo_theory_value_t *value, bool *has_value) -> bool {
        CLINGO_TRY {
            auto *theory = static_cast<clingcon_theory *>(self);
            auto sym = theory->propagator.get_symbol(static_cast<var_t>(index - 1));
            if (has_value != nullptr) {
                *has_value = sym.has_value();
            }
            if (sym) {
                if (symbol != nullptr) {
                    *symbol = c_cast(*sym);
                    clingo_symbol_acquire(*symbol);
                }
                if (value != nullptr) {
                    value->type = clingo_theory_value_type_int;
                    // NOLINTNEXTLINE
                    value->int_number = theory->propagator.get_value(static_cast<var_t>(index - 1), thread_id);
                }
            }
        }
        CLINGO_CATCH;
    }

    static auto on_statistics(void *self, clingo_stats_t *stats) -> bool {
        CLINGO_TRY {
            auto *theory = static_cast<clingcon_theory *>(self);
            uint64_t root = 0;
            handle_error(clingo_stats_root(stats, &root));
            // NOTE: the maps do not necessarily exist yet
            auto map = Clingo::Stats{stats, root}.map();
            theory->propagator.on_statistics(map.insert(Clingo::stats_step_root(), Clingo::StatsType::map),
                                             map.insert(Clingo::stats_accu_root(), Clingo::StatsType::map));
        }
        CLINGO_CATCH;
    }

    Clingo::Library lib;
    Propagator propagator{lib};
    Clingo::Options::ParserList parsers;
    RewriteState rewrite_state;
    bool shift_constraints{true};
    bool registered{false};
    bool initialized{false};
    bool can_decide{false};
    bool warned_heuristic{false};
    bool warned_record{false};
    bool has_atoms{false};
    bool has_objective{false};
    bool is_application{false};
    bool control_enumeration{false};
};

} // namespace

extern "C" auto clingcon_create(clingo_lib_t *lib, clingo_theory_t *theory) -> bool {
    CLINGO_TRY {
        *theory = clingo_theory_t{
            clingcon_theory::info,
            clingcon_theory::destroy,
            clingcon_theory::register_,
            clingcon_theory::rewrite_ast,
            clingcon_theory::prepare,
            nullptr, // no custom search
            clingcon_theory::register_options,
            clingcon_theory::validate_options,
            clingcon_theory::on_model,
            clingcon_theory::on_statistics,
            clingcon_theory::lookup_symbol,
            clingcon_theory::assignment_next,
            clingcon_theory::assignment_get_value,
            nullptr,
        };
        theory->self = std::make_unique<clingcon_theory>(Clingo::Library{lib, true}).release();
    }
    CLINGO_CATCH;
}
