# GTA2 on Android, stage 2: Direct3D on Vulkan — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** GTA2's Direct3D draws on the tablet's Adreno through Vulkan instead of win32hle's software rasteriser, and its frames reach the screen through a Vulkan swapchain at 60 frames a second at 1752x1095. The pictures match the software path's, the game logic stays identical, and a failed Vulkan start falls back to software. The backend exposes the hooks the stage-3 3D view needs.

**Architecture:**
- **Mirror of the Mac, file for file.** `src/android/d3d_vulkan.c` mirrors pcrecomp's `d3d_metal.m` with the GTA2 patch (`build-macos/gta2-hle/d3d_metal.m`, 1527 lines), in behaviour and in structure. It sits on a small Metal-shaped helper, `src/android/vk/vkh.c`, over Vulkan 1.3.
- **Presentation split like the Mac's.**
  - `src/android/gta2_present_vk.c` mirrors `gta2_present_hle.m`: the host-side wiring, start, fallback and capture.
  - `src/android/gta2_vk_present.c` mirrors `gta2_metal_present.m`: the drawing. It draws the frame with the quantisation and the gamma table, and it does the composition that SDL's renderer does today: the five scale modes, the bars, crt and the F10 menu. It also owns the swapchain.
  - screen.c learns a Vulkan branch through one Android-only staged patch.
- **Shaders.** They are GLSL 450 in `src/android/shaders/`, compiled on the Mac at build time (`glslangValidator`, `spirv-opt -O`, `spirv-val`) and embedded as `uint32_t` arrays. The tablet never compiles a shader.
- **Two steps (the spec's 2a and 2b).** First, d3d_vulkan's frames come down to memory and SDL's GLES renderer still presents them. Then direct presentation goes through `SDL_Vulkan_CreateSurface` on screen.c's window, opened in its existing Vulkan mode (`hle_screen_gl = 2`).

**Tech Stack:**
- C17, NDK r30, CMake + Ninja, Vulkan 1.3. `libvulkan.so` is loaded by `dlopen`, so there is no link dependency.
- SDL2 2.32.10 (`SDL_vulkan.h`), with GLSL 450 and SPIRV-Tools from `/opt/homebrew/bin`.
- zsh scripts, Python 3 standard library (`python3 -I`), and adb to `HND2UPL6` through `$ADB`.

**Spec:** `docs/superpowers/specs/2026-12-12-gta2-android-design.md`: stage outline (etapa 2, 2a and 2b), decisions D1–D7 and rulings A1–A8. Precedent and format: `docs/superpowers/plans/2026-12-12-gta2-android-stage0.md` and its ledger (rulings AN1–AN7). Research: `.superpowers/sdd/gta2-android-research/portability.md` §4–5 and `pipeline.md` §3, §8 (in the main checkout).

**Starts:**
- **The branch.** Worktree `/Users/erik-martins/Desktop/recomp-new-worl/.claude/worktrees/android-s2`, branch `android-s2`, based on main `3887d68`. The tasks run in order, each on the previous one's output.
- **Stage 0's Task 6.** If it has landed on main (docs, the frame-rate rule), the controller rebases `android-s2` onto main before Task 1.
- **First, once:** `rsync -a /Users/erik-martins/Desktop/recomp-new-worl/src/recomp/ src/recomp/`. Then `ls src/recomp` lists `gen gen_d3ddll gen_dmavideo gen_gta2`.
- **The Mac build, once, through the slot,** when `build-macos/build.ninja` is missing:

  `cmake -S . -B build-macos -G Ninja -DPCRECOMP_HOME=/Users/erik-martins/Desktop/pcrecomp -DGTA2_BUILD_TESTS=ON -DGTA_FAST_ICALLS=ON -DWITH_FFMPEG=ON && cmake --build build-macos -j8`

  The Mac gate and the Mac Metal reference sessions need it.
- **On the tablet:** the stage-0 APK and data (`push_data.sh`), as stage 0 left them.

## Global Constraints

- **A1, isolation (spec).** Vulkan on Android only. The Mac stays Metal-only with identical behaviour.
  - Android code lives in `src/android/`, `tools/android/`, `tests/android/` and `cmake/Gta2Android.cmake`.
  - **No task is expected to touch a shared file.** `CMakeLists.txt`, `cmake/Gta2Hle.cmake`, `src/macos/*`, `config/*` and `tools/*.py` stay byte-identical. A task that finds it must change one does it only inside `#ifdef __ANDROID__` and runs the Mac gate after.
  - The final task proves it: `git diff 3887d68 --stat -- CMakeLists.txt cmake/Gta2Hle.cmake src/macos config tools/*.py` prints nothing.
- **Mac gate** (final task, and after any task that touches a shared file):

  `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "android s2 Mac gate (recomp-new-worl): ~12 min" zsh -c 'cd /Users/erik-martins/Desktop/recomp-new-worl/.claude/worktrees/android-s2 && cmake --build build-macos -j8 && GTA2_DATA=/Users/erik-martins/Desktop/recomp-new-worl/gta2-game/extracted/data GTA_AUDIO_MUTE=1 ctest --test-dir build-macos'`

  Every target builds, `gta1` included, and every test passes. GTA1 and London are untouched.
- **S2-1, structure.**
  - `d3d_vulkan.c` mirrors `d3d_metal.m` one-to-one in behaviour, on the helper `src/android/vk/` (vkh). The helper wraps:
    - command buffers on timeline semaphores (`commit` / `waitUntilCompleted` / `status` / completion handlers);
    - dynamic-rendering passes with load and store;
    - push constants (`setBytes`) and push descriptors (`setTexture` / `setBuffer`);
    - a per-commit transient ring (`newBufferWithBytes`);
    - textures with staged upload and mipmaps, blit and compute;
    - layout tracking, so callers see Metal's hazard-free model;
    - a sampler cache and a persistent pipeline cache.
  - Every shader is GLSL 450, listed in `src/android/shaders/shaders.txt` (and in `tests/android/shaders/shaders.txt` for the self-test). Each one goes through `glslangValidator -V --target-env vulkan1.3`, then `spirv-opt -O`, then `spirv-val --target-env vulkan1.3`, then `tools/android/spv_embed.py`, into `build-android/gta2-android-spv/<name>.spv.h`.
  - **No runtime shader compilation on the tablet.** The opt pass also takes away the pes13 Adreno crash pattern (large Function-storage arrays indexed in loops). Shaders keep local arrays at 4 elements or fewer.
  - **pes13 code reuse: allowed, done narrowly, with attribution.**
    - **The finding.** The pes13 Vulkan backend lives in the ps3recomp toolkit at `/Users/erik-martins/Desktop/ps3recomp-pes-up` (commit `e85647a33ce5f9391788f0e3f52ab395a7fe6a89`, upstream `github.com/sp00nznet/ps3recomp`). It is **MIT-licensed**, "Copyright (c) 2026 Ned Heller / sp00nznet" (its `LICENSE`), with many contributors, the owner included. `rsx_vulkan_backend.c` carries no per-file licence header. Its SMAA source is a separate MIT licence (Jimenez et al.) and is **not** reused here. MIT is compatible with this repository (MIT, sp00nz).
    - **What may be adapted:**
      - the `dlopen` loader and entry-point loading (`libs/video/rsx_vulkan_backend.c:313-382`);
      - device picking (`:490-583`);
      - the pipeline-cache file (`:383-489`);
      - swapchain creation, loss and recreation (`:2256-2450`, `:2581-2638`).
    - **Attribution.** Any file adapting them starts with `Adapted from ps3recomp (MIT, Copyright (c) 2026 Ned Heller / sp00nznet), libs/video/rsx_vulkan_backend.c at e85647a, lines …; see src/android/vk/LICENSE.ps3recomp.txt`. That file holds the MIT text verbatim. Nothing else is copied.
- **S2-2, presentation: a small Android present module, not inside the backend.** The Mac splits it three ways, and Android keeps the same split:
  - **The backend.** `d3d_metal.m` knows nothing of windows. It only hands out ring textures (`hle_metal_frame`, `hle_metal_flip_hook`).
  - **The host wiring.** `gta2_present_hle.m` wires screen.c's hooks to those textures and owns start, fallback and capture.
  - **The drawing.** `gta2_metal_present.m` draws a frame into a target.
  - **On Android:**
    - `d3d_vulkan.c` stays window-free, which keeps it 1:1 with `d3d_metal.m` and lets stage 3 reuse it untouched.
    - `gta2_present_vk.c` mirrors `gta2_present_hle.m`.
    - `gta2_vk_present.c` mirrors `gta2_metal_present.m`. It also owns the `VkSurfaceKHR` (from `SDL_Vulkan_CreateSurface` on `hle_screen_sdl_window()`) and the swapchain, which on the Mac belong to SDL's Metal renderer.
    - Stage 4's effects plug into these two files, as they plug into the Mac's.
  - The window's API must be chosen before `hle_screen_open`. So Android's `hle_d3d_metal_enable` does every step that can fail without a window (loader, instance, device, shaders). Only then does it set `hle_screen_gl = 2`.
- **S2-3, parity.**
  - **Same ticks, same pictures.** For the same scripted inputs (the audit scenarios `replay-walk` and `classic-driving`), the Vulkan tick shots must match the software path's: **every compared tick shot has ≥ 95% of its pixels within 16 levels** (largest channel difference, at no shift; the spec's "mesma régua do Mac"). The tick logs must show **0 differing ticks**.
  - **Against the Mac.** Vulkan versus the Mac's Metal at the same scenario and settings is judged by the same rule, wherever the two tick logs agree. Ticks that disagree are reported with their first difference, not judged.
  - **Direct versus readback.** Direct presentation versus `GTA2_PRESENT_READBACK` must be bit-exact (100% identical).
  - **The smoke still passes:** `smoke.sh` gives `SMOKE PASS` in every mode.
