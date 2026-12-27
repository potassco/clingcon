% Print how watches are removed before and after solving for each thread.
#script (python)

def main(lib, ctl):
    get = lambda: ",".join(ctl.config.solver[i].remove_watches.value for i in range(len(ctl.config.solver)))
    modes = [get()]
    ctl.ground()
    ctl.solve()
    modes.append(get())
    print("modes:", *modes)

#end.

#const csp = 1.
&dom { 0..1 } = x :- csp = 1.
