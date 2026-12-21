cmake_minimum_required(VERSION 3.16)
project(Zool2Recomp C CXX RC)

# Zool 2 (Amiga, Gremlin 1993) - native port by static recompilation.
#
# The user's original media go in originals/ (never in the repository).  For each version found, the build makes
# its memory image (tools/z2_image.c, the same code the program uses: game/z2_media.c), recompiles it to C
# (amigarecomp/recompiler) and links every version into one executable, Zool2Recomp.exe, which recognises the version
# from the file it is given (IPF = AGA or ECS floppies, CUE = CD32).
#
#   cmake -S . -B build/cmake -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DZ2_SDL2_DIR=...
#   cmake --build build/cmake
#
# The generated C is never edited by hand.

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

set(Z2_SDL2_DIR "$ENV{SDL2_DIR}" CACHE PATH
    "SDL2 development package (include/ and lib/x64/): -DZ2_SDL2_DIR=... or the SDL2_DIR environment variable")
if(NOT Z2_SDL2_DIR)
    message(FATAL_ERROR "Set Z2_SDL2_DIR (or SDL2_DIR) to the SDL2 development package (SDL2-devel-2.x-mingw or -VC)")
endif()
option(Z2_LAUNCHER "recomp-ui launcher at start-up" ON)

# --- recompiler ----------------------------------------------------------------
add_subdirectory(amigarecomp/recompiler)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# Code the recompiler missed runs on the Musashi interpreter, which adds it to game/discovered_<version>.toml for the
# next build (game/z2_musashi.c).
set(MUSASHI_DIR "${CMAKE_SOURCE_DIR}/external/musashi")
add_executable(m68kmake "${MUSASHI_DIR}/m68kmake.c")
set(MUSASHI_GEN "${CMAKE_BINARY_DIR}/musashi")
add_custom_command(
    OUTPUT "${MUSASHI_GEN}/m68kops.c" "${MUSASHI_GEN}/m68kops.h"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${MUSASHI_GEN}"
    COMMAND m68kmake "${MUSASHI_GEN}" "${MUSASHI_DIR}/m68k_in.c"
    DEPENDS m68kmake "${MUSASHI_DIR}/m68k_in.c"
    COMMENT "Musashi: m68kops.c"
    VERBATIM)
set(INTERPRETER_SOURCES game/z2_musashi.c "${MUSASHI_DIR}/m68kcpu.c" "${MUSASHI_GEN}/m68kops.c"
                        "${MUSASHI_DIR}/softfloat/softfloat.c")

# Tools: the memory images, a disassembler
add_executable(z2_image tools/z2_image.c game/z2_media.c)
target_include_directories(z2_image PRIVATE amigarecomp/runner game)
add_executable(dis68k tools/dis68k.c "${MUSASHI_DIR}/m68kdasm.c")
target_include_directories(dis68k PRIVATE "${MUSASHI_DIR}")
target_compile_options(dis68k PRIVATE -w)

# --- the generated C, one library per game version ------------------------------
# Every version has its image, its game_<v>.toml and its self-modified immediates (game/immediates_<v>.txt).  The
# generated C goes in a library whose symbols are all renamed <v>_... (tools/rinomina_simboli.cmake): the versions
# live in the same executable and the runner picks the one of the media (amigarecomp/runner/amiga_codice.h).
find_program(Z2_NM llvm-nm REQUIRED)
find_program(Z2_OBJCOPY llvm-objcopy REQUIRED)
set(Z2_GAME_INCLUDES
    "${MUSASHI_DIR}" "${MUSASHI_GEN}"
    "${CMAKE_SOURCE_DIR}/amigarecomp/runner" "${CMAKE_SOURCE_DIR}/amigarecomp/runner/include"
    "${CMAKE_SOURCE_DIR}/game" "${CMAKE_SOURCE_DIR}/build")

