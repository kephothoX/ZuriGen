# ---------------------------------------------------------------------------
# Codelab programs.  Each one prints [PASS]/[FAIL] per step and a final
# "ZG-LABnn PASS|FAIL" line; codelabs/assess.ps1 grades on those.
#
#   host labs 03-06, 12  -> ctest -L codelab (solutions)
#   QNX labs 01-02, 07-11, 13 -> built for the target; solutions run by the QEMU boot script,
#                       any variant by codelabs/run-qnx-lab.ps1
# ---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.25)
# Every hands-on lab has a starter (the learner edits it; its checks fail until the TODOs are done)
# and a solution (complete).  zg_host_lab(<name> <lab dir> <file> <libs...>) builds both:
#   <name>             from <lab dir>/starter/<file>
#   <name>_solution    from <lab dir>/solution/<file>
# ctest -L codelab runs the solutions.  The starters are tests only with
# -DZG_CODELAB_LEARNER_TESTS=ON (label codelab-learner), which is meant to fail until you finish.
option(ZG_CODELAB_LEARNER_TESTS "Register the starter programs as tests (they fail until completed)" OFF)
function(zg_host_lab name dir file)
    foreach(_variant starter solution)
        if(_variant STREQUAL "solution")
            set(_target ${name}_solution)
        else()
            set(_target ${name})
        endif()
        add_executable(${_target} ${dir}/${_variant}/${file})
        target_link_libraries(${_target} PRIVATE ${ARGN})
        target_compile_definitions(${_target} PRIVATE ZG_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    endforeach()
    if(ZURIGENMEDASSIST_BUILD_TESTS)
        add_test(NAME codelab.${name} COMMAND ${name}_solution)
        set_tests_properties(codelab.${name} PROPERTIES LABELS codelab PASS_REGULAR_EXPRESSION "ZG-LAB[0-9]+ PASS")
        if(ZG_CODELAB_LEARNER_TESTS)
            add_test(NAME codelab-learner.${name} COMMAND ${name})
            set_tests_properties(codelab-learner.${name} PROPERTIES LABELS codelab-learner PASS_REGULAR_EXPRESSION "ZG-LAB[0-9]+ PASS")
        endif()
    endif()
endfunction()
zg_host_lab(lab03_policy      03-policy-supervisor  lab03_policy.cpp      zg-policy)
zg_host_lab(lab04_perception  04-perception-adapter lab04_perception.cpp  zg-vision zg-simulator)
zg_host_lab(lab05_faults      05-fault-injection    lab05_faults.cpp      zg-simulator)
zg_host_lab(lab06_evidence    06-evidence-replay    lab06_evidence.cpp    zg-evidence)
zg_host_lab(lab12_capstone   12-capstone           lab12_capstone.cpp    zg-policy)
# Lab 04's portable sources (zg-vision, zg-simulator) also cross-compile for QNX: the labs above are
# built by the QNX configure too, so no extra block is needed.
if(ZURIGENMEDASSIST_QNX_TARGET)
    # Labs 01 and 02 run on the QNX target.  The starter targets build the learner's code (the client and
    # check programs are complete in starter/ and grade whichever server is running); the *_solution
    # server targets build the finished servers.  The boot image contains the solution variants only.
    add_executable(lab01_server            01-native-ipc/starter/lab01_server.cpp)
    add_executable(lab01_client            01-native-ipc/starter/lab01_client.cpp)
    add_executable(lab01_server_solution   01-native-ipc/solution/lab01_server.cpp)
    add_executable(lab01_client_solution   01-native-ipc/starter/lab01_client.cpp)
    add_executable(lab02_status_resmgr          02-resource-manager/starter/lab02_status_resmgr.cpp)
    add_executable(lab02_check                  02-resource-manager/starter/lab02_check.cpp)
    add_executable(lab02_status_resmgr_solution 02-resource-manager/solution/lab02_status_resmgr.cpp)
    add_executable(lab02_check_solution         02-resource-manager/starter/lab02_check.cpp)
    foreach(_lab lab01_server lab01_client lab01_server_solution lab01_client_solution
                 lab02_status_resmgr lab02_check lab02_status_resmgr_solution lab02_check_solution)
        target_compile_features(${_lab} PRIVATE cxx_std_20)
        target_compile_definitions(${_lab} PRIVATE _QNX_SOURCE=1)
        target_compile_options(${_lab} PRIVATE -Wall -Wextra)
    endforeach()
    # Labs 07-11 are single programs: the program starts its own server and client threads (or
    # processes) and prints the ZG-LABnn line itself.  They are script-run (run-qnx-lab.ps1) or run
    # from Momentics; they are not in the boot image.
    set(_single_labs
        lab07_fixed_priority:07-fixed-priority
        lab08_watchdog:08-timers-pulses
        lab09_identity:09-client-identity
        lab10_slog2:10-slog2-tracing
        lab11_latency:11-latency-under-load)
    foreach(_entry ${_single_labs})
        string(REPLACE ":" ";" _parts ${_entry})
        list(GET _parts 0 _name)
        list(GET _parts 1 _dir)
        add_executable(${_name}          ${_dir}/starter/${_name}.cpp)
        add_executable(${_name}_solution ${_dir}/solution/${_name}.cpp)
        foreach(_t ${_name} ${_name}_solution)
            target_compile_features(${_t} PRIVATE cxx_std_20)
            target_compile_definitions(${_t} PRIVATE _QNX_SOURCE=1)
            target_compile_options(${_t} PRIVATE -Wall -Wextra)
        endforeach()
    endforeach()
    target_link_libraries(lab10_slog2          PRIVATE slog2)
    target_link_libraries(lab10_slog2_solution PRIVATE slog2)
    # Lab 13 is one program too, but it is built from three files: the shared check program
    # (starter/lab13_drive.cpp) plus the learner's two functions (agent_exchange.cpp and
    # permit_gate.cpp).  The solution target swaps in solution/ versions of those two files, which are
    # the same files zg-drive is built from.  The lab brings its own permit gate, so it links
    # zg-drive-core but not zg-drive-gate.
    foreach(_variant starter solution)
        set(_t lab13_drive)
        if(_variant STREQUAL "solution")
            set(_t lab13_drive_solution)
        endif()
        add_executable(${_t}
            13-run-and-drive/starter/lab13_drive.cpp
            13-run-and-drive/${_variant}/agent_exchange.cpp
            13-run-and-drive/${_variant}/permit_gate.cpp)
        target_compile_features(${_t} PRIVATE cxx_std_20)
        target_compile_definitions(${_t} PRIVATE _QNX_SOURCE=1)
        target_compile_options(${_t} PRIVATE -Wall -Wextra)
        target_link_libraries(${_t} PRIVATE zg-drive-core zg-transport zg-policy zg-simulator)
    endforeach()
endif()

