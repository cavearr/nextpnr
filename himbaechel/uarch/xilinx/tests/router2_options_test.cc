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

#include <memory>
#include <string>
#include <vector>
#include "command.h"
#include "gtest/gtest.h"
#include "log.h"
#include "nextpnr.h"

USING_NEXTPNR_NAMESPACE

namespace {
// nextpnr's own command line, on a context with no design: keeps the settings it leaves for the router
struct OptionsOnly : public CommandHandler
{
    using CommandHandler::CommandHandler;
    void setupArchContext(Context *ctx) override
    {
        for (const auto &setting : ctx->settings) {
            const bool is_text = setting.second.is_string;
            settings[setting.first.str(ctx)] =
                    is_text ? setting.second.as_string() : std::to_string(setting.second.as_int64());
        }
    }
    std::unique_ptr<Context> createContext(dict<std::string, Property> & /*values*/) override
    {
        init_share_dirname();
        ArchArgs args;
        args.device = "xc7a50tcsg324-1";
        return std::unique_ptr<Context>(new Context(args));
    }
    po::options_description getArchOptions() override { return po::options_description("no options"); }
    dict<std::string, std::string> settings;
};
} // namespace

class Router2OptionsTest : public ::testing::Test
{
  protected:
    virtual void SetUp()
    {
        streams = log_streams;
        had_nonfatal_error = false;
    }
    virtual void TearDown() { log_streams = streams; }

    int run(std::vector<std::string> args)
    {
        args.insert(args.begin(), "nextpnr");
        std::vector<char *> argv;
        for (std::string &arg : args)
            argv.push_back(&arg[0]);
        OptionsOnly handler(int(argv.size()), argv.data());
        const int rc = handler.exec();
        settings = handler.settings;
        return rc;
    }

    // 0 if the setting was left for router2 to give it its default
    float setting(const std::string &key) const
    {
        const auto found = settings.find("router2/" + key);
        const bool is_there = found != settings.end();
        return is_there ? std::stof(found->second) : 0.0f;
    }

    decltype(log_streams) streams;
    dict<std::string, std::string> settings;
};

TEST_F(Router2OptionsTest, the_gentle_schedule_is_only_for_who_asks)
{
    ASSERT_EQ(run({"--placer", "static"}), 0);
    EXPECT_EQ(settings.count("router2/currCongWeightMult"), 0u);
    ASSERT_EQ(run({"--placer", "static", "--router2-gentle"}), 0);
    EXPECT_EQ(setting("currCongWeightMult"), 0.25f);
    ASSERT_EQ(run({"--router2-gentle", "--router2-cong-mult", "1.5"}), 0);
    EXPECT_EQ(setting("currCongWeightMult"), 1.5f);
}

TEST_F(Router2OptionsTest, router2_set_can_be_repeated)
{
    ASSERT_EQ(run({"--router2-set", "histCongWeight=1.5", "--router2-set", "bbMargin/x=5"}), 0);
    EXPECT_EQ(setting("histCongWeight"), 1.5f);
    EXPECT_EQ(setting("bbMargin/x"), 5.0f);
}

TEST_F(Router2OptionsTest, router2_set_with_a_key_router2_does_not_have_is_an_error)
{
    EXPECT_NE(run({"--router2-set", "currCongWeighMult=0.5"}), 0);
    EXPECT_NE(run({"--router2-set", "histCongWeight"}), 0);
}

TEST_F(Router2OptionsTest, router2_set_with_a_value_router2_cannot_read_is_an_error)
{
    ASSERT_EQ(run({"--router2-set", "bbBudget=1"}), 0);
    EXPECT_EQ(setting("bbBudget"), 1.0f);
    EXPECT_NE(run({"--router2-set", "bbBudget=true"}), 0);
    EXPECT_NE(run({"--router2-set", "histCongWeight=high"}), 0);
    EXPECT_NE(run({"--router2-set", "bbMargin/x=2.5"}), 0);
}
