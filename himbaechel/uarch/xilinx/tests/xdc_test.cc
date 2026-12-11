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

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "command.h"
#include "gtest/gtest.h"
#include "log.h"
#include "nextpnr.h"
#include "uarch/xilinx/xilinx.h"
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

USING_NEXTPNR_NAMESPACE

static int process_id()
{
#ifdef _WIN32
    return _getpid();
#else
    return getpid();
#endif
}

// create_clock in the XDC reader, on a Context of the xc7a50t with a net clk to constrain
class XilinxXdcTest : public ::testing::Test
{
  protected:
    virtual void SetUp()
    {
        init_share_dirname();
        chipArgs.device = "xc7a50tcsg324-1";
        ctx = new Context(chipArgs);
        ctx->uarch->init(ctx);
        ctx->late_init();
        clk = ctx->createNet(ctx->id("clk"));
    }

    virtual void TearDown()
    {
        std::remove(filename.c_str());
        delete ctx;
    }

    // Reads the constraints from a file, as -o xdc= does
    void parse(const std::string &constraints)
    {
        {
            std::ofstream out(filename);
            out << constraints;
        }
        static_cast<XilinxImpl *>(ctx->uarch.get())->parse_xdc(filename);
    }

    ArchArgs chipArgs;
    Context *ctx;
    NetInfo *clk;
    // one file per process: a test binary of another build may run at the same time
    const std::string filename = ::testing::TempDir() + "nextpnr_xdc_test_" + std::to_string(process_id()) + ".xdc";
};

// A negative period was applied to the net, and the timing analysis overflowed on N-1 periods of a multicycle path
TEST_F(XilinxXdcTest, a_negative_clock_period_is_an_error)
{
    EXPECT_THROW(parse("create_clock -period -10.000 [get_nets clk]\n"), log_execution_error_exception);
    EXPECT_EQ(clk->clkconstr.get(), nullptr);
}

TEST_F(XilinxXdcTest, a_clock_period_of_zero_is_an_error)
{
    EXPECT_THROW(parse("create_clock -period 0 [get_nets clk]\n"), log_execution_error_exception);
    EXPECT_EQ(clk->clkconstr.get(), nullptr);
}

// std::stod reads "nan" and "inf" as numbers, and converting either to a delay was undefined
TEST_F(XilinxXdcTest, a_clock_period_of_nan_is_an_error)
{
    EXPECT_THROW(parse("create_clock -period nan [get_nets clk]\n"), log_execution_error_exception);
    EXPECT_EQ(clk->clkconstr.get(), nullptr);
}

TEST_F(XilinxXdcTest, an_infinite_clock_period_is_an_error)
{
    EXPECT_THROW(parse("create_clock -period inf [get_nets clk]\n"), log_execution_error_exception);
    EXPECT_EQ(clk->clkconstr.get(), nullptr);
}

TEST_F(XilinxXdcTest, a_positive_clock_period_constrains_the_net)
{
    parse("create_clock -period 10.000 [get_nets clk]\n");
    ASSERT_NE(clk->clkconstr.get(), nullptr);
    EXPECT_EQ(clk->clkconstr->period.minDelay(), 10000);
    EXPECT_EQ(clk->clkconstr->high.minDelay(), 5000);
    EXPECT_EQ(clk->clkconstr->low.minDelay(), 5000);
}

// A backslash at the end of a line continues the command on the next line, as Tcl and Vivado read it. Each line was
// a command of its own: the first one took the backslash as its target. A message names the line a command starts on.
TEST_F(XilinxXdcTest, a_backslash_continues_the_command_on_the_next_line)
{
    CellInfo *a = ctx->createCell(ctx->id("a"), ctx->id("$nextpnr_ibuf"));
    std::ostringstream warnings;
    log_streams.push_back(std::make_pair(&warnings, LogLevel::WARNING_MSG));
    EXPECT_NO_THROW(parse("create_clock -period 10.000 \\\n"
                          "    [get_nets clk]\n"
                          "set_property -dict {PACKAGE_PIN E3 \\\r\n"
                          "    IOSTANDARD LVCMOS33} \\\r\n"
                          "    [get_ports a]\n"
                          "\n"
                          "no_such_command \\\n"
                          "    x\n"));
    log_streams.pop_back();
    ASSERT_NE(clk->clkconstr.get(), nullptr);
    EXPECT_EQ(clk->clkconstr->period.minDelay(), 10000);
    EXPECT_EQ(a->attrs.at(ctx->id("PACKAGE_PIN")).as_string(), "E3");
    EXPECT_EQ(a->attrs.at(ctx->id("IOSTANDARD")).as_string(), "LVCMOS33");
    EXPECT_NE(warnings.str().find("ignoring unsupported XDC command 'no_such_command' (on line 7)"), std::string::npos)
            << warnings.str();
}

