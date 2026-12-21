cmake_minimum_required(VERSION 3.16)
project(AmigaRecomp C)

# Static 68000 -> C recompiler for Amiga games (OCS/ECS/AGA).
# Frontend: m68k-recomp-core, "genesis" profile (plain 68000, without the
# SCC68070 extensions). Only the profile's name comes from the Genesis: decoder,
# validator and generator are the 68000's and know nothing of the hardware.
# The image is a snapshot of chip RAM (src/rom_parser.c).

set(CMAKE_C_STANDARD 11)

if(NOT M68K_RECOMP_CORE_DIR)
    set(M68K_RECOMP_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../external/m68k-recomp-core")
endif()
include("${M68K_RECOMP_CORE_DIR}/cmake/M68kRecompCore.cmake")
m68k_recomp_core_sources(M68K_RECOMP_CORE_SOURCES genesis)
m68k_recomp_core_include_dirs(M68K_RECOMP_CORE_INCLUDE_DIRS genesis)

# Computed jumps (src/salti_calcolati.h): the generator lives in
# a shared submodule, so a copy of it is compiled with the two additions.
set(CG_ORIGINALE "${M68K_RECOMP_CORE_DIR}/profiles/genesis/code_generator.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CG_ORIGINALE}")
file(READ "${CG_ORIGINALE}" CG_TESTO)
set(CG_ANCORA_SEME "/* Duff's-device probe runs FIRST without function-range bounds.")
set(CG_ANCORA_PROBE "/* Anchor: the instruction at `base` defines the uniform-sequence")
string(FIND "${CG_TESTO}" "${CG_ANCORA_SEME}" CG_POS_SEME)
string(FIND "${CG_TESTO}" "${CG_ANCORA_PROBE}" CG_POS_PROBE)
if(CG_POS_SEME EQUAL -1 OR CG_POS_PROBE EQUAL -1)
    message(FATAL_ERROR "code_generator.c has changed: review the additions for computed jumps")
endif()
string(REPLACE "${CG_ANCORA_SEME}"
    "if (salto_calcolato_passo(base)) {
        for (int i = 0; i < SALTI_CALCOLATI_DESTINAZIONI; i++)
            addrset_insert(worklist, base + (uint32_t)i * salto_calcolato_passo(base));
        return;
    }
    ${CG_ANCORA_SEME}" CG_TESTO "${CG_TESTO}")
string(REPLACE "${CG_ANCORA_PROBE}"
    "if (salto_calcolato_passo(base)) {
        int trovati = 0;
        for (int i = 0; i < SALTI_CALCOLATI_DESTINAZIONI && i < max_targets; i++) {
            uint32_t t = base + (uint32_t)i * salto_calcolato_passo(base);
            if (addrset_contains(instrs, t)) out_targets[trovati++] = t;
        }
        return trovati;
    }
    ${CG_ANCORA_PROBE}" CG_TESTO "${CG_TESTO}")
# Variable immediates (src/salti_calcolati.h, immediato_variabile): the #imm operand is
# read from memory at the address of the extension word
set(CG_ANCORA_IMM "        case 4: { /* #imm */")
string(FIND "${CG_TESTO}" "${CG_ANCORA_IMM}" CG_POS_IMM)
if(CG_POS_IMM EQUAL -1)
    message(FATAL_ERROR "code_generator.c has changed: review the variable immediates addition")
endif()
string(REPLACE "${CG_ANCORA_IMM}"
    "${CG_ANCORA_IMM}
            if (immediato_variabile(instr->addr)) {
                uint32_t ext_addr = instr->addr + er->bp;
                if (sz == M68K_SIZE_L) { er_next(er); er_next(er);
                    snprintf(out_expr, 256, \"m68k_read32(0x%08Xu)\", ext_addr); }
                else { er_next(er);
                    snprintf(out_expr, 256, sz == M68K_SIZE_B ? \"(uint8_t)m68k_read16(0x%08Xu)\"
                             : \"m68k_read16(0x%08Xu)\", ext_addr); }
                break;
            }" CG_TESTO "${CG_TESTO}")
# ...and the one of addi/subi/cmpi (emit_alui_arith and MN_CMPI), for the same sites: the lines
# that print the constant with 0x%Xu (checked: if the generator changes, an error)
function(cg_sostituisci CG_V CG_N)
    string(FIND "${CG_TESTO}" "${CG_V}" CG_POS_V)
    if(CG_POS_V EQUAL -1)
        message(FATAL_ERROR "code_generator.c has changed: review the variable immediates of addi/subi/cmpi")
    endif()
    string(REPLACE "${CG_V}" "${CG_N}" CG_TESTO "${CG_TESTO}")
    set(CG_TESTO "${CG_TESTO}" PARENT_SCOPE)
endfunction()
cg_sostituisci([=[%s (%s)0x%Xu);\n",]=] [=[%s (%s)%s);\n",]=])
cg_sostituisci([=[ct, ct, src_expr, op, ct, imm);]=] [=[ct, ct, src_expr, op, ct, immediato_c(addr, sz, imm));]=])
cg_sostituisci([=[- (%s)0x%Xu);\n",]=] [=[- (%s)%s);\n",]=])
cg_sostituisci("\n                ct, res, ct, ct, src_expr, ct, imm);"
               "\n                ct, res, ct, ct, src_expr, ct, immediato_c(addr, sz, imm));")
cg_sostituisci([=[snprintf(db, sizeof(db), "(%s)0x%Xu", ct, imm);]=]
               [=[snprintf(db, sizeof(db), "(%s)%s", ct, immediato_c(addr, sz, imm));]=])
set(CG_COPIA "${CMAKE_CURRENT_BINARY_DIR}/code_generator_f1gp.c")
file(WRITE "${CG_COPIA}.nuovo" "#include \"salti_calcolati.h\"\n${CG_TESTO}")
configure_file("${CG_COPIA}.nuovo" "${CG_COPIA}" COPYONLY)
list(FILTER M68K_RECOMP_CORE_SOURCES EXCLUDE REGEX "profiles/genesis/code_generator\\.c$")
list(APPEND M68K_RECOMP_CORE_SOURCES "${CG_COPIA}")

add_executable(AmigaRecomp
    src/main_amiga.c
    src/rom_parser.c
    ${M68K_RECOMP_CORE_SOURCES}
    src/game_config.c
    src/toml.c
)

target_include_directories(AmigaRecomp PRIVATE
    src
    ${M68K_RECOMP_CORE_INCLUDE_DIRS}
    "${M68K_RECOMP_CORE_DIR}/profiles/genesis"
)

# also in development builds: without it, large games take more than ten minutes
target_compile_options(AmigaRecomp PRIVATE -O2)

set_target_properties(AmigaRecomp PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
