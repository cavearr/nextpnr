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

#include <cstdlib>
#include <string>
#include <vector>
#include "command.h"
#include "gtest/gtest.h"
#include "nextpnr.h"
#include "placer1.h"
#include "uarch/xilinx/xilinx.h"

#define HIMBAECHEL_CONSTIDS "uarch/xilinx/constids.inc"
#include "himbaechel_constids.h"

USING_NEXTPNR_NAMESPACE

// Refinement tries bels up to three tiles away, so a cell that legalisation took far from its nets stays there when all
// of those are taken. With wantedMoves it also tries the place its nets want.  The case: a flip-flop, or a LUT with its
// flip-flop, behind a wall of others that cannot move, and what it connects to on the other side of the device.
class XilinxPlacerRefineTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        init_share_dirname();
        ArchArgs chipArgs;
        chipArgs.device = "xc7a50tcsg324-1";
        ctx = new Context(chipArgs);
        ctx->uarch->init(ctx);
        ctx->late_init();
        xil = reinterpret_cast<XilinxImpl *>(ctx->uarch.get());
        ctx->settings[ctx->id("timing_driven")] = Property(1, 1);
        ctx->settings[ctx->id("target_freq")] = std::to_string(100e6);
        clock = ctx->createNet(ctx->id("clock"));
    }

    void TearDown() override { delete ctx; }

    CellInfo *flip_flop(const std::string &name, NetInfo *d)
    {
        CellInfo *ff = ctx->createCell(ctx->id(name), id_SLICE_FFX);
        for (auto p : {id_D, id_CK, id_CE, id_SR})
            ff->addInput(p);
        ff->addOutput(id_Q);
        ff->attrs[id_X_ORIG_TYPE] = Property("FDRE");
        ff->connectPort(id_D, d);
        const bool is_in_the_case = d != nullptr || name == "source";
        if (is_in_the_case)
            ff->connectPort(id_CK, clock);
        ff->connectPort(id_Q, ctx->createNet(ctx->id(name + "_q")));
        return ff;
    }

    CellInfo *lut1(const std::string &name, NetInfo *a)
    {
        CellInfo *lut = ctx->createCell(ctx->id(name), id_SLICE_LUTX);
        lut->addInput(id_A1);
        lut->addOutput(id_O6);
        lut->params[id_INIT] = Property(1, 2);
        lut->attrs[id_X_ORIG_TYPE] = std::string("LUT1");
        lut->connectPort(id_A1, a);
        lut->connectPort(id_O6, ctx->createNet(ctx->id(name + "_o")));
        return lut;
    }

    static int tiles_between(Loc a, Loc b) { return std::abs(a.x - b.x) + std::abs(a.y - b.y); }

    // Places the case, refines, and gives how far from its nets the cell ends, in tiles
    int refined_distance(bool with_lut, bool wanted_moves)
    {
        CellInfo *source = flip_flop("source", nullptr);
        CellInfo *lut = with_lut ? lut1("lut", source->getPort(id_Q)) : nullptr;
        CellInfo *moved = flip_flop("moved", with_lut ? lut->getPort(id_O6) : source->getPort(id_Q));
        std::vector<CellInfo *> fixed{source, flip_flop("reader0", moved->getPort(id_Q)),
                                      flip_flop("reader1", moved->getPort(id_Q))};

        // the first and the last logic tile of the grid, and the flip-flops near the last one
        std::vector<BelId> ffs;
        for (BelId bel : ctx->getBels()) {
            const bool is_ff = ctx->getBelType(bel) == id_SLICE_FFX;
            if (is_ff)
                ffs.push_back(bel);
        }
        const Loc home = ctx->getBelLocation(ffs.front()), away = ctx->getBelLocation(ffs.back());
        EXPECT_GT(tiles_between(home, away), 40);
        const Loc moved_loc(away.x, away.y, BEL_FF);
        std::vector<std::pair<BelId, CellInfo *>> wall;
        for (BelId bel : ffs) {
            const Loc loc = ctx->getBelLocation(bel);
            const bool is_near = std::abs(loc.x - away.x) <= 6 && std::abs(loc.y - away.y) <= 6;
            const bool is_in_its_tile = loc.x == moved_loc.x && loc.y == moved_loc.y;
            if (is_near && !is_in_its_tile)
                wall.emplace_back(bel, flip_flop("wall" + std::to_string(wall.size()), nullptr));
        }
        if (with_lut) {
            lut->cluster = moved->cluster = lut->name;
            lut->constr_children.push_back(moved);
            lut->constr_abs_z = moved->constr_abs_z = false;
            moved->constr_z = BEL_FF - BEL_6LUT;
        }
        ctx->assignArchInfo();
        xil->assign_cell_tags();
        xil->cell_tags_set = true;

        for (size_t i = 0; i < fixed.size(); i++)
            ctx->bindBel(ctx->getBelByLocation(Loc(home.x, home.y, (int(i) << 4) | BEL_FF)), fixed.at(i),
                         STRENGTH_LOCKED);
        for (auto &w : wall)
            ctx->bindBel(w.first, w.second, STRENGTH_LOCKED);
        ctx->bindBel(ctx->getBelByLocation(moved_loc), moved, with_lut ? STRENGTH_STRONG : STRENGTH_WEAK);
        if (with_lut)
            ctx->bindBel(ctx->getBelByLocation(Loc(away.x, away.y, BEL_6LUT)), lut, STRENGTH_STRONG);

        Placer1Cfg cfg(ctx);
        cfg.wantedMoves = wanted_moves;
        EXPECT_TRUE(placer1_refine(ctx, cfg));
        if (with_lut) {
            const Loc a = ctx->getBelLocation(lut->bel), b = ctx->getBelLocation(moved->bel);
            EXPECT_EQ(tiles_between(a, b), 0);
            EXPECT_EQ(b.z - a.z, BEL_FF - BEL_6LUT);
        }
        return tiles_between(ctx->getBelLocation(moved->bel), home);
    }

    Context *ctx;
    XilinxImpl *xil;
    NetInfo *clock; // with it the paths have a timing cost
};

TEST_F(XilinxPlacerRefineTest, by_default_a_cell_behind_a_wall_stays_there)
{
    EXPECT_GT(refined_distance(false, false), 40);
}

TEST_F(XilinxPlacerRefineTest, with_wanted_moves_it_goes_to_its_nets) { EXPECT_LE(refined_distance(false, true), 3); }

TEST_F(XilinxPlacerRefineTest, and_so_does_a_lut_with_its_flip_flop) { EXPECT_LE(refined_distance(true, true), 3); }
