---
icon: material/repeat
---

# Scripts and Multi-shot Solving

*clingcon* supports Python scripts and solving a program multiple times while
adding rules and constraints in between.

## Python Scripts

Functions defined in scripts can be called during grounding. Because theory
atoms cannot contain external functions, the call has to be in the body of the
rule:

```clingo title="function.lp"
#script (python)
from clingo.symbol import Number


def capacity(lib, n):
    return Number(lib, 2 * n.number)
#end.

&dom { 0..N } = x :- N = @capacity(5).
&maximize { x }.
```

```console
$ clingcon function.lp
Answer: 1
Assignment:
x=10
Optimization: -10
OPTIMUM FOUND
```

Scripts require a *clingo* library with Python support. Whether it is available
can be checked with `clingcon --version`, which then also shows a Python
version. The `pyclingcon` command always supports scripts.

A `main` function controls grounding and solving. The following program is
solved twice:

```clingo title="main.lp"
#script (python)
def main(lib, ctl):
    ctl.ground()
    ctl.solve()
    ctl.ground([("step", [])])
    ctl.solve()
#end.

&dom { 0..10 } = x.
&maximize { x }.

#program step.
&sum { x } <= 5.
```

```console
$ clingcon main.lp --quiet=1
Answer: 1
Assignment:
x=10
Optimization: -10
Answer: 1
Assignment:
x=5
Optimization: -5
OPTIMUM FOUND
```

Constraints added later apply in addition to the ones added before. In the same
way, elements of an objective in later program parts are added to the ones in
earlier parts.

!!! warning
    Do not add constraints in a script using `ctl.parse_string`. The elements of
    such constraints are not rewritten, so equal elements are only counted once.
    Use program parts as in the example above instead.

## Incremental Solving

The incremental mode of *clingo* is supported, too. The following program
determines the number of steps needed to reach the value `5`:

```clingo title="steps.lp"
#include <incmode>.

#program base.
&sum { x(0) } = 0.

#program step(t).
&sum { x(t-1) } <= x(t).
&sum { x(t) } <= x(t-1) + 2.

#program check(t).
&sum { x(t) } = 5 :- query(t).
```

```console
$ clingcon steps.lp --quiet=1
Answer: 1
query(3)
Assignment:
x(0)=0 x(1)=1 x(2)=3 x(3)=5
SATISFIABLE
```
