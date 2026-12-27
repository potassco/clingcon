---
icon: material/chess-queen
---

# N-Queens

[:material-play-circle: Run in the demo](../demo.md?example=n-queens)

Place `n` queens on a board with `n` rows and columns such that they do not
attack each other.

```console
$ clingcon examples/n-queens/encoding.lp -c n=8
Answer: 1
p(1) p(2) p(3) p(4) p(5) p(6) p(7) p(8)
Assignment:
q(1)=2 q(2)=7 q(3)=5 q(4)=8 q(5)=1 q(6)=4 q(7)=6 q(8)=3
SATISFIABLE
```

The number of solutions for a board of size 8 is well known:

```console
$ clingcon examples/n-queens/encoding.lp -c n=8 0 --quiet=2
SATISFIABLE

Models       : 92
```

## The Encoding

There has to be exactly one queen per column. Hence, there is one variable `q(N)`
for each column `N` whose value is the row of its queen. It remains to ensure
that queens are in different rows and on different diagonals. Two queens are on
the same diagonal if the sums or the differences of their row and column are
equal. This can be expressed with three `&distinct` constraints.

## `encoding.lp`

```clingo
--8<-- "examples/n-queens/encoding.lp"
```
