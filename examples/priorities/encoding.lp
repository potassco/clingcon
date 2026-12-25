% Buy enough capacity for n users. The price is most important. Among the
% cheapest solutions, one with as few machines as possible is selected.

#const n = 70.

% machine(Type, Capacity, Price)
machine(small,  10, 2).
machine(medium, 30, 6).
machine(large,  50, 11).

&dom { 0..n } = buy(M) :- machine(M,_,_).
&sum { C*buy(M) : machine(M,C,_) } >= n.

% levels with higher priorities are optimized first
&minimize { P*buy(M)@2 : machine(M,_,P) }.
&minimize { buy(M)@1 : machine(M,_,_) }.
