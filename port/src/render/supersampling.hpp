#pragma once

#include <cstdint>

namespace dc::render {

/** What a GPU has room for: its own memory in all, and what the system lets the game have of it now (0 if the driver can't say). */
struct GpuRoom {
    std::uint64_t heap = 0;
    std::uint64_t budget = 0;
};

/** What anti-aliasing keeps of frames past the picture, which grows with the samples too. */
enum class FramesKept : std::uint8_t {
    None, /**< Off and SMAA. */
    Taa,  /**< TAA's history. */
    Fsr,  /**< FSR's history and its many working pictures. */
};

/**
 * The most samples a pixel, of 1, 2 and 4, whose pictures fit in the GPU's memory at this window size: the game's effects keep pictures as large as
 * the picture they're drawn into, so their memory grows with the samples, and so does what anti-aliasing keeps. 4 if nothing's known of the GPU.
 */
int MostSupersamplingFor(const GpuRoom &room, std::uint32_t window_width, std::uint32_t window_height, FramesKept kept);

} // namespace dc::render
