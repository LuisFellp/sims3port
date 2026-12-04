# FSR / FidelityFX SDK 2.4: inputs, Vulkan, Anti-Lag 2, AFMF 2, ANGLE interop, licence

Resumo (PT): pesquisa em fontes oficiais, feita em 2026-12-03. O SDK 2.4 existe: a tag `v2.4.0` foi publicada em 2026-10-28 (verificado). Os release notes e o anuncio da AMD dizem que o FSR Upscaling 4.1.2 passou a rodar em RX 6000 e tem suporte Vulkan com paridade com DX12 (verificado), mas a propria documentacao do 4.1.2 ainda diz "7000 series ou 9000 series ou superior", entao o conflito fica aberto. O Frame Generation ML (4.0.x) e o Swapchain 4.0.0 exigem RX 9000 (verificado); em RX 6000 o caminho seria o FSR FG 3.1.x / Swapchain 3.1.7, sem requisito de geracao declarado na doc (inferido). Anti-Lag 2 em Vulkan existe via `VK_AMD_anti_lag` (registro Khronos verificado; AMD diz RDNA 1+ e driver 24.9.1+). AFMF 2: o usuario confirmou (2026-12-03, release notes do Adrenalin 24.9.1 e imprensa) suporte a OpenGL, Vulkan, DX11 e DX12; a GPU alvo e RX 9070 XT (RDNA 4). Licenca: o `license.md` do SDK lista como MIT os headers `ffx_*.h` e as DLLs assinadas `amd_fidelityfx_{upscaler,framegeneration}_{dx12,vk}.dll`; os demais arquivos ficam sob um bloco proprietario (binary-only, sem engenharia reversa). Vale uma revisao juridica antes de empacotar com GPL-2.0-or-later.

Scope: exact input requirements for the planned path (GLES -> Vulkan via ANGLE, `--renderer vulkan`, synthesized motion vectors, FSR Upscaling in NativeAA 1.0x, FSR Frame Generation, Anti-Lag 2 via `VK_AMD_anti_lag`, comparison with driver AFMF 2). Nothing here is tested on hardware.

## 0. Method, tags and sources

Tags:
- **[verified-source]**: read in an official source this session (URL given; local copy in `refs/raw/` when saved).
- **[inferred]**: my reasoning from the cited sources. Not tested.
- **[unverified]**: not confirmed. Either the source was unreachable, the sources disagree, or nothing was found.

Source IDs (every claim below cites one or more):

| ID | Source | URL | Local copy (gitignored `refs/raw/`) |
|---|---|---|---|
| S1 | FidelityFX-SDK release list (14 releases, via GitHub API, all dates) | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases | queried with `gh api repos/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases` on 2026-12-03 (not saved) |
| S2 | v2.4.0 release notes ("What's new in the AMD FSR SDK 2.4.0?") | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/tag/v2.4.0 | `gh api repos/.../releases/tags/v2.4.0` (not saved) |
| S3 | Repo README at default branch (Known Issues table, "DirectX 12 or Vulkan" line) | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK | WebFetch summary only |
| S4 | FSR Upscaling 4.1.2 doc (`super-resolution-ml.md`) | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/techniques/super-resolution-ml.md | `refs/raw/fsr-sdk-2.4.0/techniques_super-resolution-ml.md` |
| S5 | FSR 3.1.6 Upscaler doc (`super-resolution-upscaler.md`) | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/techniques/super-resolution-upscaler.md | `refs/raw/fsr-sdk-2.4.0/techniques_super-resolution-upscaler.md` |
| S6 | FSR Frame Generation 4.0.2 doc (`frame-interpolation-ml.md`) | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/techniques/frame-interpolation-ml.md | `refs/raw/fsr-sdk-2.4.0/techniques_frame-interpolation-ml.md` |
| S7 | FSR Frame Generation (Swapchain) 4.0.0 / 3.1.7 doc (`frame-interpolation-swap-chain.md`) | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/techniques/frame-interpolation-swap-chain.md | `refs/raw/fsr-sdk-2.4.0/techniques_frame-interpolation-swap-chain.md` |
| S8 | FSR Frame Generation 3.1.6 doc (`frame-interpolation.md`) | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/techniques/frame-interpolation.md | `refs/raw/fsr-sdk-2.4.0/techniques_frame-interpolation.md` |
| S9 | FSR Frame Generation API doc (`frame-interpolation-api.md`) | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/techniques/frame-interpolation-api.md | `refs/raw/fsr-sdk-2.4.0/techniques_frame-interpolation-api.md` |
| S10 | `ffx_upscale.h` (dispatch struct, flags) | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/upscalers/include/ffx_upscale.h | `refs/raw/fsr-sdk-2.4.0/ffx_upscale.h.txt` |
| S11 | `ffx_framegeneration.h` | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/framegeneration/include/ffx_framegeneration.h | `refs/raw/fsr-sdk-2.4.0/ffx_framegeneration.h.txt` |
| S12 | FFX API getting-started (Vulkan backend setup) | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/getting-started/ffx-api.md | `refs/raw/fsr-sdk-2.4.0/getting-started_ffx-api.md` |
| S13 | SDK licence file | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/license.md | `refs/raw/fsr-sdk-2.4.0/license.md` |
| S14 | GPUOpen news "AMD FSR SDK 2.4 Brings ML Upscaling to RX 6000 Series and Ryzen APUs" (published 2026-10-28, updated 2026-11-16) | https://gpuopen.com/learn/amd-fsr-sdk-2-4-rx-6000-ryzen-apus/ | `refs/raw/amd-antilag/gpuopen_fsr-sdk-2-4.txt` (text extract) |
| S15 | GPUOpen "AMD Radeon Anti-Lag 2 SDK" page (requirements section) | https://gpuopen.com/anti-lag-2/ | `refs/raw/amd-antilag/gpuopen_anti-lag-2.html` |
| S16 | AntiLag2-SDK repo (DX11/DX12 integration, MIT) | https://github.com/GPUOpen-LibrariesAndSDKs/AntiLag2-SDK | WebFetch summary only |
| S17 | Khronos registry `vk.xml` (extension `VK_AMD_anti_lag`, number 477) | https://github.com/KhronosGroup/Vulkan-Docs/blob/main/xml/vk.xml | `refs/raw/khronos-anti-lag/vk.xml` (main, fetched 2026-12-03) |
| S18 | `VK_AMD_anti_lag` proposal (AMD, CC-BY-4.0) | https://github.com/KhronosGroup/Vulkan-Docs/blob/main/proposals/VK_AMD_anti_lag.adoc | `refs/raw/khronos-anti-lag/VK_AMD_anti_lag_proposal.adoc` |
| S19 | ANGLE extension specs: `EGL_ANGLE_vulkan_image`, `EGL_ANGLE_device_vulkan`, `EGL_ANGLE_platform_angle_vulkan`, GL-side `ANGLE_vulkan_image` | https://github.com/google/angle/tree/main/extensions | `refs/raw/angle/*.txt` |
| S20 | ANGLE source `ImageVk.cpp` (`exportVkImage`, texture-target `initialize`) and `include/EGL/eglext_angle.h` | https://github.com/google/angle/blob/main/src/libANGLE/renderer/vulkan/ImageVk.cpp | `refs/raw/angle/ImageVk.cpp.txt` |
| S21 | AMD AFMF product page and AFMF 2 tech-preview release note | https://www.amd.com/en/products/software/adrenalin/afmf.html ; https://www.amd.com/en/resources/support-articles/release-notes/RN-RAD-WIN-AFMF2-TECH-Preview.html | NOT reachable: `curl` returned HTTP 000 and WebFetch timed out (2026-12-03). Search-result snippets only. |
| S23 | User confirmation (2026-12-03): AMD Adrenalin 24.9.1 release notes + press coverage, read by the user | (not fetched here; amd.com unreachable from this machine) | AFMF 2 supports OpenGL, Vulkan, DX11 and DX12. Target GPU: RX 9070 XT (RDNA 4). |
| S22 | TechRadar article on AFMF 2.1 driver (secondary) | https://www.techradar.com/computing/gaming-pcs/amds-new-driver-adds-afmf-2-1-support-for-improved-frame-generation-and-it-could-be-a-game-changer-for-handheld-gaming-pcs | search snippet only |
| S23 | FidelityFX-SDK `Kits/Cauldron2/framework/render/vk/device_vk.cpp` (uses `VK_AMD_anti_lag`) | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/main/Kits/Cauldron2/framework/render/vk/device_vk.cpp | `gh search code` hit on default branch, not the v2.4.0 tag (not saved) |
| S24 | v2.3.0 notes ("Added support for AMD FSR Upscaling 4.1 on RX 7000") | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/v2.4.0/Kits/FidelityFX/docs/whats-new/version_2_3_0.md | `gh api` grep (not saved) |

