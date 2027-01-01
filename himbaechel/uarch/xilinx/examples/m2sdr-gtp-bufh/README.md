# LiteX-M2SDR GTP TX clocking through BUFHs (xc7a200tsbg484-3)

The TX clocking of LiteEth's A7 1000BASE-X PHY, without LiteEth: the
channel's TXOUTCLK goes through a BUFG to a PLL, whose outputs each go
through a BUFH, one to TXUSRCLK/TXUSRCLK2 and the TX data registers, the
other to fabric flops.  The reference of the GTP PLL is a 125 MHz fabric
clock on GTGREFCLK0.  Pins are those of a LiteX-M2SDR on the LiteX Acorn
Baseboard Mini (SFP0, GTP channel X0Y6).

## What it covers

A BUFH clocks its own clock region only, the GT channels in it included.
`preplace_clocking()` put the TX PLL on a CMT a clock region away from the
GTP channel and the BUFHs next to it:

- without the BUFH changes, the PLL -> BUFH arc does not route
  ("Failed to route arc 0.0 of net 'txpll_clk0' ... to
  X139Y78/BUFHCE_X0Y0.I");
- with only the PLL -> BUFH arc routed with the clocks (the LiteEth case),
  it routes and meets timing, but TXUSRCLK/TXUSRCLK2 come through a LUT and
  the fabric, and the BUFH loads through LUT route-throughs: no link on the
  board.

Vivado puts the TX PLL and the two BUFHs in the GTP's clock region (the
X139Y234 clock row in prjxray names, the one of GTP_COMMON_MID_LEFT_X103Y231),
and the loads on the clock network.  `vivado.tcl` builds the same design
with Vivado, for comparison with `bit2fasm`.

The channel parameters are LiteEth's.  The TX sends K28.5 commas;
`user_led` blinks from the 125 MHz BUFH clock once the channel reports
TXRESETDONE.
