#!/bin/sh
# ---------------------------------------------------------------------------
# zg-boot.sh -- runs ON the QNX target at the end of system start-up.
#
# Starts zg-agent, runs the zg-selftest acceptance + latency suite over real
# native IPC, verifies the tamper-evident evidence chain the agent wrote, runs
# the host-parity scenarios natively, then leaves the agent running so you can
# `cat /dev/zg/status` from the console.
#
# SIMULATION ONLY.
# ---------------------------------------------------------------------------
export PATH=/proc/boot:/system/bin:$PATH
export LD_LIBRARY_PATH=/proc/boot:/system/lib:/system/lib/dll

echo "ZG-BOOT begin"
uname -a
echo "ZG-BOOT cpus: `pidin info 2>&1 | head -2 | tr '\n' ' '`"

mkdir -p /data/zg
cd /data/zg

# ── Codelab 01: native message passing ────────────────────────────────────
echo "ZG-BOOT codelab 01 (native IPC)"
lab01_server &
LAB01_SERVER=$!
waitfor /dev/name/local/zg-lab01 10
lab01_client
LAB01=$?
wait $LAB01_SERVER 2>/dev/null

# ── Codelab 02: read-only resource manager ───────────────────────────────
echo "ZG-BOOT codelab 02 (resource manager)"
lab02_status_resmgr &
LAB02_SERVER=$!
waitfor /dev/zglab/status 10
echo "ZG-BOOT cat /dev/zglab/status:"
cat /dev/zglab/status
lab02_check
LAB02=$?
kill -TERM $LAB02_SERVER
echo "ZG-BOOT codelabs exit lab01=$LAB01 lab02=$LAB02"

echo "ZG-BOOT starting zg-agent"
# Operators = members of group 3000.  Without --operator-gid
# the agent refuses every RESET and every clear of the site-wide STOP.
OPERATOR_GID=3000
zg-agent --evidence-dir /data/zg --operator-gid $OPERATOR_GID --forget-after-ms 3000 > /data/zg/agent.log 2>&1 &
AGENT=$!
waitfor /dev/name/local/zg-agent 20
waitfor /dev/zg/status 20
ls -l /dev/name/local/ /dev/zg/

echo "ZG-BOOT running zg-selftest"
zg-selftest --bench 2000 --operator-gid $OPERATOR_GID --forget-after-ms 3000
RC=$?
echo "ZG-BOOT selftest exit=$RC"
# ── zg-drive: several robots through the running agent, expected verdicts ──
# Every run starts with an operator clear of the site-wide STOP (key z) and an
# operator reset of each robot (key c) at step 0: an earlier scenario may have
# left the site stopped or a robot latched, and a reset also forgets its permit
# sequence.  z never clears a latch and c never lifts the site-wide STOP, so
# both are needed.
echo "ZG-BOOT zg-drive multi-robot scenarios"
DRC=0
KEYS=0:z,0:c@robot-01,0:c@robot-02
drive_check() {
    SCEN=$1; shift
    zg-drive --scenario $SCEN --plain --fast --steps 80 --operator-gid $OPERATOR_GID --keys $KEYS > /data/zg/drive-$SCEN.log 2>&1
    echo "ZG-BOOT drive $SCEN: `grep 'ZG-DRIVE RESULT' /data/zg/drive-$SCEN.log`"
    for PAT in "$@"; do
        grep -q -- "$PAT" /data/zg/drive-$SCEN.log || { echo "ZG-BOOT drive $SCEN: expected '$PAT' not found"; DRC=1; }
    done
}
drive_check two-robots-clear "ZG-DRIVE RESULT: COMPLETED" "robots=2 arrived=2"
drive_check two-robots-person "ZG-DRIVE ROBOT robot-01 arrived=1" "ZG-DRIVE ROBOT robot-02 arrived=0" "reasons=PERSON_IN_PROTECTIVE_ENVELOPE"
drive_check robot-estop "ZG-DRIVE ROBOT robot-01 arrived=1" "ZG-DRIVE ROBOT robot-02 arrived=0 .* reason=EMERGENCY_LATCHED"
# Site-wide STOP: every robot stopped with SITE_STOP_ACTIVE, and it stays set.
drive_check site-stop "ZG-DRIVE ROBOT robot-01 arrived=0 .* reason=SITE_STOP_ACTIVE" "ZG-DRIVE ROBOT robot-02 arrived=0 .* reason=SITE_STOP_ACTIVE" "site_stop=1"
# e-stop robot-02, site-wide STOP, site clear: robot-02 still latched, robot-01 resumes and arrives.
drive_check estop-and-site-stop "ZG-DRIVE ROBOT robot-01 arrived=1" "ZG-DRIVE ROBOT robot-02 arrived=0 .* reason=EMERGENCY_LATCHED" "robot=robot-02 .*reasons=EMERGENCY_LATCHED,SITE_STOP_ACTIVE" "site_stop=0"
KEYS=0:z,0:c@robot-01,0:c@robot-02,0:c@robot-03,0:c@robot-04,0:c@robot-05
# Five robots: three obstructed and stopped, two clear and arriving (no site-wide STOP).
drive_check five-robots-three-stopped "robots=5 arrived=2" "ZG-DRIVE ROBOT robot-01 arrived=1" "ZG-DRIVE ROBOT robot-03 arrived=1" "ZG-DRIVE ROBOT robot-02 arrived=0 .* reason=PERSON_IN_PROTECTIVE_ENVELOPE" "ZG-DRIVE ROBOT robot-04 arrived=0 .* reason=PERSON_IN_PROTECTIVE_ENVELOPE" "ZG-DRIVE ROBOT robot-05 arrived=0 .* reason=OBSTACLE_IN_PROTECTIVE_ENVELOPE"
KEYS=0:z,0:c@robot-01,0:c@robot-02

