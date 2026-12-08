#pragma once

#include <vulkan/vulkan.h>

#include <array>
#include <cstdint>
#include <vector>

#include "gpu.hpp"

namespace noktus {

/**
 * AMD's FidelityFX Super Resolution 3.1 as native anti-aliasing (FSR Native AA): its upscaler's passes, from AMD's own GLSL (third_party/fsr3),
 * run at the picture's own size. Noktus makes the passes' images and pipelines and records them itself, in place of the FidelityFX SDK's runtime,
 * so it runs on any GPU Noktus does. The render thread's.
 */
class Fsr {
public:
    Fsr(Gpu &gpu, VkPipelineCache cache, PFN_vkCmdPushDescriptorSetKHR push_descriptors);
    ~Fsr();
    Fsr(const Fsr &) = delete;
    Fsr &operator=(const Fsr &) = delete;

    /** Makes the passes' pipelines, once; false if the GPU can't run them (a storage format, writing images without a format, quad subgroup
        operations in compute) or its driver can't make them. */
    bool Prepare();

    /** Whether it runs at this size: prepared, and the picture not too small for its pyramid. */
    bool RunsAt(std::uint32_t width, std::uint32_t height) const;

    /** An image as FSR reads it: sampled in the layout given. */
    struct Input {
        VkImageView   view = VK_NULL_HANDLE;
        VkImageLayout layout = VK_IMAGE_LAYOUT_GENERAL;
    };

    /** One frame's anti-aliasing, all at width by height. */
    struct Frame {
        VkCommandBuffer      commands = VK_NULL_HANDLE;
        std::uint32_t        width = 0;
        std::uint32_t        height = 0;
        Input                color;    /**< The scene, jittered. */
        Input                depth;    /**< Its depth, 1 nearest. */
        Input                motion;   /**< Where each pixel was, less where it is, in fractions of the picture, unjittered. */
        Input                reactive; /**< How little each pixel's history counts, 0 to 1. */
        VkImageView          output = VK_NULL_HANDLE; /**< A storage image, in the general layout. */
        std::array<float, 2> jitter{};                /**< How far the scene was drawn moved, in pixels, right and down. */
        std::array<float, 16> projection{};           /**< The scene's eye to clip, column by column, unjittered. */
        float                metres_per_unit = 1.0f;
        bool                 restart = false; /**< Nothing before this frame to follow. */
        bool                 hdr = false;     /**< The colour is linear light, past 1 where bright, not the display's encoding from 0 to 1. */
        float                seconds = 0.0f;  /**< Since the frame before. */
        float                sharpness = 0.0f; /**< RCAS after it, 0 to 1. */
    };

    /** Records FSR into the frame's commands; the output written for the fragment shader to read. Makes its images first at a new size. */
    void Run(const Frame &frame);

    /** Destroys the images made for a size, the GPU done with them. */
    void Forget();

private:
    bool Make();
    void MakeImages(VkCommandBuffer commands, std::uint32_t width, std::uint32_t height);
    void DestroyImages();
    void Clear(VkCommandBuffer commands, const Image &image, float value);
    // Records a pass, its bindings' images given by image(use) as numbers of Fsr.cpp's Use, its constants at this frame's slot.
    template <typename Images>
    void Dispatch(VkCommandBuffer commands, std::uint32_t pass, bool hdr, std::uint32_t groups_x, std::uint32_t groups_y, const Images &image);

    Gpu            &gpu_;
    VkDevice        device_ = VK_NULL_HANDLE;
    VkPipelineCache cache_ = VK_NULL_HANDLE;
    PFN_vkCmdPushDescriptorSetKHR push_descriptors_ = nullptr;
    bool            prepared_ = false;
    bool            tried_ = false;
    VkSampler       point_ = VK_NULL_HANDLE;
    VkSampler       linear_ = VK_NULL_HANDLE;
    std::vector<VkShaderModule>        modules_;
    std::vector<VkDescriptorSetLayout> set_layouts_;
    std::vector<VkPipelineLayout>      layouts_;
    std::vector<std::array<VkPipeline, 2>> pipelines_; // each pass's, for the display's encoding and for linear light

    // The passes' images, at the picture's size (half for the pyramids'), each kept in the general layout.
    std::uint32_t        width_ = 0;
    std::uint32_t        height_ = 0;
    Image                dilated_motion_;
    Image                dilated_depth_;
    Image                previous_nearest_depth_;
    Image                intermediate_; // the farthest depth, then the luma's instability
    std::array<Image, 2> luma_;
    Image                spd_atomic_;
    Image                frame_info_;
    Image                spd_mips_;
    Image                farthest_mip1_;
    Image                shading_change_;
    Image                dilated_reactive_;
    Image                new_locks_;
    std::array<Image, 2> accumulation_;
    std::array<Image, 2> luma_history_;
    std::array<Image, 2> upscaled_;
    Image                zero_; // 1x1, 0: no transparency and composition mask, and the Lanczos table the passes as built don't read
    Buffer               constants_;
    std::uint32_t        slot_ = 0;
    std::uint32_t        frame_index_ = 0;
    bool                 first_ = true;
    std::array<float, 2> last_jitter_{};
    float                frames_followed_ = 0.0f;
    bool                 last_hdr_ = false;
};

} // namespace noktus
