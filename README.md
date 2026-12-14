# Constraint-Based Parity Game Solving (NOC)

NOC solves parity games with constraint programming. Its core is the
**No-Opponent-Cycle** global constraint, which forbids cycles won by the opponent,
together with propagators that enforce it and explain their inferences to a Lazy
Clause Generation solver. Because the model treats both players symmetrically, NOC
can search for a winning strategy of Player EVEN and of Player ODD in parallel and
stop as soon as either search answers.

This repository contains the implementation and the experimental setup of the paper

> G. Hernandez, J. Garcia, J. Gutierrez, J. J. Dekker and G. Tack.
> *A Constraint-Based Approach to Solving Parity Games*, 2026.

The benchmark games used in the paper are published separately (see
[Benchmarks](#benchmarks)).

## Executables

There is one executable per solver engine. All of them share the same driver
(game reading, preprocessing, the EVEN/ODD searches and the report).

| Executable    | Engine                                   | Models (first is default) |
|---------------|------------------------------------------|---------------------------|
| `noc-chuffed` | [Chuffed](https://github.com/chuffed/chuffed) (LCG) | `bool`, `int`  |
| `noc-sonar`   | [SoNar-CP](https://github.com/GonzaloHernandez/sonar-cp) (bundled in `sonar/`) | `bool` |
| `noc-cadical` | [CaDiCaL](https://github.com/arminbiere/cadical) (IPASIR-UP) | `bool` |
| `noc-ortools` | [Google OR-Tools](https://github.com/google/or-tools) CP-SAT | `int` |
| `noc-gecode`  | [Gecode](https://www.gecode.org)         | `int`                     |
| `zra`         | Zielonka's recursive algorithm with improved attractors (reference solver, no constraint model) | `recursive` |

The configuration used as the default in the paper is `noc-chuffed` with the Boolean
model, the `scc` propagator and the `reach` brancher, solving for both players in
parallel. These are the defaults of `noc-chuffed`.

## Building

Requirements: a C++17 compiler and CMake 3.16 or later. `noc-sonar` and `zra` have no
external dependencies. The other executables are built only if their engine is found;
CMake prints a warning and skips the ones that are missing.

```sh
cmake -S . -B build/cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build/cmake -j
```

The binaries are written to `build/`.

CMake looks for the engines in `~/.local` (and OR-Tools also in `~/.local/ortools`).
For other locations, pass `-DCMAKE_PREFIX_PATH="<dir1>;<dir2>"`. Single engines can be
disabled with `-DENABLE_CHUFFED=OFF`, `-DENABLE_CADICAL=OFF`, `-DENABLE_ORTOOLS=OFF` or
`-DENABLE_GECODE=OFF`.

Versions used in the paper:

| Engine   | Version | Needed by CMake                                       |
|----------|---------|-------------------------------------------------------|
| Chuffed  | 0.13    | `chuffed/core/engine.h`, `libchuffed`, `libchuffed_fzn` |
| CaDiCaL  | 3.0.0   | `cadical.hpp`, `libcadical`                           |
| OR-Tools | 9.15    | CMake package `ortools`                               |
| Gecode   | 6.2.0   | `gecode/kernel.hh` and the `minimodel`, `int`, `float`, `set`, `search`, `kernel`, `support` libraries |

## Usage

```sh
build/noc-chuffed --gm jurd-20-10.gm --init 0
```

```
Winner             : EVEN
Side               : EVEN-search
Read time          : 0.0005
Prep time          : 0.0018
Solving time       : 0.0005
```

NOC decides which player wins from the initial vertex given by `--init`. `Side` tells
which search answered (`EVEN-search`, `ODD-search`, or `preprocessing` if the
preprocessing alone decided the game). Times are in seconds. In the paper, the reported
time is `Prep time + Solving time`.

### Options

Common to all executables:

| Option | Meaning |
|--------|---------|
| `--gm <file>` | Game in PGSolver format (default: `game.gm`) |
| `--hoa <file>` | Game in HOA format (`*.hoa`, `*.ehoa`) |
| `--dzn <file>` | Game in MiniZinc data format |
| `--init <v>` | Initial vertex (default: 0) |
| `--player <even\|odd\|both>` | Search for a winning strategy of EVEN, of ODD, or of both in parallel (default: `both`) |
| `--preprocess <on\|off>` | Single parity, self-loops, one-player cycles, attractors and ranks before the search (default: `on`) |
| `--model <name>` | Constraint model, see the table above |
| `-h`, `--help` | Show all options |

Options of the NOC executables:

| Option | Values |
|--------|--------|
| `--noc-prop <mode>` | `scc` (default): checker that detects strongly connected components won by the opponent<br>`scc-prop`: `scc` that also forbids edges<br>`dfs`: eager propagator that explores every path (exponential)<br>`memo+scc`, `memo+scc-prop`, `memo+dfs`: memoising DFS before the given complete propagator |
| `--brancher <name>` | `reach` (default): first undecided edge of a reached vertex of the player<br>`default`: the engine's own search |

Example: ODD's perspective only, with the memoising propagator on Gecode:

```sh
build/noc-gecode --gm game.gm --init 5 --player odd --noc-prop memo+scc
```

## MiniZinc interface

In MiniZinc, the game is the global constraint `parity_game`, which Chuffed
implements natively with the `scc` propagator and the `reach` brancher. Further
requirements are stated as ordinary MiniZinc constraints. The example
`minizinc/energy.mzn` extracts a winning play (a prefix followed by a cycle) and
requires its cycle to have a non-negative total weight (Section *Games with
Additional Constraints* of the paper).

The solver is `fzn-noc-chuffed`, built together with `noc-chuffed`. The solver
configuration `minizinc/noc.msc` points to it in `build/`, so it is passed directly
to `--solver`:

```sh
minizinc --solver minizinc/noc.msc minizinc/energy.mzn minizinc/data/jurd-2-1.dzn
```

```
Prefix : [1]
Cycle  : [3, 4]
Energy : 1 per cycle
----------
```

The vertices are numbered from 1. The play starts at `init` and then repeats the
cycle forever. Use `-a` for all the winning plays, and `-D player=1` to search from
ODD's perspective. `=====UNSATISFIABLE=====` means that the player has no winning
play whose cycle has a non-negative weight.

The constraint is

```minizinc
include "parity_game.mzn";
constraint parity_game(owners, priors, sources, targets, V, E, init, player);
```

where `V[v]` holds if vertex `v` is reached and `E[e]` if edge `e` is selected. It is
satisfiable if and only if `player` (0 = EVEN, 1 = ODD) wins from `init`. The selected
edges of `player` are then a winning strategy.

A data file holds `nvertices`, `nedges`, `owners`, `priors`, `sources`, `targets`,
`init` and, for `energy.mzn`, one weight per edge in `weights`. `minizinc/gm2dzn.py`
writes all but the weights from a PGSolver game, where `--init` is the PGSolver id of
the initial vertex:

```sh
minizinc/gm2dzn.py game.gm --init 0 -o game.dzn
echo "weights = [...];" >> game.dzn
```

`energy.mzn` looks up edges in vertex-by-vertex matrices, so it is meant for small
games.

## Benchmarks

The 310 games of the paper (families EquivalenceCh, ModelCh, PGSolver and RandomG,
each split into small and large games) and the 8 Jurdziński games are available at
Monash Bridges:

> https://doi.org/10.26180/35309557

The dataset includes `manifest.csv`, which lists the initial vertex used for each
game in the experiments, together with sizes, sources and checksums. Most games come
from the benchmark set of J. J. A. Keiren (*Benchmarks for Parity Games*, FSEN 2015).

## Repository layout

```
arena/     Game representation, game generators and parsers (PGSolver, HOA, dzn)
parity/    Driver, preprocessing and one main_<engine>.cpp per executable
  models/  The NOC constraint models for each engine
minizinc/  MiniZinc interface: fzn-noc-chuffed, noc.msc, parity_game and examples
sonar/     SoNar-CP, the MiniSat-based CP solver used by noc-sonar
utils/     Tarjan's SCC algorithm and Zielonka's algorithm (zra)
```

## Citing

If you use NOC or the benchmark set, please cite the paper and the dataset:

```bibtex
@misc{Hernandez:Bridges:ParityBenchmarks:2026,
  author = {Hernandez, Gonzalo and Garcia, Julian and Gutierrez, Julian and
            Dekker, Jip J. and Tack, Guido},
  title  = {Parity Game Benchmark Set for ``A Constraint-Based Approach to
            Solving Parity Games''},
  howpublished = {Monash University, Dataset},
  year   = {2026},
  doi    = {10.26180/35309557}
}
```