TEST_F(XilinxXdcTest, a_backslash_on_the_last_line_ends_the_command)
{
    EXPECT_NO_THROW(parse("create_clock -period 8.000 [get_nets clk] \\\n"));
    ASSERT_NE(clk->clkconstr.get(), nullptr);
    EXPECT_EQ(clk->clkconstr->period.minDelay(), 8000);
}

// A backslash at the end of a comment makes the next line comment too, also after a ';' and on a continued command:
// Vivado does not apply it. The reader cut the comment first, never saw the backslash, and took the next line for a
// command.
TEST_F(XilinxXdcTest, a_comment_that_ends_in_a_backslash_goes_on_to_the_next_line)
{
    NetInfo *clk2 = ctx->createNet(ctx->id("clk2"));
    NetInfo *clk3 = ctx->createNet(ctx->id("clk3"));
    std::ostringstream warnings;
    log_streams.push_back(std::make_pair(&warnings, LogLevel::WARNING_MSG));
    bool threw = false;
    try {
        parse("# 100 MHz \\\n"
              "create_clock -period 5.000 [get_nets clk]\n"
              "create_clock -period 8.000 \\\n"
              "    [get_nets clk2] ;# 125 MHz \\\r\n"
              "create_clock -period 6.000 [get_nets clk]\r\n"
              "create_clock -period 10.000 [get_nets clk3]\n"
              "no_such_command\n");
    } catch (const log_execution_error_exception &) {
        threw = true;
    }
    log_streams.pop_back();
    EXPECT_FALSE(threw) << warnings.str();
    EXPECT_EQ(clk->clkconstr.get(), nullptr);
    ASSERT_NE(clk2->clkconstr.get(), nullptr);
    EXPECT_EQ(clk2->clkconstr->period.minDelay(), 8000);
    ASSERT_NE(clk3->clkconstr.get(), nullptr);
    EXPECT_EQ(clk3->clkconstr->period.minDelay(), 10000);
    EXPECT_NE(warnings.str().find("ignoring unsupported XDC command 'no_such_command' (on line 7)"), std::string::npos)
            << warnings.str();
}

// A backslash before a # escapes it. The reader cuts the line at that #, and the backslash it left at the end of the
// line joined the next command to this one. Vivado reads the two lines as two commands.
TEST_F(XilinxXdcTest, an_escaped_hash_does_not_continue_the_line)
{
    ctx->createCell(ctx->id("a"), ctx->id("$nextpnr_ibuf"));
    std::ostringstream warnings;
    log_streams.push_back(std::make_pair(&warnings, LogLevel::WARNING_MSG));
    bool threw = false;
    try {
        parse("set_property IOSTANDARD LVCMOS33 [get_ports a\\#1]\n"
              "create_clock -period 10.000 [get_nets clk]\n");
    } catch (const log_execution_error_exception &) {
        threw = true;
    }
    log_streams.pop_back();
    EXPECT_FALSE(threw) << warnings.str();
    ASSERT_NE(clk->clkconstr.get(), nullptr);
    EXPECT_EQ(clk->clkconstr->period.minDelay(), 10000);
}

// Vivado takes any backslash at the end of a line as a continuation, also where Tcl reads an escaped backslash (the
// second of two) or a backslash (the last character of the file): the line after "set dir C:\\boards\\" is part of
// that command, the line after a comment that ends that way is comment, and the last command is read without its
// backslash.
TEST_F(XilinxXdcTest, any_backslash_at_the_end_of_a_line_continues_it_as_in_vivado)
{
    NetInfo *clk2 = ctx->createNet(ctx->id("clk2"));
    NetInfo *clk3 = ctx->createNet(ctx->id("clk3"));
    std::ostringstream warnings;
    log_streams.push_back(std::make_pair(&warnings, LogLevel::WARNING_MSG));
    bool threw = false;
    try {
        parse("set dir C:\\\\boards\\\\\n"
              "create_clock -period 5.000 [get_nets clk2]\n"
              "# in C:\\\\boards\\\\\n"
              "create_clock -period 6.000 [get_nets clk3]\n"
              "create_clock -period 10.000 [get_nets clk] \\");
    } catch (const log_execution_error_exception &) {
        threw = true;
    }
    log_streams.pop_back();
    EXPECT_FALSE(threw) << warnings.str();
    EXPECT_EQ(clk2->clkconstr.get(), nullptr);
    EXPECT_EQ(clk3->clkconstr.get(), nullptr);
    ASSERT_NE(clk->clkconstr.get(), nullptr);
    EXPECT_EQ(clk->clkconstr->period.minDelay(), 10000);
}

