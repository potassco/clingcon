---
icon: material/factory
---

# Flow Shop

[:material-play-circle: Run in the demo](../demo.md?example=flow-shop)

Each task has to be processed on all machines in the given order, and a machine
can only process one task at a time. The folder contains several encodings.

## Fixed Order of Tasks

In a permutation flow shop, all machines process the tasks in the same order. The
encodings `fsD.lp` and `fsE.lp` select a permutation with rules and use
constraints for the start times. They only differ in the constraints: `fsD.lp`
uses `&diff` and `fsE.lp` uses `&sum`. Both need a constant `bound`, which limits
the time to process all tasks:

```console
$ clingcon examples/flowshop/fsE.lp examples/flowshop/fsI.lp -c bound=16
Answer: 1
permutation(a,c) permutation(b,a)
Assignment:
(a,1)=1 (a,2)=7 (b,1)=0 (b,2)=1 (c,1)=4 (c,2)=11
SATISFIABLE
```

There is no solution with a smaller bound:

```console
$ clingcon examples/flowshop/fsE.lp examples/flowshop/fsI.lp -c bound=15
UNSATISFIABLE
```

Instead of trying different bounds, `fsO.lp` declares `bound` to be a variable
and minimizes it:

```console
$ clingcon examples/flowshop/fsO.lp examples/flowshop/fsI.lp --quiet=1
Answer: 1
permutation(a,c) permutation(b,a)
Assignment:
bound=16 (a,1)=1 (a,2)=7 (b,1)=0 (b,2)=1 (c,1)=4 (c,2)=11
Cost: 16
SATISFIABLE
```

## Using `&disjoint`

Encoding `fsG.lp` does not need any rules to select an order. The
[`&disjoint`](../language/global.md#disjoint) constraint ensures that tasks do not
overlap on a machine. Here, the order of tasks can differ from machine to machine:

```console
$ clingcon examples/flowshop/fsG.lp examples/flowshop/fsI.lp -c bound=16
Answer: 1
Assignment:
(a,1)=1 (a,2)=7 (b,1)=0 (b,2)=1 (c,1)=4 (c,2)=11
SATISFIABLE
```

## `fsI.lp`

```clingo
--8<-- "examples/flowshop/fsI.lp"
```

## `fsO.lp`

```clingo
--8<-- "examples/flowshop/fsO.lp"
```

## `fsG.lp`

```clingo
--8<-- "examples/flowshop/fsG.lp"
```
