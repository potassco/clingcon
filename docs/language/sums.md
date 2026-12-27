---
icon: material/sigma
---

# Sums

Linear constraints are the most important constraints. They have the form

```text
&sum { e1; ...; en } rel rhs
```

where `rel` is one of `<=`, `>=`, `<`, `>`, `=`, or `!=`. Each element `ei` is
a linear term, optionally followed by a condition, and the right-hand side
`rhs` is a linear term, too. For example,

```clingo
&sum { 3*x; -2*y; 4 } <= z + 10.
```

stands for `3*x - 2*y + 4 <= z + 10`. Terms can also be combined with `+` and
`-`, so the constraint can equally be written as follows:

```clingo
&sum { 3*x - 2*y + 4 } <= z + 10.
```

Coefficients have to be integers. To express fractions, multiply the whole
constraint. For example, use `&sum { 3*x; 2*y } <= 6` for *x/2 + y/3 ≤ 1*.

## Elements and Conditions

Conditions select which elements contribute to a sum. If all atoms in a
condition are facts, they are evaluated during grounding:

```clingo
cost(a,3). cost(b,5).
&sum { C*amount(I) : cost(I,C) } <= 30.
```

Conditions can also depend on the stable model. An element contributes nothing
if its condition is false:

```clingo title="select.lp"
{ select(1..3) }.
&sum { 2**X : select(X) } = total.
&sum { total } >= 11.
```

```console
$ clingcon select.lp 0
Answer: 1
select(2) select(3)
Assignment:
total=12
Answer: 2
select(1) select(2) select(3)
Assignment:
total=14
SATISFIABLE
```

This way, information can be passed from the stable model to variables. Here,
variable `total` captures the sum of the values of the selected items.

!!! warning "Equal elements are counted"
    Unlike in *clingo*'s aggregates, each element of a theory atom counts, even
    if it is equal to another one. The same holds for the ground instances of
    an element. Given facts `p(1)` and `p(2)`, the following constraints are
    equivalent:

    ```clingo
    p(1..2).
    &sum { x; x } = 2.
    &sum { x : p(X) } = 2.
    &sum { 2*x } = 2.
    ```

    Hence, it is not necessary to add further terms to make elements unique.

## Difference Constraints

The `&diff` constraint

```clingo
&diff { a - b } <= 5.
```

stands for `&sum { a - b } <= 5` and exists for compatibility with
[*clingo-dl*](https://github.com/potassco/clingo-dl). Programs that only
consist of difference constraints can often be solved faster by *clingo-dl*.

## Large Values

If a value does not fit into the supported range, an error is reported instead
of returning wrong results:

```clingo title="large.lp"
&sum { x } >= 2000000000.
```

```console
$ clingcon large.lp
UNKNOWN

*** ERROR: (clingcon): value out of range
*** Info : (clingcon):   in &sum { x } >= 2000000000
```
