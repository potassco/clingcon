---
icon: material/compass
---

# Heuristics

Directive `&heuristic` suggests which variables to decide on and which values to
try first. It only affects the search and never the solutions. Directives are
followed with option `--order-heuristic=directives`:

```clingo title="heuristic.lp"
&dom { 0..5 } = x.
&heuristic { x } = max.
```

```console
$ clingcon heuristic.lp --order-heuristic=directives
Answer: 1
Assignment:
x=5
SATISFIABLE
```

## Values

The following directive leaves the selection of variables to the solver but
tries small values first, which is a good way to start:

```clingo
task(a). task(b).
&dom { 0..9 } = start(T) :- task(T).
&heuristic { start(T) : task(T) } = min.
```

The following guards are available:

| Guard              | Values to try first                                   |
| :----------------- | :---------------------------------------------------- |
| `= min`, `= max`   | the smallest or largest value                         |
| `<= mid`, `>= mid` | the lower or upper half of the domain                 |
| `= n`              | the values closest to integer `n`                     |
| none               | just select the variable and split its domain in half |

## Variables

Variables can be followed by keys to determine the order in which to decide on
them:

```clingo
dur(a,3). dur(b,2).
&dom { 0..9 } = start(T) :- dur(T,_).
&heuristic { start(T), min, -D : dur(T,D) } = min.
```

This directive first selects the task that can start earliest and prefers longer
ones in case of a tie. Keys are compared from left to right preferring small
values:

| Key          | Meaning                                      |
| :----------- | :------------------------------------------- |
| an integer   | a fixed value                                |
| `size`       | the number of remaining values               |
| `min`, `max` | the smallest and largest remaining value     |

A minus reverses the order. Remaining ties are broken by comparing the names of
variables. Decisions on variables with keys are made before all other ones.

!!! warning
    Fixing the order can lead to good solutions quickly but can also slow down
    the search considerably because the solver can no longer focus on the
    variables involved in conflicts. Start with directives without keys.

## Levels and Conditions

A level can be assigned to variables, as in `start(T)@2, min`. Higher levels are
considered first and the default level is zero. All variables with keys on the
same level must have the same kinds of keys. Among directives without keys for
the same variable, the one with the highest level is used.

Directives can have conditions and rule bodies. They are followed as long as both
are true. For example, the search can start from a known solution:

```clingo
known(a,3). known(b,0).
&dom { 0..9 } = start(T) :- known(T,_).
&heuristic { start(T)@1, 0 } = S :- known(T,S).
```

## Remarks

- The guards are only followed exactly for variables with keys. For other ones,
  values can only be selected as far as the solver already distinguishes them.
- Directives for variables that do not occur in constraints are ignored without
  a warning.
- *clingo*'s `#heuristic` directives for atoms are independent of `&heuristic`
  and can be enabled with `--heuristic=Domain`.
