# LiteX-M2SDR ICAPE2 IDCODE read (xc7a200tsbg484-3)

An unplaced `ICAPE2` reading IDCODE with the sequence of LiteX's ICAP core
(sync, read, desync).  The value read is in the USER1 data register of a
`BSCANE2`, and `user_led` blinks when it matches the XC7A200T's.

## What it covers

An ICAP has two sites, `ICAP_X0Y0` and `ICAP_X0Y1`.  The packer took the
first one, and the `ICAP.IN_USE` bits of `CFG_CENTER_MID` were never
written: the port did not answer.  Vivado places an `ICAPE2` on
`ICAP_X0Y1`, which nextpnr now does too, with `ICAP.IN_USE` (#255).

On an XC7A200T (USER1 read with `openocd ... -c "init; irscan xc7.tap 0x02;
puts [drscan xc7.tap 32 0]; exit"`):

- before #255: `00000000`;
- after, and with Vivado (`vivado.tcl`, same design): `13636093`.
