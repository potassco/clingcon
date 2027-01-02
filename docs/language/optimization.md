---
icon: material/chart-line
---

# Optimization

Directives `&minimize` and `&maximize` specify an objective function over
variables:

```clingo title="objective.lp"
&dom { 0..9 } = x.
&dom { 0..9 } = y.
&sum { x; y } >= 5.
&minimize { 3*x; 2*y; 1 }.
```

```console
$ clingcon objective.lp
Answer: 1
Assignment:
x=0 y=5
Optimization: 11
OPTIMUM FOUND
```

Elements are linear terms with optional conditions as in
[sums](sums.md#elements-and-conditions). Again, equal elements count, and
elements of several directives are summed up. Internally, objectives are always
minimized. Hence, costs are negated when using `&maximize`:

```clingo title="max.lp"
&dom { 0..9 } = x.
&maximize { 2*x }.
```

```console
$ clingcon max.lp
Answer: 1
Assignment:
x=9
Optimization: -18
OPTIMUM FOUND
```

## Priorities

Priorities are added with `@`. Elements with a higher priority are more
important, and the default priority is `0`:

```clingo title="priorities.lp"
&dom { 0..3 } = x.
&dom { 0..3 } = y.
&sum { x; y } >= 3.
&minimize { x@2; y@1 }.
```

```console
$ clingcon priorities.lp
Answer: 1
Assignment:
x=0 y=3
Optimization: 0@2 3@1
OPTIMUM FOUND
```

The solver first minimizes `x` and then `y` among the best solutions. The
[capacity example](../examples/priorities.md) shows a practical use.

## Translation

Small objectives are translated into *clingo*'s `#minimize` constraints. In
this case, costs are printed as `Optimization`, and all of *clingo*'s
optimization algorithms and modes are available. For example, unsatisfiable
core based optimization can be selected with `--opt-strategy=usc`, and all
optimal solutions are enumerated as follows:

```clingo title="ties.lp"
&dom { 0..3 } = x.
&dom { 0..3 } = y.
&sum { x; y } >= 2.
&minimize { x; y }.
```

```console
$ clingcon ties.lp --opt-mode=optN --quiet=1 0
Answer: 1
Assignment:
x=1 y=1
Optimization: 2
Answer: 2
Assignment:
x=0 y=2
Optimization: 2
Answer: 3
Assignment:
x=2 y=0
Optimization: 2
OPTIMUM FOUND

  Optimal    : 3
```

Option `--translate-opt=<n>` determines up to which size objectives are
translated. Objectives over variables with large domains are not translated.
Instead, *clingcon* takes care of them. Costs are then printed as `Cost`, and
each solution is better than the previous one:

```console
$ clingcon priorities.lp --translate-opt=0
Answer: 1
Assignment:
x=0 y=3
Cost: 0@2 3@1
SATISFIABLE
```

There are some differences if an objective is not translated:

- The last solution is optimal if the search has been completed. The result is
  `SATISFIABLE` and not `OPTIMUM FOUND`.
- Options `--opt-mode` and `--opt-strategy` do not affect the objective. There
  is a warning if the former is used. In particular, enumerating all optimal
  solutions needs a second call with a constraint that fixes the costs.
- Do not combine the objective with `#minimize` statements. There is a warning
  if this happens.

## Schemes

For objectives that are not translated, option `--opt-scheme` configures how
to approach the optimum:

`joint`
:   Require each solution to be better than the previous one considering all
    priorities. This is the default.

`levels`
:   Optimize the priorities one after the other, starting with the highest one.

`bisect`
:   Like `levels` but also try to improve costs in larger steps. This can help
    if the first solutions are far from the optimum and costs only improve
    slowly. If a target cannot be reached with a reasonable effort, it is given
    up temporarily; see option `--opt-limit`.

The schemes `levels` and `bisect` have no effect if the search space is split
among threads (`--parallel-mode=<n>,split`). When solving with assumptions, they
are less effective unless `--enum-mode=user` is selected, which is the default
when optimizing with the *clingcon* application.

By default, the solver prefers values that lead to small costs for the variables
in the objective. With option `--sign-opt=follow`, this is extended to variables
that are connected to the objective by sums, which is useful if the objective is
a single variable like the end of a schedule.