Commit/tag pins: SDK v2.4.0 (S2, S4 to S13); Khronos and ANGLE files are on `main` as of 2026-12-03; GPUOpen pages as fetched 2026-12-03.

## 1. Which SDK version exists

- Latest tag is `v2.4.0`, published `2026-10-28T13:18:15Z`. [verified-source] (S1). GPUOpen gives the same date. [verified-source] (S14).
- The release is titled "AMD FSR SDK 2.4.0", with the codename "Redstone" in the README. [verified-source] (S2, S3). The repo name is `FidelityFX-SDK`. So the user's "FidelityFX SDK 2.4" is this release.
- Release history (S1): 2.0.0 (2025-08-20, first public FSR 4.0.2), 2.1.0 (2025-12-10), 2.1.1 (2026-02-23), 2.2.0 (2026-03-23), 2.3.0 (2026-06-24), 2.4.0 (2026-10-28). [verified-source]
- No release after v2.4.0 was found in the list as of 2026-12-03. [verified-source] (S1)
- Component versions in 2.4.0: Upscaling 4.1.2 (S4), Frame Generation 4.0.2 (S6), Frame Generation (Swapchain) 4.0.0 and 3.1.7 (S7), FSR Frame Generation 3.1.6 (S8), FSR 3.1.6 upscaler (S5), Ray Regeneration 1.2.1 (S2). [verified-source]

## 2. Claims in the plan that the sources confirm or contradict

| Plan assumption | Finding | Tag | Sources |
|---|---|---|---|
| "SDK 2.4 exists" | Yes. v2.4.0, 2026-10-28. | [verified-source] | S1, S14 |
| "Vulkan at parity with DX12" | Stated for Upscaling 4.1.2, Frame Generation 4.0.2, Frame Gen (Swapchain) 4.0.0, FSR 3.1.6 and FG 3.1.6. **Not** on Vulkan: Ray Regeneration and Neural Radiance Caching. | [verified-source] | S2, S3, S14 |
| "FSR 4.1.2 on RX 6000+" | AMD states Upscaling 4.1.2 added RX 6000 (RDNA 2) discrete GPUs, plus Ryzen AI Max 300/400 and selected Ryzen AI 9 / Z2 APUs. **Conflict:** the Upscaling 4.1.2 doc's "Limitations" section says "FSR4 requires an AMD 7000 series discrete GPU or AMD 9000 series GPU or later." The doc's performance table does list RX 6900 XT, 6700 XT, 6600 and 6500 XT (INT8 model). Treat "RX 6000 supported" as AMD-claimed, with an unresolved doc conflict. Test on an RX 6000 card. | [verified-source] (conflict) | S2, S14, S4 |
| "FSR 4 ML upscaling was RDNA4-only" | Out of date. 2.3.0 added Upscaling 4.1 on RX 7000 (RDNA 3). 2.4.0 added RX 6000 (RDNA 2). | [verified-source] | S24, S2 |
| "FSR 4 frame generation on RX 6000" | Not supported. FG 4.0.2 requires "AMD Radeon RX 9000 Series or later" on DX12 and Vulkan. FG (Swapchain) 4.0.0 requires RX 9000 too, and otherwise falls back to Swapchain 3.1.7. | [verified-source] | S6, S7 |
| "Anti-Lag 2 on Vulkan via VK_AMD_anti_lag" | The extension exists in the Khronos registry (number 477). AMD's GPUOpen page lists RDNA 1+ hardware and Adrenalin 24.9.1+ for Vulkan. **Conflict:** the AntiLag2-SDK repo lists only DX11/DX12. | [verified-source] (conflict) | S17, S15, S16 |
| "SDK is MIT" | Partly. `license.md` places the `ffx_*.h` headers and the signed `amd_fidelityfx_upscaler_{dx12,vk}.dll` and `amd_fidelityfx_framegeneration_{dx12,vk}.dll` under the MIT block. Every file not listed falls under a proprietary block (binary-only redistribution, no reverse engineering). See section 8. | [verified-source] | S13 |
| "AFMF 2 API coverage" | OpenGL, Vulkan, DX11 and DX12, per the Adrenalin 24.9.1 release notes as reported by the user (S23). Our GLES-on-desktop-GL path therefore qualifies without the Vulkan renderer. | [user-confirmed] | S23 |
| "AFMF 2 on RX 6000 and Vulkan" | Not verified here. AMD's pages were unreachable. Secondary sources say AFMF 2.1 covers RX 6000/7000/9070 from driver 25.3.1 and works with Vulkan and OpenGL. | [unverified] | S21 (unreachable), S22 |