function(z2_version V MEDIA)
    set(IMAGE "${CMAKE_SOURCE_DIR}/build/${V}_mem.bin")
    add_custom_command(
        OUTPUT "${IMAGE}"
        COMMAND z2_image "${MEDIA}" "${IMAGE}"
        DEPENDS z2_image "${MEDIA}"
        COMMENT "memory image of the ${V} version"
        VERBATIM)
    set(GEN_DIR "${CMAKE_BINARY_DIR}/generated_${V}")
    set(GEN_FILES "${GEN_DIR}/z2_decls.h" "${GEN_DIR}/z2_dispatch.c"
                  "${GEN_DIR}/z2_layout.c" "${GEN_DIR}/z2_cycles.c")
    # number of "part" files: keep in step with GENESIS_SPLIT_PART_COUNT of the recompiler
    foreach(i RANGE 0 31)
        if(i LESS 10)
            set(i "0${i}")
        endif()
        list(APPEND GEN_FILES "${GEN_DIR}/z2_part${i}.c")
    endforeach()
    if(NOT EXISTS "${CMAKE_SOURCE_DIR}/game/discovered_${V}.toml")
        file(WRITE "${CMAKE_SOURCE_DIR}/game/discovered_${V}.toml"
             "# Functions found at run time by the interpreter (game/z2_musashi.c), version ${V}\n[functions]\nextra = [\n]\n")
    endif()
    if(NOT EXISTS "${CMAKE_SOURCE_DIR}/game/immediates_${V}.txt")
        file(WRITE "${CMAKE_SOURCE_DIR}/game/immediates_${V}.txt"
             "# Instructions whose immediate operand the game rewrites (self-modifying code), version ${V}:\n# one address per line (hexadecimal), the generated C reads the operand from memory.\n")
    endif()
    # relative paths for the recompiler (C executables on Windows and non-ASCII characters)
    file(RELATIVE_PATH IMAGE_REL "${CMAKE_SOURCE_DIR}/game" "${IMAGE}")
    file(RELATIVE_PATH GEN_DIR_REL "${CMAKE_SOURCE_DIR}/game" "${GEN_DIR}")
    add_custom_command(
        OUTPUT ${GEN_FILES}
        COMMAND ${CMAKE_COMMAND} -E make_directory "${GEN_DIR}"
        COMMAND ${CMAKE_COMMAND} -E env "AMIGARECOMP_IMMEDIATI=${CMAKE_SOURCE_DIR}/game/immediates_${V}.txt"
                $<TARGET_FILE:AmigaRecomp> "${IMAGE_REL}" --game "game_${V}.toml" --output-dir "${GEN_DIR_REL}"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/game"
        DEPENDS AmigaRecomp "${IMAGE}" "${CMAKE_SOURCE_DIR}/game/game_${V}.toml"
                "${CMAKE_SOURCE_DIR}/game/immediates_${V}.txt" "${CMAKE_SOURCE_DIR}/game/discovered_${V}.toml"
        COMMENT "AmigaRecomp: 68000 -> C (${V})"
        VERBATIM)
    add_custom_command(
        OUTPUT "${GEN_DIR}/immagine_crc.h"
        COMMAND Python3::Interpreter "${CMAKE_SOURCE_DIR}/tools/crc_immagine.py" "${IMAGE}" "${GEN_DIR}/immagine_crc.h"
        DEPENDS "${IMAGE}" "${CMAKE_SOURCE_DIR}/tools/crc_immagine.py"
        COMMENT "image CRC (${V})"
        VERBATIM)

    add_library(code_${V} STATIC ${GEN_FILES} "${GEN_DIR}/immagine_crc.h" amigarecomp/runner/amiga_codice_versione.c)
    target_compile_definitions(code_${V} PRIVATE "AMIGA_CODICE_NOME=\"${V}\"")
    target_include_directories(code_${V} PRIVATE ${Z2_GAME_INCLUDES} "${GEN_DIR}")
    # the game must run in real time in development builds too
    set_source_files_properties(${GEN_FILES} PROPERTIES COMPILE_OPTIONS "-w;-O1")

    set(OUT "${CMAKE_BINARY_DIR}/libcode_${V}_renamed.a")
    add_custom_command(
        OUTPUT "${OUT}"
        COMMAND ${CMAKE_COMMAND} "-DNM=${Z2_NM}" "-DOBJCOPY=${Z2_OBJCOPY}"
                "-DENTRATA=$<TARGET_FILE:code_${V}>" "-DUSCITA=${OUT}" "-DPREFISSO=${V}_"
                -P "${CMAKE_SOURCE_DIR}/tools/rinomina_simboli.cmake"
        DEPENDS code_${V} "${CMAKE_SOURCE_DIR}/tools/rinomina_simboli.cmake"
        COMMENT "symbols of the ${V} version prefixed with ${V}_"
        VERBATIM)
    add_custom_target(code_${V}_renamed DEPENDS "${OUT}")
    set_property(GLOBAL APPEND PROPERTY Z2_VERSIONS ${V})
endfunction()

# The versions whose media are in originals/ (or given with -DZ2_MEDIA_<V>=...)
set(Z2_ORIG "${CMAKE_SOURCE_DIR}/originals")
set(Z2_MEDIA_AGA "${Z2_ORIG}/Zool 2 (1993)(Gremlin)(AGA)[0415]/Zool2AGA_Disk1.ipf" CACHE FILEPATH
    "Disk 1 of the AGA version (IPF)")
set(Z2_MEDIA_AGA_CC "${Z2_ORIG}/Zool 2 (1993)(Gremlin)(AGA)[compilation Commodore Combat][2427]/Zool2_Disk1.ipf"
    CACHE FILEPATH "Disk 1 of the AGA version, Commodore Combat release (IPF)")
set(Z2_MEDIA_ECS "${Z2_ORIG}/Zool 2 (1993)(Gremlin)[1111]/Zool2_Disk1.ipf" CACHE FILEPATH "Disk 1 of the ECS version (IPF)")
set(Z2_MEDIA_CD32 "${Z2_ORIG}/Zool 2 (Europe)/Zool 2 (Europe).cue" CACHE FILEPATH "The CD32 cue")
foreach(v AGA AGA_CC ECS CD32)
    string(TOLOWER ${v} vl)
    if(EXISTS "${Z2_MEDIA_${v}}")
        z2_version(${vl} "${Z2_MEDIA_${v}}")
    else()
        message(STATUS "Without ${Z2_MEDIA_${v}}: no ${vl} version")
    endif()
