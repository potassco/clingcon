---
icon: material/bag-personal
---

# Knapsack

[:material-play-circle: Run in the demo](../demo.md?example=knapsack)

Select items such that their total value is as large as possible and their total
weight does not exceed the capacity.

```console
$ clingcon examples/knapsack/knapsack.lp --quiet=1
Answer: 6
select(1) select(2) select(5)
Assignment:
total=13
Optimization: -13
OPTIMUM FOUND
```

## The Encoding

The choice rule decides which items to select. The sums use conditions that are
not facts, so weights and values only count for selected items. The value of the
selected items is stored in variable `total`, which is then maximized by
minimizing its negation.

This small problem could also be solved with *clingo*'s aggregates. With sums
over variables, the encoding can easily be extended. For example, to select
multiple copies of an item, replace the weight `W` by `W*copies(I)` with a
variable for the number of copies.

For large instances, option `--split-sums=30` can improve performance.

## `knapsack.lp`

```clingo
--8<-- "examples/knapsack/knapsack.lp"
```