drive_check head-on "ZG-DRIVE ROBOT robot-01 arrived=0" "ZG-DRIVE ROBOT robot-02 arrived=0" "reasons=OBSTACLE_IN_PROTECTIVE_ENVELOPE"
echo "ZG-BOOT drive exit=$DRC"

EV=`grep -o 'evidence_path=[^ ]*' /dev/zg/status | head -1 | sed 's/evidence_path=//'`
sleep 1

echo "ZG-BOOT stopping agent (SIGTERM) to flush evidence"
kill -TERM $AGENT
sleep 1
echo "ZG-BOOT agent log:"
cat /data/zg/agent.log

echo "ZG-BOOT slog2 (zg-agent):"
slog2info 2>&1 | grep -i 'zg-agent' | head -20

echo "ZG-BOOT evidence file: $EV"
ls -l "$EV"
echo "ZG-BOOT last evidence lines:"
tail -n 3 "$EV" | cut -c1-200
echo "ZG-BOOT verifying evidence hash chain with zg-cli"
zg-cli verify "$EV"
VRC=$?
echo "ZG-BOOT verify exit=$VRC"

echo "ZG-BOOT native scenario runs (zg-cli built for QNX)"
SRC=0
for S in normal-delivery person-in-path restricted-zone emergency-latched stale-perception; do
    zg-cli run-scenario $S --ticks 5 --out /data/zg/$S.jsonl | head -3
    zg-cli verify /data/zg/$S.jsonl || SRC=1
done
for S in two-robots-clear two-robots-person robot-estop head-on site-stop estop-and-site-stop five-robots-three-stopped; do
    zg-cli run-multi $S | grep 'MULTI RESULT'
    zg-cli run-multi $S > /dev/null || SRC=1
done
echo "ZG-BOOT scenarios exit=$SRC"

echo "ZG-BOOT restarting agent for interactive use"
zg-agent --evidence-dir /data/zg --operator-gid $OPERATOR_GID --forget-after-ms 3000 > /data/zg/agent2.log 2>&1 &

TOTAL=0
[ "$RC" = "0" ] || TOTAL=1
[ "$VRC" = "0" ] || TOTAL=1
[ "$SRC" = "0" ] || TOTAL=1
[ "$DRC" = "0" ] || TOTAL=1
[ "$LAB01" = "0" ] || TOTAL=1
[ "$LAB02" = "0" ] || TOTAL=1
if [ "$TOTAL" = "0" ]; then
    echo "ZG-BOOT RESULT: PASS"
else
    echo "ZG-BOOT RESULT: FAIL selftest=$RC verify=$VRC scenarios=$SRC drive=$DRC lab01=$LAB01 lab02=$LAB02"
fi
echo "ZG-BOOT DONE"
