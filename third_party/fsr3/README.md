# AMD FidelityFX Super Resolution 3.1 upscaler, GLSL

The shaders of FSR 3.1's upscaler as the FidelityFX SDK 1.1.4 has them for Vulkan
(https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK, tag v1.1.4: `sdk/include/FidelityFX/gpu` and
`sdk/src/backends/vk/shaders/fsr3upscaler`), under the MIT licence in `LICENSE.txt`. Noktus compiles them itself and runs their passes
(`src/vulkan/fsr.cpp`) in place of the SDK's runtime. Only the files those passes include are here, with the debug view's pass.

Changed from 1.1.4:

- `gpu/fsr3upscaler/ffx_fsr3upscaler_reproject.h`: the 16-bit path (FFX_HALF, which Noktus doesn't build) samples the history at the
  previous frame's output size, as FSR 3.1.6 (SDK 2.4) does and the 32-bit path already did.
- `gpu/fsr3upscaler/ffx_fsr3upscaler_callbacks_glsl.h`: the luma history's storage image is declared `rgba16f`, the format the SDK makes
  it in (it was declared `rgba8`).