// The backslash, the newline and the spaces and tabs that start the next line are one space, also inside braces, as
// Tcl and Vivado read them. The reader kept the indentation: a value split over two lines was another value than on
// one line.
TEST_F(XilinxXdcTest, a_continued_line_loses_its_indentation)
{
    CellInfo *lut = ctx->createCell(ctx->id("lut"), ctx->id("LUT2"));
    parse("set_property LOCK_PINS {I0:A6\\\n"
          "    \tI1:A5} [get_cells lut]\n");
    EXPECT_EQ(lut->attrs.at(ctx->id("LOCK_PINS")).as_string(), "I0:A6 I1:A5");
}

// Vivado's PULLUP/PULLDOWN/KEEPER TRUE on a port: the pull resistor the bitstream writer reads
// from PULLTYPE. Without it, an open-drain bus with no external pull-up (I2C) floated.
TEST_F(XilinxXdcTest, pullup_true_selects_the_pull_up)
{
    CellInfo *sda = ctx->createCell(ctx->id("sda"), ctx->id("$nextpnr_iobuf"));
    parse("set_property PULLUP TRUE [get_ports sda]\n");
    ASSERT_EQ(sda->attrs.count(ctx->id("PULLTYPE")), 1U);
    EXPECT_EQ(sda->attrs.at(ctx->id("PULLTYPE")).as_string(), "PULLUP");
}

TEST_F(XilinxXdcTest, pulldown_and_keeper_in_a_dict_select_their_pull)
{
    CellInfo *a = ctx->createCell(ctx->id("a"), ctx->id("$nextpnr_ibuf"));
    CellInfo *b = ctx->createCell(ctx->id("b"), ctx->id("$nextpnr_ibuf"));
    parse("set_property -dict {PULLDOWN true IOSTANDARD LVCMOS33} [get_ports a]\n"
          "set_property KEEPER 1 [get_ports b]\n");
    EXPECT_EQ(a->attrs.at(ctx->id("PULLTYPE")).as_string(), "PULLDOWN");
    EXPECT_EQ(a->attrs.at(ctx->id("IOSTANDARD")).as_string(), "LVCMOS33");
    EXPECT_EQ(b->attrs.at(ctx->id("PULLTYPE")).as_string(), "KEEPER");
}

TEST_F(XilinxXdcTest, pullup_false_leaves_no_pull)
{
    CellInfo *sda = ctx->createCell(ctx->id("sda"), ctx->id("$nextpnr_iobuf"));
    parse("set_property PULLUP FALSE [get_ports sda]\n");
    EXPECT_EQ(sda->attrs.count(ctx->id("PULLTYPE")), 0U);
}

TEST_F(XilinxXdcTest, pullup_true_and_pulltype_pullup_agree)
{
    CellInfo *sda = ctx->createCell(ctx->id("sda"), ctx->id("$nextpnr_iobuf"));
    parse("set_property PULLUP TRUE [get_ports sda]\n"
          "set_property PULLTYPE PULLUP [get_ports sda]\n");
    EXPECT_EQ(sda->attrs.at(ctx->id("PULLTYPE")).as_string(), "PULLUP");
}

TEST_F(XilinxXdcTest, two_different_pulls_are_an_error)
{
    ctx->createCell(ctx->id("sda"), ctx->id("$nextpnr_iobuf"));
    EXPECT_THROW(parse("set_property PULLTYPE PULLDOWN [get_ports sda]\n"
                       "set_property PULLUP TRUE [get_ports sda]\n"),
                 log_execution_error_exception);
}

TEST_F(XilinxXdcTest, lowercase_pulltype_conflicts_with_pullup_true)
{
    CellInfo *sda = ctx->createCell(ctx->id("sda"), ctx->id("$nextpnr_iobuf"));
    EXPECT_THROW(parse("set_property pulltype PULLDOWN [get_ports sda]\n"
                       "set_property PULLUP TRUE [get_ports sda]\n"),
                 log_execution_error_exception);
    ASSERT_EQ(sda->attrs.count(ctx->id("PULLTYPE")), 1U);
    EXPECT_EQ(sda->attrs.at(ctx->id("PULLTYPE")).as_string(), "PULLDOWN");
}

