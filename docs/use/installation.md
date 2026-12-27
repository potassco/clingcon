---
icon: material/wrench
---

# Installation

*clingcon* consists of the `clingcon` command, a C library, and a Python
package, which also provides the command `pyclingcon`.

!!! note "Development version"
    This documentation describes the development version of *clingcon*, which
    requires *clingo* 6. Packages of this version are published to separate
    channels for development builds, as described below. The packages in the
    regular channels contain the latest release, which works with *clingo* 5
    and is not covered by this documentation.

## Development Packages

The development version is available from the `dev-20` label of the potassco
channel on [Anaconda](https://anaconda.org/potassco/clingcon):

```console
conda install -c potassco/label/dev-20 -c conda-forge clingcon
```

The package contains the `clingcon` command. The packages `libclingcon` with
the C library and `python-clingcon` with the Python module can also be
installed separately.

The Python package is available on
[TestPyPI](https://test.pypi.org/project/clingcon/):

```console
pip install --extra-index-url https://test.pypi.org/simple/ clingcon
```

Ubuntu packages are available from the `wip-20` personal package archive:

```console
sudo add-apt-repository ppa:potassco/wip-20
sudo apt update
sudo apt install clingcon
```

A successful installation makes the `clingcon` command available:

```console
clingcon --version
```

## Released Packages

Releases are available from the following channels:

- <https://anaconda.org/potassco/clingcon>
- <https://anaconda.org/conda-forge/clingcon>
- <https://pypi.org/project/clingcon/>
- <https://launchpad.net/~potassco/+archive/ubuntu/stable>

## Installing from Source

*clingcon* is written in C++20 and built with [CMake](https://cmake.org). All
requirements can be installed with conda:

```console
conda create -n clingcon -c potassco/label/dev-20 -c conda-forge cmake ninja clingo cxx-compiler
conda activate clingcon
```

Then clone the [repository](https://github.com/potassco/clingcon) and build
the development branch:

```console
git clone --recursive --branch wip-20 https://github.com/potassco/clingcon.git
cd clingcon
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The binary is then available as `build/bin/clingcon`. The Python package can
be built and installed from the repository's root directory with `pip install
.`. See the [development guide](../community/development.md) for running the
tests.
