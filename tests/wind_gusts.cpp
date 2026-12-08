#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "test_window.hpp"

// Renderer::Gust: the wind's gusts as the ground grass bends to them, for what's moved on the CPU in the same wind (cloth).
namespace {

int g_failures = 0;

void Check(const char *what, bool passed) {
    std::printf("%s %s\n", passed ? "ok    " : "FAILED", what);
    g_failures += passed ? 0 : 1;
}

} // namespace

int main() {
    TestWindow         window;
    noktus::VulkanHost host = window.Host();
    host.world_units_per_metre = 10.0f; // as Chronicle's world
    auto renderer = noktus::CreateVulkanRenderer(host);
    const noktus::Wind wind = {.toward = {0.3f, 0.0f, 0.1f}, .speed = 0.4f, .gustiness = 1.0f};

    renderer->BeginTick();
    Check("still air blows as its mean", renderer->Gust({0, 0, 0}, {}) == 1.0f);
    // Over a stretch of the world, a share of the mean: about 1 on average, never under a fifth, gusting well past the mean and lulling well under.
    std::vector<float> shares;
    for (int x = 0; x < 200; x++) {
        for (int z = 0; z < 200; z++) {
            shares.push_back(renderer->Gust({static_cast<float>(x) * 37.0f, 0.0f, static_cast<float>(z) * 37.0f}, wind));
        }
    }
    double sum = 0.0;
    for (const float share : shares) {
        sum += share;
    }
    const double mean = sum / static_cast<double>(shares.size());
    const auto [least, most] = std::ranges::minmax(shares);
    std::printf("       over 740 m square: mean %.3f, least %.3f, most %.3f\n", mean, least, most);
    Check("about the mean on average", std::abs(mean - 1.0) < 0.05);
    Check("never under a fifth", least >= 0.2f);
    Check("gusts and lulls", most > 1.5f && least < 0.5f);
    const float here = renderer->Gust({100.0f, 0.0f, 200.0f}, wind);
    Check("the same place asked again, the same", renderer->Gust({100.0f, 0.0f, 200.0f}, wind) == here);
    renderer->EndTick();

    // Carried downwind: a second later, what blew at a place blows 7 m (70 units) further along the wind, near enough (the field's copies drift at
    // their own speeds).
    std::vector<float> before;
    for (int i = 0; i < 64; i++) {
        before.push_back(renderer->Gust({static_cast<float>(i) * 53.0f, 0.0f, static_cast<float>(i) * 29.0f}, wind));
    }
    for (int tick = 0; tick < 60; tick++) {
        renderer->BeginTick();
        renderer->EndTick();
    }
    renderer->BeginTick();
    const float length = std::sqrt(0.3f * 0.3f + 0.1f * 0.1f);
    double      carried_off = 0.0;
    double      still_off = 0.0;
    for (int i = 0; i < 64; i++) {
        const noktus::Vec3 place = {static_cast<float>(i) * 53.0f, 0.0f, static_cast<float>(i) * 29.0f};
        const noktus::Vec3 downwind = {place.x + 70.0f * 0.3f / length, 0.0f, place.z + 70.0f * 0.1f / length};
        carried_off += std::abs(renderer->Gust(downwind, wind) - before[static_cast<std::size_t>(i)]);
        still_off += std::abs(renderer->Gust(place, wind) - before[static_cast<std::size_t>(i)]);
    }
    renderer->EndTick();
    std::printf("       a second on: %.3f off downwind, %.3f off where it was\n", carried_off / 64.0, still_off / 64.0);
    Check("a gust is carried downwind", carried_off < 0.6 * still_off);

    std::printf("wind gusts: %s\n", g_failures == 0 ? "passed" : "FAILED");
    return g_failures == 0 ? 0 : 1;
}
