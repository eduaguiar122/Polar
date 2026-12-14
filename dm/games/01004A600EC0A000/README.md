# Immortals Fenyx Rising (`01004A600EC0A000`)

Base game 1.3.4 (the `.nup` meta block; NCM version 720896), SDK 10.4.0, NVN, Ubisoft's Anvil engine with Havok and Wwise. The dump is one base package, no updates and no add-ons: three code modules (`main`, `rtld`, `sdk`) and a RomFS of 615 files, 16.35 GB — 372 `.forge` world archives, 132 `.webm` videos, 109 Wwise `.pck` files and the root `ShaderDataNVN.bin`. On Android (Snapdragon 870 / Adreno 650, Turnip v27.0.0-R3), the game reaches open-world gameplay ("A Stranger Shore") at **22–29 fps**; two graphical bugs remain open and troubleshooting is currently paused.

## What it needs

| Setting | Where | Why |
|---|---|---|
| `modules main sdk` | [`game.tsv`](game.tsv) | `main` imports only from `sdk`; there is no `subsdk` on this build |
| `romfs_marker ShaderDataNVN.bin` | `game.tsv` | the root shader archive, present in every copy of the game |
| `zip_store .forge:.pck:.webm` | `game.tsv` | those files are already compressed or media |
| `mem_reserve`, `mem_alias`, `mem_stack`, `app_pool` | `game.tsv` | the survey's provisional split: the NPDM declares 8 MB of system resource and `main` never sets a heap, so the game maps its memory itself in a 4.375 GB alias region; refine after a real boot |
| `sys_resource 0x800000` | `game.tsv` | the NPDM declares 8 MB of system resource, enabling virtual address memory |
| `shader_groups ShaderDataNVN=global` | `game.tsv` | `ShaderDataNVN.bin` in `global`; per-level `.forge` shaders in `other` |
| `depth_mode zero` | `game.tsv` | Anvil selects near = 0 through `nvnDeviceSetDepthMode` (upstream `nxnative`) |
| `game_env DM_VK_WORKER=0 DM_VK_WALK_MEMO=0 DM_VK_WRITE_MEMO=0` | `game.tsv` | `DM_VK_WORKER=0` avoids async replay-worker races (`VK_ERROR_DEVICE_LOST`); `DM_VK_WALK_MEMO=0 DM_VK_WRITE_MEMO=0` clears concentric black/rainbow rings around the moon |
| [`dual_want.tsv`](dual_want.tsv) | profile | `03cbd63fe553b97c` writes colour output 1 blended with a `SRC1` factor |
| `status bring-up` | [`readiness.tsv`](readiness.tsv) | reaches open-world gameplay at 22–29 fps on Turnip, with two graphical bugs still open (paused) |

SDK 10.4.0 is much older than Mario's SDK 16: NVN object sizes, API versions and service layouts differ, so any boot failure must be checked against [NVN objects](../../../docs/reference/nvn-objects.md) rather than assumed to be the game's own code. The survey's rewrite-site census is in the work folder (see Survey).

## Shaders

`ShaderDataNVN.bin` (27.8 MB) is a set of Ubisoft **GPUCODEONLY** code-only archives. Each is a 0x10-byte header followed by a code area, a four-byte record and the control section that names the code length at `+0x704`. Graphics code areas begin with `0x12345678`; compute ones are headerless and their stage comes from the control's thread group at `+0x748`. The first blob holds headed code and the later ones headerless code; both pair by the same rule. This needed a new general reader in `shader_split.py` ([shaders.md](../../../docs/reference/shaders.md#ubisofts-gpucodeonly-shader-archives)), with `test_gpu_codeonly.py` covering both forms.

A further 20,311 distinct shaders live inside `scimitar` `.forge` archives (`DataNX_*_nvn.forge`, `DataNX_*_patch_01.forge`, `dlc_*/*.forge`, 56 files total) inside `THFIRE` (`33 aa fb 57 99 fa 04 10`, Oodle codec 10) compressed chunks (`dm/gfx/tools/forge.py` + `shader_split.py`).

The full split reads **22,889 distinct shaders** (905 compute, 15 domain, 95 geometry, 11 hull, 8,871 pixel, 12,992 vertex; 2,578 `global` and 20,311 `other`) with no `[RED]` lines, matching all 46 programs previously captured by `DM_NVN_SHDUMP=1`. There are no vertex / pixel variation pairs: every program is a single stage, so the split supplies no pairing table. The Vulkan build translates all **22,889 / 22,889** shaders into **26,515** `spirv-val`-valid SPIR-V modules (`150.4 MB` `dmsh_vk.lib`, `600.7 MB` before compression).

## Survey

