# Clingcon

![clingcon CI tests](https://github.com/potassco/clingcon/workflows/tests/badge.svg)

Clingcon is an answer set solver for constraint logic programs building upon
the answer set solver [clingo]. It extends the high-level modeling language of
ASP with constraints over finite domain integer variables.

The latest source release is available under the [releases][release] tab.
Binary packages can be installed using on of the following package managers:

- Packages for a wide range of platforms are available on [Anaconda][conda]
- Ubuntu users can install packages from our [Ubuntu PPA][ubuntu]
- Clingcon's Python module is available on [PyPI][pypi]

## Building a release version with conda

    conda create -n clingcon -c potassco/label/dev -c conda-forge \
          clingo ninja cmake cxx-compiler
    conda activate clingcon
    cmake -G Ninja \
          -Bbuild/release \
          -H. \
          -DCMAKE_BUILD_TYPE=Release \
          -DCMAKE_INSTALL_PREFIX="${CONDA_PREFIX}" \
          -DCMAKE_INSTALL_LIBDIR=lib \
          -DCLINGCON_MANAGE_RPATH=Off
    cmake --build build/release --target install
    clingcon --version

## Python scripts and incremental solving

If *clingo* has been built with Python support, programs can contain
`#script (python)` blocks. Functions defined there can be called during
grounding and a `main` function can be used to control grounding and solving.
For example, the following program is solved twice:

    #script (python)
    def main(lib, ctl):
        ctl.ground()
        ctl.solve()
        ctl.ground([("step", [])])
        ctl.solve()
    #end.

    &sum { x } <= 10.
    &maximize { x }.

    #program step.
    &sum { x } <= 5.

The theory is prepared and receives models and statistics automatically. The
incremental mode (`#include <incmode>.`) is supported, too. The `pyclingcon`
command of the Python package works like `clingcon` and always supports scripts.

## Elements and conditions

Unlike in clingo's aggregates, each element of a theory atom counts, even if it
is equal to another one. The same holds for the ground instances of an element.
For example, given facts `p(1..2)`, the following constraints are equivalent:

    &sum { x; x } = 2.
    &sum { x : p(X) } = 2.
    &sum { 2*x } = 2.

Elements of `&sum` constraints and objectives can have conditions that are not
facts. Such elements contribute nothing if their condition is false:

    { p(1..2) }.
    &sum { X*x : p(X) } <= 10.

## Heuristic directives

With option `--order-heuristic=directives`, clingcon follows directives that
suggest which variables to decide on and which values to try first. They only
affect the search and never the solutions:

    &heuristic { start(T) : task(T) } = min.

This directive leaves the selection of variables to the solver but tries small
values first. This is a good way to start. The following guards are available:

| Guard              | Values to try first                                     |
| ------------------ | ------------------------------------------------------- |
| `= min`, `= max`   | the smallest or largest value                           |
| `<= mid`, `>= mid` | the lower or upper half of the domain                   |
| `= n`              | the values closest to integer `n`                       |
| none               | just select the variable and split its domain in half   |

Variables can be followed by keys to determine the order in which to decide on
them:

    &heuristic { start(T), min, -D : dur(T,D) } = min.

This directive first selects the task that can start earliest and prefers longer
ones in case of a tie. Keys are compared from left to right preferring small
values. They are either integers, `size` (the number of remaining values), or
`min` and `max` (the smallest and largest remaining value). A minus reverses the
order. Remaining ties are broken by comparing the names of variables. Decisions
on variables with keys are made before all other ones. This can lead to good
solutions quickly but can also slow down the search considerably.

A level can be assigned to variables, as in `start(T)@2, min`. Higher levels are
considered first and the default level is zero. All variables with keys on the
same level must have the same kinds of keys. Among directives without keys for
the same variable, the one with the highest level is used.

Directives can have conditions and rule bodies. They are followed as long as both
are true. For example, the search can start from a known solution:

    &heuristic { start(T)@1, 0 } = S :- known(T,S).

The guards are only followed exactly for variables with keys. For other ones,
values can only be selected as far as the solver already distinguishes them.
Furthermore, directives for variables that do not occur in constraints are
ignored without a warning.

## Development

The Makefile is meant for development. It is also possible to create a compile
database to use with linting plugins.

    conda install -n clingcon -c conda-forge -c programfan \
          compdb libcxx clang-tools
    conda activate clingcon
    make compdb

With this, plugins like [vim-ale] should be able to lint the source code while
editing.

### Profiling

The makefile enables easy setup of profiling. To profile, use

    make BUILD_TYPE=profile
    ./build/profile/bin/clingcon <options>

To visualize the callgraph, use

    pprof --gv ./build/profile/bin/clingcon clingcon.solve.prof

To browse the profiling data, use

    pprof --callgrind ./build/profile/bin/clingcon clingcon.solve.prof > clingcon.solve.out
    kcachegrind clingcon.solve.out

[vim-ale]: https://github.com/dense-analysis/ale/
[release]: https://github.com/potassco/clingcon/releases/
[clingo]: https://github.com/potassco/clingo/
[conda]: https://anaconda.org/conda-forge/clingcon/
[pypi]: https://pypi.org/project/clingcon/
[ubuntu]: https://launchpad.net/~potassco/
