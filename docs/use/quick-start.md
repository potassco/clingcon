---
icon: material/rocket-launch
---

# Quick Start

A *clingcon* program is an answer set program with additional constraints
over integer variables. A solution consists of a stable model and an
assignment of integers to the variables that satisfies all constraints that
apply. To follow along without installing anything, use the [demo](../demo.md).

## A First Example

Three tasks with given durations have to be processed on a single machine:

```clingo
task(a,3). task(b,2). task(c,4).
```

The start time of each task is an integer variable. Directive `&dom`
determines the possible values:

```clingo
&dom { 0..20 } = start(T) :- task(T,_).
```

For each pair of tasks, one has to be processed before the other. This is a
decision, which is expressed by a rule with a disjunction in the head:

```clingo
before(S,T); before(T,S) :- task(S,_), task(T,_), S < T.
```

Depending on the decision, a constraint has to hold. Constraints are written as
theory atoms starting with `&sum`. The elements are separated by semicolons and
summed up. A task has to end before the next one starts:

```clingo
&sum { start(S); D } <= start(T) :- before(S,T), task(S,D).
```

Assume that task `c` has to start before time `2`, and that the product of
task `a` is needed at time `7`:

```clingo
&sum { start(c) } < 2.
&sum { start(a); 3 } <= 7.
```

All of these rules together form a program, here stored in file `tasks.lp`:

```clingo title="tasks.lp"
task(a,3). task(b,2). task(c,4).
&dom { 0..20 } = start(T) :- task(T,_).

before(S,T); before(T,S) :- task(S,_), task(T,_), S < T.
&sum { start(S); D } <= start(T) :- before(S,T), task(S,D).

&sum { start(c) } < 2.
&sum { start(a); 3 } <= 7.

#show before/2.
```

```console
$ clingcon tasks.lp
Answer: 1
before(a,b) before(c,a) before(c,b)
Assignment:
start(a)=4 start(b)=7 start(c)=0
SATISFIABLE
```

The stable model is printed first, followed by the assignment.

## Optimization

By default, only one of many solutions is printed. To find one where all tasks
are completed as early as possible, introduce a variable `end` that is at least
as large as the end of each task and minimize it:

```clingo title="opt.lp"
task(a,3). task(b,2). task(c,4).
&dom { 0..20 } = start(T) :- task(T,_).

before(S,T); before(T,S) :- task(S,_), task(T,_), S < T.
&sum { start(S); D } <= start(T) :- before(S,T), task(S,D).

&sum { start(T); D } <= end :- task(T,D).
&minimize { end }.

#show before/2.
&show { end }.
```

```console
$ clingcon opt.lp --quiet=1
Answer: 1
before(a,c) before(b,a) before(b,c)
Assignment:
end=9
Cost: 9
SATISFIABLE
```

Option `--quiet=1` only prints the last and thus best solution. Directive
`&show` selects the variables to print. The solution is optimal because the search
has been completed; see [optimization](../language/optimization.md#translation)
for when `OPTIMUM FOUND` is printed instead.

## Global Constraints

Placing tasks one after the other on a machine is so common that there is a
constraint for it. The rules for `before/2` can be replaced by

```clingo
task(a,3). task(b,2). task(c,4).
&disjoint { start(T)@D : task(T,D) }.
```

which states that the intervals given by start times and durations must not
overlap. The [global constraints](../language/global.md) page describes when
this is a good idea.

## Next Steps

- The [language](../language/index.md) section describes all constraints and
  directives.
- The [examples](../examples/index.md) show how to model typical problems.
- The [tuning](../solving/tuning.md) page has hints for hard problems.
- The [Python API](../solving/api.md) page shows how to use the solver from
  Python.