## 3. Upscaler inputs (FSR Upscaling 4.1.2; FSR 3.1.6 notes where 4.1.2 is silent)

Dispatch struct: `ffxDispatchDescUpscale` (S10). Field and flag names are from the header.

### 3.1 Resources

| Input | Resolution | Format | Requirements | Tag, sources |
|---|---|---|---|---|
| Color | Render | Application-specified | Linear colour preferred. HDR flag `FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE` (bit 0, create-time). For non-linear input: `FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE` (bit 8, create-time), plus per-dispatch `FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB` or `_PQ`. Input must be **before tonemapping** (tonemapping is listed as "Post processing B", after FSR). | [verified-source] S4, S5, S10 |
| Depth | Render | Application-specified, one float per texel | Header comment: "32bit depth values." Flags `FFX_UPSCALE_ENABLE_DEPTH_INVERTED` (bit 3, [1..0]) and `FFX_UPSCALE_ENABLE_DEPTH_INFINITE` (bit 4). An inverted infinite depth is "strongly recommended." D32S8 is allowed; the stencil is ignored (`VK_FORMAT_D32_SFLOAT_S8_UINT`). | [verified-source] S4, S5, S10 |
| Motion vectors | Render by default; presentation resolution with `FFX_UPSCALE_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS` (bit 1) | Application-specified, 2 floats per texel. No format is mandated. The string `R16G16_FLOAT` does not appear in the docs read; the only R16G16-family format named is the `R16G16B16A16_UNORM` capability requirement of FSR 3 (S5, line 356). | [verified-source] S4, S5, S10 |
| Transparency & composition mask | Render | R8_UNORM (FSR 3 doc). Optional. | [verified-source] S5 |
| Reactive mask | Render | R8_UNORM (FSR 3 doc). Optional for FSR 4 (see 3.3). | [verified-source] S5, S4 |
| Exposure | 1x1 | `R32_FLOAT` (FSR 4 doc) | Optional. Can be omitted with `FFX_UPSCALE_ENABLE_AUTO_EXPOSURE` (bit 5). | [verified-source] S4, S10 |
| Output | Presentation | Application-specified | Header comment: "(at presentation resolution)". | [verified-source] S10 |

Vulkan: the docs say to transition every input to `VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL` before dispatch. [verified-source] (S4, S5). The DX12 state is `D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE` (S4).

### 3.2 Motion vectors (convention and scale)

- Meaning: motion "from a pixel in the current frame to the position of that same pixel in the previous frame" (S5). So `mv = prevPos - currPos`, in screen space. [verified-source]
- Range: "[<-width, -height> ... <width, height>]" (S4, S5), described as matching screenspace. The units are the render-target size, not normalised UV. [verified-source] (S4, S5, S10)
- Scale: `pixelSpaceMV = motionVector * motionVectorScale` (S10). Set `motionVectorScale = renderSize` if the vectors are in UV space [0,1], or `(1,1)` if they are already in pixel space. Use `displaySize` for display-resolution vectors. [verified-source] (S10)
- **Doc snippet looks wrong [inferred]:** S4 and S5 show NDC-space vectors `prev.xy/prev.w - curr.xy/curr.w` and then `motionVectorScale = (renderWidth, renderHeight)`. An NDC delta spans 2 units across the screen, and UV = NDC/2 for the x axis. By the header's own rule, a UV-space vector times `renderSize` gives pixels. So the snippet's NDC delta times `renderSize` comes out 2x too large, and it does not flip the Y axis. Check with the debug view (S4) before relying on it.
- Y axis: the doc says the vectors match "screenspace" but does not state whether +Y points down. [unverified]. Settle it with the debug view.
- Jitter: vectors are **not** jittered unless `FFX_UPSCALE_ENABLE_MOTION_VECTORS_JITTER_CANCELLATION` (bit 2) is set (S4, S5, S10). [verified-source]
- Coverage: write vectors for all opaque, alpha-tested and alpha-blended pixels; include vertex-shader animation (scrolling UVs) (S4). Alpha-blended pixels without vectors should go into the reactive mask (S5). [verified-source]
- Precision: the SDK uses 16-bit internally, so higher precision does not help (S4, S5). [verified-source]

### 3.3 Reactive, transparency and optional resources (FSR 4)

- FSR 4 "no longer requires" the reactive or T&C mask. They may still be supplied. The header-level query `ffxQueryDescUpscaleGetResourceRequirements` reports which resources are required and which optional (S4). [verified-source]
- Reactive values: 0..1, clamp near 0.9 (S5). [verified-source]
- A `NULL` reactive or T&C resource gives an internal cleared 1x1 texture (S5). [verified-source]

