#script (python)
from clingo.symbol import Number


def main(lib, ctl):
    ctl.ground()
    for n in range(3):
        optimum = []

        def on_model(model):
            for sym in model.symbols(theory=True):
                if sym.match("__csp_cost", 1):
                    optimum.append(sym.arguments[0].string)

        ctl.ground([("step", [Number(lib, n)])])
        ctl.solve(on_model=on_model)
        print("optimum", optimum[-1], flush=True)
#end.

{ a }.
&sum { x } <= 12 :- a.
&sum { x } <= 8 :- not a.
&maximize { x }.

#program step(t).
&sum { x } <= 10-3*t.
