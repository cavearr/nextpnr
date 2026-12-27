/*
 *  nextpnr -- Next Generation Place and Route
 *
 *  Copyright (C) 2026  nextpnr contributors
 *
 *  Permission to use, copy, modify, and/or distribute this software for any
 *  purpose with or without fee is hereby granted, provided that the above
 *  copyright notice and this permission notice appear in all copies.
 *
 *  THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 *  WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 *  MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 *  ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 *  WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 *  ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 *  OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 *
 */

#include <string>
#include "command.h"
#include "gtest/gtest.h"
#include "nextpnr.h"
#include "uarch/xilinx/xilinx.h"

#define HIMBAECHEL_CONSTIDS "uarch/xilinx/constids.inc"
#include "himbaechel_constids.h"

USING_NEXTPNR_NAMESPACE

// The PCIe hard block's inputs go through the PCIE_INT_INTERFACE input delay wherever prjxray-db can program it
// (XilinxImpl::init_pcie_input_delay).  xc7a50t has one PCIe block; its PCIE_INT_INTERFACE_L tiles are enough.
class XilinxPcieInputDelayTest : public ::testing::Test
{
  protected:
    virtual void SetUp()
    {
        init_share_dirname();
        chipArgs.device = "xc7a50tcsg324-1";
        ctx = new Context(chipArgs);
        ctx->uarch->init(ctx);
        ctx->late_init();
        xil = reinterpret_cast<XilinxImpl *>(ctx->uarch.get());
    }

    virtual void TearDown() { delete ctx; }

    void set_option(const char *name, const char *value)
    {
        ctx->args.options.insert(
                std::make_pair(std::string(name), po::variable_value(boost::any(std::string(value)), false)));
    }

    // The pip src -> dst of the first PCIE_INT_INTERFACE_L tile, by wire name
    PipId pcie_l_pip(const std::string &src, const std::string &dst) const
    {
        for (int tile = 0; tile < ctx->chip_info->tile_insts.ssize(); tile++) {
            const auto &tt = ctx->chip_info->tile_types[ctx->chip_info->tile_insts[tile].type];
            if (IdString(tt.type_name).str(ctx) != "PCIE_INT_INTERFACE_L")
                continue;
            for (int i = 0; i < tt.pips.ssize(); i++) {
                const auto &pd = tt.pips[i];
                if (IdString(tt.wires[pd.src_wire].name).str(ctx) == src &&
                    IdString(tt.wires[pd.dst_wire].name).str(ctx) == dst)
                    return PipId(tile, i);
            }
            return PipId();
        }
        return PipId();
    }

    std::string imux(int n) const { return "PCIE_INT_INTERFACE_IMUX_L" + std::to_string(n); }
    std::string delay(int n) const { return "PCIE_INT_INTERFACE_IMUX_L_DELAY" + std::to_string(n); }
    std::string out(int n) const { return "PCIE_INT_INTERFACE_IMUX_L_OUT" + std::to_string(n); }

    ArchArgs chipArgs;
    Context *ctx;
    XilinxImpl *xil;
};

// Input 0 has a bit for DELAY0 -> OUT0: the direct pip is refused, the delayed leg is open.
TEST_F(XilinxPcieInputDelayTest, delayable_input_takes_the_delay)
{
    PipId direct = pcie_l_pip(imux(0), out(0));
    PipId into_delay = pcie_l_pip(imux(0), delay(0));
    PipId delay_leg = pcie_l_pip(delay(0), out(0));
    ASSERT_NE(direct, PipId());
    ASSERT_NE(into_delay, PipId());
    ASSERT_NE(delay_leg, PipId());
    EXPECT_FALSE(ctx->checkPipAvail(direct));
    EXPECT_TRUE(ctx->checkPipAvail(into_delay));
    EXPECT_TRUE(ctx->checkPipAvail(delay_leg));
}

