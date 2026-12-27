# Vulkan-Headers — vendored, verbatim

Khronos' Vulkan API headers (`v1.3.275`, commit `217e93c664ec6704ec2d8c36fa116c1a4a1e2d40`), copied verbatim so `ddraw.vcxproj` builds the native Vulkan backend without an external Vulkan SDK dependency.

- `Vulkan/inc/vulkan/`: `vulkan.h`, `vulkan_core.h`, `vk_platform.h`, `vulkan_win32.h`
- `Vulkan/inc/vk_video/`: the seven video-codec headers included unconditionally by `vulkan_core.h`

## Licence

All 11 headers carry `SPDX-License-Identifier: Apache-2.0`. Full license text is preserved beside them in `LICENSE.txt` alongside upstream's `LICENSE.upstream.md`. Do not modify these headers directly; update by re-fetching verbatim from <https://github.com/KhronosGroup/Vulkan-Headers>.
