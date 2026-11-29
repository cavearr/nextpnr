# Timing calibration files for `xilinx_gen.py --timing-cal`

    python3 gen/xilinx_gen.py --xray <prjxray-db>/virtex7 --device xc7vx485t \
        --timing-cal gen/timing-cal/xc7vx485t-2.slow.cal.json --bba chipdb-xc7vx485t.bba

Without `--timing-cal`, the generator's output is unchanged.

## Schema (all delays in ps)

| key | form | meaning |
|---|---|---|
| `classes` | `{class: {rise: f, fall: f}}` | a factor on nextpnr's delay (pip intrinsic delay, pip output resistance, node resistance) for pips into wires of that class: `sgl dbl quad hex lvb lv lh` (see `cal_wire_class` in `xilinx_gen.py`) |
| `per_use` | `{class: {rise: ps, fall: ps}}` | a fixed delay for pips into that class (`fan`, `byp`), which prjxray prices at about 0 ps |
| `lut_pin` | `{A1..A6: {rise: ps, fall: ps}}` | the cost of a LUT stage entered on that physical pin, beyond its IMUX pip (timing classes `LUTPIN<j>`, and `LUTRT<j>` for route-throughs) |
| `lut_stage_overhead` | ps | what nextpnr already prices in every stage outside the fitted classes (site stub, CLB pips), subtracted from `lut_pin` |
| `dsp48e1` | `{"<src>-><dst>": [min, max], "add:<src>-><dst>": ..., "clk->P", "preg_setup", "preg_hold"}` | DSP48E1 arcs per pair of buses, for the multiplier and (with `add:`) for USE_MULT=NONE. Without this key the DSP has no arcs, as before |

nextpnr times one value per pip: max takes the fall figure and min the rise figure. Keys the generator does not know (`units`, `source`, `note`, `*_note`) are ignored.

## xc7vx485t-2.slow.cal.json

This is the VC707 (xc7vx485t-2). It is the 2026-11-09 fit of nextpnr's pip delays to silicon measurements on hand-routed windows, rescaled to Vivado's slow corner (max) and fast corner (min). The rescaling was done against Vivado's endpoint timing of a nextpnr route imported with json2dcp (legend64, all 34,778 endpoints matched by placement). After the rescaling, nextpnr's delays are 1.02 times Vivado's slow corner overall (0.95 to 1.12 for 10% to 90% of endpoints), and the worst paths are 17.98 ns in nextpnr against 18.28 ns in Vivado. The `source` and `note` fields give the history.

In the `dsp48e1` table only A->P and B->P are read off Vivado; the other entries are estimates from the -2 data sheet's ratios. These are typical delays of one part, for steering place and route, not for timing sign-off.
