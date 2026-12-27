---
icon: material/server
---

# Capacity

[:material-play-circle: Run in the demo](../demo.md?example=capacity)

Buy enough machines to serve a number of users. The price is most important. Among
the cheapest solutions, one with as few machines as possible should be selected.

```console
$ clingcon examples/priorities/encoding.lp --quiet=1
Answer: 3
machine(large,50,11) machine(medium,30,6) machine(small,10,2)
Assignment:
buy(large)=0 buy(medium)=2 buy(small)=1
Optimization: 14@2 3@1
OPTIMUM FOUND
```

The first cost is the price and the second one the number of machines. If only the
price is minimized, a solution with more machines at the same price could be
selected.

## `encoding.lp`

```clingo
--8<-- "examples/priorities/encoding.lp"
```