### 3.4 Jitter

- Source: Halton(2,3) sequence. Get the phase count and offsets from `ffxQueryDescUpscaleGetJitterPhaseCount` and `ffxQueryDescUpscaleGetJitterOffset`. Offsets are returned in **pixel** units (S4, S5). [verified-source]
- Sequence length per mode (S4): Quality (1.5x) 18; Balanced (1.7x) 23; Performance (2.0x) 32; Ultra performance (3.0x) 72; custom `ceil(8 * n^2)`.
- Projection (S4): `jx' = 2*jx/renderWidth`, `jy' = -2*jy/renderHeight`, then `jitteredProj = translate(jx', jy', 0) * proj`. Note the minus sign on Y. [verified-source]
- Apply to all rendering, including transparent and ray-traced objects (S4). [verified-source]
- Dispatch: set `jitterOffset` to the offset actually applied (S10). A custom sequence must never produce `(0,0)` (S5). [verified-source]

### 3.5 Camera, time, reset, sharpness, exposure

| Field | Requirement | Tag, sources |
|---|---|---|
| `cameraNear`, `cameraFar` | Distances to the near and far planes. The FG doc says `cameraFar` is used only for non-infinite depth (S9). The upscaler doc does not say. | [verified-source] S10; [inferred] for the upscaler |
| `cameraFovAngleVertical` | Vertical FOV **in radians**. | [verified-source] S10 |
| `viewSpaceToMetersFactor` | View-space units to metres. Used by FG (S11); not described for the upscaler. | [verified-source] S10 |
| `frameTimeDelta` | **Milliseconds** since the last frame (about 16.6 at 60 fps). Values under 1.0 trigger a debug warning. Drives the temporal part of auto-exposure. | [verified-source] S4, S10 |
| `reset` | `true` on the first frame after a camera jump cut. Slightly slower (clears internal resources). | [verified-source] S4, S5, S10 |
| `enableSharpening`, `sharpness` | Bool, plus `sharpness` 0..1. The published FSR 4 numbers were measured with RCAS sharpening off. | [verified-source] S10, S4 |
| `preExposure` | Must be > 0. Divides the input back to the pre-packed signal. | [verified-source] S10, S4 |
| Exposure | Must match the app's own tonemapping. Auto-exposure uses the ISO 100 formula in S4. | [verified-source] S4 |
| Mip bias | `log2(renderRes/displayRes) - 1.0`. Quality -1.58, Balanced -1.76, Performance -2.0, Ultra -2.58. | [verified-source] S4, S5 |

### 3.6 Quality modes and ratios

NativeAA 1.0x, Quality 1.5x, Balanced 1.7x, Performance 2.0x, Ultra performance 3.0x (per dimension). Both the FSR 4 and the FSR 3 doc list these. [verified-source] (S4, S5). NativeAA behaviour beyond the ratio is not described. [unverified]

### 3.7 FSR 4 specifics

- Shading language: HLSL `CS_6_6` for DX12, SPIR-V "universal 1.5" for Vulkan (S4). FSR 3 is `CS_6_2` / `CS_6_6` (S5). [verified-source]
- Signed binary: FSR 4 "requires integration ... and use of the signed binary distribution" (S4). Shipped DLLs are in `Kits/FidelityFX/signedbin/` (S13). [verified-source]
- Non-linear colour: the input should be linear. If not, use the flags in 3.1 (S4). [verified-source]
- Memory (RX 9070 XT, DX12, approximate): 1920x1080 81 MB; 3840x2160 318 MB; 7680x4320 1274 MB (S4). [verified-source]
- Performance (per-frame cost, FSR 4 performance mode, RX cards): RX 9070 XT FP8 at 3840x2160 1316 us; RX 6900 XT INT8 at 3840x2160 3190 us; RX 6600 INT8 at 1920x1080 2183 us; RX 6500 XT INT8 at 1920x1080 3130 us. [verified-source] (S4). The RX 6000 rows use the INT8 model, not FP8.
- Debug checker: `FFX_UPSCALE_ENABLE_DEBUG_CHECKING` at create-time prints warnings. It also warns about inverted+infinite depth with a very low `cameraFar` (S4). [verified-source]

### 3.8 Vulkan backend setup

- `VkDeviceContext` takes `vkDevice`, `vkPhysicalDevice` and `vkDeviceProcAddr`, and goes in the backend desc (S12). [verified-source]
- Required device extensions or Vulkan API version for FSR upscaling: not found in the docs read. [unverified]
- Capability floor for FSR 3.1.6 (not stated for FSR 4): typed UAV load and `R16G16B16A16_UNORM` (S5, line 356). FSR 4.1.2 lists no equivalent line in the doc read (S4). [verified-source]
- The Vulkan version is stated only for FG 4.0.2 (Vulkan 1.2+, see 4.1). [verified-source] (S6)

## 4. Frame generation inputs

Which FG path depends on GPU and API:

| Path | GPU requirement | Vulkan | Source |
|---|---|---|---|
| FSR Frame Generation 4.0.2 (ML, `frame-interpolation-ml`) | RX 9000 or later, Windows 11 | Vulkan 1.2+ | S6 |
| FSR Frame Generation (Swapchain) 4.0.0 (driver-assisted pacing) | RX 9000 or later; driver 26.10.1+ for pacing | Parity with DX12 | S7 |
| FSR Frame Generation (Swapchain) 3.1.7 (fallback on other hardware) | Only typed UAV load and `R16G16B16A16_UNORM` (S7) | Parity | S7, S2 |
| FSR Frame Generation 3.1.6 (analytic) | Typed UAV load and `R16G16B16A16_UNORM` (S8) | Parity (S2) | S8, S2 |

For the RX 6000 target this means FG 3.1.x / Swapchain 3.1.7. The doc gives no GPU-generation floor for those, so RDNA 2 support is [inferred] and untested. The FG 3.1.6 doc does not state a Vulkan minimum. [verified-source]

