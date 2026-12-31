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
#include <vector>
#include "command.h"
#include "gtest/gtest.h"
#include "nextpnr.h"
#include "uarch/xilinx/xilinx.h"

#define HIMBAECHEL_CONSTIDS "uarch/xilinx/constids.inc"
#include "himbaechel_constids.h"

USING_NEXTPNR_NAMESPACE

// A strip of logic between two transceiver quads has one way out, through two interconnect tiles.  The placer must
// leave it empty: what it would put there cannot be routed.
class XilinxDeadEndTest : public ::testing::Test
{
  protected:
    void load(const std::string &device)
    {
        init_share_dirname();
        chipArgs.device = device;
        ctx = new Context(chipArgs);
        ctx->uarch->init(ctx);
        ctx->late_init();
        xil = reinterpret_cast<XilinxImpl *>(ctx->uarch.get());
    }

    virtual void TearDown() { delete ctx; }

    bool is_interconnect(int x, int y) const
    {
        const bool on_the_grid = x >= 0 && x < ctx->chip_info->width && y >= 0 && y < ctx->chip_info->height;
        if (!on_the_grid)
            return false;
        const std::string type =
                IdString(chip_tile_info(ctx->chip_info, tile_by_xy(ctx->chip_info, x, y)).type_name).str(ctx);
        return type == "INT_L" || type == "INT_R";
    }

    // No interconnect tile in the row beyond the strip, within the reach of any two neighbouring columns of the fabric
    bool row_is_closed_on_both_sides(int x, int y) const
    {
        const int reach = 8;
        for (int d = 3; d <= reach; d++) {
            const bool a_way_out = is_interconnect(x - d, y) || is_interconnect(x + d, y);
            if (a_way_out)
                return false;
        }
        return true;
    }

    // A LUT cell on the first LUT bel of a tile; nullptr if the tile has none
    CellInfo *lut_on(int tile, const char *name, BelId &bel, PlaceStrength strength = STRENGTH_WEAK)
    {
        for (BelId candidate : ctx->getBelsByTile(tile % ctx->chip_info->width, tile / ctx->chip_info->width)) {
            const bool is_a_free_lut = ctx->getBelType(candidate) == id_SLICE_LUTX && ctx->checkBelAvail(candidate);
            if (!is_a_free_lut)
                continue;
            CellInfo *ci = ctx->createCell(ctx->id(name), id_SLICE_LUTX);
            ctx->bindBel(candidate, ci, strength);
            bel = candidate;
            return ci;
        }
        return nullptr;
    }

    // The first logic tile inside, or outside, the strips
    int logic_tile(bool in_a_dead_end) const
    {
        for (int tile = 0; tile < ctx->chip_info->tile_insts.ssize(); tile++) {
            const std::string type = IdString(chip_tile_info(ctx->chip_info, tile).type_name).str(ctx);
            const bool is_the_one = type.rfind("CLB", 0) == 0 && xil->dead_end_tile.at(tile) == in_a_dead_end;
            if (is_the_one)
                return tile;
        }
        return -1;
    }

    void tag_cells()
    {
        ctx->assignArchInfo();
        xil->assign_cell_tags();
        xil->cell_tags_set = true;
    }

    ArchArgs chipArgs;
    Context *ctx = nullptr;
    XilinxImpl *xil = nullptr;
};

TEST_F(XilinxDeadEndTest, a_device_with_no_strip_between_holes_has_no_dead_end)
{
    load("xc7a50tcsg324-1");
    ASSERT_TRUE(xil->dead_end_tile.empty());
}

// On the xc7a200t the two pairs of transceiver quads, at the top and at the bottom, leave a column of logic between
// them: 50 tiles each.  The suite is named after the die: the CI builds no chipdb for it.
class XilinxDeadEndA200tTest : public XilinxDeadEndTest
{
  protected:
    virtual void SetUp() { load("xc7a200tfbg484-2"); }
};

TEST_F(XilinxDeadEndA200tTest, the_two_strips_between_the_quads_are_dead_ends)
{
    ASSERT_FALSE(xil->dead_end_tile.empty());
    int logic_tiles = 0, interconnect_tiles = 0;
    for (int tile = 0; tile < ctx->chip_info->tile_insts.ssize(); tile++) {
        const bool is_dead_end = xil->dead_end_tile.at(tile);
        if (!is_dead_end)
            continue;
        const int x = tile % ctx->chip_info->width, y = tile / ctx->chip_info->width;
        const std::string type = IdString(chip_tile_info(ctx->chip_info, tile).type_name).str(ctx);
        logic_tiles += type.rfind("CLB", 0) == 0;
        const bool here = is_interconnect(x, y);
        interconnect_tiles += here;
        // in its row there is no interconnect beyond the strip, on either side
        if (here)
            ASSERT_TRUE(row_is_closed_on_both_sides(x, y)) << "X" << x << "Y" << y;
    }
    ASSERT_EQ(logic_tiles, 100);
    ASSERT_EQ(interconnect_tiles, 200);
}

