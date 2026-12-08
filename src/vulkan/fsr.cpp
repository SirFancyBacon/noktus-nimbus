#include "vulkan/fsr.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <span>
#include <stdexcept>

#include "fsr_accumulate_hdr.h"
#include "fsr_accumulate_sdr.h"
#include "fsr_luma_instability_hdr.h"
#include "fsr_luma_instability_sdr.h"
#include "fsr_luma_pyramid_hdr.h"
#include "fsr_luma_pyramid_sdr.h"
#include "fsr_prepare_inputs_hdr.h"
#include "fsr_prepare_inputs_sdr.h"
#include "fsr_prepare_reactivity_hdr.h"
#include "fsr_prepare_reactivity_sdr.h"
#include "fsr_rcas_hdr.h"
#include "fsr_rcas_sdr.h"
#include "fsr_shading_change_hdr.h"
#include "fsr_shading_change_pyramid_hdr.h"
#include "fsr_shading_change_pyramid_sdr.h"
#include "fsr_shading_change_sdr.h"
#include "fsr_debug_view_hdr.h"
#include "fsr_debug_view_sdr.h"

namespace noktus {

namespace {

// What each binding of a pass is.
enum class Use : std::uint8_t {
    Color,
    Depth,
    Motion,
    Reactive,
    Zero,
    FrameInfo,
    DilatedMotion,
    DilatedDepth,
    PreviousNearestDepth,
    Intermediate,
    CurrentLuma,
    PreviousLuma,
    SpdAtomic,
    SpdMip0,
    SpdMip1,
    SpdMip2,
    SpdMip3,
    SpdMip4,
    SpdMip5,
    SpdMips,
    FarthestMip1,
    ShadingChange,
    DilatedReactive,
    NewLocks,
    AccumulationRead,
    AccumulationWrite,
    LumaHistoryRead,
    LumaHistoryWrite,
    UpscaledRead,
    UpscaledWrite,
    Output,
    Main,
    Spd,
    Rcas,
};

enum class Kind : std::uint8_t { Sampled, Storage, Uniform };

struct Binding {
    Kind kind;
    Use  use;
};

constexpr Binding S(Use use) { return {Kind::Sampled, use}; }
constexpr Binding W(Use use) { return {Kind::Storage, use}; }
constexpr Binding U(Use use) { return {Kind::Uniform, use}; }

struct FsrPass {
    std::array<const std::uint32_t *, 2> code; // for the display's encoding, for linear light
    std::array<std::size_t, 2>           bytes;
    std::vector<Binding>                 bindings; // in the order of their binding numbers, from 0
};

enum PassId : std::uint32_t { kPrepareInputs, kLumaPyramid, kShadingChangePyramid, kShadingChange, kPrepareReactivity, kLumaInstability, kAccumulate, kRcas, kDebugView, kPassCount };

#define FSR_CODE(name) {k_fsr_##name##_sdr, k_fsr_##name##_hdr}, {sizeof(k_fsr_##name##_sdr), sizeof(k_fsr_##name##_hdr)}

// Each pass's bindings, as its GLSL numbers them (third_party/fsr3/shaders, the FSR3UPSCALER_BIND_ defines), and the resources FSR's own
// dispatch (the SDK's ffx_fsr3upscaler.cpp) gives them.
const std::array<FsrPass, kPassCount> &Passes() {
    using enum Use;
    static const std::array<FsrPass, kPassCount> passes = {{
        {FSR_CODE(prepare_inputs),
         {S(Motion), S(Depth), S(Color), W(DilatedMotion), W(DilatedDepth), W(PreviousNearestDepth), W(Intermediate), W(CurrentLuma), U(Main)}},
        {FSR_CODE(luma_pyramid),
         {S(CurrentLuma), S(Intermediate), W(SpdAtomic), W(FrameInfo), W(SpdMip0), W(SpdMip1), W(SpdMip2), W(SpdMip3), W(SpdMip4), W(SpdMip5), W(FarthestMip1), U(Main),
          U(Spd)}},
        {FSR_CODE(shading_change_pyramid),
         {S(CurrentLuma), S(PreviousLuma), S(DilatedMotion), S(FrameInfo), W(SpdAtomic), W(SpdMip0), W(SpdMip1), W(SpdMip2), W(SpdMip3), W(SpdMip4), W(SpdMip5), U(Main),
          U(Spd)}},
        {FSR_CODE(shading_change), {S(SpdMips), W(ShadingChange), U(Main)}},
        {FSR_CODE(prepare_reactivity),
         {S(PreviousNearestDepth), S(DilatedMotion), S(DilatedDepth), S(Reactive), S(Zero), S(AccumulationRead), S(ShadingChange), S(CurrentLuma), S(FrameInfo),
          W(DilatedReactive), W(NewLocks), W(AccumulationWrite), U(Main)}},
        {FSR_CODE(luma_instability),
         {S(FrameInfo), S(DilatedReactive), S(DilatedMotion), S(FrameInfo), S(LumaHistoryRead), S(FarthestMip1), S(CurrentLuma), W(LumaHistoryWrite), W(Intermediate),
          U(Main)}},
        // Its Lanczos table isn't read as built (FFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE 0): the zero image stands in.
        {FSR_CODE(accumulate),
         {S(FrameInfo), S(DilatedReactive), S(DilatedMotion), S(UpscaledRead), S(Zero), S(FarthestMip1), S(CurrentLuma), S(Intermediate), S(Color), W(UpscaledWrite),
          W(Output), W(NewLocks), U(Main)}},
        {FSR_CODE(rcas), {S(FrameInfo), S(UpscaledWrite), W(Output), U(Main), U(Rcas)}},
        // FSR's own view of what it found (DC_FSR_DEBUG=1), in place of the picture.
        {FSR_CODE(debug_view), {S(DilatedReactive), S(DilatedMotion), S(DilatedDepth), S(UpscaledRead), S(FrameInfo), W(Output), U(Main)}},
    }};
    return passes;
}

#undef FSR_CODE

// The samplers every pass declares, at the bindings FSR's GLSL gives them.
constexpr std::uint32_t kPointBinding = 1000;
constexpr std::uint32_t kLinearBinding = 1001;

// The constants' blocks in a slot of the ring, each where a uniform buffer may start on any GPU.
constexpr VkDeviceSize  kBlock = 256;
constexpr VkDeviceSize  kMainBlock = 0;
constexpr VkDeviceSize  kSpdBlock = kBlock;
constexpr VkDeviceSize  kRcasBlock = 2 * kBlock;
constexpr VkDeviceSize  kSlotBytes = 3 * kBlock;
// More slots than frames in flight: a slot is written again only once the frame that read it is done.
constexpr std::uint32_t kSlots = 4;

// The jitter's phases FSR expects at the picture's own size: 8 times the square of the scale, as Noktus's TAA jitter has.
constexpr float kJitterPhases = 8.0f;

// FSR's pyramids need six levels of half the picture.
constexpr std::uint32_t kLeastSide = 128;
constexpr std::uint32_t kSpdLevels = 6;

// FSR's main constants, as its GLSL's std140 block (cbFSR3UPSCALER_t) lays them out.
struct MainConstants {
    std::int32_t render_size[2];
    std::int32_t previous_render_size[2];
    std::int32_t upscale_size[2];
    std::int32_t previous_upscale_size[2];
    std::int32_t max_render_size[2];
    std::int32_t max_upscale_size[2];
    float        device_to_view_depth[4];
    float        jitter[2];
    float        previous_jitter[2];
    float        motion_vector_scale[2];
    float        downscale_factor[2];
    float        motion_vector_jitter_cancellation[2];
    float        tan_half_fov;
    float        jitter_phases;
    float        delta_time;
    float        delta_pre_exposure;
    float        view_to_metres;
    float        frame_index;
    float        velocity_factor;
    float        reactiveness_scale;
    float        shading_change_scale;
    float        accumulation_added_per_frame;
    float        min_disocclusion_accumulation;
};
static_assert(sizeof(MainConstants) == 148 && sizeof(MainConstants) <= kBlock);

struct SpdConstants {
    std::uint32_t mips;
    std::uint32_t work_groups;
    std::uint32_t work_group_offset[2];
    std::uint32_t render_size[2];
};

struct RcasConstants {
    std::uint32_t config[4];
};

// The formats the passes write as storage, which a GPU must be able to.
constexpr std::array kStorageFormats = {VK_FORMAT_R8_UNORM,        VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16_SFLOAT,     VK_FORMAT_R16G16_SFLOAT,
                                        VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32_UINT, VK_FORMAT_R32G32B32A32_SFLOAT};

std::uint32_t Groups(std::uint32_t size, std::uint32_t per_group) { return (size + per_group - 1) / per_group; }

// FSR's packHalf2x16 for the CPU (ffx_core_cpu.h's ffxPackHalf2x16): RCAS's constants.
std::uint32_t Half(float value) {
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    const std::uint32_t sign = (bits >> 16) & 0x8000u;
    const std::int32_t  exponent = static_cast<std::int32_t>((bits >> 23) & 0xFFu) - 127 + 15;
    if (exponent <= 0) {
        return sign;
    }
    if (exponent >= 31) {
        return sign | 0x7C00u;
    }
    return sign | (static_cast<std::uint32_t>(exponent) << 10) | ((bits >> 13) & 0x3FFu);
}

} // namespace

Fsr::Fsr(Gpu &gpu, VkPipelineCache cache, PFN_vkCmdPushDescriptorSetKHR push_descriptors)
    : gpu_(gpu), device_(gpu.Device()), cache_(cache), push_descriptors_(push_descriptors) {}

Fsr::~Fsr() {
    DestroyImages();
    if (constants_.buffer != VK_NULL_HANDLE) {
        gpu_.DestroyBuffer(constants_);
    }
    for (const auto &pair : pipelines_) {
        for (VkPipeline pipeline : pair) {
            vkDestroyPipeline(device_, pipeline, nullptr);
        }
    }
    for (VkPipelineLayout layout : layouts_) {
        vkDestroyPipelineLayout(device_, layout, nullptr);
    }
    for (VkDescriptorSetLayout layout : set_layouts_) {
        vkDestroyDescriptorSetLayout(device_, layout, nullptr);
    }
    for (VkShaderModule module : modules_) {
        vkDestroyShaderModule(device_, module, nullptr);
    }
    vkDestroySampler(device_, point_, nullptr);
    vkDestroySampler(device_, linear_, nullptr);
}

bool Fsr::Prepare() {
    if (tried_) {
        return prepared_;
    }
    tried_ = true;
    // A driver that can't make FSR's pipelines leaves it unavailable (TAA in its place), not the renderer unmade.
    try {
        prepared_ = Make();
    } catch (const std::exception &) {
        prepared_ = false;
    }
    return prepared_;
}

bool Fsr::Make() {
    if (push_descriptors_ == nullptr || !gpu_.WritesWithoutFormat()) {
        return false;
    }
    // The pyramids' SPD swaps values within quads of a subgroup, in compute.
    VkPhysicalDeviceVulkan11Properties subgroups = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES};
    VkPhysicalDeviceProperties2        properties2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    properties2.pNext = &subgroups;
    vkGetPhysicalDeviceProperties2(gpu_.Physical(), &properties2);
    if ((subgroups.subgroupSupportedOperations & VK_SUBGROUP_FEATURE_QUAD_BIT) == 0 || (subgroups.subgroupSupportedStages & VK_SHADER_STAGE_COMPUTE_BIT) == 0) {
        return false;
    }
    for (const VkFormat format : kStorageFormats) {
        VkFormatProperties properties;
        vkGetPhysicalDeviceFormatProperties(gpu_.Physical(), format, &properties);
        if ((properties.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) == 0) {
            return false;
        }
    }
    VkSamplerCreateInfo sampler = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.maxLod = VK_LOD_CLAMP_NONE;
    sampler.magFilter = sampler.minFilter = VK_FILTER_NEAREST;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    Check(vkCreateSampler(device_, &sampler, nullptr, &point_), "vkCreateSampler");
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    Check(vkCreateSampler(device_, &sampler, nullptr, &linear_), "vkCreateSampler");
    for (const FsrPass &pass : Passes()) {
        std::vector<VkDescriptorSetLayoutBinding> bindings;
        for (std::uint32_t i = 0; i < pass.bindings.size(); i++) {
            VkDescriptorSetLayoutBinding binding = {};
            binding.binding = i;
            binding.descriptorCount = 1;
            binding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
            binding.descriptorType = pass.bindings[i].kind == Kind::Sampled   ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                     : pass.bindings[i].kind == Kind::Storage ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
                                                                              : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            bindings.push_back(binding);
        }
        // Pushed with the rest: as immutable samplers of a pushed set, the RTX 3070's driver (595) sampled nothing but 0 through them.
        for (const std::uint32_t number : {kPointBinding, kLinearBinding}) {
            VkDescriptorSetLayoutBinding binding = {};
            binding.binding = number;
            binding.descriptorCount = 1;
            binding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
            binding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
            bindings.push_back(binding);
        }
        VkDescriptorSetLayoutCreateInfo set = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        set.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
        set.bindingCount = static_cast<std::uint32_t>(bindings.size());
        set.pBindings = bindings.data();
        VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
        Check(vkCreateDescriptorSetLayout(device_, &set, nullptr, &set_layout), "vkCreateDescriptorSetLayout");
        set_layouts_.push_back(set_layout);
        VkPipelineLayoutCreateInfo layout = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layout.setLayoutCount = 1;
        layout.pSetLayouts = &set_layout;
        VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
        Check(vkCreatePipelineLayout(device_, &layout, nullptr, &pipeline_layout), "vkCreatePipelineLayout");
        layouts_.push_back(pipeline_layout);
        pipelines_.push_back({}); // each kept as it's made, so ~Fsr frees it if a later one fails
        for (std::size_t light = 0; light < 2; light++) {
            VkShaderModuleCreateInfo module_info = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            module_info.codeSize = pass.bytes[light];
            module_info.pCode = pass.code[light];
            VkShaderModule module = VK_NULL_HANDLE;
            Check(vkCreateShaderModule(device_, &module_info, nullptr, &module), "vkCreateShaderModule");
            modules_.push_back(module);
            VkComputePipelineCreateInfo compute = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
            compute.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
            compute.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
            compute.stage.module = module;
            compute.stage.pName = "main";
            compute.layout = pipeline_layout;
            Check(vkCreateComputePipelines(device_, cache_, 1, &compute, nullptr, &pipelines_.back()[light]), "vkCreateComputePipelines");
        }
    }
    constants_ = gpu_.MakeBuffer(kSlots * kSlotBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Gpu::Placement::Shared);
    return true;
}

