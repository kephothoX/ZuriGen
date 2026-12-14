# ZuriGen demo video — shot list (3 minutes)

The video shows **the problem** (deciding, many times a second, whether hospital robots may move)
and **how ZuriGen solves it**: a supervisor that permits, stops or refuses every move of every robot.
It stops only the robots that need stopping, it can also stop the whole site at once, it explains
each decision, treats the unknown as unsafe, keeps tamper-evident records, and runs natively on QNX.

| File                        | Use                                                                                                                                                     |
| --------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `demo/narration.txt`        | Paste into your text-to-speech app. One paragraph per scene, 407 words, plain text.                                                                     |
| `demo/prepare-demo.ps1`     | Run before recording: builds, checks the QNX results, starts the dashboard on the five-robot session. `-Check` only checks that everything is in place. |
| `demo/show-qnx-results.ps1` | The QNX scene: presents the last on-target run, paced for the camera.                                                                                   |

---

## 1. Before you record

1. **Refresh everything** (about 5 minutes):

   ```powershell
   pwsh demo/prepare-demo.ps1 -RunTarget
   ```

   This builds, boots QNX in the virtual machine, runs the on-target checks, starts the dashboard
   and opens it in your browser. It should report `ON-TARGET RESULT: PASS`. The dashboard opens on
   **Five robots, three obstructed**. To check the material without building or starting anything,
   run `pwsh demo/prepare-demo.ps1 -Check`; it ends with `DEMO CHECK OK`.

   The script stops any running `zg-dashboard` before it starts its own. If you have one running
   that you want to keep, close this step and start the dashboard yourself with
   `zg-dashboard --port 8766`.

2. **Make the narration audio.**
   - **Settings:** paste `demo/narration.txt` into your text-to-speech app. Pick a calm voice at
     normal speed (about 150 words per minute).
   - **Splitting:** if the app can export paragraph by paragraph, do that. You get 8 clips, one per
     scene, which makes lining them up easy.
   - **Pronunciation:** if the voice says "ZuriGen" oddly, try "Zuri Gen". For "QNX", decide whether you
     want "Q N X" or "cue-nix", and write it that way in the text before generating.
   - **Length:** at 150 words per minute the speech runs about 2 minutes 40 seconds. At 165 it's about
     2 minutes 25. The timings below assume 150; scale them if your voice is faster.

3. **Set up the screen.**
   - **Browser:** the dashboard on the left two-thirds, zoom 90–100 %, bookmarks bar hidden.
   - **Terminal:** PowerShell in the ZuriGen folder, font 16 pt or more, cleared with `cls`.
   - **Recorder:** OBS Studio, or Clipchamp / Xbox Game Bar on Windows 11, at 1920 × 1080 and 30 fps.

4. **Optional, for scene 7:** boot a live QNX console beforehand, so you can type a command on camera.
   In a WSL window, about 3 minutes before recording:

   ```bash
   cp /mnt/c/Users/<you>/zg-qnx-image/output/disk-qemu /tmp/zg.img
   sudo qemu-system-x86_64 -enable-kvm -cpu host -smp 2 -m 1G \
        -drive file=/tmp/zg.img,format=raw,if=ide -nic user,model=virtio-net-pci \
        -display none -monitor none -serial stdio
   ```

   Wait for the `#` prompt (after its self-test), then type `clear`.

**Recording tip:** record each scene as its own silent clip, a few seconds longer than its narration.
Lay the audio down first in the editor, then fit the clips to it.

---

## 2. Scene by scene

Times assume narration at about 150 words per minute, with a one-second pause between paragraphs.
"Says" quotes the start of each paragraph in `narration.txt`.

The two kinds of stop are the point of scenes 3 to 5:

|                            | Per-robot stop                                                                          | Site-wide STOP                                  |
| -------------------------- | --------------------------------------------------------------------------------------- | ----------------------------------------------- |
| Who it affects             | Only the robots it names, or that have something in their path                          | Every robot, including one that registers later |
| Reason code                | `PERSON_IN_PROTECTIVE_ENVELOPE`, `OBSTACLE_IN_PROTECTIVE_ENVELOPE`, `EMERGENCY_LATCHED` | `SITE_STOP_ACTIVE`                              |
| Who may start it           | Anyone                                                                                  | Anyone                                          |
| Who may clear it           | An operator, one robot at a time                                                        | An operator, for the whole site                 |
| Does it release the other? | No                                                                                      | No                                              |

### Scene 0 — Title (0:00–0:03, no narration)

Title card: **ZuriGen: a safety supervisor for hospital robots, on QNX**. Under it, in small text:
_Simulation only_.

### Scene 1 — The problem (0:03–0:25)

**Says:** "Hospitals are starting to use small robots…"

**Shows:** the dashboard with **Five robots, three obstructed** loaded and nothing running yet: five
robots in five lanes, the roster on the right.

- On "A nurse steps out of a room", hover over one of the lanes.
- Optional captions: _Several robots at once_ · _A nurse steps out_ · _A person or a cart in the way_.

### Scene 2 — Meet ZuriGen (0:26–0:42)

**Says:** "This is ZuriGen, a safety supervisor…"

**Shows:**

1. Slowly pan or point across the dashboard: the red **SIMULATION** banner, the map, the
   **Decision inspector** and roster on the right, and the timeline below.
2. On "permit, reject, stop, or I can't tell", point at a robot's verdict in the roster.

### Scene 3 — Five robots, three stopped (0:43–1:12)

**Says:** "Here are five robots, each in its own lane…"

**Shows:**

