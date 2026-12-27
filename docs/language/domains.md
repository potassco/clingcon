---
icon: material/numeric
---

# Domains and Output

## Domains

Directive `&dom` restricts a variable to a set of values:

```clingo
&dom { 1..9 } = x.
```

The set can consist of several intervals and single values:

```clingo title="gaps.lp"
&dom { 2..3; 5; 7..8 } = x.
```

```console
$ clingcon gaps.lp 0
Answer: 1
Assignment:
x=2
Answer: 2
Assignment:
x=3
Answer: 3
Assignment:
x=5
Answer: 4
Assignment:
x=7
Answer: 5
Assignment:
x=8
SATISFIABLE
```

Domains can also depend on the body of a rule. In this case, the restriction
only applies if the body holds:

```clingo
{ holiday }.
&dom { 0..23 } = hour.
&dom { 10..16 } = hour :- holiday.
```

If there is more than one `&dom` directive for a variable, all applying ones
have to be satisfied.

!!! tip "Give variables tight domains"
    Domains are not required, but it is a good idea to provide bounds if they
    are known. They allow for detecting conflicts earlier and more constraints
    can be [translated](../solving/index.md#translation). Furthermore, asking
    for all solutions of a program with an unrestricted variable results in
    around two billion solutions.

Domains with large gaps are not a problem. In the following example, no
effort is spent on the values between `0` and `100000`:

```clingo
&dom { 0; 100000 } = x.
```

## Showing Variables

By default, all variables are printed. Once there is a `&show` directive, only
selected variables are printed:

```clingo title="show.lp"
machine(1..2).
&dom { 5..9 } = load(M) :- machine(M).
&sum { load(1); load(2) } = total.
&minimize { total }.

#show.
&show { total }.
```

```console
$ clingcon show.lp
Answer: 1
Assignment:
total=10
Optimization: 10
OPTIMUM FOUND
```

Similar to *clingo*'s `#show` statement, there are several forms:

| Directive                       | Effect                                        |
| :------------------------------ | :-------------------------------------------- |
| `&show { total }.`              | show variable `total`                         |
| `&show { load/1 }.`             | show all variables of form `load(X)`          |
| `&show { load(M) : fast(M) }.`  | show variables selected by a condition        |
| `&show { }.`                    | do not show any variables                     |

Conditions have to be facts. The directive only affects the output. Solutions
that differ in hidden variables only are still enumerated separately. To print
each stable model just once with one possible assignment, use option `--project`:

```clingo title="project.lp"
{ a }.
&dom { 0..3 } = x.
```

```console
$ clingcon project.lp --project 0
Answer: 1
Assignment:
x=0
Answer: 2
a
Assignment:
x=0
SATISFIABLE
```