bool Fsr::RunsAt(std::uint32_t width, std::uint32_t height) const {
    return prepared_ && width >= kLeastSide && height >= kLeastSide;
}

void Fsr::MakeImages(VkCommandBuffer commands, std::uint32_t width, std::uint32_t height) {
    DestroyImages();
    width_ = width;
    height_ = height;
    const std::uint32_t half_width = width / 2;
    const std::uint32_t half_height = height / 2;
    constexpr VkImageUsageFlags kUsage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const auto make = [&](Image &image, std::uint32_t w, std::uint32_t h, VkFormat format, std::uint32_t levels = 1) {
        image = gpu_.MakeImage(w, h, levels, kUsage, format);
        Barrier(commands, image.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT, levels);
    };
    make(dilated_motion_, width, height, VK_FORMAT_R16G16_SFLOAT);
    make(dilated_depth_, width, height, VK_FORMAT_R32_SFLOAT);
    make(previous_nearest_depth_, width, height, VK_FORMAT_R32_UINT);
    make(intermediate_, width, height, VK_FORMAT_R16_SFLOAT);
    for (Image &luma : luma_) {
        make(luma, width, height, VK_FORMAT_R16_SFLOAT);
    }
    make(spd_atomic_, 1, 1, VK_FORMAT_R32_UINT);
    make(frame_info_, 1, 1, VK_FORMAT_R32G32B32A32_SFLOAT);
    // The pyramid's whole chain to sample, as the SDK makes it, and its first six levels alone to write.
    const std::uint32_t levels = std::bit_width(std::max(half_width, half_height));
    make(spd_mips_, half_width, half_height, VK_FORMAT_R16G16_SFLOAT, levels);
    for (std::uint32_t level = 0; level < kSpdLevels; level++) {
        VkImageViewCreateInfo view = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = spd_mips_.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = VK_FORMAT_R16G16_SFLOAT;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, 1};
        VkImageView made = VK_NULL_HANDLE;
        Check(vkCreateImageView(device_, &view, nullptr, &made), "vkCreateImageView");
        spd_mips_.level_views.push_back(made);
    }
    make(farthest_mip1_, half_width, half_height, VK_FORMAT_R16_SFLOAT);
    make(shading_change_, half_width, half_height, VK_FORMAT_R8_UNORM);
    make(dilated_reactive_, width, height, VK_FORMAT_R8G8B8A8_UNORM);
    make(new_locks_, width, height, VK_FORMAT_R8_UNORM);
    for (std::size_t i = 0; i < 2; i++) {
        make(accumulation_[i], width, height, VK_FORMAT_R8_UNORM);
        make(luma_history_[i], width, height, VK_FORMAT_R16G16B16A16_SFLOAT);
        make(upscaled_[i], width, height, VK_FORMAT_R16G16B16A16_SFLOAT);
    }
    make(zero_, 1, 1, VK_FORMAT_R8_UNORM);
    Clear(commands, zero_, 0.0f);
    first_ = true;
}

