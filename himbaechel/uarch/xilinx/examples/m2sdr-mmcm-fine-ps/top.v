// MMCME2 dynamic fine phase shift (CLKOUT0_USE_FINE_PS).
//
// CLKOUT0 (shifted) and CLKOUT1 are both 100 MHz from a 1.6 GHz VCO: a phase
// step is 1/56 of a VCO period, a full CLKOUT0 period 56 * 16 = 896 steps.
// The phase is stepped up once every 2^17 cycles; a flop clocked by CLKOUT1
// samples a toggle of the CLKOUT0 domain, against CLKOUT1's own toggle: the
// result flips each time the shifted edge crosses the sampling edge, once
// every 896 steps.  Without the fine phase shift configuration (POWER_REG,
// MX of the output) PSDONE still answers but the phase does not move.
//
// user_led follows the result (toggles every ~1.2 s).  The USER1 data
// register (BSCANE2) holds {result, 15'b0, PSDONE count[15:0]}, for a JTAG
// readout (openocd: irscan xc7.tap 0x02; drscan xc7.tap 32 0).
module top (
    input  wire clk100,
    output wire user_led
);
    wire clk100_bufg, clkfb, clkout0, clkout1, locked, psdone;
    wire clk_ps, clk_ref;
    BUFG bufg_clk100 (.I(clk100), .O(clk100_bufg));

    reg [16:0] div    = 17'd0;
    reg        psen   = 1'b0;
    reg        busy   = 1'b0;
    reg [15:0] nsteps = 16'd0;
    always @(posedge clk100_bufg) begin
        div  <= div + 1'b1;
        psen <= 1'b0;
        if (locked && !busy && div == 17'd0) begin
            psen <= 1'b1;
            busy <= 1'b1;
        end else if (psdone) begin
            busy   <= 1'b0;
            nsteps <= nsteps + 1'b1;
        end
    end

    MMCME2_ADV #(
        .CLKIN1_PERIOD     (10.0),
        .CLKFBOUT_MULT_F   (16.0),   // 1.6 GHz VCO
        .DIVCLK_DIVIDE     (1),
        .CLKOUT0_DIVIDE_F  (16.0),   // 100 MHz, shifted
        .CLKOUT0_USE_FINE_PS ("TRUE"),
        .CLKOUT1_DIVIDE    (16)      // 100 MHz
    ) mmcm (
        .CLKIN1(clk100_bufg), .CLKIN2(1'b0), .CLKINSEL(1'b1),
        .CLKFBIN(clkfb), .CLKFBOUT(clkfb),
        .CLKOUT0(clkout0), .CLKOUT1(clkout1), .LOCKED(locked),
        .PSCLK(clk100_bufg), .PSEN(psen), .PSINCDEC(1'b1), .PSDONE(psdone),
        .RST(1'b0), .PWRDWN(1'b0),
        .DCLK(1'b0), .DEN(1'b0), .DWE(1'b0), .DADDR(7'd0), .DI(16'd0)
    );
    BUFG bufg_ps  (.I(clkout0), .O(clk_ps));
    BUFG bufg_ref (.I(clkout1), .O(clk_ref));

    // Phase detector --------------------------------------------------------
    reg t_ps = 1'b0, t_ref = 1'b0, s0 = 1'b0, x = 1'b0;
    always @(posedge clk_ps)
        t_ps <= ~t_ps;
    always @(posedge clk_ref) begin
        t_ref <= ~t_ref;
        s0    <= t_ps;
        x     <= s0 ^ t_ref;
    end
    reg [1:0] x_sync = 2'd0;
    always @(posedge clk100_bufg)
        x_sync <= {x_sync[0], x};
    assign user_led = x_sync[1];

    // USER1 data register ---------------------------------------------------
    wire tck, capture, shift, sel, tdi;
    reg  [31:0] dr = 32'd0;
    always @(posedge tck)
        if (sel & capture)
            dr <= {x_sync[1], 15'd0, nsteps};
        else if (sel & shift)
            dr <= {tdi, dr[31:1]};
    BSCANE2 #(.JTAG_CHAIN(1)) bscan (
        .TCK(tck), .CAPTURE(capture), .SHIFT(shift), .SEL(sel), .TDI(tdi), .TDO(dr[0])
    );
endmodule