TEST_F(XilinxXdcTest, quoted_and_braced_pulltype_agree_with_pullup_true)
{
    CellInfo *a = ctx->createCell(ctx->id("a"), ctx->id("$nextpnr_iobuf"));
    CellInfo *b = ctx->createCell(ctx->id("b"), ctx->id("$nextpnr_iobuf"));
    parse("set_property PULLUP TRUE [get_ports a]\n"
          "set_property PULLTYPE \"pullup\" [get_ports a]\n"
          "set_property pulltype {PULLUP} [get_ports b]\n"
          "set_property PULLUP TRUE [get_ports b]\n");
    EXPECT_EQ(a->attrs.at(ctx->id("PULLTYPE")).as_string(), "PULLUP");
    EXPECT_EQ(b->attrs.at(ctx->id("PULLTYPE")).as_string(), "PULLUP");
}

TEST_F(XilinxXdcTest, conflicting_pulltype_does_not_overwrite_existing_pull)
{
    CellInfo *sda = ctx->createCell(ctx->id("sda"), ctx->id("$nextpnr_iobuf"));
    EXPECT_THROW(parse("set_property PULLUP TRUE [get_ports sda]\n"
                       "set_property PULLTYPE PULLDOWN [get_ports sda]\n"),
                 log_execution_error_exception);
    ASSERT_EQ(sda->attrs.count(ctx->id("PULLTYPE")), 1U);
    EXPECT_EQ(sda->attrs.at(ctx->id("PULLTYPE")).as_string(), "PULLUP");
}

// Vivado reads {TRUE}, "TRUE" and TRUE as one value. A value that kept its braces or quotes read as another
// one: DIFF_TERM {TRUE} as false, so the pair had no termination; PACKAGE_PIN "E3" as a package pin named "E3".
TEST_F(XilinxXdcTest, braced_quoted_and_bare_values_are_the_same_value)
{
    const std::vector<std::string> ports = {"braced", "quoted", "bare", "in_a_dict"};
    for (const std::string &port : ports)
        ctx->createCell(ctx->id(port), ctx->id("$nextpnr_ibuf"));
    parse("set_property DIFF_TERM {TRUE} [get_ports braced]\n"
          "set_property IOSTANDARD {LVDS_25} [get_ports braced]\n"
          "set_property PACKAGE_PIN {E3} [get_ports braced]\n"
          "set_property DIFF_TERM \"TRUE\" [get_ports quoted]\n"
          "set_property IOSTANDARD \"LVDS_25\" [get_ports quoted]\n"
          "set_property PACKAGE_PIN \"E3\" [get_ports quoted]\n"
          "set_property DIFF_TERM TRUE [get_ports bare]\n"
          "set_property IOSTANDARD LVDS_25 [get_ports bare]\n"
          "set_property PACKAGE_PIN E3 [get_ports bare]\n"
          "set_property -dict {DIFF_TERM {TRUE} IOSTANDARD \"LVDS_25\" PACKAGE_PIN E3} [get_ports in_a_dict]\n");
    for (const std::string &port : ports) {
        const CellInfo *cell = ctx->cells.at(ctx->id(port)).get();
        EXPECT_EQ(cell->attrs.at(ctx->id("DIFF_TERM")).as_string(), "TRUE") << port;
        EXPECT_EQ(cell->attrs.at(ctx->id("IOSTANDARD")).as_string(), "LVDS_25") << port;
        EXPECT_EQ(cell->attrs.at(ctx->id("PACKAGE_PIN")).as_string(), "E3") << port;
        EXPECT_EQ(cell->attrs.at(ctx->id("LOC")).as_string(), "E3") << port;
    }
}

// A value in braces is one word, spaces and all: LOCK_PINS takes a list. In a -dict it was split at the spaces,
// and the dictionary had an odd number of words.
TEST_F(XilinxXdcTest, a_braced_value_with_spaces_is_kept_whole)
{
    CellInfo *a = ctx->createCell(ctx->id("lut_a"), ctx->id("LUT2"));
    CellInfo *b = ctx->createCell(ctx->id("lut_b"), ctx->id("LUT2"));
    parse("set_property LOCK_PINS {I0:A6 I1:A5} [get_cells lut_a]\n"
          "set_property -dict {LOCK_PINS {I0:A6 I1:A5}} [get_cells lut_b]\n");
    EXPECT_EQ(a->attrs.at(ctx->id("LOCK_PINS")).as_string(), "I0:A6 I1:A5");
    EXPECT_EQ(b->attrs.at(ctx->id("LOCK_PINS")).as_string(), "I0:A6 I1:A5");
}

