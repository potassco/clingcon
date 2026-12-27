---
icon: material/ruler
---

# Golomb Ruler

[:material-play-circle: Run in the demo](../demo.md?example=golomb-ruler)

A Golomb ruler has marks at integer positions such that the distances between any
two marks are different. The encoding searches for a ruler with `o` marks and at
most `l` positions:

```console
$ clingcon examples/golomb-ruler/golomb.lp
Answer: 1
Assignment:
p(1)=1 p(2)=3 p(3)=13 p(4)=20 p(5)=26 p(6)=31 p(7)=34 p(8)=35
SATISFIABLE
```

There is no such ruler with fewer positions:

```console
$ clingcon examples/golomb-ruler/golomb.lp -c l=34
UNSATISFIABLE
```

## The Encoding

The positions of the marks are strictly increasing, which breaks symmetries. The
interesting part is the `&distinct` constraint, whose elements are the differences
between all pairs of marks. There is no need to introduce variables for the
distances.

Values for distances are scarce if a ruler is short. Option `--propagate-hall`
helps to notice this earlier. Showing that there is no ruler with 9 marks and 44
positions takes about half as many conflicts or less:

```console
$ clingcon examples/golomb-ruler/golomb.lp -c o=9 -c l=44 --propagate-hall
UNSATISFIABLE
```

## `golomb.lp`

```clingo
--8<-- "examples/golomb-ruler/golomb.lp"
```