- **S2-4, performance.** At least 60 fps at 1752x1095 while walking (the smoke's `fps:` line) and while driving (`classic-driving`'s drive window). Judged as a mean of the `[screen]` 5-second windows **≥ 59.5** (a paced 60 reads 59.8–60.2). Never met by lowering the resolution or the frame rate: below target, the task reports to the controller.
- **S2-5, fallback.**
  - **Early failures.** A Vulkan failure at `loader`, `instance`, `device` or `shaders` falls back to the software rasteriser with `[vk] <step> failed (<why>): software rendering`, as the Mac's `[metal] no Metal device: software rendering`.
  - **Late failures.** A failure at `surface` or `swapchain` falls back to Vulkan frames through memory on SDL's GLES renderer.
  - **The test knob** is `GTA2_VK_FAIL=<step>` in `env.txt`, which `stop.sh` deletes.
- **S2-6, stage 3 readiness.** The hooks in Task 4's and Task 5's Interfaces (`hle_vk_*`) are the Vulkan names of the `hle_metal_*` hooks that `gta2_view3d*.m` and `gta2_present_hle.m` use. A self-test proves each one on the tablet. The 3D view itself is not built here.
- **A6, no stubs.** Every symbol either does its work or keeps the Mac's no-GPU or 3D-off behaviour with a log line. The 51 Mac GPU symbols are defined exactly once across `gta2_android_nogpu.c`, `d3d_vulkan.c` and `gta2_present_vk.c`, checked by `tools/android/check_gpu_symbols.py` after every build.
- **Names.** Symbols that the shared C (`gta2_main.c`, `gta2_lighting.c`) reads keep their Mac names, and `d3d_vulkan.c` defines them:
  - `hle_d3d_metal_enable` (defined in `gta2_present_vk.c`);
  - `hle_metal_fault`, `hle_metal_lights`, `hle_metal_lit_prim`;
  - `hle_metal_pixel_lights`, `hle_metal_lazy_locks`, `hle_metal_wait_latest`;
  - `hle_metal_texture_hook`, `hle_metal_free_hook`.

  Everything only `.m` files use on the Mac gets a Vulkan-typed `hle_vk_*` name in `src/android/d3d_vk.h`.
