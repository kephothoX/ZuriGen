# ---------------------------------------------------------------------------
# replay_roundtrip.cmake -- record each CLI scenario, then verify and replay it.
#   cmake -DCLI=<zg-cli> -DWORK=<dir> -P replay_roundtrip.cmake
# Regression test: replay used to re-run the wrong scenario (FR-014).
# ---------------------------------------------------------------------------
file(MAKE_DIRECTORY "${WORK}")
foreach(scenario normal-delivery person-in-path restricted-zone emergency-latched stale-perception)
    set(evidence "${WORK}/${scenario}.jsonl")
    file(REMOVE "${evidence}")
    foreach(step "run-scenario;${scenario};--ticks;5;--out;${evidence}" "verify;${evidence}" "replay;${evidence}")
        execute_process(COMMAND "${CLI}" ${step} RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
        if(NOT rc EQUAL 0)
            message(FATAL_ERROR "zg-cli ${step} failed (${rc}):\n${out}\n${err}")
        endif()
    endforeach()
    message(STATUS "${scenario}: recorded, verified and replayed")
endforeach()
