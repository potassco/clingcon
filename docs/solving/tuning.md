---
icon: material/tune
---

# Tuning

The default options are a good choice for most problems. If a problem is hard,
the following steps are worth trying, starting with the most promising ones.

## Improve the Encoding

Changes to the encoding usually have a larger effect than options:

- **Give variables tight domains.** Compute bounds from the instance if
  possible.
- **Prefer global constraints** if many variables have to be pairwise different
  or many intervals must not overlap.
- **Prefer atoms for small choices.** If a variable only has a few values that
  are used in many rules, atoms are a better fit than integers.
- **Break symmetries.** For example, order machines that are interchangeable.
- **Keep sums short.** If the same partial sum is used multiple times, introduce
  a variable for it.

## Use Threads

If there are several cores, let threads with different configurations compete:

```console
clingcon encoding.lp instance.lp -t4
```

Options ending in `[,<i>]` can be set for individual threads. For example,
`--refine-reasons=no,2` disables refining reasons for thread `2` only.

## Try Another Configuration

*clingo*'s search configurations often make a large difference. Try, for
example, `--configuration=trendy` or `--configuration=handy`.

!!! warning
    SAT preprocessing, which is enabled by some configurations, can lead to
    wrong results in the current development version of *clingo* 6. Add
    `--sat-prepro=no` when using a configuration other than the default.

## Options

The following options are specific to *clingcon*. Which ones help depends on the
problem. Compare them on several instances and with different seeds, for
example, using `--rand-freq=0.02 --seed=1`, because the time to solve hard
problems varies a lot.

| Situation                                        | Options to try                                  |
| :----------------------------------------------- | :---------------------------------------------- |
| Sums with many variables, like in knapsack problems | `--split-sums=30`                            |
| Good solutions are found late                    | `--sign-opt=follow`, `--opt-scheme=bisect`      |
| Objectives with priorities                       | `--opt-scheme=levels`                           |
| Small values are likely part of solutions        | `--sign-value=-` or `--sign-value=+`            |
| There is a known strategy to build solutions     | [`&heuristic`](../language/heuristics.md) directives |
| `&distinct` constraints with scarce values, like in the [Golomb ruler](../examples/golomb-ruler.md) | `--propagate-hall` |
| Domains are small                                | larger limits for `--translate-clauses` or `--translate-distinct` |
| Preprocessing takes too long                     | smaller limits for the same options             |

## Measure

Use `--stats` to see where time is spent, and `--time-limit=<n>` to compare the
quality of solutions after a fixed amount of time. To find out whether the
grounder is the bottleneck, compare the total time to the time for `Solving`. In
this case, options for the search do not help and the encoding has to be
changed.
