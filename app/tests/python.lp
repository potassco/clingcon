#script (python)
from clingo.symbol import Number


def square(lib, x):
    return Number(lib, x.number * x.number)
#end.

&sum { x } = N :- N = @square(3).
