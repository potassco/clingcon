---
icon: material/code-braces
---

# Development

## Building and Testing

*clingcon* is written in C++20 and built with [CMake]. The requirements can be
installed with conda, taking *clingo* 6 from the `dev-20` label of the potassco
channel:

```console
conda create -n clingcon -c potassco/label/dev-20 -c conda-forge cmake ninja clingo cxx-compiler pytest
conda activate clingcon
```

To build the project with its tests and run them:

```console
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCLINGCON_BUILD_TESTS=On
cmake --build build
ctest --test-dir build --output-on-failure
```

The tests comprise unit tests of the solver written with Catch2 as well as
tests of the Python API and the application.

The following CMake options are useful during development:

`CLINGCON_CROSSCHECK`
:   Enable additional, expensive consistency checks of the solver state.

`CLINGCON_PROFILE`
:   Link against gperftools for profiling, see [below](#profiling).

Furthermore, option `--check-state` of *clingcon* checks invariants of the
solver during the search.

## WebAssembly

The solver can be compiled to WebAssembly to run it in the browser. This needs
the [Emscripten] SDK and a static version of *clingo* compiled with it. To build
and install the latter below directory `prefix`, run the following commands in
the root directory of *clingo*:

```console
emcmake cmake -B build/web -DCMAKE_BUILD_TYPE=Release -DCLINGO_BUILD_WEB=On -DCMAKE_INSTALL_PREFIX="$PWD/prefix"
cmake --build build/web
cmake --install build/web
```

Afterward, build *clingcon* passing the absolute path to the directory above:

```console
emcmake cmake -B build/web -DCMAKE_BUILD_TYPE=Release -DCLINGCON_BUILD_WEB=On -Dclingo_DIR=<prefix>/lib/cmake/clingo
cmake --build build/web
```

This creates files `clingcon.js` and `clingcon.wasm` in folder
`build/web/bin/web`. The module provides a function `run_default`, which behaves
like the command line application. It supports neither threads nor Python
scripts. The test in `web/tests/run.cjs` shows how to use it.

## Code Style

The repository uses [pre-commit] to check formatting and to run linters:

```console
pre-commit run --all-files
```

## Editor Support

CMake writes a compilation database for editors and language servers if
configured with `-DCMAKE_EXPORT_COMPILE_COMMANDS=On`. With [compdb] installed,
the makefile creates one in the root directory that also covers headers:

```console
make compdb
```

## Profiling

To profile, install [gperftools] and use the makefile to create a build with
profiling enabled:

```console
make BUILD_TYPE=profile
./build/profile/bin/clingcon <options>
```

To visualize the call graph or to browse the profiling data, use one of the
following calls:

```console
pprof --gv ./build/profile/bin/clingcon clingcon.solve.prof
pprof --callgrind ./build/profile/bin/clingcon clingcon.solve.prof > clingcon.solve.out
kcachegrind clingcon.solve.out
```

## Documentation

The documentation is built with [Zensical]. To preview it locally, install
the requirements and start the development server from the repository's root
directory:

```console
pip install -r docs/requirements.txt
zensical serve
```

The [demo](../demo.md) needs the [web version](#webassembly) of *clingcon*, which
is not part of the repository. To use it locally, copy the compiled files:

```console
mkdir -p docs/assets/demo/build
cp build/web/bin/web/clingcon.{js,wasm} docs/assets/demo/build
```

[CMake]: https://cmake.org
[compdb]: https://github.com/Sarcasm/compdb
[Emscripten]: https://emscripten.org
[gperftools]: https://gperftools.github.io/gperftools/cpuprofile.html
[pre-commit]: https://pre-commit.com
[Zensical]: https://zensical.org