### 4.1 Call order and per-frame data (FG 4.0.2, `ffxDispatchDescFrameGenerationPrepareV2`)

- Mandatory order: (1) `ffxConfigure` with the FG desc; (2) `ffxDispatch` with `PrepareV2`; (3) `ffxDispatch` with the FG desc. Out-of-order calls "prohibit future automatic driver upgrades" (S6). [verified-source]
- `frameID`: must increase by exactly 1 each frame. Any other step resets FG (S9). [verified-source]
- `renderSize`: `dilatedDepth` and `dilatedMotionVectors` must be this size (S9, S11). [verified-source]
- `jitterOffset`, `motionVectorScale`, `frameTimeDelta` (ms), `reset`, `cameraNear`, `cameraFar` (non-infinite depth only), `cameraFovAngleVertical` (radians), `viewSpaceToMetersFactor`: as in section 3 (S9, S11). [verified-source]
- Camera vectors: `cameraPosition`, `cameraUp`, `cameraRight`, `cameraForward` (world space, normalised). FG 4.0.2 **requires** them; wrong or low-precision values cause wrong output (S6, S9). [verified-source]
- Depth flags: `FFX_FRAMEGENERATION_ENABLE_DEPTH_INVERTED`, `..._DEPTH_INFINITE`. MV flags: `..._DISPLAY_RESOLUTION_MOTION_VECTORS`, `..._MOTION_VECTORS_JITTER_CANCELLATION`. HDR: `..._ENABLE_HIGH_DYNAMIC_RANGE` (S9). [verified-source]
- Dilation: the docs name `dilatedDepth` and `dilatedMotionVectors`, but do not say how to dilate them. [unverified]
- Debug view: `FFX_FRAMEGENERATION_FLAG_DRAW_DEBUG_VIEW` is unsupported in FG 4.0.0+ (S6). [verified-source]
- Distortion field (optional): a 2-component UV-offset texture for post-distortion, linked to `ffxConfigureDescFrameGeneration` (S9). [verified-source]

### 4.2 Colour input and backbuffer

- Input colour is the swapchain backbuffer (callback path) or `presentColor` (manual path), at `displaySize` (S9). If the upscaled image is smaller, composite it into the backbuffer first, with the same aspect as `renderSize` (S9). [verified-source]
- `backbufferTransferFunction` (and `minMaxLuminance` for HDR) tells FG how to convert to linear RGB (S11). [verified-source]
- `generationRect` limits FG to part of the screen (e.g. letterboxed) (S9). [verified-source]
- `onlyPresentGenerated`: present only generated frames (S9). [verified-source]

### 4.3 UI: three methods (S9)

1. `presentCallback` (preferred). Called for every presented frame, real and generated, so UI can render at display rate. The callback records into the command list it receives. It is also called when FG is off. [verified-source] (S9)
2. UI texture registered with `ffxConfigureDescFrameGenerationSwapChainRegisterUiResourceVK` (`uiResource`, flags `..._USE_PREMUL_ALPHA`, `..._ENABLE_INTERNAL_UI_DOUBLE_BUFFERING`). The UI is blended at render rate. [verified-source]
3. `HUDLessColor` in the FG config: a hudless copy of the backbuffer. FG detects UI from it and skips distortion there. The field "may be empty". A different format can be used via `ffxCreateContextDescFrameGenerationHudless` (`hudlessBackBufferFormat`, e.g. RGBA8_UNORM with a BGRA8 backbuffer) (S9, S11). [verified-source]

For the plan's "hudless" approach, method 3 needs a copy of the scene before the UI pass. The UI itself stays separate, so this matches the plan. [inferred]

### 4.4 Vulkan swapchain replacement

- After context creation, `ffxQueryDescSwapchainReplacementFunctionsVK` returns replacements for `vkGetSwapchainImagesKHR`, `vkAcquireNextImageKHR`, `vkQueuePresentKHR`, `vkSetHdrMetadataEXT`, plus `pOutCreateSwapchainFFXAPI` and `pOutDestroySwapchainFFXAPI` (these take an extra `void* pContext`) (S7). [verified-source]
- Create: `ffxCreateContextDescFrameGenerationSwapChainVK`. Fill in the device, a `VkSwapchainCreateInfoKHR`, and four queues: game, async compute, present, image acquire. Each has `queue`, `familyIndex`, and an optional `submitFunc` (for concurrent submission). The `swapchain` you pass is destroyed and replaced. `oldSwapchain` must match. (S7) [verified-source]
- Optional chain `ffxCreateContextDescFrameGenerationSwapChainModeVK` with `composeOnPresentQueue` to choose where UI composition runs (S7). [verified-source]
- Queues: the interpolation work runs on the game queue or an async-compute queue (async requires `FFX_FRAMEGENERATION_ENABLE_ASYNC_WORKLOAD_SUPPORT` and `allowAsyncWorkloads`). UI composition and present run on a **second graphics queue** (S7, S9). [verified-source]
- Interpolation is recorded during `vkQueuePresentKHR` (via `frameGenerationCallback`). Manual dispatch is "highly discouraged" (S9). [verified-source]
- Shutdown: clear the engine's own `VkSwapchainKHR` copy before the context is destroyed, then clear the replacement function pointers (S7). [verified-source]

### 4.5 Pacing and presentation

- Automatic pacing with two extra threads (a high-priority pacer and a present thread). Busy-wait is used for timing (S7). [verified-source]
- Render frame rate should sit "slightly below half" the target output rate. With VSync on, render is capped at half the refresh rate (S7). [verified-source]
- Driver-assisted pacing (FG Swapchain 4.0.0): needs RX 9000+, driver 26.10.1+, exclusive or borderless-covering fullscreen, VSync off, presentation inside the VRR window. It turns off automatically when a condition fails (S7). [verified-source]
- Driver override: games on SDK 2.1+ or Swapchain 3.1.6+ can get 4.0.0 through a driver override in 26.10.1+ (S7). [verified-source]
- Frame-type reporting for PresentMon: DX12 only (S7). [verified-source]

