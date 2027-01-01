# LiteX-M2SDR MMCM dynamic fine phase shift (xc7a200tsbg484-3)

An `MMCME2_ADV` with `CLKOUT0_USE_FINE_PS`, its phase stepped up all the
time, and a phase detector against a second, unshifted output of the same
frequency (details in `top.v`).  The detector output flips once every full
CLKOUT0 period of phase steps, 896 here.

## What it covers

Vivado programs an MMCM using the dynamic fine phase shift with 0x0099 more
in `POWER_REG` (0x0199, or 0x9999 with a fractional counter) and `MX = 01`
in the counter of each output using it.  Without them PSDONE still answers
each step, but the phase does not move.

On an XC7A200T (USER1 read with `openocd ... -c "init; irscan xc7.tap 0x02;
puts [drscan xc7.tap 32 0]; exit"`, bit 31 the detector, bits 15:0 the
steps done):

- before: the steps count, the detector never flips;
- now, and with Vivado (`vivado.tcl`, same design): it flips every ~900
  steps (a finer measurement of the same MMCM setup: 898 with nextpnr, 894
  with Vivado, 896 expected).
