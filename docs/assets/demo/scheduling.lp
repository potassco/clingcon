% Schedule tasks on one machine such that they are completed as early as
% possible. Task c has to be completed before task b starts.

task(a,3). task(b,2). task(c,4).

&dom { 0..20 } = start(T) :- task(T,_).

% tasks must not overlap
&disjoint { start(T)@D : task(T,D) }.
&sum { start(c); 4 } <= start(b).

&sum { start(T); D } <= end :- task(T,D).
&minimize { end }.
