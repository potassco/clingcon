---
icon: material/set-none
---

# Global Constraints

Global constraints relate many variables at once. They are shorter than the
corresponding sums and avoid grounding a constraint for each pair of variables.
Both of them can only occur in rule heads and their
conditions have to be facts.

## Distinct

The `&distinct` constraint ensures that all its elements have different values:

```clingo title="distinct.lp"
&dom { 1..3 } = x(I) :- I = 1..3.
&distinct { x(I) : I = 1..3 }.
&sum { x(1) } > x(2).
```

```console
$ clingcon distinct.lp 0
Answer: 1
Assignment:
x(1)=2 x(2)=1 x(3)=3
Answer: 2
Assignment:
x(1)=3 x(2)=2 x(3)=1
Answer: 3
Assignment:
x(1)=3 x(2)=1 x(3)=2
SATISFIABLE
```

Elements can be linear terms. This is used in the
[n-queens example](../examples/n-queens.md) to ensure that there is at most one
queen on each diagonal:

```clingo
p(1..8).
&dom { 1..8 } = q(N) :- p(N).
&distinct { q(N)-N : p(N) }.
&distinct { q(N)+N : p(N) }.
```

Like with sums, equal elements count. The constraint `&distinct { x; x }` is
unsatisfiable.

### When to Use It

The constraint `&distinct { x; y; z }` has the same solutions as

```clingo
&sum { x } != y.
&sum { x } != z.
&sum { y } != z.
```

With `n` elements, there are `n*(n-1)/2` disequalities. Hence, prefer
`&distinct` if there are many elements: there is just one constraint to ground
and to propagate.

The constraint takes effect once elements have a fixed value, which is then
removed from the bounds of the other elements. It does not detect right away
that there are fewer values than elements.

If values are scarce, try option `--propagate-hall`. Elements are then considered
together. For example, if `x` and `y` both have domain `1..2`, no other element can
take values `1` and `2`. This is more expensive but can save a lot of search. The
option affects all `&distinct` constraints. To select individual ones, use the
`&disjoint` constraint below with intervals of length one, which has the same
solutions:

```clingo
&dom { 1..9 } = x(I) :- I = 1..9.
&disjoint { x(I)@1 : I = 1..9 }.
```

Without the option, the constraint is translated if there are few variables with
small domains. Option `--translate-distinct` controls when this happens.

## Disjoint

The `&disjoint` constraint ensures that intervals do not overlap. An element
`x@d` stands for the interval starting at variable `x` with length `d`:

```clingo title="disjoint.lp"
task(a,2). task(b,3).
&dom { 0..3 } = T :- task(T,_).
&disjoint { T@D : task(T,D) }.
#show.
```

```console
$ clingcon disjoint.lp 0
Answer: 1
Assignment:
a=3 b=0
Answer: 2
Assignment:
a=0 b=2
Answer: 3
Assignment:
a=1 b=3
Answer: 4
Assignment:
a=0 b=3
SATISFIABLE
```

An interval may start right where another one ends. Lengths have to be integers
that are known after grounding; variables are not supported. Intervals whose
length is not positive are ignored.

The start of an interval can also have form `x+c` or `c` for an integer `c`. The
latter stands for an interval that cannot be moved, for example, a break during
which a machine is not available:

```clingo title="break.lp"
task(a,2). task(b,3).
&dom { 0..5 } = T :- task(T,_).
&disjoint { T@D : task(T,D); 3@2 }.
#show.
```

```console
$ clingcon break.lp 0
Answer: 1
Assignment:
a=0 b=5
Answer: 2
Assignment:
a=1 b=5
Answer: 3
Assignment:
a=5 b=0
SATISFIABLE
```

### When to Use It

A typical application is scheduling: tasks on the same machine must not overlap.
The usual alternative is to decide on the order of tasks:

```clingo
task(a,2). task(b,3).
before(S,T); before(T,S) :- task(S,_), task(T,_), S < T.
&sum { S; D } <= T :- before(S,T), task(S,D).
```

- With `&disjoint`, nothing has to be grounded for pairs of tasks. This is an
  advantage if there are many tasks per machine. Moreover, tasks are considered
  together, so it is noticed right away if there is not enough time for all of
  them.
- With atoms for the order, the solver can learn from decisions on the order
  and the order can be used in other rules, for example, to add setup times.

It is worth trying both on small instances. The
[flow shop example](../examples/flow-shop.md) contains encodings of both kinds.
