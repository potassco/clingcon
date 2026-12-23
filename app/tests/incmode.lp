#include <incmode>.

#program base.
&sum { x(0) } = 0.

#program step(t).
&sum { x(t); -x(t-1) } <= 2.

#program check(t).
&sum { x(t) } = 5 :- query(t).
