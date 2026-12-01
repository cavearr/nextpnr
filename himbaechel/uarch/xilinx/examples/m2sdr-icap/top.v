// An ICAPE2 reading IDCODE, as LiteX's ICAP core does (sync, read, desync).
//
// The ICAPE2 is left unplaced.  It answers on ICAP_X0Y1, the site Vivado
// uses and the one whose enable (CFG_CENTER_MID ICAP.IN_USE) is in the
// database; on ICAP_X0Y0, or without the enable, it reads 0.
//
// The IDCODE read is in the USER1 data register (BSCANE2), for a JTAG
// readout (openocd: irscan xc7.tap 0x02; drscan xc7.tap 32 0), and user_led
// blinks when it matches the XC7A200T's (revision field ignored).
module top (
    input  wire clk100,
    output wire user_led
);
    wire clk;
    BUFG bufg_clk (.I(clk100), .O(clk));

    // ICAP clock: clk / 16, as LiteX's default.
    reg  [3:0] div = 4'd0;
    always @(posedge clk)
        div <= div + 1'b1;
    wire icap_clk;
    BUFG bufg_icap (.I(div[3]), .O(icap_clk));

    // The ICAP data bus has the bits of each byte reversed.
    function [31:0] swap;
        input [31:0] w;
        integer i;
        for (i = 0; i < 32; i = i + 1)
            swap[i] = w[(i / 8) * 8 + 7 - (i % 8)];
    endfunction

    localparam DUMMY  = 32'hffffffff;
    localparam SYNC   = 32'haa995566;
    localparam NOOP   = 32'h20000000;
    localparam READ   = 32'h28000000 | (5'b01100 << 13) | 1;   // IDCODE, 1 word.
    localparam DESYNC = 32'h30000000 | (5'b00100 << 13) | 1;   // CMD, 1 word.

    // Startup delay, then one read sequence: {CSIB, RDWRB, I} per step.
    reg  [15:0] wait_cnt = 16'd0;
    reg  [4:0]  step     = 5'd0;
    reg         csib     = 1'b1;
    reg         rdwrb    = 1'b0;
    reg  [31:0] i_word   = DUMMY;
    wire [31:0] o_icap;
    reg  [31:0] idcode   = 32'd0;
    always @(posedge icap_clk) begin
        if (wait_cnt != 16'hffff)
            wait_cnt <= wait_cnt + 1'b1;
        else if (step != 5'd31)
            step <= step + 1'b1;
        case (step)
            5'd1:  {csib, rdwrb, i_word} <= {2'b00, NOOP};
            5'd2:  {csib, rdwrb, i_word} <= {2'b00, SYNC};
            5'd3:  {csib, rdwrb, i_word} <= {2'b00, NOOP};
            5'd4:  {csib, rdwrb, i_word} <= {2'b00, NOOP};
            5'd5:  {csib, rdwrb, i_word} <= {2'b00, READ};
            5'd6:  {csib, rdwrb, i_word} <= {2'b00, NOOP};
            5'd7:  {csib, rdwrb, i_word} <= {2'b00, NOOP};
            5'd8:  {csib, rdwrb, i_word} <= {2'b11, NOOP};
            5'd9:  {csib, rdwrb, i_word} <= {2'b01, NOOP};
            5'd10: {csib, rdwrb, i_word} <= {2'b01, NOOP};
            5'd11: {csib, rdwrb, i_word} <= {2'b01, NOOP};
            5'd12: {csib, rdwrb, i_word} <= {2'b01, NOOP};
            5'd13: begin
                {csib, rdwrb, i_word} <= {2'b00, DESYNC};
                idcode <= swap(o_icap);
            end
            5'd14: {csib, rdwrb, i_word} <= {2'b00, 32'h0000000d};
            5'd15: {csib, rdwrb, i_word} <= {2'b00, NOOP};
            5'd16: {csib, rdwrb, i_word} <= {2'b00, NOOP};
            default: {csib, rdwrb, i_word} <= {2'b10, DUMMY};
        endcase
    end

    ICAPE2 #(.ICAP_WIDTH("X32")) icap (
        .CLK(icap_clk), .CSIB(csib), .RDWRB(rdwrb), .I(swap(i_word)), .O(o_icap)
    );

    // USER1 data register: the IDCODE read ------------------------------------
    wire tck, capture, shift, sel, tdi;
    reg  [31:0] dr = 32'd0;
    always @(posedge tck)
        if (sel & capture)
            dr <= idcode;
        else if (sel & shift)
            dr <= {tdi, dr[31:1]};
    BSCANE2 #(.JTAG_CHAIN(1)) bscan (
        .TCK(tck), .CAPTURE(capture), .SHIFT(shift), .SEL(sel), .TDI(tdi), .TDO(dr[0])
    );

    // LED -------------------------------------------------------------------
    reg [25:0] blink = 26'd0;
    always @(posedge clk)
        blink <= blink + 1'b1;
    assign user_led = (idcode[27:0] == 28'h3636093) & blink[25];
endmodule
