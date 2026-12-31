// The action gauge as packs see it (game/stamina.hpp): the moves its hook names, and, with no handler, retail's checks and costs
// unchanged.

#include <gtest/gtest.h>

#include <utility>
#include <vector>

#include "btactstatus.hpp"
#include "combat/hits.hpp"
#include "combat/hooks.hpp"
#include "dngstatusdata.hpp"
#include "dun/gameloop.hpp"
#include "savedata.hpp"
#include "stamina.hpp"

namespace dc::test {

namespace {

using dc::combat::hits::Move;

class GameStamina : public ::testing::Test {
protected:
    float kept = 0.0f;
    void  SetUp() override { kept = game::BtActStatus.action_gauge; }
    void  TearDown() override { game::BtActStatus.action_gauge = kept; }
};

} // namespace

// Retail's moves by their hits' actions, and the actions whose hits come later or from elsewhere.
TEST_F(GameStamina, TheMovesItsHookNames) {
    EXPECT_EQ(game::StaminaMove(0, 37).move, Move::Combo);
    EXPECT_EQ(game::StaminaMove(0, 37).step, 2);
    EXPECT_EQ(game::StaminaMove(0, 14).move, Move::Charged) << "Toan's charge";
    EXPECT_EQ(game::StaminaMove(2, 14).move, Move::Charged) << "Goro's, retail's";
    EXPECT_EQ(game::StaminaMove(1, 11).move, Move::Shot) << "Xiao's shot's start";
    EXPECT_EQ(game::StaminaMove(3, 16).move, Move::Charged) << "Ruby's charged spell";
    EXPECT_EQ(game::StaminaMove(5, 1).move, Move::Shot) << "any of Osmond's";
    EXPECT_EQ(game::StaminaMove(4, 5).move, Move::Unknown);
}

// With no handler: the combos' float check, the shots' whole-number check, a cost held at 0, and the refill as given.
TEST_F(GameStamina, NoHandlerIsRetail) {
    // A handler another test left would reach the game's status, which tests haven't: fail plainly instead.
    ASSERT_FALSE(combat::StaminaCostHook().Active() || combat::StaminaRegenHook().Active());
    game::BtActStatus.action_gauge = 19.9f;
    EXPECT_FALSE(game::StaminaEnough(20.0f, 0x25));
    game::BtActStatus.action_gauge = 20.0f;
    EXPECT_TRUE(game::StaminaEnough(20.0f, 0x25));
    game::BtActStatus.action_gauge = 99.9f;
    EXPECT_FALSE(game::StaminaFull(100.0f, 11)) << "cut to 99";
    game::BtActStatus.action_gauge = 100.0f;
    EXPECT_TRUE(game::StaminaFull(100.0f, 11));
    game::BtActStatus.action_gauge = 30.0f;
    game::SpendStamina(25.0f, 0x26);
    EXPECT_FLOAT_EQ(game::BtActStatus.action_gauge, 5.0f);
    game::SpendStamina(25.0f, 0x27);
    EXPECT_FLOAT_EQ(game::BtActStatus.action_gauge, 0.0f) << "held at 0";
    game::BtActStatus.action_gauge = 63.5f;
    game::SpendWholeGauge(14);
    EXPECT_FLOAT_EQ(game::BtActStatus.action_gauge, 0.0f) << "the whole gauge";
    EXPECT_FLOAT_EQ(game::StaminaCost(15.0f, 0x24), 15.0f);
    EXPECT_FLOAT_EQ(game::StaminaRegen(1.25f), 1.25f);
}

// The first swing of Toan's and Ungaga's combos, which retail neither checks nor charges: nothing asked with no handler; a handler's
// need refuses it where the gauge lacks it, and its cost is taken as it starts.
TEST_F(GameStamina, TheFirstSwingAsksOnlyAHandler) {
    ASSERT_FALSE(combat::StaminaCostHook().Active());
    alignas(64) static game::CSaveData save;
    save = {};
    const struct Reset {
        decltype(game::UserStatus) status = game::UserStatus;

        ~Reset() {
            combat::StaminaCostHook().RemoveOwner("test:first_swing");
            game::UserStatus = status;
        }
    } reset;
    game::UserStatus = save.GetDngStatus();
    game::UserStatus->cur_chara = 0;

    game::BtActStatus.action_gauge = 0.0f;
    EXPECT_TRUE(game::FirstSwingStarts(0x24)) << "retail: on an empty gauge too";
    EXPECT_FLOAT_EQ(game::BtActStatus.action_gauge, 0.0f);

    std::vector<std::pair<combat::hits::Move, int>> asked;
    combat::StaminaCostHook().Add(
        [&asked](combat::StaminaCost &ask) {
            asked.emplace_back(ask.move, ask.step);
            ask.amount = ask.cost ? 10.0f : 15.0f;
        },
        0, "test:first_swing");
    game::BtActStatus.action_gauge = 14.0f;
    EXPECT_FALSE(game::FirstSwingStarts(0x24)) << "needs 15";
    EXPECT_FLOAT_EQ(game::BtActStatus.action_gauge, 14.0f) << "nothing taken";
    game::BtActStatus.action_gauge = 40.0f;
    EXPECT_TRUE(game::FirstSwingStarts(0x24));
    EXPECT_FLOAT_EQ(game::BtActStatus.action_gauge, 30.0f) << "its cost taken";
    ASSERT_FALSE(asked.empty());
    EXPECT_EQ(asked.front().first, combat::hits::Move::Combo);
    EXPECT_EQ(asked.front().second, 1) << "the combo's first step";
    game::UserStatus->cur_chara = 4;
    game::BtActStatus.action_gauge = 40.0f;
    asked.clear();
    EXPECT_TRUE(game::FirstSwingStarts(0x25));
    EXPECT_FLOAT_EQ(game::BtActStatus.action_gauge, 30.0f) << "Ungaga's too";
    ASSERT_FALSE(asked.empty());
    EXPECT_EQ(asked.front().first, combat::hits::Move::Combo);
    EXPECT_EQ(asked.front().second, 1) << "his combo's first step";
}

} // namespace dc::test
