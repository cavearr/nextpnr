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

#include "command.h"
#include "gtest/gtest.h"
#include "nextpnr.h"

USING_NEXTPNR_NAMESPACE

// The router binds its pips in the fast mode, where bindPip does not update the load and drive tables of
// getPipDelay. Leaving the fast mode must rebuild them from the routed nets, or every delay read after routing
// (the SDF, a timing analysis) misses the load of the route.
class XilinxPipDelayTest : public ::testing::Test
{
  protected:
    virtual void SetUp() { init_share_dirname(); }
};

TEST_F(XilinxPipDelayTest, leaving_fast_mode_rebuilds_load_tables)
{
    ArchArgs chipArgs;
    chipArgs.device = "xc7a50tcsg324-1";
    Context ctx(chipArgs);
    ctx.uarch->init(&ctx);
    ctx.late_init();

    // A pip with an input capacitance, so binding it loads its source wire
    PipId loaded;
    for (auto pip : ctx.getPips()) {
        const PipTimingPOD *tmg = ctx.get_pip_timing(chip_pip_info(ctx.chip_info, pip));
        const bool has_in_cap = tmg != nullptr && tmg->in_cap.slow_max > 0;
        if (has_in_cap) {
            loaded = pip;
            break;
        }
    }
    ASSERT_NE(loaded, PipId());
    const PipTimingPOD *tmg = ctx.get_pip_timing(chip_pip_info(ctx.chip_info, loaded));
    WireId src = ctx.getPipSrcWire(loaded), dst = ctx.getPipDstWire(loaded);

    NetInfo *net = ctx.createNet(ctx.id("routed"));
    ctx.set_fast_pip_delays(true);
    ctx.bindWire(src, net, STRENGTH_WEAK);
    ctx.bindPip(loaded, net, STRENGTH_WEAK);
    EXPECT_EQ(ctx.load_cap.count(src), 0u);

    ctx.set_fast_pip_delays(false);
    ASSERT_EQ(ctx.load_cap.count(src), 1u);
    EXPECT_EQ(ctx.load_cap.at(src), uint64_t(tmg->in_cap.slow_max));
    ASSERT_EQ(ctx.drive_res.count(dst), 1u);
    EXPECT_EQ(ctx.drive_res.at(dst), uint64_t(tmg->out_res.slow_max));
}
