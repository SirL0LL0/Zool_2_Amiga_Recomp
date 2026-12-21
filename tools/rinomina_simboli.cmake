# rinomina_simboli.cmake — puts a prefix on all the symbols defined in a static library
# (the generated C of one version, see amigarecomp/runner/amiga_codice.h).
#
# cmake -DNM=llvm-nm -DOBJCOPY=llvm-objcopy -DENTRATA=lib.a -DUSCITA=lib_rinominata.a
#       -DPREFISSO=aga_ -P rinomina_simboli.cmake
#
# The symbols used but not defined (the runner: g_cpu, m68k_read16, g_game_spec...) stay as they were.

execute_process(
    COMMAND "${NM}" --defined-only --extern-only --format=just-symbols "${ENTRATA}"
    OUTPUT_VARIABLE simboli
    RESULT_VARIABLE esito)
if(NOT esito EQUAL 0)
    message(FATAL_ERROR "llvm-nm on ${ENTRATA}: ${esito}")
endif()
string(REPLACE "\n" ";" simboli "${simboli}")
list(REMOVE_DUPLICATES simboli)
set(mappa "")
set(n 0)
foreach(s IN LISTS simboli)
    string(STRIP "${s}" s)
    # the empty lines and the names of the archive's members ("file.obj:")
    if(s STREQUAL "" OR s MATCHES ":$")
        continue()
    endif()
    string(APPEND mappa "${s} ${PREFISSO}${s}\n")
    math(EXPR n "${n} + 1")
endforeach()
get_filename_component(cartella "${USCITA}" DIRECTORY)
file(WRITE "${cartella}/${PREFISSO}simboli.txt" "${mappa}")
execute_process(
    COMMAND "${OBJCOPY}" "--redefine-syms=${cartella}/${PREFISSO}simboli.txt" "${ENTRATA}" "${USCITA}"
    RESULT_VARIABLE esito)
if(NOT esito EQUAL 0)
    message(FATAL_ERROR "llvm-objcopy on ${ENTRATA}: ${esito}")
endif()
message(STATUS "${PREFISSO}: ${n} symbols renamed")
