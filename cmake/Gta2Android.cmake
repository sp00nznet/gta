# GTA2 on Android (docs/android.md), stage 0: libmain.so for the APK, the 2D
# game on win32hle's software Direct3D over SDL2. Included by the root
# CMakeLists.txt only when the NDK toolchain sets ANDROID, which then
# returns; the Mac build never reads this file. tools/android/build.sh
# configures it with the toolchain values.
#
# libmain.so is made of:
#   - the 46 C files of the Mac gta2 target (GTA2_ANDROID_HOST_SOURCES, in its
#     order; tools/android/check_sources.py keeps the two lists equal). Its 15
#     .m files are Metal: src/android/gta2_android_nogpu.c gives their 51
#     symbols the Mac's own no-GPU behaviour;
#   - win32hle's C, with the GTA2 copies of screen.c and ddraw.c
#     (cmake/Gta2Hle.cmake) and three Android copies of kernel32.c, gdidc.c
#     and bink.c (src/android/hle-patches); no d3d_metal.m;
#   - the lift, recompiled with the guest's 4 GB at GTA2_ANDROID_MEM_BASE,
#     inside the tablet's 39-bit address space (the Mac's 0x100000000000 is
#     above it).
# SDL2 is built from source as libSDL2.so, which SDLActivity loads by name;
# SDL2_ttf (freetype vendored, no harfbuzz) is linked in statically.
#
# Stage 2 (Direct3D on Vulkan): the Vulkan helper src/android/vk (vkh), which
# loads libvulkan.so with dlopen, so nothing links it; Direct3D drawn on it
# (src/android/d3d_vulkan.c, gta2_present_vk.c), which takes
# hle_d3d_metal_enable from gta2_android_nogpu.c; the shaders, GLSL 450,
# made SPIR-V headers on the Mac (gta2_android_spirv); and the helper's
# on-device self-test, gta2-vkh-selftest (tools/android/vk_selftest.sh).
# Stage 1: the Bink movies play through bink.c on our LGPL ffmpeg 9.1, four
# shared libraries that tools/android/build_ffmpeg.sh makes and the APK carries. The touch overlay's pad,
# src/android/gta2_android_touch.c, is an SDL virtual gamepad fed by the APK's TouchPad.java over JNI.

if(NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "GTA2 on Android builds for arm64-v8a only (ANDROID_ABI is '${ANDROID_ABI}')")
endif()

set(GTA2_ANDROID_SRC "$ENV{HOME}/Android/src" CACHE PATH
    "Folder holding SDL2-2.32.10/ and SDL2_ttf-2.24.0/ (tools/android/fetch_deps.sh)")
set(GTA2_ANDROID_FFMPEG "${CMAKE_BINARY_DIR}/ffmpeg-install" CACHE PATH
    "ffmpeg 9.1's install folder (tools/android/build_ffmpeg.sh)")
set(GTA2_ANDROID_MEM_BASE "0x2000000000ull" CACHE STRING
    "The guest's 4 GB as a constant host address (empty: chosen at run time, g_mem_base)")

