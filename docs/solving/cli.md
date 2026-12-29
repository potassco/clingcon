---
icon: material/console
---

# Command Line

The `clingcon` command reads programs from the given files, or from standard
input if no files are given:

```console
clingcon [number] [options] [files]
```

The optional number gives the number of solutions to compute, where `0` asks for
all of them. *clingcon* accepts all options of *clingo*. Run `clingcon --help`
for the basic options and `clingcon --help=3` for all of them. The options
specific to *clingcon* are listed in section `CSP Options`.

Options marked with :material-format-list-numbered: accept an optional thread
number as in `--split-all=yes,2`. Without a number, they apply to all threads.

## Translation

These options control how constraints are simplified and
[translated](index.md#translation) before the search:

| Option                             | Description                                                    | Default        |
| :--------------------------------- | :------------------------------------------------------------- | :------------- |
| `--[no-]shift-constraints`         | Shift constraints into heads of integrity constraints.         | enabled        |
| `--[no-]sort-constraints`          | Sort the elements of constraints.                              | enabled        |
| `--translate-clauses=<n>[,<m>]`    | Translate sums to fewer than `n` clauses each as long as there are fewer than `m` in total. | `1000,1000000` |
| `--[no-]literals-only`             | Only create order literals during translation but no clauses.  | disabled       |
| `--translate-pb=<r>[,<n>]`         | Translate to weight constraints if the ratio of variables and literals is at most `r` but prefer clauses if fewer than `n` are needed. | `1,20` |
| `--translate-distinct=<n>`         | Translate `&distinct` to fewer than `n` weight constraints.    | `1000`         |
| `--translate-opt=<n>`              | Translate objectives requiring less than `n` literals (`0` never, `max` always). | `10000` |
| `--[no-]add-order-clauses`         | Add binary clauses for order literals after translation.       | disabled       |
| `--[no-]propagate-hall`            | Propagate Hall intervals of `&distinct` constraints instead of translating them. | disabled |
| `--propagate-domains=<n>`          | Restrict domains using equalities computing at most `n` intervals (`0` disables). | `1000` |
| `--split-sums=<n>`                 | Split sums with more than `n` variables (`0` disables).        | `0`            |

## Optimization

| Option                             | Description                                                    | Default        |
| :--------------------------------- | :------------------------------------------------------------- | :------------- |
| `--opt-scheme={joint,levels,bisect}`       | Configure how to approach the optimum, see [schemes][s]. | `joint`      |
| `--opt-limit=<n>[,<f>[,<g>]]`      | Limit the effort per target when bisecting costs.              | `1000,3,1.5`   |

## Search

| Option                             | Description                                                    | Default        |
| :--------------------------------- | :------------------------------------------------------------- | :------------- |
| `--order-heuristic={none,max-chain,directives}` :material-format-list-numbered: | Assign chains of order literals or follow [`&heuristic` directives][h]. | `none` |
| `--sign-value={<n>,+,-}` :material-format-list-numbered: | Configure the sign of order literals.    | `0`            |
| `--sign-opt={no,direct,follow}`    | Prefer values leading to small costs.                          | `direct`       |
| `--split-all={yes,no}` :material-format-list-numbered: | Split all domains at once if all atoms are assigned. | `no` |

## Propagation

| Option                             | Description                                                    | Default        |
| :--------------------------------- | :------------------------------------------------------------- | :------------- |
| `--refine-reasons={yes,no}` :material-format-list-numbered: | Refine reasons during propagation.    | `yes`          |
| `--refine-introduce={yes,no}` :material-format-list-numbered: | Introduce order literals for better reasons. | `yes` |
| `--propagate-chain={yes,no}` :material-format-list-numbered: | Use the closest order literal as reason. | `yes`      |
| `--detect-cycles=<n>`              | Check for cycles after tightening a bound `n` times (`0` disables). | `8`       |

## Domains and Checks

| Option                             | Description                                                    | Default        |
| :--------------------------------- | :------------------------------------------------------------- | :------------- |
| `--min-int=<i>`, `--max-int=<i>`   | Set the range of variables without a domain.                   | `-1073741823`, `1073741823` |
| `--[no-]check-solution`            | Verify solutions before reporting them.                        | enabled        |
| `--[no-]check-state`               | Check invariants of the solver, which is meant for debugging.  | disabled       |

## Different Defaults

The `clingcon` command changes two defaults of *clingo* that are not a good fit
for constraints. Both can be overwritten on the command line:

- `--enum-mode=user` is selected when optimizing.
- `--remove-watches=lazy` is selected for programs with constraints.

Do not use `--enum-mode=record`, which can miss solutions and optima. There is a
warning if it is selected.

## Output

Solutions are extended with atoms `__csp(Var,Value)` and `__csp_cost(Cost)`,
which are printed using the output templates `--out-assign=__csp/2` and
`--out-cost=__csp_cost/1:%0`. These options can be changed to customize the
output:

```clingo title="output.lp"
&dom { 3..9 } = x.
```

```console
$ clingcon output.lp --out-assign='Values:,__csp/2:%0 = %1'
Answer: 1

Values:
x = 3
SATISFIABLE
```

With `--outf=json`, solutions are printed in JSON format and contain the atoms
directly.

[s]: ../language/optimization.md#schemes
[h]: ../language/heuristics.md
