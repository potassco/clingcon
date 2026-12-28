---
icon: material/language-python
---

# Python API

The Python package `clingcon` provides the module `clingcon` and the command
`pyclingcon`. The command works like `clingcon` but runs in the Python
interpreter it has been installed for.

## Using the Theory from Python

To use the solver from Python, create a theory object from
`clingcon.create_theory()` and register it with a control object:

```python
from clingcon import create_theory
from clingo.control import Control
from clingo.core import Library
from clingo.theory import Theory

PROGRAM = """
{ fast }.
&dom { 1..3 } = speed.
&sum { speed } >= 3 :- fast.
"""

lib = Library()
theory = Theory(lib, create_theory())
ctl = Control(lib, ["0"])
theory.register(ctl)
theory.rewrite_string(lib, ctl, PROGRAM)
ctl.ground()
theory.prepare(ctl)


def on_model(model):
    theory.on_model(model)
    values = {str(sym): val for sym, val in theory.assignment(model.thread_id)}
    print(model, values)


ctl.solve(on_model=on_model)
```

It prints each solution as a set of atoms and as a dictionary:

```console
$ python example.py
__csp(speed,1) {'speed': 1}
__csp(speed,2) {'speed': 2}
__csp(speed,3) {'speed': 3}
fast, __csp(speed,3) {'speed': 3}
```

The steps are:

1. Register the theory with the control object.
2. Add the program. The theory has to rewrite the theory atoms, which
   `theory.rewrite_files(lib, ctl, files)` and
   `theory.rewrite_string(lib, ctl, program)` take care of.
3. Ground the program.
4. Prepare the theory with `theory.prepare(ctl)`, which collects the constraints
   from the ground program.
5. Solve.

Steps 3 to 5 can be replaced by `ctl.main(theory)`, which also supports `main`
functions in scripts and `#include <incmode>`. In this case, the theory is
prepared and receives solutions and statistics automatically.

The `on_model` callback has to call `theory.on_model(model)` before the
assignment can be queried with `theory.assignment(thread_id)`. The call also
extends the model with atoms `__csp(Var,Value)`, which can be inspected like any
other atom.

## Configuration

The [options](cli.md) of *clingcon* are available in the `clingcon` group of the
configuration with dashes replaced by underscores. Flags take values `"yes"` and
`"no"`:

```python
ctl.config.clingcon.split_sums.value = "30"
ctl.config.clingcon.sort_constraints.value = "no"
```

## Optimization

Objectives that are [not translated](../language/optimization.md) need to know
about solutions. Hence, the `on_model` callback has to call
`theory.on_model(model)`; otherwise, solutions are enumerated without improving
the costs. Furthermore, the following setting is recommended to compute an
optimal solution:

```python
ctl.config.solve.enum_mode.value = "user"
```

By default, *clingo* backtracks from each solution to enumerate all of them,
which restricts the search for better ones. The setting avoids this and is
especially useful with `--opt-scheme=levels` and `--opt-scheme=bisect`. Only use
it if each solution is passed to the theory. The *clingcon* application selects
it automatically.

## Multi-shot Solving

The theory supports multi-shot solving. After grounding new program parts, call
`theory.prepare(ctl)` again before solving. See
[multi-shot solving](multi-shot.md) for how constraints accumulate.

A theory object can only be registered with one control object. Create one theory
object per control object.

## C API

The Python package is a thin wrapper around the C API declared in
[`clingcon.h`](https://github.com/potassco/clingcon/blob/wip-20/lib/c-api/include/clingcon.h).
Its function `clingcon_create` creates a theory for the interface declared in
`clingo/theory.h`, which can be used to integrate *clingcon* into other
applications.
