%-----------------------------------------------------------------------------
% parity_game: player has a positional winning strategy from init
%-----------------------------------------------------------------------------
% CSP_player of Definition 1, implemented natively by fzn-noc-chuffed with
% the NOC-SCC propagator and the NOC-Reach brancher.
%
% Vertices are numbered 1..length(owners), edges 1..length(sources); edge e
% goes from sources[e] to targets[e].
%   owners[v]   0 (EVEN) or 1 (ODD)
%   priors[v]   priority of v
%   V[v]        v is reached
%   E[e]        e is selected
%   player      0 (EVEN) or 1 (ODD)
%
% Satisfiable iff player wins from init; the selected edges of player are
% then a winning strategy.

predicate parity_game(array [int] of int:      owners,
                      array [int] of int:      priors,
                      array [int] of int:      sources,
                      array [int] of int:      targets,
                      array [int] of var bool: V,
                      array [int] of var bool: E,
                      int:                     init,
                      int:                     player);
