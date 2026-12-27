# clingcon

[![CI](https://github.com/potassco/clingcon/actions/workflows/test.yml/badge.svg?branch=wip-20)](https://github.com/potassco/clingcon/actions/workflows/test.yml)

*clingcon* extends the answer set solver [clingo] with constraints over integer
variables. Constraints are written as theory atoms and can be freely combined
with rules, choices, and conditions. For example, the following program
schedules three tasks on a machine such that they are completed as early as
possible:

```
task(a,3). task(b,2). task(c,4).

&dom { 0..20 } = start(T) :- task(T,_).
&disjoint { start(T)@D : task(T,D) }.
&sum { start(T); D } <= end :- task(T,D).
&minimize { end }.
```

## Documentation

The documentation is available at <https://docs.potassco.org/clingcon/>:

- [Installation](https://docs.potassco.org/clingcon/use/installation/)
- [Quick start](https://docs.potassco.org/clingcon/use/quick-start/)
- [Language](https://docs.potassco.org/clingcon/language/)
- [Solving and tuning](https://docs.potassco.org/clingcon/solving/)
- [Examples](https://docs.potassco.org/clingcon/examples/)
- [Development](https://docs.potassco.org/clingcon/community/development/)
- [Changes](https://docs.potassco.org/clingcon/community/changes/)

It covers the development version based on *clingo* 6.

## Installation

Packages of the latest release are available from the following channels:

- <https://anaconda.org/conda-forge/clingcon>
- <https://anaconda.org/potassco/clingcon>
- <https://pypi.org/project/clingcon/>
- <https://launchpad.net/~potassco/+archive/ubuntu/stable>

See the [installation page][installation] for packages of the development
version and for building from source.

## License

*clingcon* is distributed under the [MIT license][license].

[clingo]: https://potassco.org/clingo/
[installation]: https://docs.potassco.org/clingcon/use/installation/
[license]: https://github.com/potassco/clingcon/blob/wip-20/LICENSE.md
