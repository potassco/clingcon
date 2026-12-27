#include "app.hh"

#include <emscripten/bind.h>

#include <string>
#include <string_view>
#include <vector>

namespace {

//! Run clingcon in a web worker.
//!
//! It behaves just like clingcon on the command line. Files have to be added to
//! the virtual file system and the output is passed to the print functions of
//! the module.
//!
//! The function has the same name as the one in the web version of clingo to be
//! able to use both of them in the same way.
//!
//! @param[in] args the command line arguments
auto run_default(std::vector<std::string> const &args) -> int {
    Clingo::Library lib;
    Clingcon::App app{lib};
    auto views = std::vector<std::string_view>{args.begin(), args.end()};
    return Clingo::main(lib, views, &app);
}

} // namespace

// NOLINTNEXTLINE
EMSCRIPTEN_BINDINGS(clingcon) {
    emscripten::function("run_default", &run_default);
    emscripten::register_vector<std::string>("StringVec");
}
