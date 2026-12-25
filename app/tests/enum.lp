% Check that enumeration is just left to clingcon if this is safe.

&dom { 0..5 } = x.
&sum { x } >= 2.

#program optimize.
&minimize { x }.

#script (python)

def main(lib, ctl):
    cfg = ctl.config.solve
    modes = []

    def solve():
        ctl.solve()
        modes.append(str(cfg.enum_mode).strip('"'))

    ctl.ground([("base", [])])
    solve()
    ctl.ground([("optimize", [])])
    solve()
    # Note: Solutions could be found repeatedly in this mode.
    cfg.opt_mode = "optN"
    solve()
    cfg.opt_mode = "opt"
    solve()
    cfg.enum_mode = "bt"
    solve()
    print("modes:", *modes)

#end.