1. Click **Load / Reset** (the preset is already **Five robots, three obstructed**), then **Run**.
2. At step 4 a person appears in one lane and an obstacle in two more. About a second later three
   robots turn red and hold, and the roster header reads **3 stopped, 2 moving**.
3. On "The other two have a clear path", point at the two robots still moving, then at their arrival.
4. Click **Pause**. On "a stop reaches only the robots that need it", point at the roster rows. The
   three obstructed robots read **stopped (obstructed)**, the other two **moving** or **arrived**.
5. Click one stopped robot in the roster. In the inspector point at `PERSON_IN_PROTECTIVE_ENVELOPE`
   (or `OBSTACLE_IN_PROTECTIVE_ENVELOPE`) and its sentence.

### Scene 4 — Unknown is not safe (1:13–1:35)

**Says:** "The most important rule is simple…"

**Shows:** use the **Step** button so each verdict stays on screen.

1. **Load / Reset**, then click **Step** three times. Click `robot-01` in the roster.
2. On "a camera frame arrives too late": click **Stale observation**, then **Step**. `robot-01` shows
   **UNKNOWN**, reason `OBSERVATION_STALE`. The other robots are unaffected.
3. On "An emergency stop works the same way": click the **E-stop** button on `robot-01`'s own row,
   then **Step**. `robot-01` reads **stopped (e-stop)** with `EMERGENCY_LATCHED`. Point out that
   only that row changed.
4. On "until an operator deliberately resets it": with `robot-01` selected, click **Clear emergency**,
   then **Step**.

### Scene 5 — The site-wide STOP (1:36–1:59)

**Says:** "Sometimes the whole site must stop…"

**Shows:**

1. **Load / Reset** and click **Run**. After about a second click the **E-stop** button on `robot-03`'s
   row (this sets up the last sentence of the scene).
2. On "The site-wide stop is a different button": point at the **Site-wide STOP** card, then click
   **Site-wide STOP**.
3. The red banner appears: _SITE-WIDE STOP: every robot is stopped…_. Every robot reads
   **stopped (site-wide)** (`robot-03` reads **stopped (site-wide + e-stop)**), and the roster says
   **5 stopped, 0 moving**. Point at `SITE_STOP_ACTIVE` in the inspector.
4. On "Only an operator can clear it": click **Operator: clear site-wide STOP**. The banner goes and
   the robots with a clear path move again.
5. On "does not release a robot's own emergency stop": point at `robot-03`, which still reads
   **stopped (e-stop)**.

### Scene 6 — Evidence you can check (2:00–2:16)

**Says:** "Every decision is written to an evidence log…"

**Shows:** stay in the same session as scene 5.

1. Click **Verify chain**. Under the buttons: _Chain intact: … events verified._
2. Click **Replay check**: _Replay matches_, with the injected faults, the e-stop and both site-wide
   steps re-applied.
3. Optional, if time allows: click **Export → HTML** and open the downloaded report for a second.

### Scene 7 — On QNX (2:17–2:39)

**Says:** "Underneath, the supervisor runs as a native service on QNX eight…"

**Shows:**

1. _(Optional, if you pre-booted the live console.)_ On "Requests travel through QNX message
   passing", type `cat /dev/zg/status` at the QNX `#` prompt. The live counters, the priority,
   `operator_gid=3000` and the `site_stop=` line appear. Hold for about 5 seconds.
2. Switch to PowerShell and run:

   ```powershell
   pwsh demo/show-qnx-results.ps1
   ```

   It reveals one block about every 2.5 seconds, in narration order:
   - the target and the running agent;
   - decisions over message passing;
   - broken input refused, and the watchdog;
   - operator-only release of the emergency stop;
   - several robots: five robots with three obstructed, and an ordinary user who may e-stop one
     robot but not reset it;
   - the site-wide STOP: both robots held with `SITE_STOP_ACTIVE`, an ordinary user who may assert it
     but not clear it, the operator clear, and a robot's own e-stop surviving the clear;
   - priority and response times;
   - the evidence and the final **PASS**.

   If your narration runs faster or slower, use `-Pause 2` or `-Pause 3`.

3. Let the _The site-wide STOP_ block sit on screen while the narration says "Only an operator,
   identified by the kernel itself".

### Scene 8 — Close (2:40–2:52)

**Says:** "ZuriGen drives simulated robots only…"

**Shows:** cut back to the dashboard on the five-robot session, or to the README page in your editor.

### Scene 9 — End card (2:53–3:00, no narration)

**ZuriGen**, with: _Safety supervisor · QNX 8.0 · Simulation only_.
Under it: _Start here: README.md → QUICK_START.md_.

---

## 3. After recording: a quick check

| Check                                                                | Why                                                                                                                                                    |
| -------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------ |
| The **SIMULATION** banner is visible in at least one dashboard shot  | the video must never suggest real-robot control                                                                                                        |
| Every verdict mentioned in the narration is on screen at that moment | the viewer sees the claim being backed up                                                                                                              |
| Scene 3 shows three robots stopped and two moving at the same time   | the claim is that a stop reaches only the robots that need it                                                                                          |
| Scene 5 shows the red banner, and the clear lifts it                 | both halves of the site-wide STOP are on screen                                                                                                        |
| The numbers in the QNX scene match the `show-qnx-results.ps1` output | the narration quotes no timing; if the run was on a busy host the script shows slower figures and a non-zero deadline count, which is true of that run |
| The total runs 3:00 or less                                          | trim scenes 4 or 6 first; they carry the least new information                                                                                         |