- **Internal formats.**
  - Render targets and `copy_texels` destinations are `VK_FORMAT_R8G8B8A8_UNORM`: attachment, sampled, storage and transfer usage, storage-capable on every Vulkan device.
  - Draw textures are `VK_FORMAT_B8G8R8A8_UNORM` sampled (the argb cache's byte order, uploaded as is), and key textures `VK_FORMAT_R8_UINT`.
  - Depth is `VK_FORMAT_D32_SFLOAT` with depth clamp on, like Metal's `MTLDepthClipModeClamp`.
  - The swapchain is a `*_UNORM` format, never sRGB, so values pass unchanged.
  - Readback buffers use `HOST_VISIBLE|HOST_COHERENT|HOST_CACHED` memory.
- **Threads.** Every helper, backend and presenter call runs on the game thread, the one that called `hle_screen_open`. The lazy-lock fault path runs on that thread too. The helper has no locks, and stage 3 must keep to this or add one.
- **Ini defaults (D2, unchanged):** `res=1752x1095`, `fps=60`, `scale=integer`, `widescreen=1`, `picture=Classic`. If stage 0's frame-rate rule lowered `push_data.sh`'s defaults, Task 7 restores these once the target is met.
- **Testing (A8, AN2, AN4, AN5, AN7).**
  - Every build, host test and device run goes through `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "<what> (recomp-new-worl): ~N min" <cmd>`.
  - Device scripts call `$ADB` (a zsh array) and hold `device_lock`. They start with `tablet_preflight` (Task 1): asleep, dozing, our app or the launcher in front, or wait at most 9 minutes; never close another app.
  - The intro waits for one press (AN7).
  - Device runs are unmuted; Mac runs use `GTA_AUDIO_MUTE=1`. We test alone: the owner never tests.
  - Each device step's screenshots are looked at by the implementer, who writes what they show into the task's `notes.txt`.
- **Evidence** goes to `work/android/s2-t<N>/` (git-ignored). The numbers end up in `docs/android.md` and the audit section.
- **Commits:** English, the repo's style, title "GTA2 on Android, stage 2: …". No Co-Authored-By or attribution line, no push. Stage only the task's paths (`git add <paths>`). Never `git stash`.

## Review Focus

1. **The owner launches from the launcher after our tests.** No test knob survives (`GTA2_SOFTWARE_D3D`, `GTA2_VK_FAIL`, `GTA2_PRESENT_READBACK`, `GTA2_VK_HOOKTEST`), and the owner's ini comes back byte-identical after a scenario run that wrote a test ini (fps 30). Pinned in:
   - Task 3, Step 6: `cmp` of the device ini against the copy saved before;
   - Task 6, Step 5: a plain launch after the fallback runs logs no knob and draws with Vulkan.
2. **HOME and back during play.** The ANativeWindow is replaced, so the old surface is lost. The picture must come back with no crash and no black screen. Pause and resume semantics stay stage 1's. Pinned in Task 5, Step 9 (HOME, relaunch, `[present] swapchain recreated (surface lost)`, a non-flat screenshot, the pad still walks).
3. **The tablet turned 180° (sensorLandscape).** The picture must stay upright. Pinned in Task 5, Step 10: `user_rotation 3` with the owner's rotation settings restored by a trap, and the screenshot upright.
4. **F10 opened over the Vulkan picture.** The menu must draw, take keys and change a setting. Pinned in Task 5, Step 8 (screenshot of the menu, Scaling → nearest chosen by keys, `[screen] menu: nearest` and the picture's mode changed).
5. **A long session.** Textures are remade on every content change, so a leak would grow until the low-memory killer ends the game. Pinned in Task 7, Step 6: 10 minutes in the city with `[vk]` memory at 10 min within 10% of its 2-min value.

---

### Task 1: The Vulkan helper and the shader build, proven on the tablet by a native self-test

**Files:**
- Create: `src/android/vk/vkh_loader.h`, `src/android/vk/vkh_loader.c` (adapted loader, attribution header), `src/android/vk/LICENSE.ps3recomp.txt`.
- Create: `src/android/vk/vkh.h`, `src/android/vk/vkh.c`.
- Create: `src/android/shaders/shaders.txt` (empty list with its format comment; Task 2 fills it).
- Create: `tests/android/shaders/shaders.txt`, `tests/android/shaders/selftest.vert`, `selftest_tex.frag`, `selftest_color.frag`, `selftest_pack.comp`, `selftest_unpack.comp`.
- Create: `tools/android/spv_embed.py`, `tools/android/vk_selftest.sh`, `tests/android/vkh_selftest.c`.
- Modify: `cmake/Gta2Android.cmake`:
  - `find_program` for `glslangValidator`, `spirv-opt` and `spirv-val` (REQUIRED, in `/opt/homebrew/bin`);
  - a function `gta2_android_spirv(listfile outdir outvar)` that reads a `shaders.txt` and adds one custom command per line;
  - the vkh sources added to `gta2_android`;
  - a new executable target `gta2_vkh_selftest` (vkh + test shaders + `tests/android/vkh_selftest.c`, links `dl log m`).
- Modify: `tools/android/env.sh`: `tablet_preflight` moved out of `smoke.sh`, with the same behaviour and exit-2 lines.
- Modify: `tools/android/smoke.sh`: calls `tablet_preflight`.
- Modify: `tools/android/host_tests.sh`: the shader and embed checks.

**Interfaces:**
- Consumes: stage 0's `env.sh` (`$ADB`, `device_lock`, `device_unlock`, `NDK_BIN`), `build.sh`.
- Produces:
  - **`shaders.txt` format.** One shader per line: `<name> <stage vert|frag|comp> <file> [-DNAME=VALUE ...]`; `#` starts a comment. The output is `build-android/gta2-android-spv/<name>.spv.h`, defining `static const uint32_t gta2_spv_<name>[]` and `#define gta2_spv_<name>_size <bytes>`.
  - **`spv_embed.py IN.spv NAME OUT.h`.** Exit 1 unless the file is a whole number of words starting with magic `0x07230203`.
  - **`vkh_loader.h`:**
    - `VK_NO_PROTOTYPES`, `<vulkan/vulkan.h>`;
    - an X-macro `VKH_GLOBAL_FUNCS(X)` / `VKH_INSTANCE_FUNCS(X)` / `VKH_DEVICE_FUNCS(X)` declaring `extern PFN_vkX vkX;` for every entry point used, so callers write plain `vkCmdDraw(…)`;
    - `int vkh_load(char *why, size_t n);` (dlopen `libvulkan.so`, 0 or -1);
    - `int vkh_load_instance(VkInstance i);`
    - `int vkh_load_device(VkDevice d);`
  - **`vkh.h` (the Metal-shaped helper).** Opaque `vkh_tex_t` (`id<MTLTexture>`), `vkh_buf_t` (`id<MTLBuffer>`), `vkh_cmd_t` (`id<MTLCommandBuffer>`) and `vkh_pipe_t` (a pipeline and its layout). The declarations:
    ```c
    typedef struct { VkInstance instance; VkPhysicalDevice phys; VkDevice dev; VkQueue queue; uint32_t family;
                     VkPhysicalDeviceProperties props; int bc, r32f_blend; } vkh_dev_t;
    typedef struct { const char *cache_path; const char *fail_step; } vkh_init_t;   /* fail_step: GTA2_VK_FAIL, or NULL */
    int  vkh_init(const vkh_init_t *o, char *step, size_t step_n, char *why, size_t why_n); /* 0, or -1: step loader|instance|device */
    const vkh_dev_t *vkh_dev(void);                 /* NULL before init or after a failure */
    void vkh_shutdown(void);
    enum { VKH_TEX_SAMPLED = 1, VKH_TEX_STORAGE = 2, VKH_TEX_ATTACHMENT = 4, VKH_TEX_TRANSFER = 8, VKH_TEX_TRANSIENT = 16 };
    vkh_tex_t *vkh_tex_new(VkFormat f, int w, int h, int levels, unsigned usage);
    void vkh_tex_release(vkh_tex_t *t);             /* freed once every command buffer committed so far is done */
    int  vkh_tex_w(const vkh_tex_t *t), vkh_tex_h(const vkh_tex_t *t); VkFormat vkh_tex_format(const vkh_tex_t *t);
    int  vkh_tex_replace(vkh_cmd_t *c, vkh_tex_t *t, int x, int y, int w, int h, const void *px, size_t row_bytes); /* staged, into c's prologue */
    void vkh_tex_mipmaps(vkh_cmd_t *c, vkh_tex_t *t);
    enum { VKH_USE_ATTACH = 1, VKH_USE_SAMPLED, VKH_USE_STORAGE_R, VKH_USE_STORAGE_W, VKH_USE_COPY_SRC, VKH_USE_COPY_DST };
    void vkh_use(vkh_cmd_t *c, vkh_tex_t *t, int use);   /* the barrier a use needs; outside a pass only */
    enum { VKH_DEVICE = 0, VKH_HOST_WRITE = 1, VKH_HOST_READ = 2 };   /* host read: HOST_CACHED */
    vkh_buf_t *vkh_buf_new(size_t n, VkBufferUsageFlags usage, int host);
    void *vkh_buf_map(vkh_buf_t *b); VkBuffer vkh_buf_handle(const vkh_buf_t *b); void vkh_buf_release(vkh_buf_t *b);
    void *vkh_transient(vkh_cmd_t *c, size_t n, size_t align, VkBuffer *buf, VkDeviceSize *off);   /* per commit, recycled when done */
    vkh_cmd_t *vkh_cmd_begin(void);
    void vkh_commit(vkh_cmd_t *c);                  /* submits [prologue, body]; signals the timeline */
    void vkh_wait(vkh_cmd_t *c);  int vkh_done(const vkh_cmd_t *c);
    void vkh_on_done(vkh_cmd_t *c, void (*fn)(void *), void *arg);   /* run by vkh_poll on this thread, in commit order */
    void vkh_poll(void);
    vkh_cmd_t *vkh_cmd_retain(vkh_cmd_t *c); void vkh_cmd_release(vkh_cmd_t *c);
    VkCommandBuffer vkh_cmd_vk(vkh_cmd_t *c);       /* for code that records its own commands (stage 3) */
    enum { VKH_LOAD, VKH_CLEAR, VKH_DONTCARE };
    typedef struct { vkh_tex_t *tex; int load; float clear[4]; int store; } vkh_attach_t;
    void vkh_pass_begin(vkh_cmd_t *c, const vkh_attach_t *colors, int ncolor, const vkh_attach_t *depth);
    void vkh_pass_end(vkh_cmd_t *c);  int vkh_in_pass(const vkh_cmd_t *c);
    typedef struct { VkDescriptorType type; VkShaderStageFlags stages; } vkh_binding_t;
    typedef struct { const vkh_binding_t *bindings; int nbindings; uint32_t push_bytes; } vkh_layout_desc_t;
    typedef struct { const uint32_t *vs, *fs; size_t vs_n, fs_n; vkh_layout_desc_t layout;
                     const VkVertexInputAttributeDescription *attrs; int nattrs; uint32_t stride;
                     VkPrimitiveTopology topology; VkFormat colors[4]; int ncolor; VkFormat depth;
                     VkPipelineColorBlendAttachmentState blend[4]; } vkh_gfx_desc_t;
    vkh_pipe_t *vkh_pipe_graphics(const vkh_gfx_desc_t *d);   /* dynamic: viewport, scissor, depth test/write/op, cull */
    vkh_pipe_t *vkh_pipe_compute(const uint32_t *cs, size_t n, const vkh_layout_desc_t *l);
    void vkh_set_pipe(vkh_cmd_t *c, vkh_pipe_t *p);
    void vkh_set_bytes(vkh_cmd_t *c, VkShaderStageFlags st, uint32_t off, const void *p, uint32_t n);
    void vkh_set_tex(vkh_cmd_t *c, int binding, vkh_tex_t *t, VkSampler s);   /* push descriptor */
    void vkh_set_buf(vkh_cmd_t *c, int binding, VkBuffer b, VkDeviceSize off, VkDeviceSize n);
    void vkh_set_vertices(vkh_cmd_t *c, VkBuffer b, VkDeviceSize off);
    void vkh_set_viewport(vkh_cmd_t *c, int w, int h);  void vkh_set_scissor(vkh_cmd_t *c, int x, int y, int w, int h);
    void vkh_set_depth(vkh_cmd_t *c, int test, int write, VkCompareOp op);
    void vkh_draw(vkh_cmd_t *c, uint32_t first, uint32_t count);
    void vkh_dispatch(vkh_cmd_t *c, uint32_t gx, uint32_t gy);              /* after vkh_set_pipe of a compute pipe */
    void vkh_copy_tex(vkh_cmd_t *c, vkh_tex_t *src, vkh_tex_t *dst, int w, int h);
    void vkh_copy_tex_to_buf(vkh_cmd_t *c, vkh_tex_t *src, vkh_buf_t *dst, int w, int h);
    void vkh_copy_buf(vkh_cmd_t *c, VkBuffer src, VkDeviceSize off, vkh_buf_t *dst, size_t n);
    VkSampler vkh_sampler(VkFilter f, VkSamplerAddressMode a, float aniso);   /* cached */
    int  vkh_cache_save(void);                      /* the pipeline cache to o->cache_path: 0, or -1 */
    ```
  - **Hazard rules.** `vkh_set_tex` inside a pass, on a texture not already ready for that use, logs `[vkh] <format> <w>x<h> not ready for sampling inside a pass` and counts a bug (`vkh_bugs()`, returning `unsigned`). Callers `vkh_use` before `vkh_pass_begin`.
  - **What `vkh_init` requires** (Vulkan ≥ 1.3; missing any → step `device`, why names it):
    - the extensions `VK_KHR_push_descriptor` and `VK_KHR_swapchain` (instance: `VK_KHR_surface`, `VK_KHR_android_surface`);
    - the features `dynamicRendering`, `synchronization2`, `depthClamp`, `independentBlend` and `storageBuffer16BitAccess`.
  - **Recorded, not required:** `textureCompressionBC` (`bc`, stage 3) and `R32_SFLOAT` colour-attachment blending (`r32f_blend`, Task 4).
  - **`GTA2_VK_FAIL` is read by `vkh_init`** for `loader`, `instance` and `device`. Each logs `[vk] GTA2_VK_FAIL=<step>: failing on purpose (a test)` and fails at that step, after doing the real work before it.
  - **`tablet_preflight`** (env.sh) returns 0 when the tablet may be used. Otherwise it prints one of smoke's exit-2 lines and returns 2.
  - **`vk_selftest.sh [--again]`** holds `device_lock`, runs `tablet_preflight`, then pushes `build-android/gta2-vkh-selftest` to `/data/local/tmp/gta2-vkh/` and runs it there with cache path `/data/local/tmp/gta2-vkh/cache.bin`. It prints its output and exits with its code.

- [ ] **Step 1: Write the host checks first** (`host_tests.sh`).
  - Every line of both `shaders.txt` files compiles, optimises and validates with the exact command chain of S2-1. Print `shaders: <n> compiled, optimised and valid` (Task 1: 5).
  - `spv_embed.py` turns a known 20-byte file into a header whose words read back equal, and refuses a 6-byte file and a file with a wrong magic: `spv_embed: ok`.
  - Run `zsh tools/android/host_tests.sh`. Expected: FAIL (no shaders, no `spv_embed.py`).
- [ ] **Step 2: Write `tests/android/vkh_selftest.c`.**
  - It prints `vkh selftest: <name> ok` or `vkh selftest: <name> FAIL (<why>)` per test, then `vkh selftest: <k> of 8 ok`, and exits 0 only when all pass. The tests, in order:
    1. **`probe`.** `vkh_init` returns 0. It prints:
       - `vkh: <deviceName>, Vulkan <maj>.<min>.<patch>, driver <hex>`;
       - one line per required feature or extension, `yes` or `no`;
       - `bc <0|1>`, `r32f_blend <0|1>`;
       - the readback memory type's flags (it must include `HOST_CACHED`).
    2. **`pack_unpack_565`.** A 61x37 surface image with pitch 128 bytes, filled with pseudo-random RGB565 (seed 1), is unpacked into an RGBA8 target and packed back. Every row's first 122 bytes are equal.
    3. **`pack_unpack_8888`.** The same at 61x37, pitch 256: masks `0xFF0000/0xFF00/0xFF/0`, then with alpha `0xFF000000`. Equal bytes.
    4. **`pass_blend`.** A 64x64 target is cleared to (0,0,255,255). A triangle over its left half is drawn with colour (255,0,0,128), blend SRC_ALPHA/ONE_MINUS_SRC_ALPHA. Pixel (16,32) reads (128±1, 0, 127±1).
    5. **`depth`.** On D32_SFLOAT cleared to 1.0, a quad at z 0.5 is drawn green, then one at z 0.7 red, with LESS. The centre reads green.
    6. **`texture_fetch`.** A 4x4 B8G8R8A8 texture through `vkh_tex_replace`, drawn as a full 4x4 quad with `texelFetch`. The 16 pixels read back as the texels (byte order converted).
    7. **`transient_ring`.** Three commits, each taking ¾ of the ring with its own pattern, each read back with `vkh_copy_buf`. All three patterns are intact, and `vkh_on_done` ran 3 times in commit order.
    8. **`pipeline_cache`.** `vkh_cache_save()` returns 0. With `--again`, the init log has `[vkh] pipeline cache: <n> bytes from <path>` with n > 0, else `none yet`.
- [ ] **Step 3: Implement** `spv_embed.py`, `gta2_android_spirv`, the loader, the helper and the test shaders. Then run the host checks. Expected: `shaders: 5 compiled, optimised and valid`, `spv_embed: ok`, and stage 0's lines, exit 0.
- [ ] **Step 4: Build** through the slot: `zsh tools/android/build.sh && ninja -C build-android gta2_vkh_selftest`. Expected:
  - exit 0, no warnings in `src/android/vk/`;
  - `$NDK_BIN/llvm-readelf -d build-android/libmain.so | grep NEEDED` still has no `libvulkan.so`, nor does the self-test (dlopen only).

  Save the outputs to `work/android/s2-t1/build.txt`.
- [ ] **Step 5: The device self-test** (slot, ~3 min):

  `zsh tools/android/vk_selftest.sh > work/android/s2-t1/selftest-1.txt; zsh tools/android/vk_selftest.sh --again > work/android/s2-t1/selftest-2.txt`

  Expected: both files end `vkh selftest: 8 of 8 ok`, and run 2 shows the cache loaded. **If `probe` reports a required item `no`, stop and report to the controller** with the probe lines. No design change is made without a ruling.
- [ ] **Step 6: smoke.sh still passes after the preflight move** (slot, ~5 min): `zsh tools/android/smoke.sh`. Expected: `SMOKE PASS`, software path as in stage 0.
- [ ] **Step 7: Commit:** "GTA2 on Android, stage 2: a Metal-shaped Vulkan helper, shaders built on the Mac, proven by a self-test on the tablet".

### Task 2: `d3d_vulkan.c`: Direct3D drawn on the GPU, frames down to memory (stage 2a)

**Files:**
- Create: `src/android/d3d_vk.h`, `src/android/d3d_vulkan.c`.
- Create, in `src/android/shaders/`:
  - `d3d.vert`;
  - `d3d.frag` (`-DDIST=1` gives `d3d_dist_frag`);
  - `clear.frag` (and `clear_dist_frag`), `blit.frag` (and `blit_dist_frag`);
  - `pack.comp`, `unpack.comp`, `keycopy.comp`.

  List them in `shaders.txt`.
- Create: `src/android/gta2_present_vk.c` (in this task, only `hle_d3d_metal_enable`).
- Create: `tools/android/check_gpu_symbols.py`, `tests/android/mac_gpu_symbols.txt` (the 51 names, one per line, taken from stage 0's `gta2_android_nogpu.c`).
- Modify:
  - `src/android/gta2_android_nogpu.c`: remove `hle_d3d_metal_enable`;
  - `src/android/gta2_android_main.c`: no forced software (below), the default `GTA2_VK_CACHE=@FILES@/cache/vk-pipelines.bin`, and the banner `GTA2 stage 2`;
  - `cmake/Gta2Android.cmake`: the sources;
  - `tools/android/build.sh`: it runs `check_gpu_symbols.py` after the link;
  - `tools/android/smoke.sh`, `tools/android/smoke_check.py`, `tests/android/smoke_check_test.py`.

**Interfaces:**
- Consumes: vkh (Task 1); win32hle's `d3d_gpu.h` (`d3d_gpu_t`, `hle_d3d_gpu`), `d3d_raster.h` (`rstate_t`, `rvert_t`, `surf_t`), and the staged `ddraw.c` hooks (`hle_dd_free_hook`, `hle_dd_flip_hook`, `hle_dd_sync_hook`, `hle_dd_blit_hook`, `hle_dd_frame_hook`).
- Produces:
  - `int hle_d3d_vulkan_enable(void);` (`d3d_vk.h`), for the cases below:
    - **Success:** `vkh_init`, the shader modules, the pack, unpack and keycopy pipelines, the clear and blit pipelines (both depth options and both alpha options) and the blank textures all made. The ddraw hooks are set, then `hle_d3d_gpu`, and it logs `[vk] drawing on <deviceName> (Vulkan <a.b.c>)`. Returns 0.
    - **A failed step:** it logs `[vk] <step> failed (<why>): software rendering`, undoes what it made (`vkh_shutdown`) and returns -1. Step `shaders` covers modules and pipelines, and `GTA2_VK_FAIL=shaders` fails there on purpose.
  - `const vkh_dev_t *hle_vk_device(void);`: NULL unless enabled (`hle_metal_device`).
  - `int hle_d3d_metal_enable(void);` (`gta2_present_vk.c`, the name `gta2_main.c` calls): returns `hle_d3d_vulkan_enable()`. Task 5 adds the window choice.
  - **The `d3d_gpu_t` behaviour** is `{ "vulkan", triangle, line, clear, end_scene, sync }`, with `d3d_metal.m`'s semantics function for function (records, dirty list, batches by `memcmp` of `rstate_t`, flip ring of 8 packed to memory, `m_frame`, `m_touch`, `m_sync`, `m_blit`, `m_free`, `m_flip`). Its pipeline key is Metal's key plus the topology class (triangles, lines, points). Depth state, cull, viewport and scissor are dynamic.
  - **Shader mapping:**
    - Push constants: U (96 B: `int4 a,b,c,d; float4 tf, fogc`) for the fragment stage, and the target size (8 B) for the vertex stage. The lights LS go in a uniform buffer from the transient ring, written again only when they change within a commit.
    - Vertices are attributes in this order: `p, dif, spec, wp, base` (vec4 each), then `uv` (vec2) and `mask` (uvec2), 96 bytes.
    - Vulkan's clip y points down, so the vertex shader writes `ny = y / h * 2 - 1` where Metal writes `1 - y / h * 2`. The pixels are the same.
    - `rh` is `noperspective` and `mask` is `flat`. Textures are combined image samplers with a nearest sampler; `texelFetch` ignores filtering.
  - **The glue.** env.txt `GTA2_SOFTWARE_D3D=1` selects software, and no longer is it forced. The line `[android] Direct3D: Vulkan unless env.txt sets GTA2_SOFTWARE_D3D=1` replaces stage 0's "overruled" line.
  - **`check_gpu_symbols.py BUILD_DIR`** (run with `$NDK_BIN/llvm-nm`):
    - it prints `gpu symbols: 51 defined once (nogpu <a>, d3d_vulkan <b>, present_vk <c>)`;
    - it exits 1, naming the symbol, when one is missing, defined twice, or not on the list.
  - **Smoke modes.** `smoke.sh [--env FILE] [--expect software|memory|vulkan|fallback]`, where `--env` lines are appended to its env file. It writes `expect.txt`, and `smoke_check.py verdict` adds the check `renderer`:
    - `software`: no `[vk] drawing on` line, and `[screen] … renderer opengles2`.
    - `memory`: `[vk] drawing on` and `[present] frames through memory`.
    - `vulkan` (Task 5): `[vk] drawing on` and `[present] frames stay on the GPU: Vulkan swapchain`.
    - `fallback`: `[vk] … failed (` and the software lines.
    - The default is `memory` in this task, and `vulkan` from Task 5.
    - In later steps, `--env <VAR=value, …>` means a file in the task's evidence folder holding those lines.
  - The diagnostics `HLE_METALTRACE` and `HLE_METAL_POINT` become `HLE_VKTRACE` and `HLE_VK_POINT`, with the same meaning.
  - The smoke also sets `HLE_VKSTATS=1`. Its `[vk]` stats lines come in Task 7; until then nothing reads it.

- [ ] **Step 1: Write the failing tests.**
  - `smoke_check_test.py` gains `test_renderer_memory` (a fixture log with `[vk] drawing on Adreno (TM) 825` and `[present] frames through memory` passes under `memory`), `test_renderer_mismatch` (that log under `software` → `SMOKE FAIL:` naming `renderer`), and `test_renderer_fallback`.
  - A host check runs `check_gpu_symbols.py` against a fixture of three `llvm-nm`-style listings: a fixture with `hle_d3d_metal_enable` twice exits 1 and names it.
  - Run `zsh tools/android/host_tests.sh`. Expected: FAIL.
- [ ] **Step 2: Port the MSL `g_src` of `build-macos/gta2-hle/d3d_metal.m:41-258` to the GLSL files**, entry point for entry point (`vs`, `fs`, `fs_d`, `fs_clear`, `fs_clear_d`, `fs_blit`, `fs_blit_d`, `pack`, `unpack`, `keycopy`).
  - Port the whole `shade()`: lights, soft shadow, aniso, colour key, alpha test, specular and fog.
  - The 13-tap shadow loop and the aniso loop keep their arrays at 2–4 elements.
  - pack and unpack address the transfer buffer as 16- or 32-bit words.
  - Save `spirv-cross --msl` of `d3d.frag` to `work/android/s2-t2/d3d_frag.msl` for the reviewer to read against the MSL.
- [ ] **Step 3: Implement `d3d_vulkan.c`** as the mirror of `d3d_metal.m:260-1527`, minus the GTA2 extensions that Task 4 adds (lazy locks, fill, lights setters, AO, aniso and shadows setters, tri hook, copy_texels, at_target) and the direct ring that Task 5 adds.
  - **Metal → helper:**
    - `commit`/`waitUntilCompleted`/`status` → `vkh_commit`/`vkh_wait`/`vkh_done`;
    - the vertex pool → `vkh_transient`;
    - `replaceRegion` → `vkh_tex_replace` into the prologue (a texture never changes under queued work: a new one per content generation, as Metal does);
    - before any pass that samples a render target (`m_blit`'s source), `vkh_use(…, VKH_USE_SAMPLED)` closing the open pass first.
  - Set `hle_d3d_metal_enable` in `gta2_present_vk.c`, the glue change, and the symbol check in `build.sh`.
  - Run the host tests. Expected: all lines, including `gpu symbols` from the last build, exit 0.
- [ ] **Step 4: Build, package, install** (slot, ~25 min): `zsh tools/android/build.sh && zsh tools/android/package_apk.sh --install`. Expected:
  - `gpu symbols: 51 defined once (nogpu 50, d3d_vulkan 0, present_vk 1)`;
  - no warnings in `src/android/`;
  - `Success`.
- [ ] **Step 5: Device smoke, Vulkan** (slot, ~6 min): `zsh tools/android/smoke.sh --expect memory`. Expected:
  - `SMOKE PASS` with `check renderer: ok`;
  - `gta2.log` has `[vk] drawing on Adreno` and no `[vkh] … not ready`.

  Look at `game.png` and `walk.png`, and write in `work/android/s2-t2/notes.txt` that the city, HUD, sprites and text draw as in stage 0's shots. Record the `fps:` line (not judged yet).
- [ ] **Step 6: Device smoke, software still** (slot, ~6 min): an env file with `GTA2_SOFTWARE_D3D=1`, then `smoke.sh --env work/android/s2-t2/sw.env --expect software`. Expected: `SMOKE PASS`, about stage 0's fps.
- [ ] **Step 7: Commit:** "GTA2 on Android, stage 2: Direct3D drawn by Vulkan on the tablet, frames through memory".

### Task 3: The parity bench: the same ticks in software and on Vulkan, compared

**Files:**
- Create: `tools/android/scenario.sh`, `tools/android/parity_check.py`, `tests/android/parity_check_test.py`.
- Modify: `tools/android/host_tests.sh` (runs the new test).
- Modify, only if a parity failure is traced there: `src/android/d3d_vulkan.c`, `src/android/shaders/*`.

**Interfaces:**
- Consumes:
  - `config/gta2-audit-scenarios.json` (`keys`, `tick_keys`, `tick_shots`, `seconds`; read only);
  - `tools/compare_gta2_replay.py` (`read_ticks`, `compare_ticks`, `read_ppm`, `compare_frame`; imported through a `sys.path` insert of `tools/`, not changed);
  - the replay knobs of `gta2_replay.c` (`GTA2_TICK_KEYS`, `GTA2_TICK_LOG`, `GTA2_TICK_SHOTS`, `GTA_SHOTS`);
  - Task 2's modes.
- Produces:
  - **`scenario.sh NAME --mode software|vulkan|readback OUTDIR [--fps 30|60] [--seconds N] [--env FILE]`:**
    - It holds the device lock and runs `tablet_preflight`.
    - It saves `files/gta2/gta2-android.ini` to `OUTDIR/ini-saved.ini`. With `--fps`, it pushes a copy whose `[game] fps=` is changed, and a trap pushes the saved one back and `cmp`s it.
    - It writes the env: the scenario's `GTA_KEYS` and `GTA2_TICK_KEYS`, `GTA2_TICK_SHOTS`, `GTA2_TICK_LOG=@FILES@/gta2/ticks.log`, `GTA_SHOTS=@FILES@/gta2/shots` (made empty first), `GTA2_STATE_LOG`, `HLE_PRESENTTRACE=1`, `HLE_VKSTATS=1`, and the mode:
      - `software`: `GTA2_SOFTWARE_D3D=1`;
      - `readback`: `GTA2_PRESENT_READBACK=1`;
      - `vulkan`: nothing.
    - The intro press (AN7) comes from a `pad.sh a 250` once the state log shows `frontend`, before the scenario's keys start. The env sets `GTA2_PAD_FILE`.
    - It launches, waits `seconds` + 15 s, then pulls `ticks.log`, `shots/*.ppm` → `OUTDIR/presented/`, `gta2.log`, `logcat.txt` and `state.jsonl`.
    - It writes `OUTDIR/drive_lines.txt` (`A B`): the log's line counts when `ticks.log` first shows `car <n>` and when it next shows `car -` (polled every 2 s).
    - Then `stop.sh`. It prints `scenario <NAME> <mode>: <n> ticks, <k> shots` and exits 0. It exits 1 if no tick was logged, 2 for preflight.
    - The `OUTDIR` layout is the one `compare_gta2_replay.py` reads (`ticks.log`, `presented/tickNNNNN.ppm`).
  - **`parity_check.py A B [--share 0.95] [--level 16] [--exact] [--report-only]`:**
    - It prints `parity: ticks <n> common, <d> differ` (with the first difference when d > 0).
    - Per common shot: `parity: tick<NNNNN> <pp.p>% within <level> (min <share%>), best shift dx dy`.
    - The last line is `PARITY PASS` (exit 0) or `PARITY FAIL: <reasons>` (exit 1).
    - `--exact` needs 100.0% identical. `--report-only` always exits 0; it is used for the Mac's own software-versus-Metal ruler.
    - A missing shot on one side is a FAIL naming the tick.
  - **`parity_check.py png A.png B.png [--share] [--level]`:** the same rule on two screenshots (PNG via `smoke_check.py`'s reader).

- [ ] **Step 1: Write the failing tests** (`tests/android/parity_check_test.py`, fixtures in a temporary folder):
  - `test_identical`: same ticks and same ppm → `PARITY PASS`, 100.0%.
  - `test_tick_differs`: one tick line's `rand` differs → FAIL naming `ticks`, with the first difference printed.
  - `test_within_level`: every pixel +16 → 100.0% within 16, PASS. Every pixel +17 → 0.0%, FAIL naming the tick.
  - `test_share_boundary`: 94.9% of pixels off by 40 fails, 95.0% passes.
  - `test_exact`: one pixel off by 1 → PASS normally, FAIL with `--exact`.
  - `test_missing_shot`: a shot only in A → FAIL naming it.
  - `test_png`: two 8x8 PNGs written with `zlib` + `struct`, 1 pixel off by 20 → 98.4% within 16.

  Run `python3 -I tests/android/parity_check_test.py`. Expected: errors (no module).
- [ ] **Step 2: Implement `parity_check.py` and `scenario.sh`.** Run the host tests. Expected: the new test `OK` (7 tests) after the earlier lines.
- [ ] **Step 3: The Mac's ruler** (slot, ~8 min, Mac, muted):

  `python3 -I tools/audit_gta2_macos.py --renderer metal --scenario replay-walk --res 1752x1095 --widescreen --fps 30 --output work/android/s2-t3/mac`, and the same with `--renderer software`.

  Then `parity_check.py <mac-software> <mac-metal> --report-only > work/android/s2-t3/mac-ruler.txt`. **If any of the Mac's own shots is under 95%, stop and report** to the controller with that file. The rule would then be beyond what Metal itself meets, and it is not relaxed here.
- [ ] **Step 4: Android software versus Vulkan** (slot, ~14 min). For S in `replay-walk classic-driving` and M in `software vulkan`:

  `zsh tools/android/scenario.sh S --mode M work/android/s2-t3/S-M --fps 30`

  Then `parity_check.py work/android/s2-t3/S-software work/android/s2-t3/S-vulkan`. Expected: `PARITY PASS` for both, with `ticks … 0 differ`. On FAIL, find the cause in `d3d_vulkan.c` or the shaders (look at the worst shot side by side) and fix it there. Never widen the rule.
- [ ] **Step 5: Android Vulkan versus the Mac's Metal** (no new runs): `parity_check.py work/android/s2-t3/mac/<metal session> work/android/s2-t3/replay-walk-vulkan`.
  - Expected: `PARITY PASS` where ticks agree.
  - If the tick logs differ (frontend timing between SDL2 and sdl2-compat), keep the report, list the first differing tick in `notes.txt` and judge only the shots at ticks before it.
- [ ] **Step 6: The owner's ini is back.** After every run, `scenario.sh`'s trap has pushed `ini-saved.ini` back. `$ADB exec-out run-as io.github.gta2recomp cat files/gta2/gta2-android.ini | cmp - work/android/s2-t3/replay-walk-vulkan/ini-saved.ini` prints nothing. `files/env.txt` and `files/pad.txt` are gone.
- [ ] **Step 7: Commit:** "GTA2 on Android, stage 2: the same ticks drawn in software and on Vulkan, compared".

### Task 4: GTA2's extensions on Vulkan and the stage-3 hooks, with a self-test on the tablet

**Files:**
- Modify: `src/android/d3d_vulkan.c`: the GTA2 parts of `d3d_metal.m`:
  - lazy locks (`guard_range`, `guard`, `unguard`, `m_lock`, `m_unlock`, `hle_metal_fault`, the guarded download in `finish_download`, `m_free`'s unguarding);
  - `m_fill` and `widen8`;
  - `hle_metal_lights`, `hle_metal_lit_prim` and the lit vertices in `m_triangle`;
  - soft shadows and aniso;
  - the AO distance target (pipelines with a second attachment, `g_dist_frame`, block samples);
  - `hle_vk_tri_hook`, `hle_vk_copy_texels` with `encode_copies`, `hle_vk_at_target(_ex)`, `hle_vk_is_sprite_shadow`;
  - `hle_metal_texture_hook`, `hle_metal_free_hook`.
- Modify: `src/android/d3d_vk.h`.
- Modify: `src/android/gta2_android_nogpu.c`: remove the 7 names that move, below, and `gta2_present_lighting`, `gta2_present_shadows`, `gta2_present_aniso`, `gta2_world_drawn`.
- Modify: `src/android/gta2_present_vk.c`: those four, mirroring `gta2_present_hle.m:177-184, 288-314, 331-359` for the three Direct3D-side settings only.
  - Presets stay classic and are refused, so `hle_metal_pixel_lights` follows `g_lighting_set` alone. Soft shadows use `SOFT_SHADOW_TEXELS 1.5f`.
  - `gta2_world_drawn` calls the hook test when it is on, and otherwise returns, as the Mac does with the 3D view and the effects off.
- Create: `src/android/gta2_vk_hooktest.c`, `src/android/gta2_vk_hooktest.h`.
- Modify: `cmake/Gta2Android.cmake`, `tools/android/scenario.sh` (`--shot-at-tick N`), `tools/android/smoke_check.py` and `tests/android/smoke_check_test.py` (`hooks DIR`).

**Interfaces:**
- Consumes: Task 2's backend and the `vkh_*` helper. `gta2_main.c`'s use of `hle_metal_lazy_locks`, `hle_metal_fault` (its SIGSEGV/SIGBUS handler), `hle_metal_free_hook` and `hle_metal_texture_hook`; `gta2_lighting.c`'s use of `hle_metal_lights`, `hle_metal_lit_prim` and `hle_metal_pixel_lights`.
- Produces. Defined in `d3d_vulkan.c` with the Mac names and the types of `gta2_hle_extensions.h`, which it includes:
  - `int hle_metal_fault(void *addr);`
  - `void hle_metal_lights(int n, const float (*l)[12], float ambient);`
  - `void hle_metal_lit_prim(int n, const float (*xy)[2], const float (*wp)[3], const float (*base)[3], const uint32_t mask[2]);`
  - `int hle_metal_pixel_lights;`, `int hle_metal_lazy_locks;`
  - `int (*hle_metal_texture_hook)(struct surf *, int *, int *, const uint32_t **, const uint8_t **);`, `void (*hle_metal_free_hook)(struct surf *);`

  And the stage-3 hooks in `d3d_vk.h` (S2-6). The Mac name each mirrors is in the comment.
  ```c
  extern int (*hle_vk_tri_hook)(const void *st, const void *a, const void *b, const void *c);   /* hle_metal_tri_hook: 1 = not drawn */
  int  hle_vk_copy_texels(void *tex, int x, int y, int w, int h, vkh_tex_t *dst, int dx, int dy); /* hle_metal_copy_texels; dst RGBA8 + STORAGE; 0 ok, -1 */
  void hle_vk_at_target(void (*fn)(vkh_cmd_t *cmd, vkh_tex_t *color, const uint32_t bits[4]));   /* hle_metal_at_target */
  void hle_vk_at_target_ex(void (*fn)(vkh_cmd_t *cmd, vkh_tex_t *color, const uint32_t bits[4]), int whole); /* ..._ex */
  int  hle_vk_is_sprite_shadow(const void *st, const void *a, const void *b, const void *c);       /* hle_metal_is_sprite_shadow */
  void hle_vk_ao(int on);  vkh_tex_t *hle_vk_world_dist(float *block_px);                         /* hle_metal_ao, _world_dist */
  void hle_vk_aniso(int taps);  void hle_vk_shadows(float radius);                                 /* hle_metal_aniso, _shadows */
  ```
  - **The callback contract of `at_target`.** `fn` records into `cmd` with no pass open. It may begin its own passes with `color` as an attachment (LOAD) and its own depth (`VKH_TEX_TRANSIENT`), or `vkh_use` it for sampling or storage. The helper's tracking takes `color` back for d3d_vulkan's next pass. This is the "same frame" stage 3 draws in.
  - **The AO distance format.** `R32_SFLOAT` when Task 1's probe gave `r32f_blend 1`, else `R16_SFLOAT`; 65504, the "none" value the Mac writes, is the largest half. The log line is `[vk] distances in R32F|R16F`.
  - **The hook test** (`gta2_vk_hooktest.h`): `int gta2_vk_hooktest_on(void);` (env `GTA2_VK_HOOKTEST=1`) and `void gta2_vk_hooktest_world(void);` (called by `gta2_world_drawn`). From world tick 60, over consecutive frames, it logs:
    - `[vk-hooks] tri_hook: <n> triangles in one world, <s> sprite shadows` (n ≥ 100). The counting hook returns 0.
    - `[vk-hooks] copy_texels: <k> of 4096 texels as the CPU's`. These are the first 64x64 textured triangle's texels, copied into a test texture and read back. Key → transparent black is compared with `surf_t.argb`/`keyed`; it needs k = 4096.
    - `[vk-hooks] at_target_ex: a 32x32 magenta square drawn into frame <f>`, a clear at (0, h/2 − 16) inside the callback, kept for 90 frames. The middle of the left edge is clear of GTA2's HUD.
    - `[vk-hooks] world distances: centre <d>, block <b> px`, with AO on for one frame; d finite and < 65504.
    - `[vk-hooks] all ok`, or `[vk-hooks] FAIL: <names>`.

- [ ] **Step 1: Write the failing check.** `smoke_check.py` gains `hooks DIR`. It exits 0 when `gta2.log` has `[vk-hooks] all ok` and the square's pixels in `hooks.png` are magenta. That is screen pixels x 4..60, y 1066..1122: the 2x picture, at integer scale, of the 32x32 square at (0, 531) in the 1752x1095 frame. It passes when they are, each channel within 24 of (255, 0, 255). Tests `test_hooks_pass` and `test_hooks_no_square` go in `smoke_check_test.py`. Run the host tests. Expected: FAIL.
- [ ] **Step 2: Implement** the extensions, the setters, the hook test and the moves out of `nogpu.c`.
  - **Lazy locks** guard with `mprotect` at `getpagesize()` granularity (4 KB here, 16 KB-safe through `getpagesize()`), exactly as `d3d_metal.m:914-1009`.
  - **The fault path.** `gta2_main.c`'s handler (under bionic's libsigchain) calls `hle_metal_fault`, which waits on the GPU on the faulting game thread, as the Mac does.
  - Build and install (slot, ~25 min). Expected: `gpu symbols: 51 defined once (nogpu 39, d3d_vulkan 7, present_vk 5)`, host tests green.
- [ ] **Step 3: Smoke with lazy locks** (slot, ~6 min): `smoke.sh --expect memory`. Expected: `SMOKE PASS`, and the log has no `fault: signal`. Then `smoke.sh --env <GTA2_EAGER_LOCKS=1> --expect memory`: `SMOKE PASS`, and the log has `[host] locks read the GPU's pixels back at once (GTA2_EAGER_LOCKS)`.
- [ ] **Step 4: The hook test** (slot, ~5 min). `scenario.sh replay-walk --mode vulkan work/android/s2-t4/hooks --env <GTA2_VK_HOOKTEST=1>`, with one `shot.sh work/android/s2-t4/hooks/hooks.png` taken by `scenario.sh --shot-at-tick 120` (a flag added here: a screenshot when `ticks.log` reaches that tick). Then `smoke_check.py hooks work/android/s2-t4/hooks`. Expected: exit 0, all five `[vk-hooks]` lines, and the magenta square visible (write what the screenshot shows).
- [ ] **Step 5: Parity again with the extensions.**
  - Re-run Task 3's Step 4 pair for `replay-walk`. Expected: `PARITY PASS`.
  - Then the Direct3D-side settings against the Mac's Metal:
    - Mac: `audit_gta2_macos.py --renderer metal --scenario replay-walk --res 1752x1095 --widescreen --fps 30 --lighting pixel --shadows soft --aniso 8`;
    - Android: `scenario.sh replay-walk --mode vulkan … --fps 30 --env <GTA2_LIGHTING=pixel, GTA2_SHADOWS=soft, GTA2_ANISO=8>`.
  - `parity_check.py <mac> <android>`. Expected: `PARITY PASS` where ticks agree (as Task 3, Step 5). The log has `[present] lighting: per pixel`, `[present] shadows: soft …`, `[present] anisotropic filtering: on`.
- [ ] **Step 6: Commit:** "GTA2 on Android, stage 2: GTA2's lazy locks, lights, shadows and the 3D view's hooks on Vulkan, self-tested".

### Task 5: Frames presented by Vulkan: the swapchain, the presenter and the F10 menu (stage 2b)

**Files:**
- Create: `src/android/gta2_android_screen.h`, `src/android/hle-patches/screen-vulkan.patch`.
- Create: `src/android/gta2_vk_present.h`, `src/android/gta2_vk_present.c` (swapchain parts adapted from ps3recomp, with the attribution header).
- Create, in `src/android/shaders/` and listed: `present.vert`, `present.frag` (frame: quantise, replicate, table, sampling by mode), `bars.frag`, `ui.frag`.
- Modify: `src/android/gta2_present_vk.c` (`gta2_present_start`, `gta2_present_direct`, the hooks, capture, fallback, the window choice), `src/android/d3d_vulkan.c` and `d3d_vk.h` (the direct ring, `hle_metal_wait_latest`), `src/android/gta2_android_nogpu.c` (remove `gta2_present_start`, `gta2_present_direct`, `hle_metal_wait_latest`).
- Modify: `cmake/Gta2Android.cmake`. Stage `screen.c` a second time: copy `${GTA2_HLE_SCREEN}` (the Mac-patched copy from `cmake/Gta2Hle.cmake`) to `build-android/gta2-android-hle/screen.c`, apply `screen-vulkan.patch` with `patch -s -F 0 -p1`, and use it in place of the Mac-patched copy.
- Modify: `tools/android/key.sh` (adds `f12`), `tools/android/smoke.sh` (default `--expect vulkan`), `tools/android/smoke_check.py`, `tests/android/smoke_check_test.py`, `tools/android/host_tests.sh` (the patch check).
- Create: `tools/android/presenter.sh`.

**Interfaces:**
- Consumes: Task 2/4's backend; screen.c's GL mode (`hle_screen_gl`, `hle_screen_sdl_window`, `hle_screen_gl_picture`); `gta2_gamma_table(gta2_gamma_current(), lut)` (`gta2_gamma.h`); `gta2_replay_shot_wanted()`.
- Produces:
  - **`gta2_android_screen.h`** (included by the patched screen.c inside `#ifdef __ANDROID__`):
    ```c
    typedef struct {
        int gpu;                            /* 1: the frame is d3d_vulkan's ring texture (hle_vk_frame); px NULL */
        const uint8_t *px; int pitch, bpp;  /* else the frame in memory after hle_screen_filter_hook; 8-bit converted to 32 */
        int w, h, dw, dh;                   /* the frame; the drawable (SDL_Vulkan_GetDrawableSize) */
        int dst_x, dst_y, dst_w, dst_h;     /* screen.c's g_dst, computed as its renderer path computes it */
        int mode, bars;                     /* k_modes index (0 sharp 1 smooth 2 crt 3 nearest 4 integer); the blur beside */
        const uint32_t *ui; int ui_pitch;   /* the F10 menu, ARGB8888 on transparent; NULL while closed */
        int ui_x, ui_y, ui_w, ui_h;         /* the union of its open levels' boxes */
    } hle_screen_vk_frame_t;
    extern int (*hle_screen_vk_draw_hook)(const hle_screen_vk_frame_t *f);  /* 1 submitted, 0 not shown */
    extern int (*hle_screen_vk_present_hook)(void);                         /* after pace(): 1 shown, 0 not */
    int hle_screen_vk_fallback(void);    /* SDL renderer (opengles2) made on the window, hle_screen_gl 0: 0, or -1 */
    ```
  - **The patch's behaviour, only with `hle_screen_gl == 2`.**
    - **`hle_screen_open`:**
      - makes an ARGB8888 `SDL_Surface` of the drawable size, and `g_ren = SDL_CreateSoftwareRenderer(surface)`, which serves the F10 menu's layout, text and input mapping only;
      - sets `hle_dd_primary_hook = primary_changed`;
      - logs `[screen] android, Vulkan window <dw>x<dh> (the host draws), menu on a software renderer`.
    - **`present()`,** after the filter and frame hooks, branches before the renderer path. `gpu` is computed as the Mac patch computes it; `g_ren` is the menu's software renderer here, so it is not NULL. It:
      - fills `hle_screen_vk_frame_t`, with `g_dst` by the same arithmetic;
      - when `g_menu_depth`, clears only the menu's union rectangle, runs `menu_draw()` into the surface and passes that rectangle;
      - calls the draw hook, then `pace()` on flips, then the present hook;
      - prints the `HLE_PRESENTTRACE` line in the existing format (`[screen] %.1f frames shown/s (%u of them flips), …`), so the smoke's fps parser reads it unchanged.
    - **`hle_screen_vk_fallback`:**
      - frees the software renderer and the surface;
      - calls `SDL_CreateRenderer(g_win, -1, SDL_RENDERER_PRESENTVSYNC)`, which recreates the window as OpenGL on Android (SDL's GLES2 renderer does it itself);
      - sets `hle_screen_gl = 0`;
      - logs `[screen] Vulkan presentation off: SDL renderer <name>`.
  - **`gta2_vk_present.h`** (the drawing):
    ```c
    int  gta2_vk_present_init(const vkh_dev_t *d);                   /* pipelines: 0, or -1 */
    int  gta2_vk_present_open(SDL_Window *w, char *step, size_t sn, char *why, size_t wn); /* surface, swapchain: 0, -1 (step surface|swapchain) */
    void gta2_vk_present_close(void);                                 /* swapchain and surface destroyed: the window is free */
    int  gta2_vk_present_draw(const hle_screen_vk_frame_t *f, vkh_tex_t *frame, const uint32_t bits[3], const uint8_t lut[3][256]); /* 0, -1 */
    int  gta2_vk_present_queue(void);                                 /* 0, or -1 */
    int  gta2_vk_present_encode(vkh_cmd_t *c, vkh_tex_t *frame, vkh_tex_t *target, int w, int h,
                                const uint32_t bits[3], const uint8_t lut[3][256]);   /* the Mac's encode: into a w x h target */
    ```
    - The frame shader is `gta2_metal_present.m`'s exact path: each channel rounded to the surface's width, widened by bit replication, then the table. A memory frame (already filtered) is drawn with bits 8,8,8 and an identity table.
    - **Sampling by mode:**
      - nearest and integer: nearest;
      - smooth: bilinear;
      - sharp and crt: sharp-bilinear (SDL's prescale by k = min(dst_w / w, dst_h / h), nearest, then bilinear, done in one pass);
      - crt: SDL's scanline rectangles in integer math (rows `dst_y + (3y+2)*dst_h/(3h)` to `dst_y + (y+1)*dst_h/h`, black at alpha 96) when `dst_h ≥ 2h`.
    - **Bars:** the frame drawn bilinear into a 24x15 target, stretched over the drawable at colour 90/255.
    - **The menu** blends on top (alpha). It is uploaded only while open, only its rectangle.
    - **The swapchain:**
      - FIFO, `minImageCount + 1` images, a non-sRGB `*_UNORM` format;
      - `preTransform = currentTransform`, with the extent swapped and the composition rotated for 90 and 270, and flipped for 180;
      - `OUT_OF_DATE` or `SURFACE_LOST` recreates it, the surface too when lost, at most once per frame, logged `[present] swapchain recreated (<reason>)`; `SUBOPTIMAL` is ignored when the transform is unchanged;
      - its caps are logged once (`currentTransform`, extent, image count, format).
  - **`d3d_vk.h` additions:** `extern int hle_vk_direct;`, `vkh_tex_t *hle_vk_frame(int take, int *w, int *h, uint32_t bits[4]);` and `extern void (*hle_vk_flip_hook)(vkh_cmd_t *cmd, vkh_tex_t *frame, int slot, const uint32_t bits[4]);`.
    - With `hle_vk_direct`, `show_flip` copies the front into ring texture `i` (RGBA8) and calls the flip hook (unset in stage 2), as `d3d_metal.m:1303-1317` does.
    - The presenter's commands go on the same queue after the flip's, so `hle_vk_frame` never waits on the CPU and a ring entry is never overwritten under a read (submission order plus the helper's barrier). `hle_metal_wait_latest` is defined because `gta2_main.c` writes it. Its Mac meaning, not waiting for the GPU, is Android's only behaviour, as `d3d_vulkan.c` says in a comment.
  - **`gta2_present_vk.c`.**
    - **`hle_d3d_metal_enable`:**
      - runs `hle_d3d_vulkan_enable()`;
      - on success, and without `GTA2_PRESENT_READBACK`, it runs `gta2_vk_present_init`. A failure there is step `shaders`: Vulkan Direct3D stays, frames go through memory, and it logs `[vk] shaders failed (the presenter's pipelines): frames through memory`;
      - when that succeeds, it sets `hle_screen_gl = 2`. The exception is a run in which `gta2_main.c` will not call `gta2_present_start`: `GTA_SHOTS` without `GTA2_CAPTURE_PRESENTED` or `GTA2_TICK_SHOTS` (`gta2_main.c:1006`). Such a run keeps SDL's renderer, so a window never opens with nobody presenting into it.
    - **`gta2_present_start(cap, interval_ms)`:**
      - no device: returns 0;
      - `GTA2_PRESENT_READBACK`: logs `[present] frames through memory (GTA2_PRESENT_READBACK)`, returns 0;
      - `hle_screen_gl != 2`: returns 0;
      - otherwise `gta2_vk_present_open(hle_screen_sdl_window(), …)`. A failure goes to `fall_back("<step> failed (<why>)")`. Success sets `hle_screen_gpu_hook`, the two Vulkan hooks and `hle_vk_direct = 1`, and logs `[present] frames stay on the GPU: Vulkan swapchain <w>x<h>, <n> images, FIFO, transform <t>`. Returns 0.
    - **`fall_back(why)`:** logs `[present] frames come down to memory again: <why>` (the Mac's words), `gta2_vk_present_close()`, `hle_screen_vk_fallback()`, `hle_vk_direct = 0`, and clears the hooks.
    - **Capture** mirrors `gta2_present_hle.m:46-73, 123-127`: it draws the frame with `gta2_vk_present_encode` into a readback target, waits, and calls `cap(px, w, h, w*4, 32)` at most every `interval_ms`, or when `gta2_replay_shot_wanted()`. So `GTA2_TICK_SHOTS` works in direct mode.

- [ ] **Step 1: Write the failing checks.**
  - `smoke_check_test.py`: `test_renderer_vulkan` (the swapchain line passes `vulkan`) and `test_renderer_vulkan_missing`.
  - A host check that `screen-vulkan.patch` applies with `-F 0` to `build-android/gta2-hle/screen.c`, and that every line it adds lies between `#ifdef __ANDROID__` and its `#endif` (a small awk walk): `screen patch: applies, Android-only`.
  - Run the host tests. Expected: FAIL.
- [ ] **Step 2: Implement** the patch, the two present files, the shaders and the direct ring. Build and install (slot, ~25 min). Expected:
  - `gpu symbols: 51 defined once (nogpu 36, d3d_vulkan 8, present_vk 7)`;
  - host tests green.
- [ ] **Step 3: Smoke, direct** (slot, ~6 min): `smoke.sh`. Expected:
  - `SMOKE PASS` with `check renderer: ok`;
  - the log has the swapchain line and its caps line.

  Look at all four shots and compare them with Task 2's (same scenes, nothing missing, no tearing or offset).
- [ ] **Step 4: Direct versus readback, exact** (slot, ~10 min):
  - `scenario.sh replay-walk --mode vulkan …/direct --fps 30`;
  - `scenario.sh replay-walk --mode readback …/readback --fps 30`;
  - `parity_check.py …/readback …/direct --exact`.

  Expected: `PARITY PASS` at 100.0%.
- [ ] **Step 5: Software versus direct:** `parity_check.py work/android/s2-t3/replay-walk-software …/direct`. Expected: `PARITY PASS`, 0 differing ticks.
- [ ] **Step 6: The presenter against SDL's, all five modes** (slot, ~12 min).
  - `presenter.sh` (a 40-line helper in `tools/android/`):
    - pushes a test ini with `res=1024x768`, the owner's saved and restored as in `scenario.sh`;
    - takes `frontend.png` at the menu, then `key.sh f12` four times with a screenshot after each: integer, then sharp, smooth, crt, nearest;
    - does this once with `GTA2_SOFTWARE_D3D=1` (SDL GLES presenter) and once with Vulkan.
  - Then `parity_check.py png` per pair. Expected: every pair ≥ 95% within 16; `integer` and `nearest` ≥ 99.9%.
  - Look at the crt and bars shots: scanlines and dark blurred bars on both.
- [ ] **Step 7: Tick shots in direct mode.** `work/android/s2-t5/direct/presented/` holds every tick the scenario lists, and the log has a `[replay] shot at world tick` line for each.
- [ ] **Step 8: F10 over Vulkan** (slot, ~4 min). At the frontend:
  - `key.sh f10` → screenshot `f10.png`: the menu drawn, legible, over the picture;
  - `key.sh down` to Scaling, `key.sh right` (or `enter`), select `nearest`, `enter` → the log has `[screen] menu: nearest`;
  - a screenshot shows the menu closed.

  Write what the shots show.
- [ ] **Step 9: HOME and back** (Review Focus 2; slot, ~4 min). In game:
  - `$ADB shell input keyevent KEYCODE_HOME`, wait 5 s;
  - `$ADB shell am start -n io.github.gta2recomp/.GTA2Activity` (singleTask resumes), wait 5 s;
  - `shot.sh back.png`, then `pad.sh up 3000`.

  Expected: no crash (the process is still the same pid), `[present] swapchain recreated (surface lost)` or `(out of date)` in the log, a non-flat `back.png` (the screens rule of `smoke_check.py`) and a new `ped_position_q14` in the state log.
- [ ] **Step 10: Turned 180°** (Review Focus 3; slot, ~4 min).
  - Save `settings get system accelerometer_rotation` and `user_rotation`, then `settings put system accelerometer_rotation 0` and `settings put system user_rotation 3`. A trap puts both saved values back.
  - In game, `shot.sh rot180.png`.

  Expected: the HUD upright in the screenshot (screencap shows the logical orientation), and the log's recreate line naming the new transform. Restore, then check the values read back as saved.
- [ ] **Step 11: Commit:** "GTA2 on Android, stage 2: frames presented by Vulkan, with the F10 menu, exact to the readback".

### Task 6: Falling back: Vulkan refused at every step, the game still plays

**Files:**
- Modify: `src/android/d3d_vulkan.c` (`GTA2_VK_FAIL=shaders`), `src/android/gta2_vk_present.c` (`GTA2_VK_FAIL=surface|swapchain` inside `gta2_vk_present_open`, after the real work before that step). The helper's three early steps are Task 1's.
- Modify: `tools/android/smoke_check.py`, `tests/android/smoke_check_test.py` (the `fallback` expectation split by step).

**Interfaces:**
- Consumes: every step name above; `smoke.sh --env --expect`.
- Produces:
  - **The expectation `fallback-early`:**
    - `[vk] GTA2_VK_FAIL=<step>: failing on purpose (a test)`, then `[vk] <step> failed (`…`): software rendering`;
    - no `[vk] drawing on`;
    - `[screen] … renderer opengles2`.
  - **The expectation `fallback-late`:**
    - `[vk] drawing on`;
    - `[present] frames come down to memory again: <step> failed (`;
    - `[screen] Vulkan presentation off: SDL renderer opengles2`;
    - and frames shown afterwards: a `[screen] … frames shown/s` line after it.

- [ ] **Step 1: Write the failing tests:** `test_fallback_early_pass`, `test_fallback_early_drew_vulkan` (a `[vk] drawing on` line present → FAIL `renderer`) and `test_fallback_late_pass`. Run the host tests. Expected: FAIL.
- [ ] **Step 2: Implement** the knob points and the two expectations. Build and install (slot, ~20 min).
- [ ] **Step 3: Early steps** (slot, ~25 min). For each of `loader instance device shaders`: `smoke.sh --env <GTA2_VK_FAIL=step> --expect fallback-early`. Expected: `SMOKE PASS` ×4, with the exact lines.
- [ ] **Step 4: Late steps** (slot, ~13 min). For `surface swapchain`: `smoke.sh --env <GTA2_VK_FAIL=step> --expect fallback-late`. Expected: `SMOKE PASS` ×2. Look at `walk.png` from each: the city drawn.
- [ ] **Step 5: Nothing lingers** (Review Focus 1). Run `launch.sh` with no env file, wait 30 s, pull the log, then `stop.sh`. Expected: no `GTA2_VK_FAIL` and no `failing on purpose`; `[vk] drawing on` and the swapchain line present.
- [ ] **Step 6: Commit:** "GTA2 on Android, stage 2: a refused Vulkan falls back to software or to frames through memory".

### Task 7: 60 frames a second at 1752x1095, walking and driving

**Files:**
- Modify: `src/android/d3d_vulkan.c`: `HLE_VKSTATS`, mirroring `d3d_metal.m:340-404`:
  - p50/p95/p99/max frame ms;
  - GPU ms per flip from timestamp queries;
  - flips on the GPU, packed and in memory;
  - uploads, downloads and waits;
  - locks guarded and touched, and fills;
  - plus `vk memory <MB>` (the helper's live allocations) and `rss <MB>` (`/proc/self/statm`).
- Modify, as the measurements lead: `src/android/d3d_vulkan.c`, `src/android/vk/vkh.c`, `src/android/gta2_vk_present.c`.
- Modify: `tools/android/smoke_check.py` and its test (a judged `fps` check under `vulkan`, and `fps LOG A B`), `tools/android/scenario.sh` (nothing new if `drive_lines.txt` serves), `tools/android/push_data.sh` (defaults back to `res=1752x1095 fps=60` if stage 0 lowered them).

**Interfaces:**
- Consumes: the smoke's `walk_lines.txt`, `scenario.sh`'s `drive_lines.txt`, `HLE_PRESENTTRACE`.
- Produces:
  - **The stats lines:**
    - `[vk] frame ms p50 <a> p95 <b> p99 <c> max <d> over <n>; GPU <g> ms a flip; vk memory <m> MB; rss <r> MB`;
    - `[vk] <x> flips/s: <y> on the GPU, <z> packed to memory, <w> already in memory; <u> uploads/s, <v> downloads/s (<s> synchronous), <t> texture loads/s, <mb> MB/s through memory; <k> waits for the GPU; <l> locks/s guarded, <f> touched; <q> fills/s on the GPU`.
  - **`smoke_check.py fps LOG A B`:** prints `fps: <x.x> over <n> windows` from the `[screen]` lines numbered A < line ≤ B, and exits 1 if there are none.
  - **The `fps` check** under `--expect vulkan`: `check fps: ok` when the walk's mean is ≥ 59.5, else `check fps: FAIL (<x.x> < 59.5)`.

- [ ] **Step 1: Write the failing tests:** `test_fps_pass` (windows of 299, 300 and 301 flips → 60.0, ok), `test_fps_low` (windows of 200 flips → FAIL naming `fps`) and `test_fps_cli`. Run them. Expected: FAIL.
- [ ] **Step 2: Measure as built** (slot, ~15 min):
  - `push_data.sh --reset-ini` with the D2 defaults;
  - `smoke.sh` twice;
  - `scenario.sh classic-driving --mode vulkan work/android/s2-t7/drive-1 --fps 60`, then `smoke_check.py fps <log> $(cat drive_lines.txt)`.

  Save the `[vk]` stats lines.
- [ ] **Step 3: Tune until both reach ≥ 59.5,** one change at a time, each measured, the numbers in `work/android/s2-t7/notes.txt`. The levers, in the order the stats point to:
  - waits for the GPU on the game thread (lazy locks on, downloads not synchronous);
  - texture loads a second (the cache by `argb_gen`);
  - pipeline creation stalls (the pipeline cache warm from `GTA2_VK_CACHE`, saved at exit and every 60 s when it grew);
  - transient-ring sizing (no mid-frame commits from a full ring);
  - batch breaks;
  - the present path's pass count;
  - FIFO against MAILBOX: keep FIFO unless the stats show the present blocking past the pace.

  Not allowed: a lower resolution, fps, or a dropped draw. If 59.5 is not reached after the levers, stop and report to the controller with the stats.
- [ ] **Step 4: The judged check.** Implement the `fps` check. Then `smoke.sh` twice (slot, ~12 min). Expected: `SMOKE PASS` both times, with `check fps: ok`.
- [ ] **Step 5: Driving** (slot, ~6 min): `scenario.sh classic-driving --mode vulkan work/android/s2-t7/drive-2 --fps 60` and `smoke_check.py fps`. Expected: ≥ 59.5 over the drive window (at least 2 windows).
- [ ] **Step 6: Ten minutes** (Review Focus 5; slot, ~13 min): `scenario.sh classic-driving --mode vulkan work/android/s2-t7/long --fps 60 --seconds 600`. Expected: the `vk memory` value at the line nearest 10 min is within 10% of the one nearest 2 min, with no `fault`, `[watchdog]` or `Fatal signal`.
- [ ] **Step 7: Parity once more** at the tuned build: Task 5's Step 4 (exact) and Step 5. Expected: `PARITY PASS` both.
- [ ] **Step 8: Commit:** "GTA2 on Android, stage 2: 60 frames a second at 1752x1095, walking and driving".

### Task 8: The final run on the tablet, the Mac gate, and the docs

**Files:**
- Modify (create if stage 0's Task 6 has not landed): `docs/android.md`. Add a "Stage 2: Direct3D on Vulkan" section:
  - the architecture and the Mac file each Android file mirrors;
  - the env knobs: `GTA2_SOFTWARE_D3D`, `GTA2_PRESENT_READBACK`, `GTA2_VK_FAIL`, `GTA2_VK_HOOKTEST`, `GTA2_VK_CACHE`, `HLE_VKSTATS`;
  - the log lines;
  - the scripts: `vk_selftest.sh`, `scenario.sh`, `parity_check.py`, `presenter.sh`, `smoke.sh --env/--expect`;
  - the measured fps, the parity numbers and the evidence folders;
  - the pes13 reuse and its licence;
  - what stage 3 builds on (the `hle_vk_*` hooks and the helper);
  - what stays for stages 1, 3 and 4.
- Modify: `docs/gta2-remaster-audit.md`. Add a dated Portuguese section: "## GTA 2 no Android, etapa 2: Direct3D sobre Vulkan (<data>)", with the PASS lines and the evidence paths.

**Interfaces:**
- Consumes: every script above.
- Produces: the docs only.

- [ ] **Step 1: A clean build** (slot, ~35 min): `rm -rf build-android`, then `build.sh`, `package_apk.sh --install`, `push_data.sh --reset-ini` and `vk_selftest.sh`. Expected:
  - `gpu symbols: 51 defined once …`;
  - `vkh selftest: 8 of 8 ok`;
  - `Success`;
  - `ini: written (res=1752x1095 fps=60)`.
- [ ] **Step 2: The smoke twice** (slot, ~12 min). Expected: `SMOKE PASS` ×2 with `check renderer: ok` and `check fps: ok`.
- [ ] **Step 3: Parity, final** (slot, ~25 min):
  - Task 3's pair for both scenarios;
  - Task 5's exact pair;
  - the Mac comparison (the Mac sessions re-run at this commit through the slot).

  Expected: every `PARITY PASS` as defined in S2-3.
- [ ] **Step 4: One fallback of each kind** (slot, ~12 min): `GTA2_VK_FAIL=device` with `fallback-early`, and `GTA2_VK_FAIL=swapchain` with `fallback-late`. Expected: `SMOKE PASS` ×2.
- [ ] **Step 5: The Mac gate and A1.** Run the Mac gate. Expected: everything builds, all tests pass. Then `git diff 3887d68 --stat -- CMakeLists.txt cmake/Gta2Hle.cmake src/macos config tools/*.py` prints nothing, and `zsh tools/android/host_tests.sh` is green.
- [ ] **Step 6: Write the docs** with the numbers from Steps 1–4 and Task 7: fps walking and driving, GPU ms per flip, vk memory, APK and `libmain.so` sizes, and the parity shares (min and mean per scenario).
  - What was not verified on purpose: background pause semantics (stage 1), the 3D view (stage 3), picture presets, bloom, LUT, SMAA and the scaler (stage 4).
- [ ] **Step 7: Commit:** "GTA2 on Android, stage 2: Direct3D on Vulkan, measured, compared and written up".
