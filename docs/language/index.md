---
icon: material/code-braces
---

# Language

*clingcon* accepts all *clingo* programs and adds theory atoms for constraints
over integer variables:

| Theory atom                              | Purpose                                   | Place        |
| :--------------------------------------- | :---------------------------------------- | :----------- |
| [`&dom`](domains.md)                     | Restrict the domain of a variable         | head         |
| [`&show`](domains.md#showing-variables)  | Select variables to print                 | fact         |
| [`&sum`](sums.md)                        | Linear constraints                        | head or body |
| [`&diff`](sums.md#difference-constraints) | Difference constraints                   | head or body |
| [`&nsum`](nonlinear.md)                  | Constraints with a product of variables   | head or body |
| [`&distinct`](global.md#distinct)        | Pairwise different values                 | head         |
| [`&disjoint`](global.md#disjoint)        | Intervals that do not overlap             | head         |
| [`&minimize`, `&maximize`](optimization.md) | Objectives                             | fact         |
| [`&heuristic`](heuristics.md)            | Suggest what to decide on                 | head         |

## Variables

Variables are ground terms like `x`, `end`, `start(task(1))`, or `(1,2)`. There
is no need to declare them. They live in a namespace of their own, so a
variable `x` and an atom `x` are unrelated.

All variables are integers. By default, their values lie between `-1073741823`
and `1073741823`. Options `--min-int` and `--max-int` change this range.

## Constraints in Heads and Bodies

A constraint in the head of a rule has to hold whenever the body holds. If the
body does not hold, nothing is required, in particular, not the negation of the
constraint:

```clingo
{ fast }.
&dom { 1..10 } = speed.
&sum { speed } >= 8 :- fast.
```

Here, variable `speed` takes any value from `1` to `10` if `fast` is false.

A constraint in the body of a rule is true if and only if it is satisfied by
the assignment:

```clingo title="body.lp"
&dom { 0..2 } = x.
a :- &sum { x } != 1.
```

```console
$ clingcon body.lp 0
Answer: 1
Assignment:
x=1
Answer: 2
a
Assignment:
x=0
Answer: 3
a
Assignment:
x=2
SATISFIABLE
```

Integrity constraints can be used to exclude assignments, too. The following
two lines are equivalent:

```clingo
:- &sum { x } < 8.
&sum { x } >= 8.
```

!!! note "Atoms in heads and bodies"
    Constraints in heads and bodies are independent of each other. The program

    ```clingo
    &dom { 4..5 } = x.
    &sum { x } >= 5 :- &sum { x } >= 5.
    ```

    has two solutions, one with `x=4` and one with `x=5`. The rule does not
    enforce anything because its body already implies its head.

## Terms

Constants in constraints are integers. They can be computed with the operators
`+`, `-`, `*`, `/`, `\`, and `**`, which are evaluated like in *clingo*:

```clingo
&dom { 0..9 } = x.
&sum { (7/2)*x } = 2**3+1.
```

stands for `3*x = 9`. Products of variables are only supported by
[`&nsum`](nonlinear.md).
