---
hide:
  - navigation
  - toc
---

# clingcon

*clingcon* extends [clingo](https://potassco.org/clingo/) with constraints
over integer variables. Constraints are written as theory atoms like
`&sum { start(a); 3 } <= start(b)` and can be freely combined with rules,
choices, and conditions. Variables can have large domains because values are
only represented as far as they are needed during the search.

```clingo
task(a,3). task(b,2). task(c,4).

&dom { 0..20 } = start(T) :- task(T,_).
&disjoint { start(T)@D : task(T,D) }.
&sum { start(T); D } <= end :- task(T,D).
&minimize { end }.
```

<div class="grid cards" markdown>

-   :material-play-circle: **[Demo](demo.md)**

    Try *clingcon* in your browser without installing anything.

-   :material-wrench: **[Installation](use/installation.md)**

    Install *clingcon* and its Python package.

-   :material-rocket-launch: **[Quick Start](use/quick-start.md)**

    Solve your first program with constraints over integers.

-   :material-code-braces: **[Language](language/index.md)**

    Domains, sums, global constraints, optimization, and heuristics.

-   :material-tune: **[Solving](solving/index.md)**

    How the solver works, how to tune it, and how to use it from Python.

-   :material-lightbulb-on: **[Examples](examples/index.md)**

    Puzzles, packing, and scheduling problems.

</div>

!!! note "Development version"
    This documentation describes the development version of *clingcon* based
    on *clingo* 6, which is developed on the
    [`wip-20`](https://github.com/potassco/clingcon/tree/wip-20) branch.

!!! info
    *clingcon* is part of the [Potassco](https://potassco.org) suite.
