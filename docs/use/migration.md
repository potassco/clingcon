---
icon: material/swap-horizontal
---

# Migration

This page summarizes what to look out for when switching to this version. The
[changes](../community/changes.md) list all improvements and fixes.

## From clingcon 5.2 and Earlier

**Equal elements are counted.** Each element of a theory atom and each of its
ground instances contributes to a sum. Up to version 5.2, equal elements were
only considered once, as in *clingo*'s aggregates. For example, given facts
`p(1)` and `p(2)`, the sum in

```clingo
p(1..2).
&sum { x : p(X) } = 2.
```

is now `x + x`, and it was just `x` before. It is no longer necessary to make
elements unique. See [sums](../language/sums.md#elements-and-conditions) for
details.

**Python scripts work out of the box.** Option `--enable-python` has been
removed. Scripts can also define a `main` function.

**Small objectives are translated.** Their costs are printed as `Optimization`
instead of `Cost`, and `OPTIMUM FOUND` is reported in the end. See
[optimization](../language/optimization.md#translation).

**Precedence of `**` and unary minus.** The term `- 2**2` is now evaluated to
`-4` as in *clingo*.

**Statistics.** Costs are reported as an array `Costs` with one value per
priority instead of a single value `Cost`.

**Python code** has to be adapted to the interface of *clingo* 6. See the
[Python API](../solving/api.md) page.

## From clingcon 3

*clingcon* 5 is a new implementation, which shares ideas but no code with
version 3.

- The theory is built in. Do not include `csp.lp` anymore.
- The options have changed completely. Section `CSP Options` of
  `clingcon --help=3` lists the available ones. For most problems, no options
  are needed.
- The remarks about equal elements above apply, too. Check sums whose elements
  can coincide.
