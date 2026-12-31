cmake_minimum_required(VERSION 3.20)
project(gta-recomp C)

set(CMAKE_C_STANDARD 17)

# --- Platform ---
if(WIN32)
    add_definitions(-DPLATFORM_WINDOWS -DWIN32_LEAN_AND_MEAN -DNOMINMAX -D_CRT_SECURE_NO_WARNINGS)
endif()

# --- Dependencies ---
# SDL2 is optional for now -- stub out if not found
find_package(SDL2 QUIET)
find_package(OpenGL QUIET)

# pcrecomp supplies the lifted code's CPU contract (runtime/recomp32/recomp_types.h).
set(PCRECOMP_HOME "$ENV{PCRECOMP}" CACHE PATH "pcrecomp checkout")
if(NOT PCRECOMP_HOME)
    foreach(cand ../pcrecomp)
        if(EXISTS "${CMAKE_SOURCE_DIR}/${cand}/runtime/recomp32/recomp_types.h")
            get_filename_component(PCRECOMP_HOME "${CMAKE_SOURCE_DIR}/${cand}" ABSOLUTE)
            break()
        endif()
    endforeach()
endif()
if(NOT EXISTS "${PCRECOMP_HOME}/runtime/recomp32/recomp_types.h")
    message(FATAL_ERROR "pcrecomp not found: set PCRECOMP to a checkout of https://github.com/sp00nznet/pcrecomp")
endif()
include_directories(BEFORE "${PCRECOMP_HOME}/runtime/recomp32")

if(ANDROID)
    include(cmake/Gta2Android.cmake)   # GTA2 on Android (docs/android.md): libmain.so for the APK
    return()
endif()

# --- Collect generated recompiled sources ---
file(GLOB GTA1_RECOMP_SOURCES "src/recomp/gen/recomp_*.c")

if(NOT GTA1_RECOMP_SOURCES)
    message(FATAL_ERROR
        "No lifted sources in src/recomp/gen/.\n"
        "The lifted C is generated from your own copy of the game, not shipped "
        "with this repository. Generate it first:\n"
        "  python tools/lift.py \"<path to>/Grand Theft Auto.exe\"\n"
        "  python tools/patch_gen.py")
endif()