file(GLOB GTA2_RECOMP_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/recomp/gen_gta2/*.c")
if(NOT GTA2_RECOMP_SOURCES)
    message(FATAL_ERROR
        "No lifted GTA2 in src/recomp/gen_gta2 (git-ignored, made from the owner's game). In a worktree, copy it:\n"
        "  rsync -a /Users/erik-martins/Desktop/recomp-new-worl/src/recomp/ src/recomp/")
endif()
foreach(dep SDL2-2.32.10 SDL2_ttf-2.24.0)
    if(NOT EXISTS "${GTA2_ANDROID_SRC}/${dep}/CMakeLists.txt")
        message(FATAL_ERROR "No ${dep} in ${GTA2_ANDROID_SRC}: run zsh tools/android/fetch_deps.sh")
    endif()
endforeach()

if(NOT EXISTS "${GTA2_ANDROID_FFMPEG}/lib/libavformat.so")
    message(FATAL_ERROR "No ffmpeg in ${GTA2_ANDROID_FFMPEG} (lib/libavformat.so): run zsh tools/android/build_ffmpeg.sh")
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# --- ffmpeg 9.1, LGPL 2.1 or later, shared: the APK carries the four libraries beside libmain.so ---
foreach(lib avformat avcodec swresample avutil)
    add_library(ffmpeg::${lib} SHARED IMPORTED)
    set_target_properties(ffmpeg::${lib} PROPERTIES
        IMPORTED_LOCATION "${GTA2_ANDROID_FFMPEG}/lib/lib${lib}.so"
        INTERFACE_INCLUDE_DIRECTORIES "${GTA2_ANDROID_FFMPEG}/include")
endforeach()

# --- SDL2, shared: SDLActivity loads libSDL2.so and calls it by JNI name ---
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
add_subdirectory("${GTA2_ANDROID_SRC}/SDL2-2.32.10" sdl2 EXCLUDE_FROM_ALL)

# --- SDL2_ttf, static, freetype vendored, no harfbuzz ---
# A static SDL2_ttf asks for SDL2::SDL2-static by name (its CMakeLists.txt);
# here that name is the shared libSDL2.so above, which libmain.so links.
add_library(SDL2::SDL2-static ALIAS SDL2)
set(SDL2TTF_VENDORED ON CACHE BOOL "" FORCE)
set(SDL2TTF_HARFBUZZ OFF CACHE BOOL "" FORCE)
set(SDL2TTF_SAMPLES OFF CACHE BOOL "" FORCE)
set(SDL2TTF_INSTALL OFF CACHE BOOL "" FORCE)
set(_gta2_shared "${BUILD_SHARED_LIBS}")
set(BUILD_SHARED_LIBS OFF)
# The vendored freetype asks for CMake 2.8.12, which CMake 4 no longer accepts: its 3.5 policies instead.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
add_subdirectory("${GTA2_ANDROID_SRC}/SDL2_ttf-2.24.0" sdl2_ttf EXCLUDE_FROM_ALL)
unset(CMAKE_POLICY_VERSION_MINIMUM)
set(BUILD_SHARED_LIBS "${_gta2_shared}")
# The sources include <SDL2/SDL_ttf.h>; SDL2_ttf's own folder has SDL_ttf.h at its top.
set(_gta2_ttf_include "${CMAKE_BINARY_DIR}/gta2-android-include")
configure_file("${GTA2_ANDROID_SRC}/SDL2_ttf-2.24.0/SDL_ttf.h" "${_gta2_ttf_include}/SDL2/SDL_ttf.h" COPYONLY)

# --- win32hle: the GTA2 copies of screen.c and ddraw.c, the Android copies of kernel32.c, gdidc.c and bink.c ---
set(HLE "${PCRECOMP_HOME}/runtime/win32hle")
file(GLOB HLE_SOURCES CONFIGURE_DEPENDS "${HLE}/*.c")
list(FILTER HLE_SOURCES EXCLUDE REGEX "_selftest\\.c$|/[.]_[^/]*$")
include(cmake/Gta2Hle.cmake)

# gta2_stage_hle (cmake/Gta2Hle.cmake) for the Android patches: the audited
# pcrecomp file, by SHA-256, patched into the build folder by each patch in
# turn, with no fuzz.
#   gta2_android_stage_hle(<file> <sha256> <out var> <patch>...)
set(_gta2_android_stage "${CMAKE_BINARY_DIR}/gta2-android-hle")
file(MAKE_DIRECTORY "${_gta2_android_stage}")
function(gta2_android_stage_hle name sha out)
    set(src "${HLE}/${name}")
    if(NOT ARGN)
        message(FATAL_ERROR "gta2_android_stage_hle(${name}): no patch named")
    endif()
    file(SHA256 "${src}" found)
    if(NOT found STREQUAL "${sha}")
        message(FATAL_ERROR
            "GTA2 on Android needs the audited pcrecomp ${name} "
            "(commit 1f2ec771184a0efee103cdc60a69d6eed1f970c1). "
            "Found SHA256 ${found}. Review the runtime before updating ${ARGN}.")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${src}")
    configure_file("${src}" "${_gta2_android_stage}/${name}" COPYONLY)
    foreach(patch IN LISTS ARGN)
        set(diff "${CMAKE_SOURCE_DIR}/src/android/hle-patches/${patch}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${diff}")
        execute_process(COMMAND "${GTA2_PATCH_EXECUTABLE}" -s -F 0 -p1 -i "${diff}"
            WORKING_DIRECTORY "${_gta2_android_stage}" RESULT_VARIABLE result
            OUTPUT_VARIABLE out_text ERROR_VARIABLE err_text)
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "GTA2 on Android: ${name} patch ${patch} failed: ${out_text}${err_text}")
        endif()
    endforeach()
    set(${out} "${_gta2_android_stage}/${name}" PARENT_SCOPE)
endfunction()
gta2_android_stage_hle(kernel32.c bb5c48036880568dfa5689b2db4bc06bdf5c0b9b753acec4d8b0b9f835fbfff1
    GTA2_ANDROID_HLE_KERNEL32 kernel32-exe-path.patch)
gta2_android_stage_hle(gdidc.c b72716040fea00f4a15e0b637310a0e5d045dd42e9a142679a82f6098bd3e605
    GTA2_ANDROID_HLE_GDIDC gdidc-fonts.patch)
# bink.c on ffmpeg, in GTA2's Bink 1.x layout: HLE_WITH_FFMPEG on this file only (mss.c stays without its MP3
# provider, which needs decoders this ffmpeg does not have).
gta2_android_stage_hle(bink.c 6318c61bce48b97140322165c6ba157dbb05e930ed8404965bf1c8885e36625c
    GTA2_ANDROID_HLE_BINK bink-gta2-layout.patch)
set_source_files_properties("${GTA2_ANDROID_HLE_BINK}" PROPERTIES COMPILE_DEFINITIONS HLE_WITH_FFMPEG)

# gta2_android_restage(<name> <in> <patch> <out var>): a file the Mac's staging already made (<in>, the audited
# pcrecomp file with src/macos/hle-patches applied), copied into the Android stage and patched once more with
# src/android/hle-patches/<patch>, with no fuzz. Stage 2's screen-vulkan.patch applies on this file's output.
function(gta2_android_restage name in patch out)
    set(diff "${CMAKE_SOURCE_DIR}/src/android/hle-patches/${patch}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${in}" "${diff}")
    configure_file("${in}" "${_gta2_android_stage}/${name}" COPYONLY)
    execute_process(COMMAND "${GTA2_PATCH_EXECUTABLE}" -s -F 0 -p1 -i "${diff}"
        WORKING_DIRECTORY "${_gta2_android_stage}" RESULT_VARIABLE result
        OUTPUT_VARIABLE out_text ERROR_VARIABLE err_text)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR
            "${patch} no longer applies to GTA2's staged ${name} (src/macos/hle-patches/screen-present.patch changed): "
            "rebase it. ${out_text}${err_text}")
    endif()
    set(${out} "${_gta2_android_stage}/${name}" PARENT_SCOPE)
endfunction()
# screen.c: GTA2's staged copy (cmake/Gta2Hle.cmake), then the F10 menu at the tablet's density and Back as Esc.
gta2_android_restage(screen.c "${GTA2_HLE_SCREEN}" screen-android.patch GTA2_ANDROID_HLE_SCREEN)

set(GTA2_ANDROID_HLE_SOURCES ${GTA2_HLE_SOURCES})
list(REMOVE_ITEM GTA2_ANDROID_HLE_SOURCES "${HLE}/kernel32.c" "${HLE}/gdidc.c" "${HLE}/bink.c" "${GTA2_HLE_SCREEN}")
list(APPEND GTA2_ANDROID_HLE_SOURCES "${GTA2_ANDROID_HLE_KERNEL32}" "${GTA2_ANDROID_HLE_GDIDC}" "${GTA2_ANDROID_HLE_BINK}"
    "${GTA2_ANDROID_HLE_SCREEN}")

# --- the shaders: GLSL 450 to SPIR-V on the Mac, embedded as C headers; the tablet compiles none ---
# The tools are Homebrew's (glslang, spirv-tools), host programs outside the NDK's sysroot.
find_program(GTA2_GLSLANG glslangValidator PATHS /opt/homebrew/bin NO_CMAKE_FIND_ROOT_PATH REQUIRED)
find_program(GTA2_SPIRV_OPT spirv-opt PATHS /opt/homebrew/bin NO_CMAKE_FIND_ROOT_PATH REQUIRED)
find_program(GTA2_SPIRV_VAL spirv-val PATHS /opt/homebrew/bin NO_CMAKE_FIND_ROOT_PATH REQUIRED)
find_program(GTA2_PYTHON3 python3 NO_CMAKE_FIND_ROOT_PATH REQUIRED)
set(GTA2_ANDROID_SPV_DIR "${CMAKE_BINARY_DIR}/gta2-android-spv")
# gta2_android_spirv(listfile outdir outvar): one custom command per line of a shaders.txt
# (src/android/shaders/shaders.txt has the format): <name> <vert|frag|comp> <file> [-DNAME=VALUE ...],
# <file> relative to the list's folder. Each runs glslangValidator --target-env vulkan1.3, spirv-opt -O,
# spirv-val --target-env vulkan1.3 and tools/android/spv_embed.py into <outdir>/<name>.spv.h; outvar
# gets the headers, for a target's sources. A malformed line stops the configure, by line.
function(gta2_android_spirv listfile outdir outvar)
    get_filename_component(dir "${listfile}" DIRECTORY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${listfile}")
    file(MAKE_DIRECTORY "${outdir}")
    file(STRINGS "${listfile}" lines)
    set(headers)
    set(embed "${CMAKE_SOURCE_DIR}/tools/android/spv_embed.py")
    foreach(line IN LISTS lines)
        string(REGEX REPLACE "#.*" "" line "${line}")
        string(STRIP "${line}" line)
        if(line STREQUAL "")
            continue()
        endif()
        separate_arguments(words UNIX_COMMAND "${line}")
        list(LENGTH words n)
        if(n LESS 3)
            message(FATAL_ERROR "${listfile}: '${line}' is not <name> <vert|frag|comp> <file> [-DNAME=VALUE ...]")
        endif()
        list(GET words 0 name)
        list(GET words 1 stage)
        list(GET words 2 file)
        set(defines)
        if(n GREATER 3)
            list(SUBLIST words 3 -1 defines)
        endif()
        if(NOT name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$" OR NOT stage MATCHES "^(vert|frag|comp)$")
            message(FATAL_ERROR "${listfile}: '${line}' is not <name> <vert|frag|comp> <file> [-DNAME=VALUE ...]")
        endif()
        foreach(d IN LISTS defines)
            if(NOT d MATCHES "^-D[A-Za-z_][A-Za-z0-9_]*(=.*)?$")
                message(FATAL_ERROR "${listfile}: '${d}' in '${line}' is not -DNAME=VALUE")
            endif()
        endforeach()
        set(src "${dir}/${file}")
        if(NOT EXISTS "${src}")
            message(FATAL_ERROR "${listfile}: ${name}'s ${src} does not exist")
        endif()
        set(o "${outdir}/${name}")
        add_custom_command(OUTPUT "${o}.spv.h"
            COMMAND "${GTA2_GLSLANG}" --target-env vulkan1.3 -S ${stage} ${defines} -o "${o}.spv" "${src}"
            COMMAND "${GTA2_SPIRV_OPT}" -O "${o}.spv" -o "${o}.opt.spv"
            COMMAND "${GTA2_SPIRV_VAL}" --target-env vulkan1.3 "${o}.opt.spv"
            COMMAND "${GTA2_PYTHON3}" -I "${embed}" "${o}.opt.spv" ${name} "${o}.spv.h"
            DEPENDS "${src}" "${listfile}" "${embed}"
            COMMENT "SPIR-V ${name} (${file})"
            VERBATIM)
        list(APPEND headers "${o}.spv.h")
    endforeach()
    set(${outvar} ${headers} PARENT_SCOPE)
endfunction()
gta2_android_spirv("${CMAKE_SOURCE_DIR}/src/android/shaders/shaders.txt" "${GTA2_ANDROID_SPV_DIR}" GTA2_ANDROID_SPV)
gta2_android_spirv("${CMAKE_SOURCE_DIR}/tests/android/shaders/shaders.txt" "${GTA2_ANDROID_SPV_DIR}" GTA2_VKH_SELFTEST_SPV)

# The Vulkan helper, compiled with every warning (its sources only).
set(GTA2_ANDROID_VKH_SOURCES src/android/vk/vkh_loader.c src/android/vk/vkh.c)
set_source_files_properties(${GTA2_ANDROID_VKH_SOURCES} tests/android/vkh_selftest.c PROPERTIES
    COMPILE_OPTIONS "-Wall;-Wextra")
# Direct3D on Vulkan (win32hle's d3d_metal.m on the Mac), host wiring (gta2_present_hle.m's), and the Stage-3 3D view.
set(GTA2_ANDROID_VK_SOURCES
    src/android/d3d_vulkan.c
    src/android/gta2_present_vk.c
    src/android/gta2_vk_g3tex.c
    src/android/gta2_view3d_sky_vk.c
    src/android/gta2_view3d_world_vk.c
    src/android/gta2_view3d_models_vk.c
    src/android/gta2_view3d_vk.c)
set_source_files_properties(${GTA2_ANDROID_VK_SOURCES} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")

# --- the lift: the same folders, globs and filters as the Mac ---
file(GLOB DMAVIDEO_RECOMP_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/recomp/gen_dmavideo/*.c")
file(GLOB D3DDLL_RECOMP_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/recomp/gen_d3ddll/*.c")
list(FILTER GTA2_RECOMP_SOURCES EXCLUDE REGEX "recomp_part\\.c$|recomp_dispatch\\.c$|/[.]_[^/]*$")
list(FILTER DMAVIDEO_RECOMP_SOURCES EXCLUDE REGEX "recomp_part\\.c$|recomp_dispatch\\.c$|/[.]_[^/]*$")
list(FILTER D3DDLL_RECOMP_SOURCES EXCLUDE REGEX "recomp_part\\.c$|recomp_dispatch\\.c$|/[.]_[^/]*$")

# --- the host: every C file of the Mac gta2 target, in its order ---
set(GTA2_ANDROID_HOST_SOURCES
    src/macos/gta2_main.c
    src/macos/gta2_dispatch.c
    src/macos/gta2_diagnostics.c
    src/macos/gta2_gamma.c
    src/macos/gta2_gamma_hle.c
    src/macos/gta2_cube.c
    src/macos/gta2_smaa_tex.c
    src/macos/gta2_widescreen.c
    src/macos/gta2_replay.c
    src/macos/gta2_controls3d_host.c
    src/macos/gta2_controls3d.c
    src/macos/gta2_fps.c
    src/macos/gta2_view3d_map.c
    src/macos/gta2_view3d_cam.c
    src/macos/gta2_view3d_spr.c
    src/macos/gta2_view3d_live.c
    src/macos/gta2_view3d_arrow.c
    src/macos/gta2_view3d_marks.c
    src/macos/gta2_view3d_radar.c
    src/macos/gta2_view3d_tiles.c
    src/macos/gta2_view3d_water.c
    src/macos/gta2_view3d_carfit.c
    src/macos/gta2_view3d_shadow.c
    src/macos/gta2_view3d_corona.c
    src/macos/gta2_view3d_carlight.c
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
    src/macos/gta_pad.c)

add_library(gta2_android SHARED
    ${GTA2_ANDROID_HOST_SOURCES}
    src/android/gta2_android_nogpu.c
    src/android/android_vm_read.c
    src/android/android_sha256.c
    src/android/gta2_android_main.c
    src/android/gta2_android_log.c
    src/android/gta2_android_pad.c
    ${GTA2_ANDROID_VK_SOURCES}
    src/android/gta2_android_touch.c
    ${GTA2_ANDROID_VKH_SOURCES}
    ${GTA2_ANDROID_SPV}
    ${GTA2_ANDROID_HLE_SOURCES}
    ${GTA2_RECOMP_SOURCES}
    ${DMAVIDEO_RECOMP_SOURCES}
    ${D3DDLL_RECOMP_SOURCES})
set_target_properties(gta2_android PROPERTIES
    OUTPUT_NAME main
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
# libSDL2.so beside libmain.so, where tools/android/build.sh and the APK packer take both.
set_target_properties(SDL2 PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_include_directories(gta2_android PRIVATE src/android src/android/vk src/macos src/remaster ${HLE}
    "${_gta2_ttf_include}" "${GTA2_ANDROID_SPV_DIR}")
target_compile_definitions(gta2_android PRIVATE RECOMP_RETADDR=0u RECOMP_LOCAL_REGS RECOMP_TRACE)
if(GTA2_ANDROID_MEM_BASE)
    target_compile_definitions(gta2_android PRIVATE RECOMP_MEM_BASE=${GTA2_ANDROID_MEM_BASE})
endif()
# As the Mac target: every file with these two, the lift at -O2 and quiet (here all three folders, with no debug
# information), gamma and the 3D map at -O2.
target_compile_options(gta2_android PRIVATE -fno-strict-aliasing -fwrapv)
set_source_files_properties(${GTA2_RECOMP_SOURCES} ${DMAVIDEO_RECOMP_SOURCES} ${D3DDLL_RECOMP_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-O2;-w;-fno-strict-aliasing;-fwrapv;-g0")
set_source_files_properties(src/macos/gta2_gamma.c src/macos/gta2_view3d_map.c PROPERTIES COMPILE_OPTIONS "-O2")
# d3ddll's corner lighting, bit for bit the lifted code: no fused multiply-add (the pragma says so too).
set_source_files_properties(src/macos/gta2_light_native.c PROPERTIES COMPILE_OPTIONS "-O2;-ffp-contract=off")
# gta2_main.c unchanged: its main() is gta2_host_main, which the app's SDL entry calls (Task 2).
set_source_files_properties(src/macos/gta2_main.c PROPERTIES
    COMPILE_DEFINITIONS "main=gta2_host_main;SDL_MAIN_HANDLED")
target_link_libraries(gta2_android PRIVATE SDL2::SDL2 SDL2_ttf
    ffmpeg::avformat ffmpeg::avcodec ffmpeg::swresample ffmpeg::avutil log android m dl)
target_link_options(gta2_android PRIVATE "-Wl,--no-undefined" "-Wl,-z,max-page-size=16384")

# --- the Vulkan helper's self-test: a plain executable, run from /data/local/tmp by tools/android/vk_selftest.sh ---
add_executable(gta2_vkh_selftest ${GTA2_ANDROID_VKH_SOURCES} tests/android/vkh_selftest.c ${GTA2_VKH_SELFTEST_SPV})
set_target_properties(gta2_vkh_selftest PROPERTIES
    OUTPUT_NAME gta2-vkh-selftest
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_include_directories(gta2_vkh_selftest PRIVATE src/android/vk "${GTA2_ANDROID_SPV_DIR}")
target_link_libraries(gta2_vkh_selftest PRIVATE dl log m)
target_link_options(gta2_vkh_selftest PRIVATE "-Wl,-z,max-page-size=16384")
