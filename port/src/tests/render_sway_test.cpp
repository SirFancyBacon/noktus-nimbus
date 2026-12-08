// Plants swaying in the wind (render/sway.hpp): a draw's sway, said around it, and none outside or after it.

#include <gtest/gtest.h>

#include "render/sway.hpp"

namespace {

using dc::render::sway::Scope;
using dc::render::sway::Shape;
using dc::render::sway::Wanted;

TEST(RenderSway, AScopeSaysHowItsDrawSwaysAndRestoresWhatWasBefore) {
    EXPECT_FALSE(Wanted().has_value()) << "none outside a scope";
    {
        const Scope crown(Shape{.base = {1, 2, 3}, .height = 10, .bend = 0.1f, .flutter = 0.02f});
        ASSERT_TRUE(Wanted().has_value());
        EXPECT_FLOAT_EQ(Wanted()->height, 10.0f);
        {
            const Scope still(std::nullopt);
            EXPECT_FALSE(Wanted().has_value()) << "a draw inside that doesn't sway";
        }
        ASSERT_TRUE(Wanted().has_value()) << "back to the crown's";
        EXPECT_FLOAT_EQ(Wanted()->base[1], 2.0f);
    }
    EXPECT_FALSE(Wanted().has_value());
}

} // namespace