# --- GTA1 target ---
if(APPLE)
    enable_language(OBJC)    # win32hle's d3d_metal.m, GTA2's Direct3D on the GPU
    # Native macOS: the lifted C on pcrecomp's runtime/win32hle, a 64-bit
    # arm64 host (RECOMP_MEM_BASE: the guest's 4 GB is one block of the
    # host's memory). Every Win32 import is answered by win32hle itself.
    # build-macos.sh builds this.
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
    pkg_check_modules(SDL2_TTF REQUIRED IMPORTED_TARGET SDL2_ttf)
    # The Bink movies (win32hle's bink.c, on ffmpeg): the intro and cutscenes
    # actually play. WITH_FFMPEG=OFF builds without it, and bink.c stubs the
    # player out.
    option(WITH_FFMPEG "Play Bink movies via ffmpeg" ON)
    if(WITH_FFMPEG)
        pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil libswresample)
    endif()
    set(HLE "${PCRECOMP_HOME}/runtime/win32hle")
    file(GLOB HLE_SOURCES CONFIGURE_DEPENDS "${HLE}/*.c")
    list(FILTER HLE_SOURCES EXCLUDE REGEX "_selftest\\.c$|/[.]_[^/]*$")
    # recomp_part.c is drive32's MSVC part-DLL artifact (__declspec); the
    # single-binary host uses recomp_dispatch.c instead.
    list(FILTER GTA1_RECOMP_SOURCES EXCLUDE REGEX "recomp_part\\.c$")
    # The audited win32hle copies with the presentation hooks (screen.c's GPU
    # hook, and GTA2's Direct3D and DirectDraw extensions).
    include(cmake/Gta2Hle.cmake)
    # GTA1 takes screen.c's copy (its hooks stay unset until a picture effect
    # is chosen, gta1_present.m, so screen.c's own path is unchanged) and
    # ddraw.c's for the extra mode alone (--res beyond the usual table: 5K,
    # 32:9); its lock, unlock and fill hooks stay unset, as without the patch.
    set(GTA1_HLE_SOURCES ${HLE_SOURCES})
    list(REMOVE_ITEM GTA1_HLE_SOURCES "${HLE}/screen.c" "${HLE}/ddraw.c")
    list(APPEND GTA1_HLE_SOURCES "${GTA2_HLE_SCREEN}" "${GTA2_HLE_DDRAW}")
    add_executable(gta1
        src/macos/main.c
        src/macos/gta_keys.c
        src/macos/gta_hooks.c
        src/macos/gta_menu.c
        src/macos/gta_mixer.c
        src/macos/gta_mss.c
        src/macos/gta_net.c
        src/macos/gta_pad.c
        src/macos/gta_smack.c
        src/macos/gta1_fps.c
        src/macos/gta1_gpu.m
        src/macos/gta1_hd.m
        src/macos/gta1_present.m
        src/macos/gta1_raster.c
        src/macos/gta1_text.m
        src/macos/gta1_replay.c
        src/macos/gta2_cube.c
        src/macos/gta2_metal_present.m
        src/macos/gta2_smaa.m
        src/macos/gta2_smaa_tex.c
        ${GTA1_HLE_SOURCES}
        ${GTA1_RECOMP_SOURCES})
    target_include_directories(gta1 PRIVATE src/macos src/remaster ${HLE})
    # The fast set redalert2-recomp's native host uses (#65, #66): local
    # registers (the globals are reloaded after every store the compiler
    # cannot prove misses guest memory), indirect-call targets cached per
    # site and in one table (safe: win32hle's machine lock runs one guest
    # thread at a time), no icall trace ring, and the x87 stack as a ring
    # with a function's own pushes in locals. The drive32 lift emits
    # RECOMP_REGS_LOCALS/OUT and _ST(i), so it takes all of these.
    # GTA_FAST_ICALLS=OFF brings the indirect-call trace ring back, for a
    # crash report that names the call chain (a debug build).
    option(GTA_FAST_ICALLS "Cache indirect-call targets, x87 ring, drop the icall trace ring" ON)
    if(GTA_FAST_ICALLS)
        target_compile_definitions(gta1 PRIVATE
            RECOMP_RESOLVE_CACHE=16384 RECOMP_ICALL_SITE_CACHE RECOMP_NO_ICALL_TRACE
            RECOMP_X87_RING RECOMP_X87_LOCAL)
    endif()
    set_source_files_properties(${GTA1_RECOMP_SOURCES} PROPERTIES
        COMPILE_OPTIONS "-O2;-w;-fno-strict-aliasing;-fwrapv")
    target_compile_options(gta1 PRIVATE -fno-strict-aliasing -fwrapv)
    target_link_libraries(gta1 PRIVATE PkgConfig::SDL2 PkgConfig::SDL2_TTF pthread m
        "-framework Metal" "-framework MetalFX" "-framework QuartzCore" "-framework Foundation"
        "-framework ImageIO" "-framework CoreGraphics" "-framework CoreText")
    set_target_properties(gta1 PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
        OUTPUT_NAME gta1)

    # --- GTA2, native macOS: the freeware gta2.exe on the same win32hle ---
    # Its own lift (src/recomp/gen_gta2, tools/lift.py without patch_gen:
    # GTA1's patches are by GTA1 address), with dmavideo.dll -- the game's
    # video layer, its 22 Vid_* exports -- lifted beside it and merged into
    # one dispatch (tools/merge_dispatch_gta2.py, Civilization III's
    # pattern). Bink cutscenes play through win32hle's bink.c; Miles through
    # gta_mss.c's shared answers; DirectPlay through gta_net.c; DirectInput8
    # through win32hle's dinput (the 8 on the 2-compatible slots).
    file(GLOB GTA2_RECOMP_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/recomp/gen_gta2/*.c")
    file(GLOB DMAVIDEO_RECOMP_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/recomp/gen_dmavideo/*.c")
    file(GLOB D3DDLL_RECOMP_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/recomp/gen_d3ddll/*.c")
    list(FILTER GTA2_RECOMP_SOURCES EXCLUDE REGEX "recomp_part\\.c$|recomp_dispatch\\.c$|/[.]_[^/]*$")
    list(FILTER DMAVIDEO_RECOMP_SOURCES EXCLUDE REGEX "recomp_part\\.c$|recomp_dispatch\\.c$|/[.]_[^/]*$")
    list(FILTER D3DDLL_RECOMP_SOURCES EXCLUDE REGEX "recomp_part\\.c$|recomp_dispatch\\.c$|/[.]_[^/]*$")
    if(GTA2_RECOMP_SOURCES)
        add_executable(gta2
            src/macos/gta2_main.c
            src/macos/gta2_dispatch.c
            src/macos/gta2_diagnostics.c
            src/macos/gta2_gamma.c
            src/macos/gta2_gamma_hle.c
            src/macos/gta2_cube.c
            src/macos/gta2_metal_present.m
            src/macos/gta2_present_hle.m
            src/macos/gta2_smaa.m
            src/macos/gta2_smaa_tex.c
            src/macos/gta2_widescreen.c
            src/macos/gta2_replay.c
            src/macos/gta2_controls3d_host.c
            src/macos/gta2_controls3d.c
            src/macos/gta2_fps.c
            src/macos/gta2_view3d.m
            src/macos/gta2_view3d_map.c
            src/macos/gta2_view3d_cam.c
            src/macos/gta2_view3d_spr.c
            src/macos/gta2_view3d_live.c
            src/macos/gta2_view3d_arrow.c
            src/macos/gta2_view3d_marks.c
            src/macos/gta2_view3d_marks.m
            src/macos/gta2_view3d_radar.c
            src/macos/gta2_view3d_tiles.c
            src/macos/gta2_view3d_water.c
            src/macos/gta2_view3d_water.m
            src/macos/gta2_view3d_carfit.c
            src/macos/gta2_view3d_shadow.c
            src/macos/gta2_view3d_shadow.m
            src/macos/gta2_view3d_corona.c
            src/macos/gta2_view3d_corona.m
            src/macos/gta2_view3d_carlight.c
            src/macos/gta2_view3d_cars.m
            src/macos/gta2_view3d_fx.m
            src/macos/gta2_view3d_peds.m
            src/macos/gta2_view3d_props.m
            src/macos/gta2_view3d_sky.m
            src/macos/gta2_view3d_night.m
            src/macos/gta2_view3d_rain.m
            src/macos/gta2_sky.c
            src/macos/gta2_cars3d.c
            src/macos/gta2_marks3d.c
            src/macos/gta2_g3tex.c
            src/macos/gta2_peds3d.c
            src/macos/gta2_peds3d_arms.c
            src/macos/gta2_peds3d_car.c
            src/macos/gta2_peds3d_fall.c
            src/macos/gta2_props3d.c
            src/macos/gta2_fx3d.c
            src/macos/gta2_shots3d.c
            src/macos/gta2_saves.c
            src/macos/gta2_version.c
            src/macos/gta2_version_hle.c
            src/macos/gta2_hd.c
            src/macos/gta2_lighting.c
            src/macos/gta2_light_native.c
            src/macos/gta_keys.c
            src/macos/gta_hooks.c
            src/macos/gta_menu.c
            src/macos/gta_mixer.c
            src/macos/gta_mss.c
            src/macos/gta_net.c
            src/macos/gta_pad.c
            ${GTA2_HLE_METAL}
            ${GTA2_HLE_SOURCES}
            ${GTA2_RECOMP_SOURCES}
            ${DMAVIDEO_RECOMP_SOURCES}
            ${D3DDLL_RECOMP_SOURCES})
        target_include_directories(gta2 PRIVATE src/macos src/remaster ${HLE})
        target_compile_definitions(gta2 PRIVATE
            RECOMP_RETADDR=0u
            RECOMP_MEM_BASE=0x100000000000ull
            RECOMP_LOCAL_REGS
            RECOMP_TRACE)
        set_source_files_properties(${GTA2_RECOMP_SOURCES} PROPERTIES
            COMPILE_OPTIONS "-O2;-w;-fno-strict-aliasing;-fwrapv")
        target_compile_options(gta2 PRIVATE -fno-strict-aliasing -fwrapv)
        set_source_files_properties(src/macos/gta2_gamma.c PROPERTIES COMPILE_OPTIONS "-O2")
        # The 3D view's map: its change check hashes the 256 chunks every world tick on the game's thread.
        set_source_files_properties(src/macos/gta2_view3d_map.c PROPERTIES COMPILE_OPTIONS "-O2")
        # d3ddll's corner lighting, bit for bit the lifted code: no fused multiply-add (the pragma says so too).
        set_source_files_properties(src/macos/gta2_light_native.c PROPERTIES COMPILE_OPTIONS "-O2;-ffp-contract=off")
        if(WITH_FFMPEG)
            target_compile_definitions(gta2 PRIVATE HLE_WITH_FFMPEG)
            target_link_libraries(gta2 PRIVATE PkgConfig::FFMPEG)
        endif()
        target_link_libraries(gta2 PRIVATE PkgConfig::SDL2 PkgConfig::SDL2_TTF pthread m
            "-framework Metal" "-framework MetalFX" "-framework QuartzCore" "-framework AppKit" "-framework Foundation")
        # Direct3D on the GPU (win32hle's d3d_metal.m): GTA2 at 1080p and
        # above is past what the software rasteriser fills at 30 a second.
        # Its build-local copy keeps flips on the GPU (gta2_present_hle.m).
        # These files manage their own memory (no ARC).
        set_source_files_properties(${GTA2_HLE_METAL} src/macos/gta2_metal_present.m
            src/macos/gta2_present_hle.m src/macos/gta2_smaa.m src/macos/gta2_view3d.m src/macos/gta2_view3d_cars.m
            src/macos/gta2_view3d_fx.m src/macos/gta2_view3d_peds.m src/macos/gta2_view3d_shadow.m src/macos/gta2_view3d_props.m src/macos/gta2_view3d_corona.m
            src/macos/gta2_view3d_water.m src/macos/gta2_view3d_marks.m src/macos/gta2_view3d_sky.m src/macos/gta2_view3d_night.m
            src/macos/gta2_view3d_rain.m PROPERTIES COMPILE_FLAGS "-fno-objc-arc")
        # The GTA2 -> GTA III cars table beside the program (and its ini), where gta2_view3d_cars.m reads it.
        configure_file("${CMAKE_SOURCE_DIR}/config/gta2-gta3-cars.txt" "${CMAKE_BINARY_DIR}/bin/gta2-gta3-cars.txt" COPYONLY)
        # The GTA2 -> GTA III peds table and the GTA III animation groups, beside the program likewise.
        configure_file("${CMAKE_SOURCE_DIR}/config/gta2-gta3-peds.txt" "${CMAKE_BINARY_DIR}/bin/gta2-gta3-peds.txt" COPYONLY)
        configure_file("${CMAKE_SOURCE_DIR}/config/gta3-ped-animgroups.txt" "${CMAKE_BINARY_DIR}/bin/gta3-ped-animgroups.txt" COPYONLY)
        # The GTA2 tile -> GTA III street prop table, beside the program likewise (gta2_view3d_props.m).
        configure_file("${CMAKE_SOURCE_DIR}/config/gta2-gta3-props.txt" "${CMAKE_BINARY_DIR}/bin/gta2-gta3-props.txt" COPYONLY)
        set_target_properties(gta2 PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
            OUTPUT_NAME gta2)

        option(GTA2_BUILD_TESTS "Build GTA2 display/guest-ABI regression tests" OFF)
        if(GTA2_BUILD_TESTS)
            enable_testing()
            add_executable(gta2_gamma_test tests/gta2_gamma_test.c src/macos/gta2_gamma.c)
            target_include_directories(gta2_gamma_test PRIVATE src/macos)
            target_link_libraries(gta2_gamma_test PRIVATE PkgConfig::SDL2)
            add_test(NAME gta2_gamma_pixels COMMAND gta2_gamma_test)

            add_executable(gta2_gamma_hle_test tests/gta2_gamma_hle_test.c
                src/macos/gta2_gamma.c src/macos/gta2_gamma_hle.c ${GTA2_HLE_SOURCES})
            target_include_directories(gta2_gamma_hle_test PRIVATE src/macos ${HLE})
            target_compile_definitions(gta2_gamma_hle_test PRIVATE
                RECOMP_RETADDR=0u RECOMP_MEM_BASE=0x100000000000ull RECOMP_LOCAL_REGS)
            target_compile_options(gta2_gamma_hle_test PRIVATE -fno-strict-aliasing -fwrapv)
            target_link_libraries(gta2_gamma_hle_test PRIVATE PkgConfig::SDL2 PkgConfig::SDL2_TTF pthread m)
            add_test(NAME gta2_gamma_guest_abi COMMAND gta2_gamma_hle_test)
            set_tests_properties(gta2_gamma_guest_abi PROPERTIES
                ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
            # version.dll on a file's own RT_VERSION resource (the attract replays' version check): the parser, pure C
            # under ASan/UBSan, then the guest ABI; each reads the user's gta2.exe beside GTA2_DATA when found.
            add_executable(gta2_version_test tests/gta2_version_test.c src/macos/gta2_version.c)
            target_include_directories(gta2_version_test PRIVATE src/macos)
            target_compile_options(gta2_version_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_version_test PRIVATE -fsanitize=address,undefined)
            add_test(NAME gta2_version_resource COMMAND gta2_version_test)
            set_tests_properties(gta2_version_resource PROPERTIES SKIP_RETURN_CODE 77
                WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
            add_executable(gta2_version_hle_test tests/gta2_version_hle_test.c
                src/macos/gta2_version.c src/macos/gta2_version_hle.c ${GTA2_HLE_SOURCES})
            target_include_directories(gta2_version_hle_test PRIVATE src/macos ${HLE})
            target_compile_definitions(gta2_version_hle_test PRIVATE
                RECOMP_RETADDR=0u RECOMP_MEM_BASE=0x100000000000ull RECOMP_LOCAL_REGS)
            target_compile_options(gta2_version_hle_test PRIVATE -fno-strict-aliasing -fwrapv)
            target_link_libraries(gta2_version_hle_test PRIVATE PkgConfig::SDL2 PkgConfig::SDL2_TTF pthread m)
            add_test(NAME gta2_version_guest_abi COMMAND gta2_version_hle_test)
            set_tests_properties(gta2_version_guest_abi PROPERTIES SKIP_RETURN_CODE 77
                WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;GTA_AUDIO_MUTE=1")
            add_executable(gta2_diagnostics_test tests/gta2_diagnostics_test.c src/macos/gta2_diagnostics.c)
            target_include_directories(gta2_diagnostics_test PRIVATE src/macos ${HLE})
            target_compile_definitions(gta2_diagnostics_test PRIVATE RECOMP_MEM_BASE=0x100000000000ull)
            add_test(NAME gta2_diagnostics_readonly COMMAND gta2_diagnostics_test)
            # The direct presentation shader against the CPU readback path, on the GPU.
            add_executable(gta2_metal_present_test tests/gta2_metal_present_test.m
                src/macos/gta2_metal_present.m src/macos/gta2_smaa.m src/macos/gta2_smaa_tex.c src/macos/gta2_gamma.c)
            target_include_directories(gta2_metal_present_test PRIVATE src/macos)
            set_source_files_properties(tests/gta2_metal_present_test.m PROPERTIES COMPILE_FLAGS "-fno-objc-arc")
            target_link_libraries(gta2_metal_present_test PRIVATE "-framework Metal" "-framework MetalFX" "-framework Foundation")
            add_test(NAME gta2_metal_present_pixels COMMAND gta2_metal_present_test)
            set_tests_properties(gta2_metal_present_pixels PROPERTIES SKIP_RETURN_CODE 77)
            # SMAA's lookup textures; against SMAA's published headers when
            # GTA2_SMAA_REF names the folder holding AreaTex.h and SearchTex.h.
            add_executable(gta2_smaa_tex_test tests/gta2_smaa_tex_test.c src/macos/gta2_smaa_tex.c)
            target_include_directories(gta2_smaa_tex_test PRIVATE src/macos)
            add_test(NAME gta2_smaa_textures COMMAND gta2_smaa_tex_test)
            find_package(Python3 COMPONENTS Interpreter REQUIRED)
            add_test(NAME gta2_array_callbacks COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/tools/check_gta2_array_callbacks.py")
            add_test(NAME gta2_array_callback_checker COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/tools/test_gta2_array_callbacks.py")
            add_test(NAME gta2_audit_observations COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/tools/test_gta2_audit_observations.py")
            add_executable(gta2_fps_angle_test tests/gta2_fps_angle_test.c)
            target_include_directories(gta2_fps_angle_test PRIVATE src/macos)
            add_test(NAME gta2_fps_angle COMMAND gta2_fps_angle_test)
            # The presenter's frame at 60 and 120: each flip's frame drawn once, in order, a flip late.
            add_executable(gta2_present_pick_test tests/gta2_present_pick_test.c)
            target_include_directories(gta2_present_pick_test PRIVATE src/macos)
            add_test(NAME gta2_present_pick COMMAND gta2_present_pick_test)
            # GTA2 in 3D's city mesh from a DMAP; the real part reads the user's maps from GTA2_DATA.
            add_executable(gta2_view3d_map_test tests/gta2_view3d_map_test.c src/macos/gta2_view3d_map.c)
            target_include_directories(gta2_view3d_map_test PRIVATE src/macos)
            add_test(NAME gta2_view3d_map COMMAND gta2_view3d_map_test)
            # Run from the source tree: the test's default data dir is relative, and an exported GTA2_DATA still wins.
            set_tests_properties(gta2_view3d_map PROPERTIES SKIP_RETURN_CODE 77
                WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
            # GTA2 in 3D's water: which lids are water, from the map's ANIM records. Pure C, under ASan/UBSan; the real part
            # reads the user's maps from GTA2_DATA, as gta2_view3d_map does.
            add_executable(gta2_view3d_water_test tests/gta2_view3d_water_test.c src/macos/gta2_view3d_water.c
                src/macos/gta2_view3d_map.c)
            target_include_directories(gta2_view3d_water_test PRIVATE src/macos)
            target_compile_options(gta2_view3d_water_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_view3d_water_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_view3d_water_test PRIVATE m)
            add_test(NAME gta2_view3d_water COMMAND gta2_view3d_water_test)
            set_tests_properties(gta2_view3d_water PROPERTIES SKIP_RETURN_CODE 77
                WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
            # GTA2 in 3D's tiles: the game's animation table read and an HD pack's images made into the 3D array's.
            add_executable(gta2_view3d_tiles_test tests/gta2_view3d_tiles_test.c src/macos/gta2_view3d_tiles.c)
            target_include_directories(gta2_view3d_tiles_test PRIVATE src/macos)
            add_test(NAME gta2_view3d_tiles COMMAND gta2_view3d_tiles_test)
            # GTA2 in 3D's chase camera: pure C and libm.
            add_executable(gta2_view3d_cam_test tests/gta2_view3d_cam_test.c src/macos/gta2_view3d_cam.c)
            target_include_directories(gta2_view3d_cam_test PRIVATE src/macos)
            target_link_libraries(gta2_view3d_cam_test PRIVATE m)
            add_test(NAME gta2_view3d_cam COMMAND gta2_view3d_cam_test)
            # GTA III controls for GTA2's 3D view: the translator, pure C and libm, under ASan/UBSan, with GTA III's camera.
            add_executable(gta2_controls3d_test tests/gta2_controls3d_test.c src/macos/gta2_controls3d.c src/macos/gta2_view3d_cam.c)
            target_include_directories(gta2_controls3d_test PRIVATE src/macos)
            target_compile_options(gta2_controls3d_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_controls3d_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_controls3d_test PRIVATE m)
            add_test(NAME gta2_controls3d COMMAND gta2_controls3d_test)
            # GTA2 in 3D's cars, people and objects as geometry: pure C.
            add_executable(gta2_view3d_spr_test tests/gta2_view3d_spr_test.c src/macos/gta2_view3d_spr.c)
            target_include_directories(gta2_view3d_spr_test PRIVATE src/macos)
            target_link_libraries(gta2_view3d_spr_test PRIVATE m)
            add_test(NAME gta2_view3d_spr COMMAND gta2_view3d_spr_test)
            # GTA III car models for GTA2's 3D view: the cache loader, the table and the per-car maths. Pure C, under ASan/UBSan
            # (LeakSanitizer is not supported on macOS; leaks(1) is run by hand); the fixture cache is written into the build dir first (a fixture test).
            add_executable(gta2_cars3d_test tests/gta2_cars3d_test.c src/macos/gta2_cars3d.c src/macos/gta2_g3tex.c)
            target_include_directories(gta2_cars3d_test PRIVATE src/macos)
            target_compile_options(gta2_cars3d_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_cars3d_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_cars3d_test PRIVATE m)
            add_test(NAME gta2_cars3d_fixture_write COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tools/gta3_xbox_cars.py" fixture "${CMAKE_BINARY_DIR}/cars3d-fixture")
            add_test(NAME gta2_cars3d_fixture_v2_write COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tools/gta3_xbox_cars.py" fixture-v2 "${CMAKE_BINARY_DIR}/cars3d-fixture-v2")
            add_test(NAME gta2_cars3d_fixture_v3_write COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tools/gta3_xbox_cars.py" fixture-v3 "${CMAKE_BINARY_DIR}/cars3d-fixture-v3")
            add_test(NAME gta2_cars3d COMMAND gta2_cars3d_test "${CMAKE_BINARY_DIR}/cars3d-fixture"
                "${CMAKE_SOURCE_DIR}/config/gta2-gta3-cars.txt" "${CMAKE_SOURCE_DIR}/tools/gta3_xbox/carnames.txt"
                "${CMAKE_BINARY_DIR}/cars3d-fixture-v2" "${CMAKE_BINARY_DIR}/cars3d-fixture-v3")
            set_tests_properties(gta2_cars3d_fixture_write PROPERTIES FIXTURES_SETUP cars3d_fixture)
            set_tests_properties(gta2_cars3d_fixture_v2_write PROPERTIES FIXTURES_SETUP cars3d_fixture)
            set_tests_properties(gta2_cars3d_fixture_v3_write PROPERTIES FIXTURES_SETUP cars3d_fixture)
            set_tests_properties(gta2_cars3d PROPERTIES FIXTURES_REQUIRED cars3d_fixture
                ENVIRONMENT "GTA_AUDIO_MUTE=1;ASAN_OPTIONS=abort_on_error=0")
            # GTA III fire for GTA2's 3D view: the particle frame classes and the engine particle pool. Pure C, under ASan/UBSan.
            add_executable(gta2_fx3d_test tests/gta2_fx3d_test.c src/macos/gta2_fx3d.c)
            target_include_directories(gta2_fx3d_test PRIVATE src/macos)
            target_compile_options(gta2_fx3d_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_fx3d_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_fx3d_test PRIVATE m)
            add_test(NAME gta2_fx3d COMMAND gta2_fx3d_test)
            set_tests_properties(gta2_fx3d PROPERTIES ENVIRONMENT "GTA_AUDIO_MUTE=1;ASAN_OPTIONS=abort_on_error=0")
            # GTA3 shots for GTA2's 3D view: the axis, the ribbon, the mean colour and the textures a kind needs. Pure C,
            # under ASan/UBSan.
            add_executable(gta2_shots3d_test tests/gta2_shots3d_test.c src/macos/gta2_shots3d.c)
            target_include_directories(gta2_shots3d_test PRIVATE src/macos)
            target_compile_options(gta2_shots3d_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_shots3d_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_shots3d_test PRIVATE m)
            add_test(NAME gta2_shots3d COMMAND gta2_shots3d_test)
            set_tests_properties(gta2_shots3d PROPERTIES ENVIRONMENT "GTA_AUDIO_MUTE=1;ASAN_OPTIONS=abort_on_error=0")
            # GTA III people for GTA2's 3D view: the peds cache loader, the tables, the pose and the pool. Pure C, under
            # ASan/UBSan; the fixture cache is written into the build dir first (a fixture test). The real cache in bin/gta3-peds
            # is checked too when the user has converted one there (skipped otherwise).
            add_executable(gta2_peds3d_test tests/gta2_peds3d_test.c src/macos/gta2_peds3d.c src/macos/gta2_g3tex.c)
            target_include_directories(gta2_peds3d_test PRIVATE src/macos)
            target_compile_options(gta2_peds3d_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_peds3d_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_peds3d_test PRIVATE m)
            add_test(NAME gta2_peds3d_fixture_write COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tools/gta3_xbox_peds.py" fixture "${CMAKE_BINARY_DIR}/peds3d-fixture")
            add_test(NAME gta2_peds3d COMMAND gta2_peds3d_test "${CMAKE_BINARY_DIR}/peds3d-fixture"
                "${CMAKE_SOURCE_DIR}/config/gta2-gta3-peds.txt" "${CMAKE_SOURCE_DIR}/config/gta3-ped-animgroups.txt"
                "${CMAKE_BINARY_DIR}/bin/gta3-peds"
                "${CMAKE_SOURCE_DIR}/tools/gta3_xbox/pednames.txt")
            set_tests_properties(gta2_peds3d_fixture_write PROPERTIES FIXTURES_SETUP peds3d_fixture)
            set_tests_properties(gta2_peds3d PROPERTIES FIXTURES_REQUIRED peds3d_fixture
                ENVIRONMENT "GTA_AUDIO_MUTE=1;ASAN_OPTIONS=abort_on_error=0")
            # GTA III people, combat (peds2 Part C): the weapon table, the punch and throw phases and the hand matrix. Pure C,
            # under ASan/UBSan. The real peds and cars caches (argv 1 and 2) are checked when given and present.
            add_executable(gta2_peds3d_arms_test tests/gta2_peds3d_arms_test.c src/macos/gta2_peds3d_arms.c src/macos/gta2_peds3d.c
                src/macos/gta2_cars3d.c src/macos/gta2_g3tex.c)
            target_include_directories(gta2_peds3d_arms_test PRIVATE src/macos)
            target_compile_options(gta2_peds3d_arms_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_peds3d_arms_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_peds3d_arms_test PRIVATE m)
            add_test(NAME gta2_peds3d_arms COMMAND gta2_peds3d_arms_test "${CMAKE_BINARY_DIR}/bin/gta3-peds"
                "${CMAKE_BINARY_DIR}/bin/gta3-cars")
            set_tests_properties(gta2_peds3d_arms PROPERTIES ENVIRONMENT "GTA_AUDIO_MUTE=1;ASAN_OPTIONS=abort_on_error=0")
            # GTA III people in cars (peds2 Part A): the doors, seats, door timelines and anchors. Pure C, under ASan/UBSan. argv[1]
            # is the cars v3 fixture; argv[2] and [3] are the real peds and cars caches (checked when present).
            add_executable(gta2_peds3d_car_test tests/gta2_peds3d_car_test.c src/macos/gta2_peds3d_car.c src/macos/gta2_peds3d.c
                src/macos/gta2_cars3d.c src/macos/gta2_g3tex.c)
            target_include_directories(gta2_peds3d_car_test PRIVATE src/macos)
            target_compile_options(gta2_peds3d_car_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_peds3d_car_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_peds3d_car_test PRIVATE m)
            add_test(NAME gta2_peds3d_car COMMAND gta2_peds3d_car_test "${CMAKE_BINARY_DIR}/cars3d-fixture-v3"
                "${CMAKE_BINARY_DIR}/bin/gta3-peds" "${CMAKE_BINARY_DIR}/bin/gta3-cars")
            set_tests_properties(gta2_peds3d_car PROPERTIES FIXTURES_REQUIRED cars3d_fixture
                ENVIRONMENT "GTA_AUDIO_MUTE=1;ASAN_OPTIONS=abort_on_error=0")
            # The fall, death and get-up rules of GTA III people (part B): pure C, under ASan/UBSan. argv[1] is the real peds cache
            # when the user has converted one in the build dir (skipped otherwise).
            add_executable(gta2_peds3d_fall_test tests/gta2_peds3d_fall_test.c src/macos/gta2_peds3d_fall.c
                src/macos/gta2_peds3d.c src/macos/gta2_g3tex.c)
            target_include_directories(gta2_peds3d_fall_test PRIVATE src/macos)
            target_compile_options(gta2_peds3d_fall_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_peds3d_fall_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_peds3d_fall_test PRIVATE m)
            add_test(NAME gta2_peds3d_fall COMMAND gta2_peds3d_fall_test "${CMAKE_BINARY_DIR}/bin/gta3-peds")
            set_tests_properties(gta2_peds3d_fall PROPERTIES ENVIRONMENT "GTA_AUDIO_MUTE=1;ASAN_OPTIONS=abort_on_error=0")
            # GTA III street props for GTA2's 3D view: the props cache loader, the table, the placement on the map's floating lids
            # and the loose objects' pose. Pure C, under ASan/UBSan; the fixture cache is written into the build dir first.
            add_executable(gta2_props3d_test tests/gta2_props3d_test.c src/macos/gta2_props3d.c src/macos/gta2_g3tex.c
                src/macos/gta2_view3d_map.c src/macos/gta2_view3d_shadow.c)
            target_include_directories(gta2_props3d_test PRIVATE src/macos)
            target_compile_options(gta2_props3d_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_props3d_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_props3d_test PRIVATE m)
            add_test(NAME gta2_props3d_fixture_write COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tools/gta3_xbox_props.py" fixture "${CMAKE_BINARY_DIR}/props3d-fixture")
            add_test(NAME gta2_props3d COMMAND gta2_props3d_test "${CMAKE_BINARY_DIR}/props3d-fixture"
                "${CMAKE_SOURCE_DIR}/config/gta2-gta3-props.txt" "${CMAKE_SOURCE_DIR}/tools/gta3_xbox/propnames.txt")
            set_tests_properties(gta2_props3d_fixture_write PROPERTIES FIXTURES_SETUP props3d_fixture)
            set_tests_properties(gta2_props3d PROPERTIES FIXTURES_REQUIRED props3d_fixture
                ENVIRONMENT "GTA_AUDIO_MUTE=1;ASAN_OPTIONS=abort_on_error=0")
            # GTA III sky for GTA2's 3D view: the sky cache loader, the time cycle mix, the clock, the fog, the game's light and
            # the horizon (through the 3D view's own camera). Pure C, under ASan/UBSan; the fixture cache is written into the
            # build dir first.
            add_executable(gta2_sky_test tests/gta2_sky_test.c src/macos/gta2_sky.c src/macos/gta2_g3tex.c src/macos/gta2_view3d_map.c
                src/macos/gta2_view3d_cam.c)
            target_include_directories(gta2_sky_test PRIVATE src/macos)
            target_compile_options(gta2_sky_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_sky_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_sky_test PRIVATE m)
            add_test(NAME gta2_sky_fixture_write COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tools/gta3_xbox_sky.py" fixture "${CMAKE_BINARY_DIR}/sky3d-fixture")
            add_test(NAME gta2_sky COMMAND gta2_sky_test "${CMAKE_BINARY_DIR}/sky3d-fixture")
            set_tests_properties(gta2_sky_fixture_write PROPERTIES FIXTURES_SETUP sky3d_fixture)
            set_tests_properties(gta2_sky PROPERTIES FIXTURES_REQUIRED sky3d_fixture
                ENVIRONMENT "GTA_AUDIO_MUTE=1;ASAN_OPTIONS=abort_on_error=0")
            # GTA III mission marks and radar textures for GTA2's 3D view: the marks cache loader. Pure C, under ASan/UBSan;
            # the fixture cache is written into the build dir first.
            add_executable(gta2_marks3d_test tests/gta2_marks3d_test.c src/macos/gta2_marks3d.c src/macos/gta2_cars3d.c
                src/macos/gta2_g3tex.c)
            target_include_directories(gta2_marks3d_test PRIVATE src/macos)
            target_compile_options(gta2_marks3d_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_marks3d_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_marks3d_test PRIVATE m)
            add_test(NAME gta2_marks3d_fixture_write COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tools/gta3_xbox_marks.py" fixture "${CMAKE_BINARY_DIR}/marks3d-fixture")
            add_test(NAME gta2_marks3d COMMAND gta2_marks3d_test "${CMAKE_BINARY_DIR}/marks3d-fixture")
            set_tests_properties(gta2_marks3d_fixture_write PROPERTIES FIXTURES_SETUP marks3d_fixture)
            set_tests_properties(gta2_marks3d PROPERTIES FIXTURES_REQUIRED marks3d_fixture
                ENVIRONMENT "GTA_AUDIO_MUTE=1;ASAN_OPTIONS=abort_on_error=0")
            # GTA III cars in GTA2's 3D view: the per-car maths and the map's slope and ground helpers. Pure C, under ASan/UBSan.
            add_executable(gta2_view3d_carfit_test tests/gta2_view3d_carfit_test.c src/macos/gta2_view3d_carfit.c
                src/macos/gta2_view3d_map.c src/macos/gta2_cars3d.c src/macos/gta2_g3tex.c)
            target_include_directories(gta2_view3d_carfit_test PRIVATE src/macos)
            target_compile_options(gta2_view3d_carfit_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_view3d_carfit_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_view3d_carfit_test PRIVATE m)
            add_test(NAME gta2_view3d_carfit COMMAND gta2_view3d_carfit_test)
            # GTA III's blob shadows in GTA2's 3D view: the corners of a shadow on the map's ground. Pure C, under ASan/UBSan.
            add_executable(gta2_view3d_shadow_test tests/gta2_view3d_shadow_test.c src/macos/gta2_view3d_shadow.c
                src/macos/gta2_view3d_map.c)
            target_include_directories(gta2_view3d_shadow_test PRIVATE src/macos)
            target_compile_options(gta2_view3d_shadow_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_view3d_shadow_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_view3d_shadow_test PRIVATE m)
            add_test(NAME gta2_view3d_shadow COMMAND gta2_view3d_shadow_test)
            # The shared corona pass of GTA2's 3D view: the queue and the brightness rule. Pure C, under ASan/UBSan.
            add_executable(gta2_view3d_corona_test tests/gta2_view3d_corona_test.c src/macos/gta2_view3d_corona.c)
            target_include_directories(gta2_view3d_corona_test PRIVATE src/macos)
            target_compile_options(gta2_view3d_corona_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_view3d_corona_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_view3d_corona_test PRIVATE m)
            add_test(NAME gta2_view3d_corona COMMAND gta2_view3d_corona_test)
            # GTA III car details in GTA2's 3D view: which delta bits are lit lamps and where a lamp sits on the model.
            # Pure C, under ASan/UBSan.
            add_executable(gta2_view3d_carlight_test tests/gta2_view3d_carlight_test.c src/macos/gta2_view3d_carlight.c
                src/macos/gta2_cars3d.c src/macos/gta2_g3tex.c)
            target_include_directories(gta2_view3d_carlight_test PRIVATE src/macos)
            target_compile_options(gta2_view3d_carlight_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_view3d_carlight_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_view3d_carlight_test PRIVATE m)
            add_test(NAME gta2_view3d_carlight COMMAND gta2_view3d_carlight_test)
            # GTA2 in 3D's live camera target and widened render rectangle: pure C.
            add_executable(gta2_view3d_live_test tests/gta2_view3d_live_test.c src/macos/gta2_view3d_live.c src/macos/gta2_view3d_cam.c)
            target_include_directories(gta2_view3d_live_test PRIVATE src/macos)
            target_link_libraries(gta2_view3d_live_test PRIVATE m)
            add_test(NAME gta2_view3d_live COMMAND gta2_view3d_live_test)
            # GTA2 in 3D's mission arrows: pure C.
            add_executable(gta2_view3d_arrow_test tests/gta2_view3d_arrow_test.c src/macos/gta2_view3d_arrow.c src/macos/gta2_view3d_cam.c)
            target_include_directories(gta2_view3d_arrow_test PRIVATE src/macos)
            target_link_libraries(gta2_view3d_arrow_test PRIVATE m)
            add_test(NAME gta2_view3d_arrow COMMAND gta2_view3d_arrow_test)
            # GTA III markers and radar for GTA2's 3D view: the target types' classes. Pure C, under ASan/UBSan.
            add_executable(gta2_view3d_marks_test tests/gta2_view3d_marks_test.c src/macos/gta2_view3d_marks.c)
            target_include_directories(gta2_view3d_marks_test PRIVATE src/macos)
            target_compile_options(gta2_view3d_marks_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_view3d_marks_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_view3d_marks_test PRIVATE m)
            add_test(NAME gta2_view3d_marks COMMAND gta2_view3d_marks_test)
            set_tests_properties(gta2_view3d_marks PROPERTIES ENVIRONMENT "GTA_AUDIO_MUTE=1;ASAN_OPTIONS=abort_on_error=0")
            # GTA III markers and radar for GTA2's 3D view: the radar's map texture (a chunk's matrix, its square, the dirty
            # squares). Pure C, under ASan/UBSan.
            add_executable(gta2_view3d_radar_test tests/gta2_view3d_radar_test.c src/macos/gta2_view3d_radar.c)
            target_include_directories(gta2_view3d_radar_test PRIVATE src/macos)
            target_compile_options(gta2_view3d_radar_test PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
            target_link_options(gta2_view3d_radar_test PRIVATE -fsanitize=address,undefined)
            target_link_libraries(gta2_view3d_radar_test PRIVATE m)
            add_test(NAME gta2_view3d_radar COMMAND gta2_view3d_radar_test)
            set_tests_properties(gta2_view3d_radar PROPERTIES ENVIRONMENT "GTA_AUDIO_MUTE=1;ASAN_OPTIONS=abort_on_error=0")
            # d3ddll's corner lighting in C against the lifted sub_00E02A80, copied out of the lift and built at -O0 (as
            # here) and -O2 (as on the tablet): every byte of guest memory, the registers, flags and x87 state.
            set(_light_gen "${CMAKE_BINARY_DIR}/light-lifted")
            foreach(_o O0 O2)
                string(TOLOWER ${_o} _ol)
                add_custom_command(OUTPUT "${_light_gen}/lifted_light_${_ol}.c"
                    COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_SOURCE_DIR}/tools/extract_lifted_fn.py"
                        "${CMAKE_SOURCE_DIR}/src/recomp/gen_d3ddll" sub_00E02A80 lifted_light_${_ol}
                        "${_light_gen}/lifted_light_${_ol}.c"
                    DEPENDS "${CMAKE_SOURCE_DIR}/tools/extract_lifted_fn.py" ${D3DDLL_RECOMP_SOURCES}
                    COMMENT "The lifted sub_00E02A80 for gta2_light_native_test (-${_o})")
                set_source_files_properties("${_light_gen}/lifted_light_${_ol}.c" PROPERTIES
                    COMPILE_OPTIONS "-${_o};-w;-fno-strict-aliasing;-fwrapv")
            endforeach()
            add_executable(gta2_light_native_test tests/gta2_light_native_test.c src/macos/gta2_light_native.c
                "${_light_gen}/lifted_light_o0.c" "${_light_gen}/lifted_light_o2.c")
            target_include_directories(gta2_light_native_test PRIVATE src/macos)
            target_compile_definitions(gta2_light_native_test PRIVATE
                RECOMP_RETADDR=0u RECOMP_MEM_BASE=0x100000000000ull RECOMP_LOCAL_REGS RECOMP_TRACE)
            target_compile_options(gta2_light_native_test PRIVATE -fno-strict-aliasing -fwrapv)
            set_source_files_properties(tests/gta2_light_native_test.c PROPERTIES COMPILE_OPTIONS "-O1")
            target_link_libraries(gta2_light_native_test PRIVATE m)
            add_test(NAME gta2_light_native COMMAND gta2_light_native_test 40000 1)
            add_test(NAME gta2_hd_pack COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/tools/test_gta2_hd_pack.py")
            # GTA III Xbox disc reader (XDVDFS, IMG, LZO1X); the real-disc part runs when GTA3_XBOX_ISO names the user's own image.
            add_test(NAME gta3_xbox_disc COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tests/gta3_xbox_disc_test.py")
            # GTA III Xbox RenderWare models and textures (DFF, TXD); banshee from the disc when GTA3_XBOX_ISO is set.
            add_test(NAME gta3_xbox_rw COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tests/gta3_xbox_rw_test.py")
            # GTA III cars converter and its cache folder (format v1); the real conversion when GTA3_XBOX_ISO is set.
            add_test(NAME gta3_xbox_cache COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tests/gta3_xbox_cache_test.py")
            # GTA III models cut for GTA2's 3D view: a box erased, a slice closed, a period found (synthetic meshes).
            add_test(NAME gta3_xbox_derive COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tests/gta3_xbox_derive_test.py")
            # GTA III people: the Skin and HAnim PLG and ANPK readers; cop.dff and ped.ifp from the disc when GTA3_XBOX_ISO is set.
            add_test(NAME gta3_xbox_peds_read COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tests/gta3_xbox_peds_read_test.py")
            # GTA III people: the peds cache (v1) written, read back and converted; the real conversion runs when GTA3_XBOX_ISO is set.
            add_test(NAME gta3_xbox_peds_cache COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tests/gta3_xbox_peds_cache_test.py")
            # GTA III street props: the props cache (v1), the IDE reader and the converter; the real conversion runs when GTA3_XBOX_ISO is set.
            add_test(NAME gta3_xbox_props COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tests/gta3_xbox_props_test.py")
            # GTA III markers and radar: the marks cache (v1) and the converter; the real conversion runs when GTA3_XBOX_ISO is set.
            add_test(NAME gta3_xbox_marks COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tests/gta3_xbox_marks_test.py")
            # GTA III sky: the time cycle, the 2dfx lights and the rain (cache v1) and the converter; the real conversion runs when GTA3_XBOX_ISO is set.
            add_test(NAME gta3_xbox_sky COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tests/gta3_xbox_sky_test.py")
            add_test(NAME gta2_replay_compare COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/tools/test_gta2_replay_compare.py")
            add_test(NAME gta2_actions_to_keys COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_SOURCE_DIR}/tests/gta2_actions_to_keys_test.py")
            # F10's GTA1 picture items, chosen, saved and read back (the host stubbed).
            add_executable(gta_menu_test tests/gta_menu_test.c src/macos/gta_menu.c)
            target_include_directories(gta_menu_test PRIVATE src/macos src/remaster ${HLE}
                $<TARGET_PROPERTY:PkgConfig::SDL2,INTERFACE_INCLUDE_DIRECTORIES>)
            target_link_libraries(gta_menu_test PRIVATE m)
            add_test(NAME gta_menu_picture_items COMMAND gta_menu_test)
        endif()
    endif()
    return()
endif()

add_executable(gta1
    # Engine core
    src/engine/main.c
    src/engine/recomp_runtime.c
    src/engine/image_loader.c
    src/engine/hybrid.c
    src/engine/iat_bridge.c
    src/engine/premap.c

    # Shim layers
    src/sound/miles_shim.c
    src/sound/mixer.c
    src/video/smacker_shim.c
    src/video/ddraw_shim.c

    # The remaster: presenter, resolution, pad, settings
    src/remaster/settings.c
    src/remaster/present.c
    src/remaster/hires.c
    src/remaster/pad.c

    # Network play: DirectPlay over TCP
    src/net/dplay.c
    src/net/coop.c

    # Generated recompiled code
    ${GTA1_RECOMP_SOURCES}
)

# Record the last 1024 lifted functions entered, dumped on a crash or a
# stack imbalance. Costs a store and a call per function, so it is opt-in.
option(GTA_TRACE "Function-entry ring tracer" OFF)
if(GTA_TRACE)
    target_compile_definitions(gta1 PRIVATE RECOMP_TRACE=1)
endif()

target_include_directories(gta1 PRIVATE
    src/
    src/common/
    src/engine/
    src/recomp/gen/
)

# Link libraries
if(SDL2_FOUND)
    target_link_libraries(gta1 PRIVATE SDL2::SDL2)
    target_compile_definitions(gta1 PRIVATE HAS_SDL2=1)
else()
    message(WARNING "SDL2 not found -- audio/video shims will be stubbed")
    target_compile_definitions(gta1 PRIVATE HAS_SDL2=0)
endif()

if(OpenGL_FOUND)
    target_link_libraries(gta1 PRIVATE OpenGL::GL)
endif()

if(WIN32)
    target_link_libraries(gta1 PRIVATE ws2_32 winmm d3d11 dxgi dxguid shell32)
endif()

# Critical linker settings for recompiled code
if(MSVC)
    target_link_options(gta1 PRIVATE
        /DYNAMICBASE:NO       # No ASLR (need fixed addresses for VA translation)
        /STACK:1048576        # host stack: the game runs on the simulated stack.
                              # 8MB reserved AT 0x400000, right on the image base.
        /LARGEADDRESSAWARE:NO # Stay in 32-bit address space
        /BASE:0x10000000      # Move our exe out of the way so we can map at 0x400000
        /HEAP:4096,4096       # Tiny heap to prevent CRT from reserving 0x400000 range
    )
    target_compile_options(gta1 PRIVATE
        /W3
        /wd4244 /wd4018 /wd4267 /wd4146  # Suppress conversion warnings from lifted code
        /wd4305 /wd4309 /wd4028 /wd4113   # More lifted code warnings
        /bigobj                            # Large object files from 500-function chunks
    )
endif()

set_target_properties(gta1 PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    OUTPUT_NAME "gta1"
)

# --- GTA2 target (placeholder) ---
# add_executable(gta2 ...)

# --- GTA London 1969 ---
#
# The same Race'n'Chase engine and the same shims; only the lifted code is
# different. Built when that lift is present, skipped quietly when it is not,
# because most people will only ever generate GTA1.
file(GLOB LONDON_RECOMP_SOURCES "src/recomp/gen_london69/*.c")
if(LONDON_RECOMP_SOURCES)
    add_executable(london
        src/engine/main.c
        src/engine/recomp_runtime.c
        src/engine/image_loader.c
        src/engine/hybrid.c
        src/engine/iat_bridge.c
        src/engine/premap.c
        src/sound/miles_shim.c
        src/sound/mixer.c
        src/video/smacker_shim.c
        src/video/ddraw_shim.c
        src/remaster/settings.c
        src/remaster/present.c
        src/remaster/hires.c
        src/remaster/pad.c
        src/net/dplay.c
        src/net/coop.c
        ${LONDON_RECOMP_SOURCES}
    )
    target_include_directories(london PRIVATE
        src/ src/common/ src/engine/ src/recomp/gen_london69/)
    if(GTA_TRACE)
        target_compile_definitions(london PRIVATE RECOMP_TRACE=1)
    endif()
    if(SDL2_FOUND)
        target_link_libraries(london PRIVATE SDL2::SDL2)
        target_compile_definitions(london PRIVATE HAS_SDL2=1)
    else()
        target_compile_definitions(london PRIVATE HAS_SDL2=0)
    endif()
    if(WIN32)
        target_link_libraries(london PRIVATE ws2_32 winmm d3d11 dxgi dxguid shell32)
    endif()
    if(MSVC)
        # Identical to gta1: the image has to land at its original base, so the
        # same constraints apply -- no ASLR, our exe moved out of the way, and a
        # small host stack and heap so neither claims 0x400000.
        target_link_options(london PRIVATE
            /DYNAMICBASE:NO /STACK:1048576 /LARGEADDRESSAWARE:NO
            /BASE:0x10000000 /HEAP:4096,4096)
        target_compile_options(london PRIVATE
            /W3 /wd4244 /wd4018 /wd4267 /wd4146
            /wd4305 /wd4309 /wd4028 /wd4113 /bigobj)
    endif()
    message(STATUS "London 1969 target enabled")
endif()