// A value in quotes is one word too, as Vivado reads it. The line was split at the spaces before the quotes were
// stripped, and the first half ended in an unbalanced quote.
TEST_F(XilinxXdcTest, a_quoted_value_with_spaces_is_kept_whole)
{
    CellInfo *quoted = ctx->createCell(ctx->id("lut_quoted"), ctx->id("LUT2"));
    CellInfo *braced = ctx->createCell(ctx->id("lut_braced"), ctx->id("LUT2"));
    parse("set_property LOCK_PINS \"I0:A6 I1:A5\" [get_cells lut_quoted]\n"
          "set_property LOCK_PINS {I0:A6 I1:A5} [get_cells lut_braced]\n");
    EXPECT_EQ(quoted->attrs.at(ctx->id("LOCK_PINS")).as_string(), "I0:A6 I1:A5");
    EXPECT_EQ(braced->attrs.at(ctx->id("LOCK_PINS")).as_string(), "I0:A6 I1:A5");
}

TEST_F(XilinxXdcTest, a_quoted_dict_is_read_as_its_braced_form)
{
    CellInfo *quoted = ctx->createCell(ctx->id("quoted"), ctx->id("$nextpnr_ibuf"));
    CellInfo *braced = ctx->createCell(ctx->id("braced"), ctx->id("$nextpnr_ibuf"));
    CellInfo *lut_quoted = ctx->createCell(ctx->id("lut_quoted"), ctx->id("LUT2"));
    CellInfo *lut_braced = ctx->createCell(ctx->id("lut_braced"), ctx->id("LUT2"));
    parse("set_property -dict \"IOSTANDARD LVDS_25 DIFF_TERM TRUE\" [get_ports quoted]\n"
          "set_property -dict {IOSTANDARD LVDS_25 DIFF_TERM TRUE} [get_ports braced]\n"
          "set_property -dict \"LOCK_PINS {I0:A6 I1:A5}\" [get_cells lut_quoted]\n"
          "set_property -dict {LOCK_PINS {I0:A6 I1:A5}} [get_cells lut_braced]\n");
    for (const CellInfo *cell : {quoted, braced}) {
        EXPECT_EQ(cell->attrs.at(ctx->id("IOSTANDARD")).as_string(), "LVDS_25") << cell->name.c_str(ctx);
        EXPECT_EQ(cell->attrs.at(ctx->id("DIFF_TERM")).as_string(), "TRUE") << cell->name.c_str(ctx);
    }
    EXPECT_EQ(lut_quoted->attrs.at(ctx->id("LOCK_PINS")).as_string(), "I0:A6 I1:A5");
    EXPECT_EQ(lut_braced->attrs.at(ctx->id("LOCK_PINS")).as_string(), "I0:A6 I1:A5");
}

TEST_F(XilinxXdcTest, a_value_with_an_unbalanced_quote_is_an_error)
{
    CellInfo *p = ctx->createCell(ctx->id("p"), ctx->id("$nextpnr_ibuf"));
    EXPECT_THROW(parse("set_property IOSTANDARD \"LVDS_25 [get_ports p]\n"), log_execution_error_exception);
    EXPECT_EQ(p->attrs.count(ctx->id("IOSTANDARD")), 0U);
}

// A DCI cascade lets a bank use the VRN and VRP resistors of another bank; nextpnr calibrates every bank against its
// own pins, so it stops instead of building a bitstream whose slave banks reference floating pins.
TEST_F(XilinxXdcTest, dci_cascade_is_an_error_that_says_so)
{
    std::ostringstream errors;
    log_streams.push_back(std::make_pair(&errors, LogLevel::ERROR_MSG));
    EXPECT_THROW(parse("set_property DCI_CASCADE {32 34} [get_iobanks 33]\n"), log_execution_error_exception);
    log_streams.pop_back();
    EXPECT_EQ(errors.str(), "ERROR: DCI_CASCADE isn't supported: each bank with DCI standards uses its own VRN and VRP "
                            "pins (on line 1)\n");
}

// The same constraint in lowercase, or inside a -dict with other properties, stops with the same message, not with
// the one about get_iobanks targets.
TEST_F(XilinxXdcTest, dci_cascade_in_lowercase_or_in_a_dict_is_an_error)
{
    for (const std::string constraint :
         {"set_property dci_cascade {32 34} [get_iobanks 33]\n",
          "set_property -dict {INTERNAL_VREF 0.75 DCI_CASCADE {32 34}} [get_iobanks 33]\n"}) {
        std::ostringstream errors;
        log_streams.push_back(std::make_pair(&errors, LogLevel::ERROR_MSG));
        EXPECT_THROW(parse(constraint), log_execution_error_exception);
        log_streams.pop_back();
        EXPECT_EQ(errors.str(), "ERROR: DCI_CASCADE isn't supported: each bank with DCI standards uses its own VRN "
                                "and VRP pins (on line 1)\n")
                << constraint;
    }
}
