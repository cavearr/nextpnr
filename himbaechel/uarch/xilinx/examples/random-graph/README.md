# Random graph: a congestion scale with one knob (xc7a50tcsg324-1)

16,384 flip-flops, each loaded from a LUT6 with a random INIT that reads six
other flip-flops.  An input is drawn within W indices of its own flip-flop, so
the window W sets how far the wires have to run and nothing else changes: the
size, the cell types and the logic depth are the same at every W.  A random
graph has Rent's exponent near 1, so no placement can make a wide window local;
a narrow one has locality a placer can find.

    cells     37,645 (W=64; within a few dozen at the other windows)
    LUT6      18,698 (the 16,384 random LUTs and the LED reduction)
    FDRE      16,392
    LUT2-5     2,076,  MUXF7 452,  MUXF8 15

`gen_random.py N WINDOW SEED` writes the Verilog (LUT6 and FDRE primitives, so
no logic optimiser can restructure it); the netlists here are
`gen_random.py 16384 W 1`, mapped by Verilator's structural backend
(jrrk2/verilator, `synthesis` branch, `--map-only-edif-flat` names).  The same
netlist, as EDIF, is what Vivado placed and routed below.  A big ROM written as
gates was tried first and is not congested: fanout replication localises each
address bit.

## Why it is in the gate

Placement figures of merit only mean something if they predict the routed
result, and the large real designs that show congestion take hours.  This
one fails the same way in minutes, at a size and a depth that do not move.

Vivado 2020.1 on the same netlists (`place_design`, `route_design`, defaults),
with the congestion measured on its placement in Vivado's tile grid by
synthgui's `scripts/placement_fom.py`:

| W | Vivado route | nets with routing errors | routed WNS | RUDY overflow over 250, per cell | cells in tiles over 300 |
|---|---|---|---|---|---|
| 64 | 1 min 46 | 0 | -0.037 ns | 0.0 | 0.0 % |
| 256 | 2 min 03 | 0 | -0.250 ns | 0.0 | 0.0 % |
| 1024 | 30 min 03 | 0 | -0.020 ns | 33.7 | 30.6 % |
| 4096 | 4 h 24 | 17,863 | -6.881 ns | 237.6 | 79.7 % |
| 16384 | 6 h 12 | 19,044 | -9.729 ns | 356.2 | 81.3 % |

Routability falls off between W = 1024 and 4096 for Vivado.  nextpnr
(HeAP, `--placer-heap-timingweight 60`, the gate default, and
`--placer-heap-congestion-spread`, which the dense entries of the gate use) is
well behind it, measured by `-o place-metrics` (section 5 and the `fom:` line)
with three seeds, four at W = 64:

| W | HeAP placement | RUDY overflow over 250 | cells in tiles over 300 | router2 |
|---|---|---|---|---|
| 64 | 8 to 10 min | 0.4 to 1.3 | 0.1 to 0.7 % | routes, 15 to 17 passes, 79.8 to 86.4 MHz |
| 256 | 9 to 10 min | 4.1 to 5.0 | 3.5 to 3.7 % | 3k to 14k wires overused after 90 min |
| 1024 | 7 to 8 min | 75.6 to 76.0 | 56.1 to 56.5 % | not tried |

(`--threads 4`; nextpnr's figures count packed cells, which reads about 16%
above the netlist count `placement_fom.py` uses.)

Without the spreading, five seeds put 0 to 2.5 %, 19 to 23 % and 66 to 71 % of
the cells in tiles over 300, and three seeds of W = 64 did not route in 90
minutes.

At W = 256 Vivado leaves no tile over 300 and nextpnr puts 4% of its cells in
one; that gap is what this entry is here to close.

## The gate entries

- `random-graph-w64`: placed and routed, the FASM assembled.  It routes;
  the share of cells in tiles over 300 must stay under 1%.
- `random-graph-w256`, `random-graph-w1024`: placed only (`--no-route`; W = 256
  does not route in 90 minutes today).  The `fom:` line is checked against a
  ceiling a little above today's worst of three seeds, so a placer change that
  makes congestion worse fails, and Vivado's figure is printed beside it as the
  target.  Lower the ceilings as the placer improves.

All three are stretch entries: non-blocking, reported.
