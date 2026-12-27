#ifndef CLINGCON_APP_H
#define CLINGCON_APP_H

#include <clingcon.h>

#include <clingo/app.hh>
#include <clingo/theory.hh>

#ifdef CLINGCON_PROFILE
#include <gperftools/profiler.h>
#endif

#include <string_view>
#include <utility>

namespace Clingcon {

#ifdef CLINGCON_PROFILE

//! Helper to profile a scope.
class Profiler {
  public:
    explicit Profiler(char const *path) { ProfilerStart(path); }
    Profiler(Profiler &&other) = delete;
    ~Profiler() { ProfilerStop(); }
};

#endif

//! Application class to run clingcon.
class App : public Clingo::App {
  public:
    explicit App(Clingo::Library lib) : lib_{std::move(lib)} {}
    //! Get program name to clingcon.
    auto do_program_name() noexcept -> std::string_view override { return "clingcon"; }
    //! Get the version.
    auto do_version() noexcept -> std::string_view override { return CLINGCON_VERSION; }
    //! Get the commit hash.
    auto do_commit_hash() noexcept -> std::string_view override {
        try {
            return theory_.commit_hash();
        } catch (...) {
            return "";
        }
    }
    //! Run main solving function.
    void do_main(Clingo::Control const &ctl, Clingo::StringSpan files) override { // NOLINT
        theory_.register_theory(ctl);
        theory_.rewrite(lib_, ctl, files);
#ifdef CLINGCON_PROFILE
        Profiler prof{"clingcon.solve.prof"};
#endif
        ctl.main(theory_);
    }

    //! Register options of the theory and optimization related options.
    void do_register_options(Clingo::Options options) override { theory_.register_options(options); }
    //! Validate options of the theory.
    void do_validate_options() override { theory_.validate_options(); }

  private:
    Clingo::Library lib_;
    Clingo::Theory theory_{lib_, clingcon_create};
};

} // namespace Clingcon

#endif
