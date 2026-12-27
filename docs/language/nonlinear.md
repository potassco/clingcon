---
icon: material/close
---

# Nonlinear Sums

The `&nsum` constraint supports a product of two variables. This makes it
possible to express areas, or prices that depend on a variable amount:

```clingo title="area.lp"
&dom { 1..12 } = width.
&dom { 1..12 } = height.
&nsum { width*height } = 12.
&sum { width } < height.
```

```console
$ clingcon area.lp 0
Answer: 1
Assignment:
height=12 width=1
Answer: 2
Assignment:
height=6 width=2
Answer: 3
Assignment:
height=4 width=3
SATISFIABLE
```

A constraint consists of a product, at most one further variable, and
constants. Both the product and the variable can have coefficients:

```clingo
var(amount). var(price). var(total).
&dom { 0..50 } = X :- var(X).
&nsum { 2*amount*price; -3*total } <= 5.
```

The two variables of the product can be the same. The following constraint is
satisfied by `-3` and `3`:

```clingo title="square.lp"
&dom { -5..5 } = x.
&nsum { x*x } = 9.
```

```console
$ clingcon square.lp 0
Answer: 1
Assignment:
x=-3
Answer: 2
Assignment:
x=3
SATISFIABLE
```

As with `&sum`, all relations are supported and constraints can occur in heads
and bodies of rules. Unlike with `&sum`, conditions have to be facts.

## Longer Expressions

Constraints with more than one product or with products of more than two
variables are rejected. They have to be split by introducing variables. For
example, *x·y + y·z ≤ 20* can be expressed as follows:

```clingo
&dom { 1..9 } = x. &dom { 1..9 } = y. &dom { 1..9 } = z.

&nsum { x*y } = xy.
&nsum { y*z } = yz.
&sum { xy; yz } <= 20.
```

Since the values of `xy` and `yz` are determined by the other variables, this
does not change the number of solutions.

## Remarks

!!! info "Experimental"
    Nonlinear constraints have not been used much so far. They are correct but
    their propagation is simple compared to the one for linear constraints: the
    bounds of a variable are derived from the bounds of the other variables. If
    you have an application, we would like to
    [hear about it](../use/help.md).

- Give variables in products small domains. The value of a product has to
  stay in the supported range, too.
- If one of the factors only has a few values, a linear encoding can be better.
  For example, if `amount` is determined by an atom `amount(N)`, use
  `&sum { N*price } = total :- amount(N)`.
