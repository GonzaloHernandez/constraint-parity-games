%-----------------------------------------------------------------------------
% A winning play with an energy condition
%-----------------------------------------------------------------------------
% Sections "Extracting Winning Plays" and "Energy Conditions" of the paper: a
% winning strategy of player, one play P that follows it, a prefix P[0..h-1]
% and a cycle P[h..t] repeated forever, and a cycle of non-negative weight.
%
%   minizinc --solver minizinc/noc.msc minizinc/energy.mzn minizinc/data/jurd-2-1.dzn
%   (-D player=1: from ODD's perspective; -a: all plays)

include "parity_game.mzn";

% Arena (see gm2dzn.py)
int: nvertices;
int: nedges;
set of int: VERTEX = 1..nvertices;
set of int: EDGE   = 1..nedges;
set of int: STEP   = 0..nvertices-1;
array [VERTEX] of 0..1: owners;         % 0 = EVEN, 1 = ODD
array [VERTEX] of int:  priors;
array [EDGE] of VERTEX: sources;
array [EDGE] of VERTEX: targets;
array [EDGE] of int:    weights;
VERTEX: init;

opt 0..1: player;                       % 0 = EVEN (default), 1 = ODD
int: side = if occurs(player) then deopt(player) else 0 endif;

% Strategy
array [VERTEX] of var bool: V;
array [EDGE]   of var bool: E;

constraint parity_game(owners, priors, sources, targets, V, E, init, side);

% Play
array [STEP] of var VERTEX: P;
var STEP: h;
var STEP: t;

% A[v,w]: an edge v -> w is selected; L[v,w]: its weight
array [VERTEX, VERTEX] of var bool: A =
    array2d(VERTEX, VERTEX,
        [exists(e in EDGE where sources[e] = v /\ targets[e] = w)(E[e])
        | v, w in VERTEX]);
array [VERTEX, VERTEX] of int: L =
    array2d(VERTEX, VERTEX,
        [sum(e in EDGE where sources[e] = v /\ targets[e] = w)(weights[e])
        | v, w in VERTEX]);

constraint h <= t;

% C_path: from init along selected edges
constraint P[0] = init;
constraint forall(s in 1..nvertices-1)(s <= t -> A[P[s-1], P[s]]);

% C_cycle: a selected edge leads from P[t] back to P[h]
constraint A[P[t], P[h]];

% C_unique: no vertex twice before the cycle closes
constraint forall(i, j in STEP where i < j)(j <= t -> P[i] != P[j]);

% Positions after t repeat P[t]: one solution per play
constraint forall(s in 1..nvertices-1)(s > t -> P[s] = P[s-1]);

% C_energy: the cycle, with the edge that closes it, has non-negative weight
var int: energy =
    sum(s in 0..nvertices-2)(bool2int(s >= h /\ s < t) * L[P[s], P[s+1]])
    + L[P[t], P[h]];
constraint energy >= 0;

solve satisfy;

output
    ["Prefix : \([fix(P[s]) | s in STEP where s < fix(h)])\n"] ++
    ["Cycle  : \([fix(P[s]) | s in STEP where s >= fix(h) /\ s <= fix(t)])\n"] ++
    ["Energy : \(energy) per cycle\n"];