The survey did not extract the 17 GB `.nup`: `01004A600EC0A000-work/make_survey_dump.py` beside it writes a folder dump whose RomFS files are **sparse** (real sizes and real 32-byte headers, no game data), so `build_ipa_from_nsp.py --survey-only` could read the ExeFS, the manifest, the rewrite-site census and the imports in place; `profile_guess.py` also read the `.nup`'s package paths directly. The report is `01004A600EC0A000-work/survey-dump/01004A600EC0A000_survey/survey.md`. The shader split then read the `.nup` directly; no game file was copied into the repository.

## Found on this game

- **Ubisoft's GPUCODEONLY shader archives**: first game with this container; the reader in `shader_split.py` is general ([shaders.md](../../../docs/reference/shaders.md#ubisofts-gpucodeonly-shader-archives)).
- **Ubisoft Anvil `.forge` `THFIRE` Oodle shader extraction** (`dm/gfx/tools/forge.py`, `shader_split.py`, `OodleNeed.java`): recovered the remaining 20,311 shaders (`46/46` of the missing shaders captured by `DM_NVN_SHDUMP=1`).
- **A bind wider than 32 handles**: the first phone run logged `[RED] bind handle count 49` tens of thousands of times; the host now records such a bind in consecutive chunks ([nvn-objects.md](../../../docs/reference/nvn-objects.md#a-bind-wider-than-32-handles)).
- **Sparse virtual pool buffer aliasing on Android** (`hle_nvn.c` `mtl_vpool_map`, `vka_mem.c`, `vka_draw.c`, `vka_spvpatch.c`): resolves virtual pool addresses to their placed physical pool segments for GPU buffers, buffer copies, texel buffers, `gmem_map`, host CPU reads, compact device-local index-buffer mirrors (`DM_VK_VPOOL_IB`), and 4 KiB-page BDA software page tables for fragmented virtual-pool SSBOs (`DM_VK_VPOOL_SSBO`, `vka_spv_vpool_ssbo()`).
- **Sparse `COMPRESSIBLE|IMAGE` texture streaming** (`vka_tex.c` `sparse_sampled`): allowed compressed sparse BC textures with `COMPRESSIBLE|IMAGE` flags to stream finer mips (`levels 2+9 -> 1+10 -> 0+11`, `0.0 MiB` zero texels).
- **Sparse virtual-pool `timg` CPU-write tracking** (`vka_tbuf.c`, `vka_mem.c` `vka_addr_next_phys` / `vka_vmap_any_dirty`): uses 4 KiB write-protection (`nvn_dirty_protect` / `nvn_dirty_since`) on backing physical runs so CPU streaming writes into already-mapped virtual-pool chunks (e.g. `144 MiB` mesh index buffer `tid 789`, `32 MiB` skinning buffer `tid 774`) incrementally re-copy only dirty runs.
- **Compute `STORAGE_TEXEL_BUFFER` integer retyping** (`vka_draw.c` `img_retype()`): `DMSH_VK_KIND_IMG` / `DMSH_VK_KIND_IMG_UBO` set `r.what = VKA_R_IMG` (not `VKA_R_TBUF`), so `img_retype()` previously skipped every compute `STORAGE_TEXEL_BUFFER`. Allowing `VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER` on `VKA_R_IMG` stopped Adreno/Turnip from flushing bitcasted small integers (`0x1p-149` = `1`) to zero in `R32_SFLOAT` views, restoring indirect compute dispatches, moonlight, and local lighting.
- **Deferred / coalesced BC alias sync across all write paths** (`vka_tex.c`, `vka_draw.c`, `vka_exec.c`): marks uncompressed 8/16 B/texel block-storage images dirty (`bc_dirty`) on render-pass color attachments, compute **and** fragment/graphics `STORAGE_IMAGE` (`imageStore`) writes, copies, and clears, then flushes once before read (outside any render pass). Fixed the `3808x3808` main terrain VT caches (`8650 -> 8647` BC3 albedo, `8651 -> 8648` BC5 normal, written via fragment `STORAGE_IMAGE` in a `34x34` pass) and eliminated the 76 ms burst spike from 126-tile `858x858 -> 3432x3432` BC3 uploads (down to 19.3 ms max GPU time).
- **Frame-0 `copied_frame` & graphics `tex_masks()` ordering** (`vka_tbuf.c`, `vka_draw.c`): fixed frame-0 `copied_frame == 0` returning `VK_NULL_HANDLE` for boot compute buffer textures (`vka_frame() + 1`), and moved `tex_masks()` before `make_images()` so UINT `FETCH1D` buffer textures get UINT 2D `timg`s created.
- **Runtime dual-source blend synthesis** (`vka_spvpatch.c` `vka_spv_dual_src()`, `DecIndex = 32`) and **`dual_want.tsv`** (`03cbd63fe553b97c`).
- **`vka_gfx_pipeline_vp()` stack-key zeroing** (`vka_draw.c`): fixed uninitialized `gkey_full` padding that leaked 86,717 duplicate graphics pipelines.

## Android bring-up (2026-11-27 to 2026-12-02, Snapdragon 870 / Adreno 650, Turnip v27.0.0-R3)

- **Resolved:**
  - Early `-4` GPU hang and 32 missing shaders cleared with the full 22,889-shader library and virtual-pool aliasing.
  - Missing 3D props, Fenyx, stairs, shipwreck, and cliffs resolved via `DM_VK_VPOOL_SSBO` + `DM_VK_VPOOL_IB` + sparse BC streaming.
  - Pitch-black foreground / zero moonlight resolved via `img_retype()` compute `STORAGE_TEXEL_BUFFER` retyping (`40e7c1ac`).
  - Pitch-black beach sand (terrain G-buffer `c0` albedo 56.7% -> 99.7%) and 76 ms VT upload spikes (down to 19.3 ms) resolved via unified deferred/coalesced `bc_dirty` BC-alias sync (`7e3c15c1`).
  - Giant grey stretched triangle behind the compass resolved via `nvn_dirty` CPU-write tracking on sparse `timg`s (`f1b72c6f`).
  - ASLR-triggered `VK_ERROR_DEVICE_LOST` when virtual pools landed at 32 KiB-aligned addresses (`0x...8000`) resolved by switching `vpool_ssbo` page tables from 64 KiB + bias to 4 KiB pages (`8f570dce`).
  - Async replay-worker `VK_ERROR_DEVICE_LOST` (Anvil submits from multiple `TaskThread`s and reuses indirect/guest buffers while `vk-replay` is behind) avoided by default via `DM_VK_WORKER=0` in `game.tsv`; concentric black/rainbow rings around the moon cleared via `DM_VK_WALK_MEMO=0 DM_VK_WRITE_MEMO=0` and `!has_tbuf` in `make_images()`; Anvil indirect culling clear (`31f233eeb98fea35`) ordered before atomic add (`c221fd01f1212d68`) in `vka_dispatch()` (ported from upstream `nxnative` `anvil_indirect_count_barrier`); duplicate `OpTypeVector` ID in `vka_spv_safe_fdiv()` fixed.
- **Open (paused):**
  - **Crimson-red brazier lighting (Green/Blue channels crushed):** The 4 braziers on the "A Stranger Shore" stairs cast saturated crimson-red light onto the stone stairs and left rock instead of warm orange-amber (flames themselves are normal orange-yellow). The `32x32x136` volumetric fog (`RGBA16F`, `binding 268` of `0345fe7dc78adfe5`) also shows `max R=1.05e-4, G=0, B=0, W=0.6538`. `bc7db41bc46442ce` (`pass 126242` draw 1) was ruled out via `DM_VK_SKIP_FS=bc7db41bc46442ce`; `pass 126241` (`aabd0f1439ab703d` + 23 tiled point-light variants) had `0` instances in `ind dump [15..38]` at frame 2500. Next step when resumed: isolate the exact pass/FS with `DM_VK_SKIP_FS` across the remaining HDR-scene passes (`pass 126240`, `126241`, `126242` draw 2, `126244`, `126245`, `126257`, `126258`).
  - **Pitch-black infinitely-stretched Greek temple columns:** The 4 static fluted temple columns behind the stairs (plus 1 ruin pillar behind them) sit at the right base positions on the stone platform, but stretch vertically straight off the top of the screen and render 100% flat pitch-black (only shaded by depth-based distance fog). All other static and skinned meshes (sand, stairs, rocks, cliffs, dead tree, shipwreck, Fenyx) match the Switch reference 1:1. Still present on `8f570dce` (4 KiB `vpool_ssbo` page tables). Next step when resumed: isolate the exact vertex shader with `DM_VK_SKIP_VS` (added in `8f570dce`).

## Status

Open-world gameplay ("A Stranger Shore") runs stably at **22–29 fps** on Snapdragon 870 / Adreno 650 (Turnip v27.0.0-R3) with no GPU hangs and 19.3 ms max streaming bursts. Beach sand, cliffs, stairs, shipwreck, sky, water, fire flames, and Fenyx render accurately; the two remaining graphical bugs above (crimson-red brazier lighting and stretched pitch-black temple columns) are paused for now. System-driver and Mac bring-up remain open, as in [03-bringup](../../../docs/agents/03-bringup.md) and [06-dev-loop](../../../docs/agents/06-dev-loop.md#checking-a-change-for-android).