### 4.6 Other constraints

- Windows 11 is required for FG 4.0.2 (S6). [verified-source]
- Memory at 1920x1080 for FG 4.0.2: 111 MB total; at 3840x2160: 410 MB (RX 9070 XT, DX12, S6). UI double buffer for the swapchain: 51 MB at 1080p (S7). [verified-source]
- Engines and sample frame-generation pipeline: not built or run here. [unverified]

## 5. Anti-Lag 2 on Vulkan (`VK_AMD_anti_lag`)

### 5.1 Extension surface (Khronos registry, S17)

- Extension `VK_AMD_anti_lag`, number 477, spec version 1, type device. Depends on `VK_KHR_get_physical_device_properties2` and `VK_VERSION_1_1`. Vendor AMD, `supported="vulkan"`. [verified-source]
- Feature: `VkPhysicalDeviceAntiLagFeaturesAMD { sType, pNext, VkBool32 antiLag; }`. Enable it on device creation. [verified-source]
- Enum `VkAntiLagModeAMD`: `VK_ANTI_LAG_MODE_DRIVER_CONTROL_AMD` = 0, `VK_ANTI_LAG_MODE_ON_AMD` = 1, `VK_ANTI_LAG_MODE_OFF_AMD` = 2. [verified-source]
- Enum `VkAntiLagStageAMD`: `VK_ANTI_LAG_STAGE_INPUT_AMD` = 0, `VK_ANTI_LAG_STAGE_PRESENT_AMD` = 1. [verified-source]
- Struct `VkAntiLagDataAMD { sType, pNext, VkAntiLagModeAMD mode, uint32_t maxFPS, const VkAntiLagPresentationInfoAMD* pPresentationInfo }`. [verified-source]
- Struct `VkAntiLagPresentationInfoAMD { sType, pNext, VkAntiLagStageAMD stage, uint64_t frameIndex }`. [verified-source]
- Command `void vkAntiLagUpdateAMD(VkDevice device, const VkAntiLagDataAMD* pData)`. Return type is `void`. [verified-source]
- Structure type names in the registry: `VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD` and `VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD`. The proposal's examples write `VK_STRUCTURE_ANTI_LAG_DATA_AMD` (no `_TYPE_`), which is a typo. Use the registry names. [verified-source] (S17, S18)

### 5.2 Semantics (AMD proposal, S18)

- Call `vkAntiLagUpdateAMD` "immediately before input to the application is processed" (stage INPUT). [verified-source]
- If `pPresentationInfo` is set, also call it before `vkQueuePresentKHR` with stage PRESENT and the same `frameIndex`. Do this every frame. [verified-source]
- `pData` may be `nullptr`. [verified-source]
- With Anti-Lag on, the call "might block for a finite time" to cut latency. `maxFPS` caps the frame rate. 0 means no cap. [verified-source]
- Single GPU only: the feature cannot be enabled on device groups with more than one device. [verified-source]
- Calling the update with mode `DRIVER_CONTROL` leaves enablement to the driver settings. [verified-source]
- The proposal is marked CC-BY-4.0, copyright 2024 AMD (S18). [verified-source]

### 5.3 AMD SDK and driver facts

- GPUOpen (S15): hardware is "AMD RDNA 1 architecture-based products, including the AMD Radeon RX 5000 Series and newer." Driver: Adrenalin **24.6.1** for DX11, **24.7.1** for DX12, **24.9.1** for Vulkan. [verified-source]
- GitHub AntiLag2-SDK (S16): DX11 and DX12 headers only. Vulkan is not mentioned. This conflicts with S15 on Vulkan. [verified-source] (conflict)
- FidelityFX-SDK source (S23, default branch) uses `VK_AMD_anti_lag` through Cauldron. A comment there says "requires Vulkan SDK >= ~1.3.283" for the header. [verified-source] (default branch, not the v2.4.0 tag)
- The v1.1.1 notes say "Frame Interpolation Swapchain 1.1.0 adds AMD Anti-Lag 2 support" (S1 release list; not checked against the tag page itself). [unverified]
- A release note for Adrenalin 24.10.37.10 is said to add Vulkan Anti-Lag 2 support. That claim comes from search snippets only (S21 unreachable). It conflicts with S15's 24.9.1. [unverified]
- Driver builds and Linux RADV support: not in scope. [unverified]

### 5.4 Interaction notes

- Anti-Lag 2 in the SDK is a separate SDK integration (DX11/DX12 in S16). On Vulkan, the plan's route is the extension itself, with no SDK. [inferred]
- The GPUOpen page says AL2 inserts "just before the user controls are sampled" (S15). This matches the INPUT stage. [verified-source]
- Interaction with FSR FG or AFMF 2: not described in any source read. [unverified]

## 6. AFMF 2 (driver-side frame generation)

- API coverage: OpenGL, Vulkan, DX11 and DX12 (Adrenalin 24.9.1 release notes and press, as confirmed by the user on 2026-12-03; not fetched from this machine). [user-confirmed, S23]
- Target hardware for this project: RX 9070 XT (RDNA 4), which also meets FSR FG 4.0.2 / Swapchain 4.0.0 requirements (RX 9000+). [user-confirmed + verified-source]
- Consequence: AFMF 2 can be compared against the current OpenGL renderer directly; the ANGLE/Vulkan renderer is only needed for the in-engine FSR path. [inferred]

