# Changes

## clingcon 5.3.0

- update to clingo 6
- count each element of a theory atom and each of its ground instances (multiset semantics)
- add support for Python scripts to the `clingcon` application (replaces option `--enable-python`)
- add support for incremental solving and `main` functions in scripts
- add support for conditions in elements of `&sum` constraints (#122)
- fix constants in objectives and distinct constraints when solving multiple times
- fix distinct constraints with elements that have equal fixed values
- evaluate `/`, `\`, and `**` in constant terms like clingo
- fix `&dom` directives with empty domains, which were ignored
- name the affected atom or objective in error messages
- reject signatures with signs in `&show` directives, as in `&show { -x/0 }`
- reject `#inf` and `#sup` where variables are expected
- fix strings with escape sequences in names of variables
- fix `&show` directives changing solutions by adding variables, as in `&show { x }` if `x` does not occur elsewhere
- fix precedence of `**` and unary minus: `- 2**2` is `-4` like in clingo
- improve propagation of `&sum`, `&nsum`, `&distinct`, and `&disjoint` constraints
- add support for priorities in objectives, as in `&minimize { x@2; y@1 }`
- add option `--opt-scheme` to optimize the priorities of an objective one after the other and to bisect costs
- add option `--opt-limit` to configure when to give up on targets when bisecting costs
- report how many targets are reached, refuted, and given up for each priority when bisecting costs in the statistics (`Targets`)
- add `&heuristic` directives to select variables and values to decide on (option `--order-heuristic=directives`)
- divide sum constraints by the greatest common divisor of their coefficients and round the bound
- support domains with gaps without introducing literals or clauses for the values in between, as in `&dom { 0; 457 } = x`
- restrict domains using equalities, as in `&sum { x } = 457*b` (`--propagate-domains`)
- add option `--split-sums` to split long sum constraints using variables for partial sums, which can speed up knapsack-like problems (off by default)
- avoid enumerating domains of variables for equalities in bodies (#95)
- propagate short sum constraints first and let further constraints use tightened bounds right away
- add support for compiling to WebAssembly to run clingcon in the browser (`CLINGCON_BUILD_WEB`)
- drop unnecessary literals from reasons of sum constraints, which can speed up knapsack-like problems (`--refine-reasons`)
- report the number of variables without bounds in the statistics (`Unbounded`)
- detect cycles of sum constraints that tighten each other's bounds in small steps (`--detect-cycles`, reported as `Cycles` in the statistics)
- prefer values with small costs for variables in objectives and optionally also follow constraints (`--sign-opt`)
- select `--enum-mode=user` in the `clingcon` application when optimizing, which often speeds up the search for objectives that are not translated
- select `--remove-watches=lazy` in the `clingcon` application by default, which can speed up problems with a lot of learned clauses
- also shift `&nsum` constraints into heads of integrity constraints (`--shift-constraints`)
- fix assignments obtained via the API, which could miss variables added in later solving steps
- check bounds set via the configuration and accept the same values for all flags
- warn if `order_heuristic` or `opt_scheme` are selected after solving first via the configuration
- raise an error if a theory object is registered with more than one control object
- report costs in the statistics as array `Costs` with one value per priority (replaces `Cost`); calls without solutions keep the previous values
- translate small objectives by default (`--translate-opt=10000`); their costs are printed as `Optimization` instead of `Cost`
- warn about mixing `#minimize` with `&minimize` constraints that are not translated
- warn if `--opt-mode` is ignored because an objective is not translated
- warn about `--enum-mode=record`, which can miss solutions and optima
- reject negative numbers for options that require non-negative ones
- translate sum constraints that need just a few clauses to clauses instead of weight constraints (second value of `--translate-pb`)
- add option `--propagate-hall` for stronger propagation of `&distinct` constraints (off by default)
- add support for offsets and fixed starts in `&disjoint` constraints, as in `&disjoint { x+1@2; 5@3 }` (#39)
- improve translation of `&disjoint` constraints with two elements
- fix `&distinct` constraints with two elements whose constants differ a lot
- fix number of constraints in statistics when solving multiple times with an objective
- fix quadratic setup time for programs with many constraints that are facts
- fix objectives and translated constraints with large values or coefficients
- fix objectives being translated despite `--translate-opt=0` if their variables are fixed
- fix nonlinear constraints (`&nsum`) that are not facts or have negative linear coefficients
- fix an assertion failure with `--order-heuristic=max-chain`
- fix solving again after a search with multiple threads has been interrupted
- fix the verification of solutions, which could fail for constant objectives with multiple threads
- thanks to Giray Havur (havurgiray) for proposing cycle detection, priorities in objectives, `&heuristic` directives, and bisecting costs (#125, #126, #127, #128)

## clingcon 5.2.2

- improve build scripts (#123)
- extend syntax of `&dom` directives
- extend syntax of `&diff` atoms

## clingcon 5.2.1

- add option `--enable-python`
- fix `clingcon_configure` to have an effect (#102)
- fix multi-shot solving (#104)
- fix parsing of numbers (#107)

## clingcon 5.2.0

- add support for ASPIF parsing

## clingcon 5.1.0

- improve translation of linear constraints (#73)
- fix incremental minimization (#77)
- fix enumeration of optimal models (#28)
- enumerate all models if there is minimize directive (#69)
- various bugs are fixed by updating to clingo 5.5.1

## clingcon 5.0.0
  * initial release
