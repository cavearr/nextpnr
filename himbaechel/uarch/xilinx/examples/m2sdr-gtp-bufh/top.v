// LiteEth's A7 1000BASE-X TX clocking on a GTP channel, without LiteEth.
//
// A 125 MHz fabric clock is the reference of the GTP PLL (GTGREFCLK0).  The
// channel's TXOUTCLK (62.5 MHz) goes through a BUFG to a PLL whose two outputs
// each go through a BUFH: 62.5 MHz to TXUSRCLK/TXUSRCLK2 and to the 20-bit TX
// data registers, 125 MHz to fabric flops.  A BUFH clocks its own clock region
// only: the BUFHs, and the PLL that feeds them, have to be in the GT's clock
// region, and their loads clocked through the clock network.  The channel
// parameters are LiteEth's.
//
// The TX sends K28.5 commas.  user_led blinks from the 125 MHz BUFH clock once
// the channel reports TXRESETDONE.
module top (
    input  wire clk100,
    output wire sfp_txp,
    output wire sfp_txn,
    input  wire sfp_rxp,
    input  wire sfp_rxn,
    output wire user_led
);
    // 125 MHz fabric clock -------------------------------------------------
    wire clk100_ibuf, crg_fb, crg_clk, crg_locked, sys_clk;
    IBUF ibuf_clk100 (.I(clk100), .O(clk100_ibuf));
    PLLE2_BASE #(
        .CLKIN1_PERIOD  (10.0),
        .CLKFBOUT_MULT  (10),   // 1 GHz VCO
        .CLKOUT0_DIVIDE (8),    // 125 MHz
        .DIVCLK_DIVIDE  (1)
    ) crg_pll (
        .CLKIN1(clk100_ibuf), .CLKFBIN(crg_fb), .CLKFBOUT(crg_fb),
        .CLKOUT0(crg_clk), .LOCKED(crg_locked), .PWRDWN(1'b0), .RST(1'b0)
    );
    BUFG bufg_sys (.I(crg_clk), .O(sys_clk));

    // GTP PLL: 125 MHz on GTGREFCLK0, 2.5 GHz -------------------------------
    reg  [7:0] qpll_rst_cnt = 8'd0;
    wire       qpll_reset = ~qpll_rst_cnt[7];
    always @(posedge sys_clk)
        if (!crg_locked)
            qpll_rst_cnt <= 8'd0;
        else if (qpll_reset)
            qpll_rst_cnt <= qpll_rst_cnt + 1'b1;

    wire qpll_lock, qpll_clk, qpll_refclk;
    GTPE2_COMMON #(
        .PLL0_FBDIV      (4),
        .PLL0_FBDIV_45   (5),
        .PLL0_REFCLK_DIV (1)
    ) gtp_common (
        .GTGREFCLK0(sys_clk), .GTGREFCLK1(1'b0), .GTREFCLK0(1'b0), .GTREFCLK1(1'b0),
        .PLL0REFCLKSEL(3'd7), .PLL0LOCKEN(1'b1), .PLL0PD(1'b0), .PLL0RESET(qpll_reset),
        .PLL1PD(1'b1), .BGBYPASSB(1'b1), .BGMONITORENB(1'b1), .BGPDB(1'b1),
        .BGRCALOVRD(5'd31), .RCALENB(1'b1),
        .PLL0LOCK(qpll_lock), .PLL0OUTCLK(qpll_clk), .PLL0OUTREFCLK(qpll_refclk)
    );

    // TX reset after the GTP PLL locks ---------------------------------------
    reg  [7:0] tx_rst_cnt = 8'd0;
    wire       tx_reset = ~tx_rst_cnt[7];
    always @(posedge sys_clk)
        if (!qpll_lock)
            tx_rst_cnt <= 8'd0;
        else if (tx_reset)
            tx_rst_cnt <= tx_rst_cnt + 1'b1;

    // TX PLL: TXOUTCLK -> BUFG -> PLL -> 2 BUFHs ----------------------------
    wire txoutclk, txoutclk_bufg, txpll_fb, txpll_clk0, txpll_clk1, txpll_locked;
    wire tx_half_clk, tx_clk;
    BUFG bufg_txoutclk (.I(txoutclk), .O(txoutclk_bufg));
    PLLE2_BASE #(
        .CLKIN1_PERIOD  (16.0),
        .CLKFBOUT_MULT  (24),   // 1.5 GHz VCO
        .CLKOUT0_DIVIDE (24),   // 62.5 MHz
        .CLKOUT1_DIVIDE (12),   // 125 MHz
        .DIVCLK_DIVIDE  (1)
    ) tx_pll (
        .CLKIN1(txoutclk_bufg), .CLKFBIN(txpll_fb), .CLKFBOUT(txpll_fb),
        .CLKOUT0(txpll_clk0), .CLKOUT1(txpll_clk1), .LOCKED(txpll_locked),
        .PWRDWN(1'b0), .RST(tx_reset)
    );
    BUFH bufh_tx_half (.I(txpll_clk0), .O(tx_half_clk));
    BUFH bufh_tx      (.I(txpll_clk1), .O(tx_clk));

    // TX data: K28.5 (RD-, RD+) as 20 raw bits ------------------------------
    reg [19:0] tx_data = 20'd0;
    always @(posedge tx_half_clk)
        tx_data <= {10'b1100000101, 10'b0011111010};

    // GTP channel ------------------------------------------------------------
    wire txresetdone;
    GTPE2_CHANNEL #(
        .ACJTAG_DEBUG_MODE          (1'd0),
        .ACJTAG_MODE                (1'd0),
        .ACJTAG_RESET               (1'd0),
        .ADAPT_CFG0                 (1'd0),
        .ALIGN_COMMA_DOUBLE         ("FALSE"),
        .ALIGN_COMMA_ENABLE         (10'h3ff),
        .ALIGN_COMMA_WORD           (2'd2),
        .ALIGN_MCOMMA_DET           ("TRUE"),
        .ALIGN_MCOMMA_VALUE         (10'd643),
        .ALIGN_PCOMMA_DET           ("TRUE"),
        .ALIGN_PCOMMA_VALUE         (9'd380),
        .CBCC_DATA_SOURCE_SEL       ("ENCODED"),
        .CFOK_CFG                   (43'h49000040e80),
        .CFOK_CFG2                  (6'd32),
        .CFOK_CFG3                  (6'd32),
        .CFOK_CFG4                  (1'd0),
        .CFOK_CFG5                  (1'd0),
        .CFOK_CFG6                  (1'd0),
        .CHAN_BOND_KEEP_ALIGN       ("FALSE"),
        .CHAN_BOND_MAX_SKEW         (1'd1),
        .CHAN_BOND_SEQ_1_1          (1'd0),
        .CHAN_BOND_SEQ_1_2          (1'd0),
        .CHAN_BOND_SEQ_1_3          (1'd0),
        .CHAN_BOND_SEQ_1_4          (1'd0),
        .CHAN_BOND_SEQ_1_ENABLE     (4'd15),
        .CHAN_BOND_SEQ_2_1          (1'd0),
        .CHAN_BOND_SEQ_2_2          (1'd0),
        .CHAN_BOND_SEQ_2_3          (1'd0),
        .CHAN_BOND_SEQ_2_4          (1'd0),
        .CHAN_BOND_SEQ_2_ENABLE     (4'd15),
        .CHAN_BOND_SEQ_2_USE        ("FALSE"),
        .CHAN_BOND_SEQ_LEN          (1'd1),
        .CLK_COMMON_SWING           (1'd0),
        .CLK_CORRECT_USE            ("FALSE"),
        .CLK_COR_KEEP_IDLE          ("FALSE"),
        .CLK_COR_MAX_LAT            (4'd9),
        .CLK_COR_MIN_LAT            (3'd7),
        .CLK_COR_PRECEDENCE         ("TRUE"),
        .CLK_COR_REPEAT_WAIT        (1'd0),
        .CLK_COR_SEQ_1_1            (9'h100),
        .CLK_COR_SEQ_1_2            (1'd0),
        .CLK_COR_SEQ_1_3            (1'd0),
        .CLK_COR_SEQ_1_4            (1'd0),
        .CLK_COR_SEQ_1_ENABLE       (4'd15),
        .CLK_COR_SEQ_2_1            (9'h100),
        .CLK_COR_SEQ_2_2            (1'd0),
        .CLK_COR_SEQ_2_3            (1'd0),
        .CLK_COR_SEQ_2_4            (1'd0),
        .CLK_COR_SEQ_2_ENABLE       (4'd15),
        .CLK_COR_SEQ_2_USE          ("FALSE"),
        .CLK_COR_SEQ_LEN            (1'd1),
        .DEC_MCOMMA_DETECT          ("FALSE"),
        .DEC_PCOMMA_DETECT          ("FALSE"),
        .DEC_VALID_COMMA_ONLY       ("FALSE"),
        .DMONITOR_CFG               (12'd2560),
        .ES_CLK_PHASE_SEL           (1'd0),
        .ES_CONTROL                 (1'd0),
        .ES_ERRDET_EN               ("FALSE"),
        .ES_EYE_SCAN_EN             ("FALSE"),
        .ES_HORZ_OFFSET             (5'd16),
        .ES_PMA_CFG                 (1'd0),
        .ES_PRESCALE                (1'd0),
        .ES_QUALIFIER               (1'd0),
        .ES_QUAL_MASK               (1'd0),
        .ES_SDATA_MASK              (1'd0),
        .ES_VERT_OFFSET             (1'd0),
        .FTS_DESKEW_SEQ_ENABLE      (4'd15),
        .FTS_LANE_DESKEW_CFG        (4'd15),
        .FTS_LANE_DESKEW_EN         ("FALSE"),
        .GEARBOX_MODE               (1'd0),
        .LOOPBACK_CFG               (1'd0),
        .OUTREFCLK_SEL_INV          (2'd3),
        .PCS_PCIE_EN                ("FALSE"),
        .PCS_RSVD_ATTR              (1'd0),
        .PD_TRANS_TIME_FROM_P2      (6'd60),
        .PD_TRANS_TIME_NONE_P2      (6'd60),
        .PD_TRANS_TIME_TO_P2        (7'd100),
        .PMA_LOOPBACK_CFG           (1'd0),
        .PMA_RSV                    (10'd819),
        .PMA_RSV2                   (14'd8256),
        .PMA_RSV3                   (1'd0),
        .PMA_RSV4                   (1'd0),
        .PMA_RSV5                   (1'd0),
        .PMA_RSV6                   (1'd0),
        .PMA_RSV7                   (1'd0),
        .RXBUFRESET_TIME            (1'd1),
        .RXBUF_ADDR_MODE            ("FAST"),
        .RXBUF_EIDLE_HI_CNT         (4'd8),
        .RXBUF_EIDLE_LO_CNT         (1'd0),
        .RXBUF_EN                   ("TRUE"),
        .RXBUF_RESET_ON_CB_CHANGE   ("TRUE"),
        .RXBUF_RESET_ON_COMMAALIGN  ("FALSE"),
        .RXBUF_RESET_ON_EIDLE       ("FALSE"),
        .RXBUF_RESET_ON_RATE_CHANGE ("TRUE"),
        .RXBUF_THRESH_OVFLW         (6'd61),
        .RXBUF_THRESH_OVRD          ("FALSE"),
        .RXBUF_THRESH_UNDFLW        (3'd4),
        .RXCDRFREQRESET_TIME        (1'd1),
        .RXCDRPHRESET_TIME          (1'd1),
        .RXCDR_CFG                  (65'h107fe106001041010),
        .RXCDR_FR_RESET_ON_EIDLE    (1'd0),
        .RXCDR_HOLD_DURING_EIDLE    (1'd0),
        .RXCDR_LOCK_CFG             (4'd9),
        .RXCDR_PH_RESET_ON_EIDLE    (1'd0),
        .RXDLY_CFG                  (5'd31),
        .RXDLY_LCFG                 (6'd48),
        .RXDLY_TAP_CFG              (1'd0),
        .RXGEARBOX_EN               ("FALSE"),
        .RXISCANRESET_TIME          (1'd1),
        .RXLPMRESET_TIME            (4'd15),
        .RXLPM_BIAS_STARTUP_DISABLE (1'd0),
        .RXLPM_CFG                  (3'd6),
        .RXLPM_CFG1                 (1'd0),
        .RXLPM_CM_CFG               (1'd0),
        .RXLPM_GC_CFG               (9'd482),
        .RXLPM_GC_CFG2              (1'd1),
        .RXLPM_HF_CFG               (10'd1008),
        .RXLPM_HF_CFG2              (4'd10),
        .RXLPM_HF_CFG3              (1'd0),
        .RXLPM_HOLD_DURING_EIDLE    (1'd0),
        .RXLPM_INCM_CFG             (1'd0),
        .RXLPM_IPCM_CFG             (1'd1),
        .RXLPM_LF_CFG               (10'd1008),
        .RXLPM_LF_CFG2              (4'd10),
        .RXLPM_OSINT_CFG            (3'd4),
        .RXOOB_CFG                  (3'd6),
        .RXOOB_CLK_CFG              ("PMA"),
        .RXOSCALRESET_TIME          (2'd3),
        .RXOSCALRESET_TIMEOUT       (1'd0),
        .RXOUT_DIV                  (3'd4),
        .RXPCSRESET_TIME            (1'd1),
        .RXPHDLY_CFG                (20'd540704),
        .RXPH_CFG                   (24'hc00002),
        .RXPH_MONITOR_SEL           (1'd0),
        .RXPI_CFG0                  (1'd0),
        .RXPI_CFG1                  (1'd1),
        .RXPI_CFG2                  (1'd1),
        .RXPMARESET_TIME            (2'd3),
        .RXPRBS_ERR_LOOPBACK        (1'd0),
        .RXSLIDE_AUTO_WAIT          (3'd7),
        .RXSLIDE_MODE               ("OFF"),
        .RXSYNC_MULTILANE           (1'd0),
        .RXSYNC_OVRD                (1'd0),
        .RXSYNC_SKIP_DA             (1'd0),
        .RX_BIAS_CFG                (12'd3891),
        .RX_BUFFER_CFG              (1'd0),
        .RX_CLK25_DIV               (3'd5),
        .RX_CLKMUX_EN               (1'd1),
        .RX_CM_SEL                  (1'd1),
        .RX_CM_TRIM                 (1'd0),
        .RX_DATA_WIDTH              (5'd20),
        .RX_DDI_SEL                 (1'd0),
        .RX_DEBUG_CFG               (1'd0),
        .RX_DEFER_RESET_BUF_EN      ("TRUE"),
        .RX_DISPERR_SEQ_MATCH       ("FALSE"),
        .RX_OS_CFG                  (8'd128),
        .RX_SIG_VALID_DLY           (4'd10),
        .RX_XCLK_SEL                ("RXREC"),
        .SAS_MAX_COM                (7'd64),
        .SAS_MIN_COM                (6'd36),
        .SATA_BURST_SEQ_LEN         (3'd5),
        .SATA_BURST_VAL             (3'd4),
        .SATA_EIDLE_VAL             (3'd4),
        .SATA_MAX_BURST             (4'd8),
        .SATA_MAX_INIT              (5'd21),
        .SATA_MAX_WAKE              (3'd7),
        .SATA_MIN_BURST             (3'd4),
        .SATA_MIN_INIT              (4'd12),
        .SATA_MIN_WAKE              (3'd4),
        .SATA_PLL_CFG               ("VCO_3000MHZ"),
        .SHOW_REALIGN_COMMA         ("TRUE"),
        .SIM_RECEIVER_DETECT_PASS   ("TRUE"),
        .SIM_RESET_SPEEDUP          ("FALSE"),
        .SIM_TX_EIDLE_DRIVE_LEVEL   ("X"),
        .SIM_VERSION                ("2.0"),
        .TERM_RCAL_CFG              (15'd16912),
        .TERM_RCAL_OVRD             (1'd0),
        .TRANS_TIME_RATE            (4'd14),
        .TST_RSV                    (1'd0),
        .TXBUF_EN                   ("TRUE"),
        .TXBUF_RESET_ON_RATE_CHANGE ("TRUE"),
        .TXDLY_CFG                  (5'd31),
        .TXDLY_LCFG                 (6'd48),
        .TXDLY_TAP_CFG              (1'd0),
        .TXGEARBOX_EN               ("FALSE"),
        .TXOOB_CFG                  (1'd0),
        .TXOUT_DIV                  (3'd4),
        .TXPCSRESET_TIME            (1'd1),
        .TXPHDLY_CFG                (20'd540704),
        .TXPH_CFG                   (11'd1920),
        .TXPH_MONITOR_SEL           (1'd0),
        .TXPI_CFG0                  (1'd0),
        .TXPI_CFG1                  (1'd0),
        .TXPI_CFG2                  (1'd0),
        .TXPI_CFG3                  (1'd0),
        .TXPI_CFG4                  (1'd0),
        .TXPI_CFG5                  (1'd0),
        .TXPI_GREY_SEL              (1'd0),
        .TXPI_INVSTROBE_SEL         (1'd0),
        .TXPI_PPMCLK_SEL            ("TXUSRCLK2"),
        .TXPI_PPM_CFG               (1'd0),
        .TXPI_SYNFREQ_PPM           (1'd1),
        .TXPMARESET_TIME            (1'd1),
        .TXSYNC_MULTILANE           (1'd0),
        .TXSYNC_OVRD                (1'd0),
        .TXSYNC_SKIP_DA             (1'd0),
        .TX_CLK25_DIV               (3'd5),
        .TX_CLKMUX_EN               (1'd1),
        .TX_DATA_WIDTH              (5'd20),
        .TX_DEEMPH0                 (1'd0),
        .TX_DEEMPH1                 (1'd0),
        .TX_DRIVE_MODE              ("DIRECT"),
        .TX_EIDLE_ASSERT_DELAY      (3'd6),
        .TX_EIDLE_DEASSERT_DELAY    (3'd4),
        .TX_LOOPBACK_DRIVE_HIZ      ("FALSE"),
        .TX_MAINCURSOR_SEL          (1'd0),
        .TX_MARGIN_FULL_0           (7'd78),
        .TX_MARGIN_FULL_1           (7'd73),
        .TX_MARGIN_FULL_2           (7'd69),
        .TX_MARGIN_FULL_3           (7'd66),
        .TX_MARGIN_FULL_4           (7'd64),
        .TX_MARGIN_LOW_0            (7'd70),
        .TX_MARGIN_LOW_1            (7'd68),
        .TX_MARGIN_LOW_2            (7'd66),
        .TX_MARGIN_LOW_3            (7'd64),
        .TX_MARGIN_LOW_4            (7'd64),
        .TX_PREDRIVER_MODE          (1'd0),
        .TX_RXDETECT_CFG            (13'd6194),
        .TX_RXDETECT_REF            (3'd4),
        .TX_XCLK_SEL                ("TXOUT"),
        .UCODEER_CLR                (1'd0),
        .USE_PCS_CLK_PHASE_SEL      (1'd0)
    ) gtp_channel (
        .PLL0CLK(qpll_clk), .PLL0REFCLK(qpll_refclk), .PLL1CLK(1'b0), .PLL1REFCLK(1'b0),
        .GTTXRESET(tx_reset), .TXUSERRDY(txpll_locked), .TXRESETDONE(txresetdone),
        .TXUSRCLK(tx_half_clk), .TXUSRCLK2(tx_half_clk), .TXOUTCLK(txoutclk),
        .TXOUTCLKSEL(3'd2), .TXSYSCLKSEL(2'd0), .TXPD(2'd0), .TXELECIDLE(1'b0),
        .TX8B10BEN(1'b0), .TXCHARISK(4'd0),
        .TXCHARDISPMODE({2'd0, tx_data[19], tx_data[9]}),
        .TXCHARDISPVAL({2'd0, tx_data[18], tx_data[8]}),
        .TXDATA({16'd0, tx_data[17:10], tx_data[7:0]}),
        .TXDIFFCTRL(4'd8), .TXBUFDIFFCTRL(3'd4), .TXDLYBYPASS(1'b1), .TXPIPPMSEL(1'b1),
        .GTPTXP(sfp_txp), .GTPTXN(sfp_txn),
        .GTPRXP(sfp_rxp), .GTPRXN(sfp_rxn), .RXPD(2'd3), .GTRXRESET(1'b1),
        .DRPCLK(sys_clk), .DRPEN(1'b0), .DRPWE(1'b0), .DRPADDR(9'd0), .DRPDI(16'd0),
        .TSTIN(20'hfffff)
    );

    // LED: 125 MHz BUFH domain, once TXRESETDONE -----------------------------
    reg [1:0]  done_sync = 2'd0;
    reg [25:0] blink = 26'd0;
    always @(posedge tx_clk) begin
        done_sync <= {done_sync[0], txresetdone};
        blink     <= blink + 1'b1;
    end
    assign user_led = done_sync[1] & blink[25];
endmodule
