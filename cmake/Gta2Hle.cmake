# Keep the upstream checkout untouched. GTA2 compiles build-local copies of
# three win32hle files with its presentation extensions (src/macos/hle-patches);
# GTA1 takes the screen.c copy alone, whose hooks stay unset unless its picture
# effects are on (gta1_present.m). Context-only patching is deliberately
# restricted to the audited sources: an unknown runtime must be reviewed
# instead of accepting a fuzzy patch.
find_program(GTA2_PATCH_EXECUTABLE patch REQUIRED)
set(_gta2_stage "${CMAKE_BINARY_DIR}/gta2-hle")
file(MAKE_DIRECTORY "${_gta2_stage}")

function(gta2_stage_hle name sha patch out)
    set(src "${HLE}/${name}")
    set(diff "${CMAKE_SOURCE_DIR}/src/macos/hle-patches/${patch}")
    file(SHA256 "${src}" found)
    if(NOT found STREQUAL "${sha}")
        message(FATAL_ERROR
            "GTA2's presentation extension needs the audited pcrecomp ${name} "
            "(commit 1f2ec771184a0efee103cdc60a69d6eed1f970c1). "
            "Found SHA256 ${found}. Review the runtime before updating ${patch}.")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${src}" "${diff}")
    configure_file("${src}" "${_gta2_stage}/${name}" COPYONLY)
    execute_process(COMMAND "${GTA2_PATCH_EXECUTABLE}" -s -F 0 -p1 -i "${diff}"
        WORKING_DIRECTORY "${_gta2_stage}" RESULT_VARIABLE result
        OUTPUT_VARIABLE out_text ERROR_VARIABLE err_text)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "GTA2 ${name} extension failed: ${out_text}${err_text}")
    endif()
    set(${out} "${_gta2_stage}/${name}" PARENT_SCOPE)
endfunction()

gta2_stage_hle(screen.c 2c643095507a3deacb5ea8950d0601487e98f5e3a03b51f7f9d97b0b3301666e
    screen-present.patch GTA2_HLE_SCREEN)
gta2_stage_hle(d3d_metal.m d321df3b3bb4d2d52f1d41c4533ef823aadc2e8d17a4c7005d674714e26d3631
    d3d_metal-present.patch GTA2_HLE_METAL)
gta2_stage_hle(ddraw.c 26176fd51fb0a84471f30634ce7e566ff3f270e63acd6e0f55fe7335cf05107a
    ddraw-gta2.patch GTA2_HLE_DDRAW)
set(GTA2_HLE_SOURCES ${HLE_SOURCES})
list(REMOVE_ITEM GTA2_HLE_SOURCES "${HLE}/screen.c" "${HLE}/ddraw.c")
list(APPEND GTA2_HLE_SOURCES "${GTA2_HLE_SCREEN}" "${GTA2_HLE_DDRAW}")
