#!/usr/bin/env python3
"""Convert a parity game in PGSolver format (*.gm) to MiniZinc data (*.dzn).

The vertices are numbered 1..nvertices in file order, as the NOC executables
number them 0..nvertices-1, and the edges 1..nedges in the order of the
successor lists. The initial vertex is given by its PGSolver id (as --init of
the NOC executables) and written as a 1-based vertex number.

    gm2dzn.py game.gm [--init <id>] [-o game.dzn]
"""

import argparse
import sys


def read_gm(path):
    """Returns (owners, priors, succs, ids): succs holds PGSolver ids, ids
    maps a PGSolver id to its 0-based position in the file."""
    owners, priors, succs, ids = [], [], [], {}
    with open(path) as f:
        # Vertex lines end with ';', but some files put several on one line
        for stmt in f.read().split(';'):
            stmt = stmt.strip()
            if not stmt or stmt.startswith(('parity', 'start', 'init')):
                continue
            # An optional "comment" ends the line
            fields = stmt.split('"')[0].split()
            if len(fields) < 4:
                raise ValueError(f"{path}: cannot parse '{stmt}'")
            vid = int(fields[0])
            ids[vid] = len(owners)
            priors.append(int(fields[1].split(',')[0]))  # First dimension
            owners.append(int(fields[2]))
            succs.append([int(w) for w in fields[3].split(',') if w])
    return owners, priors, succs, ids


def dzn_array(xs):
    return '[' + ', '.join(str(x) for x in xs) + ']'


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('gm', help='game in PGSolver format')
    ap.add_argument('--init', type=int, default=0,
                    help='PGSolver id of the initial vertex (default: 0)')
    ap.add_argument('-o', '--output', help='output file (default: stdout)')
    args = ap.parse_args()

    owners, priors, succs, ids = read_gm(args.gm)
    if args.init not in ids:
        sys.exit(f"Error: vertex {args.init} is not in {args.gm}")

    sources, targets = [], []
    for v, ws in enumerate(succs):
        for w in ws:
            if w not in ids:
                sys.exit(f"Error: successor {w} of vertex {v} is undefined")
            sources.append(v + 1)
            targets.append(ids[w] + 1)

    out = open(args.output, 'w') if args.output else sys.stdout
    out.write(f"nvertices = {len(owners)};\n")
    out.write(f"nedges = {len(sources)};\n")
    out.write(f"owners = {dzn_array(owners)};\n")
    out.write(f"priors = {dzn_array(priors)};\n")
    out.write(f"sources = {dzn_array(sources)};\n")
    out.write(f"targets = {dzn_array(targets)};\n")
    out.write(f"init = {ids[args.init] + 1};\n")
    if args.output:
        out.close()


if __name__ == '__main__':
    main()