void Fsr::DestroyImages() {
    for (Image *image : {&dilated_motion_, &dilated_depth_, &previous_nearest_depth_, &intermediate_, &luma_[0], &luma_[1], &spd_atomic_, &frame_info_, &spd_mips_,
                         &farthest_mip1_, &shading_change_, &dilated_reactive_, &new_locks_, &accumulation_[0], &accumulation_[1], &luma_history_[0], &luma_history_[1],
                         &upscaled_[0], &upscaled_[1], &zero_}) {
        if (image->image != VK_NULL_HANDLE) {
            gpu_.DestroyImage(*image);
            *image = {};
        }
    }
    width_ = height_ = 0;
}

void Fsr::Forget() {
    DestroyImages();
}

void Fsr::Clear(VkCommandBuffer commands, const Image &image, float value) {
    VkClearColorValue color = {};
    color.float32[0] = color.float32[1] = color.float32[2] = color.float32[3] = value;
    const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 1};
    vkCmdClearColorImage(commands, image.image, VK_IMAGE_LAYOUT_GENERAL, &color, 1, &range);
}

template <typename Images>
void Fsr::Dispatch(VkCommandBuffer commands, std::uint32_t pass, bool hdr, std::uint32_t groups_x, std::uint32_t groups_y, const Images &image) {
    const FsrPass &info = Passes()[pass];
    std::vector<VkDescriptorImageInfo>              images(info.bindings.size());
    std::vector<VkDescriptorBufferInfo>             buffers(info.bindings.size());
    std::vector<VkWriteDescriptorSet>               writes(info.bindings.size());
    const VkDeviceSize                              slot = static_cast<VkDeviceSize>(slot_) * kSlotBytes;
    for (std::uint32_t i = 0; i < info.bindings.size(); i++) {
        const Binding &binding = info.bindings[i];
        VkWriteDescriptorSet &write = writes[i];
        write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstBinding = i;
        write.descriptorCount = 1;
        if (binding.kind == Kind::Uniform) {
            const VkDeviceSize block = binding.use == Use::Main ? kMainBlock : binding.use == Use::Spd ? kSpdBlock : kRcasBlock;
            buffers[i] = {constants_.buffer, slot + block, kBlock};
            write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            write.pBufferInfo = &buffers[i];
        } else {
            images[i] = image(binding.use, binding.kind == Kind::Storage);
            write.descriptorType = binding.kind == Kind::Storage ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            write.pImageInfo = &images[i];
        }
    }
    const std::array<VkDescriptorImageInfo, 2> samplers = {{{point_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}, {linear_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}}};
    for (std::uint32_t i = 0; i < 2; i++) {
        VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstBinding = i == 0 ? kPointBinding : kLinearBinding;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        write.pImageInfo = &samplers[i];
        writes.push_back(write);
    }
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipelines_[pass][hdr ? 1 : 0]);
    push_descriptors_(commands, VK_PIPELINE_BIND_POINT_COMPUTE, layouts_[pass], 0, static_cast<std::uint32_t>(writes.size()), writes.data());
    vkCmdDispatch(commands, groups_x, groups_y, 1);
    // Every pass reads what the ones before wrote.
    VkMemoryBarrier2 barrier = {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    VkDependencyInfo dependency = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
}