TEST_F(XilinxDeadEndA200tTest, the_placer_cannot_put_a_cell_in_a_dead_end)
{
    BelId dead_bel, open_bel;
    CellInfo *in_dead_end = lut_on(logic_tile(true), "in_dead_end", dead_bel);
    CellInfo *in_the_open = lut_on(logic_tile(false), "in_the_open", open_bel);
    ASSERT_NE(in_dead_end, nullptr);
    ASSERT_NE(in_the_open, nullptr);
    tag_cells();
    ASSERT_FALSE(ctx->isBelLocationValid(dead_bel));
    ASSERT_TRUE(ctx->isBelLocationValid(open_bel));
}

// A cell with a LOC, or one the packer fixes, is bound before the placer runs and has no BEL attribute.
TEST_F(XilinxDeadEndA200tTest, a_cell_fixed_in_a_dead_end_before_the_placer_stays)
{
    BelId bel;
    CellInfo *ci = lut_on(logic_tile(true), "fixed", bel, STRENGTH_LOCKED);
    ASSERT_NE(ci, nullptr);
    tag_cells();
    ASSERT_EQ(ci->attrs.count(id_BEL), 0u);
    ASSERT_TRUE(ctx->isBelLocationValid(bel));
}

// The placer takes the rest of a cluster to where the BEL of its root puts it: a carry chain with a BEL on one CARRY4,
// a LUT with a BEL and the flip-flop packed with it.  Only the root has the attribute.
TEST_F(XilinxDeadEndA200tTest, a_cluster_whose_root_the_design_places_in_a_dead_end_is_legal_there)
{
    const int tile = logic_tile(true);
    CellInfo *root = ctx->createCell(ctx->id("root"), id_CARRY4);
    CellInfo *member = ctx->createCell(ctx->id("member"), id_CARRY4);
    const Loc at(tile % ctx->chip_info->width, tile / ctx->chip_info->width + 1, BEL_CARRY4);
    const BelId root_bel = ctx->getBelByLocation(at);
    ASSERT_NE(root_bel, BelId());
    ASSERT_EQ(ctx->getBelType(root_bel), id_CARRY4);
    root->cluster = member->cluster = root->name;
    root->constr_abs_z = member->constr_abs_z = true;
    root->constr_z = member->constr_z = BEL_CARRY4;
    member->constr_y = -1;
    root->constr_children.push_back(member);
    root->attrs[id_BEL] = ctx->getBelName(root_bel).str(ctx);
    std::vector<std::pair<CellInfo *, BelId>> placement;
    ASSERT_TRUE(ctx->getClusterPlacement(root->cluster, root_bel, placement));
    ASSERT_EQ(placement.size(), 2u);
    for (auto &p : placement)
        ctx->bindBel(p.second, p.first, STRENGTH_USER);
    tag_cells();
    ASSERT_EQ(member->attrs.count(id_BEL), 0u);
    ASSERT_TRUE(xil->dead_end_tile.at(member->bel.tile));
    ASSERT_TRUE(ctx->isBelLocationValid(root->bel));
    ASSERT_TRUE(ctx->isBelLocationValid(member->bel));
}

// The clock spine crosses the strips, and with it the horizontal clock buffers of those clock regions.  The clock
// network reaches them, not the way out of the strip: the placer can use them.
TEST_F(XilinxDeadEndA200tTest, the_clock_buffers_in_the_rows_of_a_dead_end_are_free_for_the_placer)
{
    int buffers = 0;
    for (BelId bel : ctx->getBels()) {
        const bool is_a_clock_buffer_in_a_strip =
                ctx->getBelType(bel) == id_BUFHCE_BUFHCE && xil->dead_end_tile.at(bel.tile);
        if (!is_a_clock_buffer_in_a_strip)
            continue;
        CellInfo *ci = ctx->createCell(ctx->idf("bufh%d", buffers++), id_BUFHCE_BUFHCE);
        ctx->bindBel(bel, ci, STRENGTH_WEAK);
        ASSERT_TRUE(ctx->isBelLocationValid(bel));
    }
    ASSERT_EQ(buffers, 48);
}