endforeach()

# the list of compiled versions, for the runner
get_property(Z2_VERSIONS GLOBAL PROPERTY Z2_VERSIONS)
set(CODES_C "/* generated by CMakeLists.txt: the game versions in this executable */\n#include \"amiga_codice.h\"\n")
set(CODES_LIST "")
foreach(v ${Z2_VERSIONS})
    string(APPEND CODES_C "extern const amiga_codice_t ${v}_amiga_codice;\n")
    string(APPEND CODES_LIST "&${v}_amiga_codice, ")
endforeach()
string(APPEND CODES_C "const amiga_codice_t *const g_amiga_codici[] = { ${CODES_LIST}0 };\n")
file(WRITE "${CMAKE_BINARY_DIR}/version_codes.c.new" "${CODES_C}")
configure_file("${CMAKE_BINARY_DIR}/version_codes.c.new" "${CMAKE_BINARY_DIR}/version_codes.c" COPYONLY)

add_executable(Zool2Recomp
    amigarecomp/runner/amiga_glue.c
    amigarecomp/runner/amiga_hw.c
    amigarecomp/runner/amiga_cia.c
    amigarecomp/runner/amiga_debug.c
    amigarecomp/runner/amiga_crash.c
    amigarecomp/runner/amiga_paula.c
    amigarecomp/runner/amiga_video_gl.c
    amigarecomp/runner/amiga_ingressi.c
    amigarecomp/runner/amiga_console.c
    amigarecomp/runner/amiga_menu.c
    amigarecomp/runner/amiga_stato.c
    amigarecomp/runner/amiga_codice.c
    amigarecomp/runner/amiga_files.c
    "${CMAKE_BINARY_DIR}/version_codes.c"
    game/z2.rc
    game/z2_spec.c
    game/z2_debug.c
    game/z2_kit.c
    game/z2_media.c
    game/z2_os.c
    game/z2_wide.c
    game/z2_vars.c
    game/z2_controls.c
    game/z2_options.c
    game/z2_hiscore.c
    game/z2_sky.c
    game/z2_cheats.c
    game/z2_sound.c
    game/z2_music.c
    ${INTERPRETER_SOURCES})
target_include_directories(Zool2Recomp PRIVATE ${Z2_GAME_INCLUDES} external/recomp-ui/src "${Z2_SDL2_DIR}/include")
target_link_directories(Zool2Recomp PRIVATE "${Z2_SDL2_DIR}/lib/x64")
foreach(v ${Z2_VERSIONS})
    add_dependencies(Zool2Recomp code_${v}_renamed)
    target_link_libraries(Zool2Recomp PRIVATE "${CMAKE_BINARY_DIR}/libcode_${v}_renamed.a")
endforeach()
target_link_libraries(Zool2Recomp PRIVATE SDL2 opengl32)
if(MINGW OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
    target_link_options(Zool2Recomp PRIVATE -static-libstdc++ -static-libgcc
                        "-Wl,-Bstatic" -lc++ -lunwind "-Wl,-Bdynamic"
                        $<$<CONFIG:Release>:-s>)
endif()
add_custom_command(TARGET Zool2Recomp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${Z2_SDL2_DIR}/lib/x64/SDL2.dll" "$<TARGET_FILE_DIR:Zool2Recomp>")

set_source_files_properties(amigarecomp/runner/amiga_hw.c amigarecomp/runner/amiga_glue.c
    PROPERTIES COMPILE_OPTIONS "-O2")

# The recomp-ui launcher (submodule external/recomp-ui, branch amiga): media, 4:3/16:9, controls, video and audio.
# game/z2_profile.h replaces consoles/amiga/amiga_profile.h of the submodule (Zool 2's actions and media).
if(Z2_LAUNCHER)
    set(RECOMP_UI_SDL3 OFF CACHE BOOL "" FORCE)
    if(NOT DEFINED RECOMP_UI_ENABLE_MODS)
        set(RECOMP_UI_ENABLE_MODS ON CACHE BOOL "" FORCE)
    endif()
    include("${CMAKE_SOURCE_DIR}/external/recomp-ui/recomp_ui.cmake")
    recomp_target_launcher_ui(Zool2Recomp CONSOLE amiga)
    target_include_directories(Zool2Recomp PRIVATE "${CMAKE_SOURCE_DIR}/external/recomp-ui/src")
    get_target_property(Z2_SOURCES Zool2Recomp SOURCES)
    foreach(f ${Z2_SOURCES})
        if(f MATCHES "(launcher_model\.c|launcher_binds\.c|launcher_imgui\.cpp|amiga_glue\.c)$")
            set_property(SOURCE "${f}" APPEND PROPERTY COMPILE_OPTIONS -include "${CMAKE_SOURCE_DIR}/game/z2_profile.h")
        endif()
    endforeach()
endif()