void Fsr::Run(const Frame &frame) {
    VkCommandBuffer commands = frame.commands;
    if (frame.width != width_ || frame.height != height_) {
        MakeImages(commands, frame.width, frame.height);
    }
    // Linear light and the display's encoding don't mix in one history.
    const bool restart = frame.restart || first_ || frame.hdr != last_hdr_;
    last_hdr_ = frame.hdr;
    const bool odd = (frame_index_ & 1u) != 0;

    // FSR's clears (its dispatch's clear jobs): its histories the first time, what restarts with the history, and what each frame builds afresh.
    if (first_) {
        for (const Image *image : {&accumulation_[0], &accumulation_[1], &luma_[0], &luma_[1]}) {
            Clear(commands, *image, 0.0f);
        }
    }
    const Image &accumulation_read = accumulation_[odd ? 1 : 0];
    if (restart) {
        if (!first_) {
            Clear(commands, accumulation_read, 0.0f); // the first time cleared it above
        }
        VkClearColorValue info = {};
        info.float32[0] = -1.0f;
        info.float32[1] = 1.0f;
        const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(commands, frame_info_.image, VK_IMAGE_LAYOUT_GENERAL, &info, 1, &range);
    }
    Clear(commands, previous_nearest_depth_, 0.0f); // depth 1 is nearest: the farthest there is
    Clear(commands, spd_atomic_, 0.0f);
    Clear(commands, spd_mips_, 0.0f);
    first_ = false;
    {
        VkMemoryBarrier2 barrier = {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
        VkDependencyInfo dependency = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(commands, &dependency);
    }

    // The constants, as FSR's dispatch works them out for a picture its own size.
    const std::int32_t width = static_cast<std::int32_t>(frame.width);
    const std::int32_t height = static_cast<std::int32_t>(frame.height);
    MainConstants main = {};
    main.render_size[0] = main.upscale_size[0] = main.max_render_size[0] = main.max_upscale_size[0] = width;
    main.render_size[1] = main.upscale_size[1] = main.max_render_size[1] = main.max_upscale_size[1] = height;
    main.previous_render_size[0] = main.previous_upscale_size[0] = restart ? width : static_cast<std::int32_t>(width_);
    main.previous_render_size[1] = main.previous_upscale_size[1] = restart ? height : static_cast<std::int32_t>(height_);
    // Depth to the eye's distance, which FSR takes as b / (depth - a), from the projection (column-major). In perspective clip z = a' z + b' and
    // clip w = s z, so depth = a' / s + b' / (|s| distance). Without perspective (clip w 1), everything stands about a metre off.
    const std::array<float, 16> &p = frame.projection;
    float a = -1000.0f;
    float b = 1000.0f;
    if (p[11] != 0.0f && p[14] != 0.0f) {
        a = p[10] / p[11];
        b = p[14] / std::fabs(p[11]);
        if (b / (0.5f - a) < 0.0f) {
            b = -b; // FSR wants the distance in front of the eye
        }
    }
    main.device_to_view_depth[0] = a;
    main.device_to_view_depth[1] = b;
    main.device_to_view_depth[2] = p[0] != 0.0f ? 1.0f / std::fabs(p[0]) : 1.0f;
    main.device_to_view_depth[3] = p[5] != 0.0f ? 1.0f / std::fabs(p[5]) : 1.0f;
    main.tan_half_fov = main.device_to_view_depth[2];
    main.jitter[0] = frame.jitter[0];
    main.jitter[1] = frame.jitter[1];
    main.previous_jitter[0] = last_jitter_[0];
    main.previous_jitter[1] = last_jitter_[1];
    last_jitter_ = frame.jitter;
    // Noktus's motion is already in fractions of the picture.
    main.motion_vector_scale[0] = main.motion_vector_scale[1] = 1.0f;
    main.downscale_factor[0] = main.downscale_factor[1] = 1.0f;
    main.jitter_phases = kJitterPhases;
    main.delta_time = std::clamp(frame.seconds, 0.0f, 1.0f);
    main.delta_pre_exposure = 1.0f;
    main.view_to_metres = p[11] != 0.0f && p[14] != 0.0f && frame.metres_per_unit > 0.0f ? frame.metres_per_unit : 1.0f;
    frames_followed_ = restart ? 0.0f : frames_followed_ + 1.0f;
    main.frame_index = frames_followed_;
    main.velocity_factor = 1.0f;
    main.reactiveness_scale = 1.0f;
    main.shading_change_scale = 1.0f;
    main.accumulation_added_per_frame = 1.0f / 3.0f;
    main.min_disocclusion_accumulation = -1.0f / 3.0f;
    // SPD's setup (ffx_spd.h's ffxSpdSetup) over the whole picture.
    const std::uint32_t spd_x = Groups(frame.width, 64);
    const std::uint32_t spd_y = Groups(frame.height, 64);
    SpdConstants        spd = {};
    spd.work_groups = spd_x * spd_y;
    spd.mips = std::min(static_cast<std::uint32_t>(std::floor(std::log2(static_cast<float>(std::max(frame.width, frame.height))))), 12u);
    spd.render_size[0] = frame.width;
    spd.render_size[1] = frame.height;
    // RCAS's (ffx_fsr1.h's FsrRcasCon), the sharpness as FSR's dispatch remaps it into stops.
    const float   stops = -2.0f * std::clamp(frame.sharpness, 0.0f, 1.0f) + 2.0f;
    const float   linear = std::exp2(-stops);
    RcasConstants rcas = {};
    rcas.config[0] = std::bit_cast<std::uint32_t>(linear);
    rcas.config[1] = Half(linear) | (Half(linear) << 16);
    auto *slot = static_cast<std::uint8_t *>(constants_.mapped) + static_cast<std::size_t>(slot_) * kSlotBytes;
    std::memcpy(slot + kMainBlock, &main, sizeof(main));
    std::memcpy(slot + kSpdBlock, &spd, sizeof(spd));
    std::memcpy(slot + kRcasBlock, &rcas, sizeof(rcas));

    const Image &accumulation_write = accumulation_[odd ? 0 : 1];
    const Image &upscaled_read = upscaled_[odd ? 1 : 0];
    const Image &upscaled_write = upscaled_[odd ? 0 : 1];
    const Image &history_read = luma_history_[odd ? 1 : 0];
    const Image &history_write = luma_history_[odd ? 0 : 1];
    const Image &current_luma = luma_[odd ? 1 : 0];
    const Image &previous_luma = luma_[odd ? 0 : 1];
    const auto image = [&](Use use, bool storage) -> VkDescriptorImageInfo {
        const auto own = [&](const Image &held) { return VkDescriptorImageInfo{VK_NULL_HANDLE, held.view, VK_IMAGE_LAYOUT_GENERAL}; };
        switch (use) {
            case Use::Color:
                return {VK_NULL_HANDLE, frame.color.view, frame.color.layout};
            case Use::Depth:
                return {VK_NULL_HANDLE, frame.depth.view, frame.depth.layout};
            case Use::Motion:
                return {VK_NULL_HANDLE, frame.motion.view, frame.motion.layout};
            case Use::Reactive:
                return {VK_NULL_HANDLE, frame.reactive.view, frame.reactive.layout};
            case Use::Output:
                return {VK_NULL_HANDLE, frame.output, VK_IMAGE_LAYOUT_GENERAL};
            case Use::Zero:
                return own(zero_);
            case Use::FrameInfo:
                return own(frame_info_);
            case Use::DilatedMotion:
                return own(dilated_motion_);
            case Use::DilatedDepth:
                return own(dilated_depth_);
            case Use::PreviousNearestDepth:
                return own(previous_nearest_depth_);
            case Use::Intermediate:
                return own(intermediate_);
            case Use::CurrentLuma:
                return own(current_luma);
            case Use::PreviousLuma:
                return own(previous_luma);
            case Use::SpdAtomic:
                return own(spd_atomic_);
            case Use::SpdMip0:
            case Use::SpdMip1:
            case Use::SpdMip2:
            case Use::SpdMip3:
            case Use::SpdMip4:
            case Use::SpdMip5:
                return {VK_NULL_HANDLE, spd_mips_.level_views[static_cast<std::size_t>(use) - static_cast<std::size_t>(Use::SpdMip0)], VK_IMAGE_LAYOUT_GENERAL};
            case Use::SpdMips:
                return own(spd_mips_);
            case Use::FarthestMip1:
                return own(farthest_mip1_);
            case Use::ShadingChange:
                return own(shading_change_);
            case Use::DilatedReactive:
                return own(dilated_reactive_);
            case Use::NewLocks:
                return own(new_locks_);
            case Use::AccumulationRead:
                return own(accumulation_read);
            case Use::AccumulationWrite:
                return own(accumulation_write);
            case Use::LumaHistoryRead:
                return own(history_read);
            case Use::LumaHistoryWrite:
                return own(history_write);
            case Use::UpscaledRead:
                return own(upscaled_read);
            case Use::UpscaledWrite:
                return own(upscaled_write);
            case Use::Main:
            case Use::Spd:
            case Use::Rcas:
                break;
        }
        (void)storage;
        return {};
    };

    const std::uint32_t source_x = Groups(frame.width, 8);
    const std::uint32_t source_y = Groups(frame.height, 8);
    Dispatch(commands, kPrepareInputs, frame.hdr, source_x, source_y, image);
    Dispatch(commands, kLumaPyramid, frame.hdr, spd_x, spd_y, image);
    Dispatch(commands, kShadingChangePyramid, frame.hdr, spd_x, spd_y, image);
    Dispatch(commands, kShadingChange, frame.hdr, Groups(frame.width / 2, 8), Groups(frame.height / 2, 8), image);
    Dispatch(commands, kPrepareReactivity, frame.hdr, source_x, source_y, image);
    Dispatch(commands, kLumaInstability, frame.hdr, source_x, source_y, image);
    Dispatch(commands, kAccumulate, frame.hdr, source_x, source_y, image);
    Dispatch(commands, kRcas, frame.hdr, Groups(frame.width, 16), Groups(frame.height, 16), image);
    static const bool debug_view = [] {
        const char *value = std::getenv("DC_FSR_DEBUG");
        return value != nullptr && value[0] == '1';
    }();
    if (debug_view) {
        Dispatch(commands, kDebugView, frame.hdr, source_x, source_y, image);
    }

    frame_index_ = (frame_index_ + 1) % 16; // FSR's FSR3UPSCALER_MAX_QUEUED_FRAMES: even, so the histories alternate
    slot_ = (slot_ + 1) % kSlots;
}

} // namespace noktus