- AMD's pages were not reachable (S21, curl HTTP 000, WebFetch timeout). Nothing below is from an official AMD page read this session.
- Secondary (search snippets, S22): AFMF 2.1 arrived in driver 25.3.1 and covers RX 6000, 7000 and 9070 series GPUs, plus Ryzen AI 300. [unverified]
- Secondary: AMD's AFMF page (as quoted in a search snippet) lists DirectX 11, DirectX 12, Vulkan and OpenGL. [unverified]
- Secondary (older, 2024 articles): borderless fullscreen was limited to RX 7000 and Radeon 700M. [unverified]
- Enabling: HYPR-RX profile or a per-game toggle in Adrenalin; RX 6000 users enable it in Graphics Options (secondary). [unverified]
- Latency: no official figures found. [unverified]
- No 26.x driver notes were found for AFMF 2 (searched 2026-12-03). [unverified]
- Practical implication: on RX 6000, AFMF is the only driver frame-gen option if the secondary sources hold. [inferred]
- Whether AFMF needs motion vectors or depth from the game: not stated in any source read. [unverified]

## 7. ANGLE interop (GLES via ANGLE to VkImage for FSR)

### 7.1 What FSR needs

- VkImage handles for colour (render res), depth (render res), motion vectors, optional exposure, and an output image (S4, S5, S10). [verified-source]
- Created on the same `VkDevice` as the FSR context, with `vkPhysicalDevice` and `vkGetDeviceProcAddr` (S12). [verified-source]
- Inputs in `SHADER_READ_ONLY_OPTIMAL` before dispatch (S4, S5). [verified-source]

### 7.2 ANGLE extensions that expose VkImage and VkDevice

- `EGL_ANGLE_device_vulkan`: `eglQueryDeviceAttribEXT` with `EGL_VULKAN_DEVICE_ANGLE` returns the `VkDevice` ANGLE uses. `EGL_VULKAN_DEVICE_EXTENSIONS_ANGLE` returns its extensions (S19). [verified-source]
- `EGL_ANGLE_platform_angle_vulkan`: selects the Vulkan backend with `EGL_PLATFORM_ANGLE_TYPE_VULKAN_ANGLE` = `0x3450` (S19). [verified-source]
- `EGL_ANGLE_vulkan_image` (draft v3, 2022-02-04): `eglExportVkImageANGLE(dpy, image, void* vk_image, void* vk_image_create_info)` returns the `VkImage` and its `VkImageCreateInfo` from an EGLImage (S19). [verified-source]
- Implementation: `ImageVk::exportVkImage` writes the image's `VkImage` handle and create info (S20). The entry point exists in `include/EGL/eglext_angle.h` (S20). [verified-source]
- The same spec also allows creating an EGLImage **from** a VkImage with `EGL_VULKAN_IMAGE_ANGLE` (S19). [verified-source]
- GL side, draft (`ANGLE_vulkan_image`, 2021-11-19): `AcquireTexturesANGLE` and `ReleaseTexturesANGLE` hand textures to and from an external API, with layouts. Built on `EXT_external_objects`. The spec's name string is written `GL_ANGLE_vulkane_image` (a typo in the source file). With `VK_KHR_unified_image_layouts`, the real layout is `VK_IMAGE_LAYOUT_GENERAL` (S19). [verified-source]

### 7.3 Can the game's GL targets be exported? (the open question)

- ANGLE's `ImageVk::initialize` has a path for texture targets: it takes the `TextureVk` behind a GL texture (S20). So an EGLImage built from a GL texture is backed by that texture's `VkImage`. [inferred from code path]
- Then `eglExportVkImageANGLE` on that EGLImage would return the texture's VkImage. [inferred] Not tested.
- The EGL call that makes an EGLImage from a GL 2D texture (`EGL_KHR_gl_texture_2D_image`) was not checked. [unverified]
- ANGLE GL and Vulkan command ordering: the app must flush or sync GL before FSR reads the image. The spec does not say how. [unverified]
- Layout: ANGLE tracks its own image layouts. FSR needs `SHADER_READ_ONLY_OPTIMAL`. So the app has to transition, or use the Acquire/Release calls above. [inferred]

### 7.4 Design implication [inferred]

The plan's `--renderer vulkan` via ANGLE needs the export path above, plus GL/Vulkan sync and layout handling. A native Vulkan renderer would avoid all of that, at much higher port cost. Neither option was tested.

## 8. Licence

- `license.md` (S13) has two blocks:
  - Block A, the default for every file not listed: "The following license applies to all files except as noted below." It grants binary-only redistribution ("in binary form only"), says "No reverse engineering, decompilation, or disassembly of this Software is permitted," and requires the notices to be reproduced. [verified-source]
  - Block B, a list of files (lines 38 to 982) followed by "are subject to the following license": the MIT text. The list includes `Kits\FidelityFX\api\include\ffx_api.h`, `ffx_upscale.h`, `ffx_framegeneration.h`, and the signed DLLs `Kits\FidelityFX\signedbin\amd_fidelityfx_upscaler_{dx12,vk}.dll` and `amd_fidelityfx_framegeneration_{dx12,vk}.dll`. [verified-source]
- Also on the MIT list: `Kits\FidelityFX\signedbin\amd_fidelityfx_loader_{dx12,vk}.dll` and `.lib`, the denoiser DLL, the radiance-cache DLL, `Kits\OpenSource\amd\antilag2\LICENSE.txt` and others. [verified-source]
- Anti-Lag 2 SDK: MIT, stated on GPUOpen (S15) and the repo (S16). [verified-source]
- So by the file's own structure, the FSR headers and the Vulkan upscaler and FG DLLs are MIT, while everything unlisted (for example the rest of the SDK tree, if any of it is shipped) falls under Block A. [inferred from the structure]
- GPL-2.0-or-later: MIT is generally regarded as GPL-compatible. That was not checked against an FSF source here. [unverified]
- FSR 4 requires the **signed, unmodified** DLL (S4, S13). [verified-source]
- Recommendation [inferred]: ship the MIT-listed DLLs unmodified, with the MIT notice, and keep Block A material out of the GPL tree. Confirm the reading with AMD or a lawyer before publishing, because the file mixes restrictive and permissive blocks and the signed-binary requirement means users may have to supply the DLLs themselves.

## 9. Gaps and what was not done

