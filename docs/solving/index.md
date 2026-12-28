---
icon: material/cog
---

# How It Works

*clingcon* integrates constraint propagation into the conflict-driven search of
*clingo*. This page gives an overview, which helps to understand the
[tuning](tuning.md) options and the statistics.

## Order Literals

The solver does not introduce an atom for each value of a variable. Instead, it
uses *order literals* of form `x <= 5`. The bounds of a variable follow from the
order literals that are true or false. For example, if `x <= 5` is true and
`x <= 2` is false, then `x` lies between `3` and `5`.

Order literals are only introduced when they are needed, either to give a reason
for a conclusion or to decide on a value. That is why variables can have large
domains. This technique is known as *lazy clause generation* or *lazy variable
generation*.

## Propagation

Whenever the bounds of variables change, the affected constraints are
propagated. For example, given `x + y <= 10` and `x >= 7`, the solver derives
`y <= 3`. It adds the conclusion in form of a clause, which is available for
conflict analysis. This way, the solver learns from conflicts involving
constraints in the same way as from conflicts involving rules.

Short sums are propagated first because they are cheap and result in short
clauses.

Once all atoms are assigned, variables without a value are split until each
variable has exactly one value. Finally, the solution is verified before it is
reported.

## Translation

Before the search starts, small constraints are translated into clauses or
weight constraints. This is often faster because no propagation by the theory
is needed. The limits are set by options `--translate-clauses`, `--translate-pb`,
`--translate-distinct`, and `--translate-opt`. Constraints over variables with
large domains are never translated completely.

In addition, constraints are simplified. For example, sums are divided by the
greatest common divisor of their coefficients, and equalities are used to remove
impossible values from domains.

## Statistics

With option `--stats`, a section `Clingcon` is added to the statistics:

| Entry                          | Meaning                                                |
| :----------------------------- | :----------------------------------------------------- |
| `Costs`                        | costs of the best solution, one value per priority     |
| `Targets`                      | targets reached, refuted, and given up per priority with `--opt-scheme=bisect` |
| `Init time`                    | time to simplify and translate constraints             |
| `Problem`                      | number of constraints, variables, clauses, and order literals |
| `Unbounded`                    | number of variables without bounds after simplification |
| `Translate`                    | effect of the translation                              |
| `Time in seconds` (per thread) | time spent on propagation, checks, and backtracking    |
| `Refined reason`               | number of clauses shortened by refining reasons        |
| `Introduced reason`            | number of reasons for which order literals were introduced |
| `Literals introduced`          | number of order literals introduced during the search  |
| `Cycles`                       | number of cycles detected by `--detect-cycles`         |

If `Unbounded` is not zero, there are variables that can still take any value
before the search starts. This can be intended but might also hint at a missing
domain or a misspelled variable.

If `Literals introduced` is very large, domains might be too large or too
loose.

## Literature

The ideas behind the system are described in the following article:

- M. Banbara, B. Kaufmann, M. Ostrowski, and T. Schaub. *Clingcon: The next
  generation*. Theory and Practice of Logic Programming, 17(4), 2017.
