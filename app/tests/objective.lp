% Check that solutions are not found repeatedly if all conditions are false.

{ a }.
&dom { 0..2 } = x.
&minimize { x : a, not a }.