- AMD's own pages (amd.com) were unreachable: AFMF 2 and the Adrenalin release notes are unverified. Driver minimums for Vulkan FSR and FG were not found.
- The Upscaling 4.1.2 doc vs release-note conflict on RX 6000 needs a test on an RX 6000 card, or a reply from AMD.
- Vulkan minimum versions for FSR upscaling and FG 3.1.x are not stated in the docs read.
- Dilation requirements for `dilatedDepth` and `dilatedMotionVectors` are not described.
- Motion-vector Y axis and the NDC snippet scale factor were not settled from the docs. Test with the debug view.
- ANGLE GL-texture to EGLImage to VkImage export is not tested. `EGL_KHR_gl_texture_2D_image` was not checked.
- Not read in full: FG Swapchain "Min framerate" and "VSync and Variable Refresh Rate" sections; FG API "Resource Lifetime" and letterboxing sections; FSR sample code. Not built or run.
- No SDK sample code was compiled. No runtime behaviour was measured.

## 10. Phase C findings from the local SDK copy (2026-12-04)

Source S24: FidelityFX SDK `v2.4.0` cloned from https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK
(tag commit 7539ae8b6568ad29ed78a753404351daf3b5cca7) into `refs/fidelityfx-sdk-2.4` (not committed). Paths
below are relative to `Kits/FidelityFX/`. Source S25: ANGLE source at commit 6a70f1e0c2c34c5d8eef34670ad05c2764598805
(`build/angle-work/angle`, fetched by tools/build_angle.ps1).

- Signed Vulkan DLLs ship in the tag: `signedbin/amd_fidelityfx_{loader,upscaler,framegeneration}_vk.dll` (+ loader
  .lib). [verified, S24]
- Upscaler API is `upscalers/include/ffx_upscale.h`, version 4.1.2. `FFX_UPSCALE_QUALITY_MODE_NATIVEAA = 0` (1.0x).
  Dispatch takes `commandList` (VkCommandBuffer on Vulkan), color/depth/motionVectors/exposure/reactive/T&C/output,
  `jitterOffset`, `motionVectorScale`, render/upscale size, `frameTimeDelta` (ms), `preExposure`, `reset`,
  `cameraNear/Far`, `cameraFovAngleVertical`, `viewSpaceToMetersFactor`, `flags`. [verified, S24 lines 87-112]
- Motion vectors: 2 floats per pixel, from the current pixel to its position in the previous frame, in pixel units
  ([-w,-h]..[w,h]). NDC MVs computed as `prevNDC.xy - curNDC.xy` are accepted with `motionVectorScale = (renderW,
  renderH)`. No jitter in MVs unless `FFX_UPSCALE_ENABLE_MOTION_VECTORS_JITTER_CANCELLATION`. Render-resolution
  MVs unless `FFX_UPSCALE_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS`. [verified, docs/techniques/
  super-resolution-upscaler.md lines 113-152]
- Y axis: the doc's NDC example has no Y flip. Jitter is converted with `-2*jitterY/renderHeight`. So Y follows the
  doc's NDC convention, where +Y is up and texture rows go down. Settle by test with the debug view. [inferred, S24]
- Depth: a single float, any precision. Flags `DEPTH_INVERTED` / `DEPTH_INFINITE`. On Vulkan, D32S8 is accepted
  and the stencil is ignored. [verified, same doc line 113]
- Dilation: `dilatedDepth` / `dilatedMotionVectors` are internal FSR resources; the application does not
  provide them. This closes the gap in section 9. [verified: neither name appears in ffx_upscale.h dispatch]
- FG swapchain on Vulkan replaces the application's swapchain. One creation struct takes physical device, device,
  `VkSwapchainCreateInfoKHR`, and game / async-compute / present / image-acquire queues (`VkQueueInfoFFXAPI`). Each
  queue has an optional `submitFunc` for queues submitted concurrently. Replacement functions are queried with
  `ffxQueryDescSwapchainReplacementFunctionsVK`. The swapchain creates 2 CPU threads. [verified,
  docs/techniques/frame-interpolation-swap-chain.md lines 33-113; framegeneration/include/vk/ffx_api_framegeneration_vk.h]
- Device setup in the SDK's own Vulkan framework (Kits/Cauldron2/framework/render/vk/device_vk.cpp lines 746-790):
  - extensions: VK_KHR_swapchain, VK_EXT_full_screen_exclusive, VK_EXT_hdr_metadata;
  - Vulkan 1.1/1.2/1.3 feature structs chained;
  - VK_KHR_cooperative_matrix and VK_EXT_shader_float8 (FSR 4 ML path);
  - VK_AMD_anti_lag with `antiLag = VK_TRUE`;
  - subgroupSizeControl.

  The FFX Vulkan backend also probes subgroup size control, float16/int8, synchronization2, descriptor indexing and
  others (backend/vk/ffx_vk.cpp lines 2097-2180). [verified, S24]
- ANGLE Vulkan interop on this commit:
  - GL_EXT_memory_object / GL_EXT_semaphore exist, but only the Fd and Fuchsia handle variants are enabled; there is
    no Win32 handle import (src/libANGLE/renderer/vulkan/vk_caps_utils.cpp lines 435-444). Sharing images with a
    second VkDevice is therefore not available on Windows. [verified, S25]
  - GL_ANGLE_vulkan_image is on (line 1338).
  - EGL_ANGLE_device_vulkan exposes ANGLE's VkInstance, VkPhysicalDevice, VkDevice, queue, queue family and
    vkGetInstanceProcAddr, plus `eglLockVulkanQueueANGLE` / unlock for sharing the queue
    (include/EGL/eglext_angle.h lines 385-403).
  - EGL_ANGLE_vulkan_image exports a VkImage and its create info from an EGLImage (lines 405-414). [verified, S25]
- Consequence for phases D/E: FSR has to run on ANGLE's own VkDevice and queue. The FG swapchain and
  VK_AMD_anti_lag / cooperative-matrix features must be enabled on that device. ANGLE does not enable them, so the
  ANGLE build needs a small patch to its device creation, or FG / Anti-Lag 2 are out. [inferred from the above]
