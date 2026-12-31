# legend64 photo-frame SoC on the Sonata (xc7a50tcsg324-1)

An RV64GC SoC on the lowRISC Sonata ONE, from
[legend64](https://github.com/jrrk2/legend64): one in-order legend64 core
(RV64IMAFDC, sv39 MMU, FPU), a direct-mapped cache in front of 8 MB of
HyperRAM, a boot ROM in block RAM, the on-board KSZ8851 Ethernet controller
(SPI), the 160x128 LCD with a frame buffer, SPI flash and an SD card
interface.  The core and the bus run at 50 MHz from the board's 25 MHz
oscillator through one MMCM.  The boot monitor in the ROM runs a self-test,
gets an address by DHCP, shows a photo frame on the LCD and boots Linux
from the flash or the network.

Like the other netlist entries this ships a **netlist**, not sources.
Unlike most of them it is not yosys output: `legend64_sonata.json.gz` is
written by the technology mapper in a Verilator fork (`verilator
--map-only-output`, github.com/jrrk2/verilator, branch fix-sweep at ee67fd5,
which removes logic nothing reads before writing the netlist).  It is the
second netlist in the gate from a front end other than yosys
(vc707-litex-romlinux is the first).  The ROM is resolved into RAMB36
`INIT` words: 16 RAMB36E1 in x4 mode hold the 49 KB boot monitor, so the
netlist needs no compiler.  15.2 MB raw, 0.96 MB gzipped.

| | |
|---|---|
| cells in the netlist | 41 666 (FD* 11 554, LUT 28 265, CARRY4 1 239, RAM64X1D 344, DSP48E1 33, RAMB36E1 55, MMCME2_ADV 1) |
| RAMB36E1 | 55 / 75 (73 %) |
| DSP48E1 | 33 / 120 (27 %) |
| clocks | `clk` 50 MHz (core and bus), `clk_rd` 50 MHz (HyperRAM read), `clk_ref` 25 MHz |

`legend64_sonata.xdc` is the pin and clock file the board build used
(only the 25 MHz input clock is constrained; the MMCM outputs are derived).

## Provenance

- Build id 0x50a70f02, `-GCLK_HZ=50000000`, boot monitor `boot_sonata.hex`;
  legend64 sources at its sonata-openflow-h work (1466305).
- Licence: legend64 is Apache-2.0 (its repository).  The SPI engine of the
  Ethernet port has the ports of lowRISC's `spi_core`, Apache-2.0 too.
- Netlist sha256 `c1f27fbcae2b15e633d7e3258464fa5c5b0ccafccef7401b4a6fe270fc75438d`
  (before gzip); the boot ROM's `INIT` words were checked byte for byte
  against the hex file.
- Mapper options: `--map-only-timing-iterations 2 --map-only-max-fanout 1000
  --map-only-bram-x2-x4 --map-only-no-wide-lut`.

## Why it is in the gate, and why with the static placer

It is the gate's one entry placed by `--placer static`: a full SoC with LUT
RAM, carry chains, MUXF7 trees, DSPs and block RAM, at 73 % of the part's
block RAM.

HeAP is not an option for this netlist on a hosted runner.  With HeAP and
the board build's flags (`--placer-heap-timingweight 100
--placer-heap-congestion-spread --router2-cong-mult 1.0 --seed 2`) router2
took 3162 s to converge on a local 4-thread run, and on openXC7/nextpnr
main (8ec8c95d) it had not converged after 5.7 hours: iteration 260,
overuse oscillating between 40 and 115 wires.  The static placer's
placement routes in a few minutes.

## Hardware status

**The netlist is proved on a board; the CI placement is not.**  Bitstreams
placed and routed from this netlist have run on a Sonata at 50 MHz
(self-test, DHCP lease, the photo frame on the LCD, Linux), with HeAP and
with the static placer, built with options that are not in this tree.  The
placement the CI entry makes has not been loaded on a board.  The entry is a
completion and Fmax check, like the other stretch entries: `clk` is asked
for 50 MHz, nextpnr reports less, and the entry runs with
`--timing-allow-fail` like every netlist entry.

## What the CI entry runs

    --threads 4 --placer static --seed 2

plus what the workflow step passes to every netlist entry (`--router router2
--timing-allow-fail -o hold-fix`).  Five seeds with that command:

| seed | router2 iterations | `clk` Fmax |
|---|---|---|
| 1 | 136 | 34.13 MHz |
| **2** | **21** | **33.39 MHz** |
| 3 | 45 | 34.35 MHz |
| 4 | 42 | 33.82 MHz |
| 5 | 25 | 32.02 MHz |

All five route to zero overuse, with 1.2 GiB of memory.  The entry takes the
seed that needs the fewest iterations.  With it, place and route takes 11
minutes on 4 cores and the bitstream half a minute.

## Regenerating

In a legend64 checkout, `synthgui/` holds the Sonata open-flow project
(`make_sonata_project.py`); the mapper command is in the project's run
script.  The netlist is `legend64_sonata.json` and the constraints
`legend64_sonata_hnv_open.xdc`.
