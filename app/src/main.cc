#include "app.hh"

#ifdef CLINGCON_PYTHON_ENABLED
#include <clingo/python.h>
#endif

#include <string_view>
#include <vector>

//! Run the clingcon application.
auto main(int argc, char *argv[]) -> int { // NOLINT(bugprone-exception-escape)
    Clingo::Library lib;
#ifdef CLINGCON_PYTHON_ENABLED
    if (!clingo_register_python(c_cast(lib))) {
        return 1;
    }
#endif
    Clingcon::App app{lib};
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    auto args = std::vector<std::string_view>{argv + 1, argv + argc};
    return Clingo::main(lib, args, &app);
}