// Input 21 has no bit for DELAY21 -> OUT21 in prjxray-db (prjxray #89, artix7 L n = 21-31 and 40-47): the delayed
// leg cannot be programmed, so the direct pip stays the way in.  If a later prjxray-db solves it, pick another n.
TEST_F(XilinxPcieInputDelayTest, undelayable_input_keeps_the_direct_pip)
{
    PipId direct = pcie_l_pip(imux(21), out(21));
    PipId delay_leg = pcie_l_pip(delay(21), out(21));
    ASSERT_NE(direct, PipId());
    ASSERT_NE(delay_leg, PipId());
    EXPECT_FALSE(ctx->checkPipAvail(delay_leg));
    EXPECT_TRUE(ctx->checkPipAvail(direct));
}

// The receive side of the PIPE (PIPERX*) runs at up to 250 MHz and goes in directly, as Vivado routes it.  The inputs
// on the user's side keep the delay.
TEST_F(XilinxPcieInputDelayTest, the_pipe_inputs_stay_direct)
{
    auto refused = [&]() {
        int count = 0;
        for (int tile = 0; tile < ctx->chip_info->tile_insts.ssize(); tile++) {
            const auto &tt = ctx->chip_info->tile_types[ctx->chip_info->tile_insts[tile].type];
            const bool is_interface = IdString(tt.type_name).str(ctx).find("PCIE_INT_INTERFACE") == 0;
            if (!is_interface)
                continue;
            for (int i = 0; i < tt.pips.ssize(); i++) {
                const std::string src = IdString(tt.wires[tt.pips[i].src_wire].name).str(ctx);
                const std::string dst = IdString(tt.wires[tt.pips[i].dst_wire].name).str(ctx);
                const bool is_from_the_fabric = src.find("DELAY") == std::string::npos;
                const bool is_direct = is_from_the_fabric && dst.find("_OUT") != std::string::npos;
                count += is_direct && !ctx->checkPipAvail(PipId(tile, i));
            }
        }
        return count;
    };
    CellInfo *pcie = ctx->createCell(ctx->id("pcie"), id_PCIE_2_1_PCIE_2_1);
    for (BelId bel : ctx->getBels()) {
        const bool is_pcie_bel = ctx->getBelType(bel) == id_PCIE_2_1_PCIE_2_1;
        if (is_pcie_bel)
            pcie->bel = bel;
    }
    ASSERT_NE(pcie->bel, BelId());
    auto add_input = [&](const char *name) {
        pcie->addInput(ctx->id(name));
        pcie->cell_bel_pins[ctx->id(name)].push_back(ctx->id(name));
    };
    const int all = refused();
    EXPECT_GT(all, 0);
    add_input("TRNTD0");
    add_input("TRNTSOF");
    xil->choose_pcie_delayed_inputs();
    EXPECT_EQ(refused(), all);
    add_input("PIPERX0DATA0");
    add_input("PIPERX0PHYSTATUS");
    xil->choose_pcie_delayed_inputs();
    EXPECT_EQ(refused(), all - 2);
}

// With no PCIe block in the design nothing is refused: a pip less would move the routes of a design that has none.
TEST_F(XilinxPcieInputDelayTest, a_design_without_the_block_keeps_its_pips)
{
    PipId direct = pcie_l_pip(imux(0), out(0));
    ASSERT_NE(direct, PipId());
    xil->choose_pcie_delayed_inputs();
    EXPECT_TRUE(ctx->checkPipAvail(direct));
}

// -o pcie-input-delay=0 gives the direct pips back.
TEST_F(XilinxPcieInputDelayTest, option_off_keeps_the_direct_pip)
{
    set_option("pcie-input-delay", "0");
    xil->init_pcie_input_delay();
    PipId direct = pcie_l_pip(imux(0), out(0));
    ASSERT_NE(direct, PipId());
    EXPECT_TRUE(ctx->checkPipAvail(direct));
}
