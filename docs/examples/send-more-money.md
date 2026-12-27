---
icon: material/cash
---

# Send More Money

[:material-play-circle: Run in the demo](../demo.md?example=send-more-money)

This is a classic puzzle: assign different digits to the letters such that the
following sum is correct. The leading digit of a number must not be zero.

```text
  S E N D
+ M O R E
---------
M O N E Y
```

There is a single solution:

```console
$ clingcon examples/send-more-money/encoding.lp 0
Answer: 1
letter(d) letter(e) letter(m) letter(n) letter(o) letter(r) letter(s) letter(y)
Assignment:
d=7 e=5 m=1 n=6 o=0 r=8 s=9 y=2
SATISFIABLE
```

## The Encoding

Each letter is a variable whose domain are the digits. Note that the name of
the variable is a term computed by the grounder:

```clingo
letter(s;e;n;d;m;o;r;y).
&dom { 0..9 } = X :- letter(X).
```

The addition is a single linear constraint with variables on both sides. The
leading digit `m` must not be zero, and all letters need different digits. Digit
`s` cannot be zero in a solution either, because otherwise the sum would be too
small to have five digits.

## `encoding.lp`

```clingo
--8<-- "examples/send-more-money/encoding.lp"
```
