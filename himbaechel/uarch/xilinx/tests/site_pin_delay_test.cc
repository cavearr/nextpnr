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

#include <vector>
#include "command.h"
#include "gtest/gtest.h"
#include "nextpnr.h"
#include "uarch/xilinx/extra_data.h"
#define HIMBAECHEL_CONSTIDS "uarch/xilinx/constids.inc"
#include "himbaechel_constids.h"

USING_NEXTPNR_NAMESPACE

// The pips into a LUT's inputs carry the delay X-Ray gives each physical site pin: from hundreds of ps on A1 to a
// few on A6 (the generator's site_pin_timing). With the 20 ps stub on every site pip the router cannot tell them apart.
class XilinxSitePinDelayTest : public ::testing::Test
{
  protected:
    virtual void SetUp()
    {
        init_share_dirname();
        chipArgs.device = "xc7a50tcsg324-1";
        ctx = new Context(chipArgs);
        ctx->uarch->init(ctx);
        ctx->late_init();
    }

    virtual void TearDown() { delete ctx; }

    // The delay of the permutation pip into this site wire from each physical pin (1 to 6), -1 where there is none.
    std::vector<delay_t> delay_by_physical_pin(WireId logical_input) const
    {
        std::vector<delay_t> delays(7, -1);
        for (PipId pip : ctx->getPipsUphill(logical_input)) {
            const auto &pip_data = chip_pip_info(ctx->chip_info, pip);
            const bool is_permutation = pip_data.flags == PIP_LUT_PERMUTATION;
            if (!is_permutation)
                continue;
            const auto &extra = *reinterpret_cast<const XlnxPipExtraDataPOD *>(pip_data.extra_data.get());
            const int physical = ((extra.pip_config >> 4) & 0xF) + 1;
            delays.at(physical) = ctx->getPipDelay(pip).maxDelay();
        }
        return delays;
    }

    ArchArgs chipArgs;
    Context *ctx;
};

TEST_F(XilinxSitePinDelayTest, lut_input_pips_carry_the_physical_pin_delay)
{
    int clb = -1;
    const int ntiles = ctx->chip_info->width * ctx->chip_info->height;
    for (int tile = 0; tile < ntiles && clb < 0; tile++) {
        const bool is_clbll = IdString(chip_tile_info(ctx->chip_info, tile).type_name).str(ctx) == "CLBLL_L";
        if (is_clbll)
            clb = tile;
    }
    ASSERT_GE(clb, 0);
    const int x = clb % ctx->chip_info->width, y = clb / ctx->chip_info->width;
    // The A 6-LUT of the tile's first slice
    BelId lut6 = ctx->getBelByLocation(Loc(x, y, BEL_6LUT));
    ASSERT_NE(lut6, BelId());

    const std::vector<delay_t> into_a1 = delay_by_physical_pin(ctx->getBelPinWire(lut6, id_A1));
    const std::vector<delay_t> into_a2 = delay_by_physical_pin(ctx->getBelPinWire(lut6, id_A2));
    const std::vector<delay_t> into_a6 = delay_by_physical_pin(ctx->getBelPinWire(lut6, id_A6));
    for (int pin = 1; pin <= 5; pin++) {
        ASSERT_GE(into_a1.at(pin), 0);
        // The delay is the physical pin's, whichever logical input the pip leads to
        EXPECT_EQ(into_a1.at(pin), into_a2.at(pin));
    }
    ASSERT_GE(into_a6.at(6), 0);
    // A1 is the slowest pin of a LUT, A6 the fastest
    EXPECT_GT(into_a1.at(1), into_a1.at(5));
    EXPECT_GT(into_a1.at(5), into_a6.at(6));
}
