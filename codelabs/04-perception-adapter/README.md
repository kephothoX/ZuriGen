# Lab 04 — The perception adapter: detections to observations

**Goal:** turn camera detections into normalized observations the policy can trust, and prove that
unreliable perception never means "corridor clear".
**Level:** intermediate. **Time:** about 60 minutes. **Runs on:** the host. The portable sources used here
(`libs/vision`, `libs/simulator`) also compile for QNX 8.0 x86_64.
**What you will write:** `camera_frame()` in `starter/lab04_perception.cpp`, the function that describes
what the camera delivers for one step. The checks that use it are already there.
**Files:** `starter/lab04_perception.cpp` (you edit this), `solution/lab04_perception.cpp` (peek only when stuck),
`libs/vision/` (the adapter) and `config/vision/corridor-camera.json` (the calibration).

> **A note on OpenCV.** OpenCV is not part of the QNX 8.0 SDP. The installed SDP has no OpenCV headers,
> no `libopencv*` libraries and no OpenCV package, so a lab that depends on it could not be built in
> Momentics. This lab therefore uses hand-written detector output: blobs in pixels, as a detector would
> report them. It needs no camera and no image library.
> This lab teaches adapter integration on **synthetic** data. It says nothing about detecting real
> people in a hospital.

## Background: the perception path

```
camera frame ─► detector ─► FrameDetections ─► ObservationBuilder ─► Observation ─► Simulator ─► policy
                 (blobs)    pixels, scores     calibration, rules    metres, [0,1]   submit only   decides
```

- **Calibration** (`config/vision/corridor-camera.json`): a documented homography from pixels to metres.
  ZuriGen never uses image positions as map positions without one. Pixels outside the image,
  or outside the verified map region, are refused.
- **ObservationBuilder** (`libs/vision/src/observation_builder.cpp`) is where perception becomes
  conservative. An undecodable frame, the wrong frame size, non-finite values, a detection it can't
  map, or implausible clutter all mark the sensor **unhealthy**. Occlusion lowers confidence.
  It never decides staleness: it passes the capture time through, and the policy judges the age.
- **The architecture guard**: `libs/vision/CMakeLists.txt` fails the configure step if the vision
  library is ever linked to the simulator, policy, transport or evidence. Vision produces data only.

## Step 1 — Build and run the starter

```powershell
cmake --build --preset host-release --target lab04_perception
.\build\host-release\codelabs\lab04_perception.exe
```

It ends with `ZG-LAB04 FAIL`. The calibration checks pass, but every check that needs a camera frame
fails, because `camera_frame()` returns an empty frame and an empty frame is "not decoded".

## Step 2 — Write camera_frame()

Open `starter/lab04_perception.cpp`. The comment above `camera_frame()` lists the five fields of
`FrameDetections` to fill in. Two of them need thought:

- `capture_timestamp_ns` is the time the frame was captured on the policy's clock. The program asks for
  a frame "just before the next step", and `age_ms` makes it older.
- `frame_width` and `frame_height` must match the size the calibration was made for (400 by 100).
  Change one of them and watch the observation become unhealthy.
  Rebuild and run. The program then walks through four steps:

1. Load the calibration and check that pixel (240, 50) maps to (12, 7.5).
2. Turn a person blob into a map-space detection. The robot stops.
3. Stale, occluded, undecodable and missing frames each give `INDETERMINATE` with a distinct reason code.
4. A clear frame leads to movement only through the permit gate: one step to issue the permit,
   one step to execute it.

## Step 3 — Read the fail-closed rule that matters most

In `ObservationBuilder::build`, a detection whose pixel can't be mapped makes the **whole observation
unhealthy**. Consider the alternative: if the adapter silently dropped that detection, a person the
camera can see would simply vanish. Failing closed turns "can't place it" into "can't say it's clear".
The policy has the same rule as a second line of defence. Any detection that reaches it without a
finite map position gives `INDETERMINATE` with `DETECTION_UNLOCALIZED`, because the envelope rule
can't measure the distance to it.

## Step 4 — Experiment

In `starter/lab04_perception.cpp`, move the person blob from pixel column 52 to column 450. That pixel is
outside the 400-pixel-wide image. Predict the verdict before you run it, then check. Restore the value.
In the dashboard, load the **Stale perception** scenario and compare: the same reason code appears.

## Step 5 — Optional: the same code on QNX

`libs/vision` and `libs/simulator` build with the QNX toolchain, so the lab compiles for QNX 8.0 as part of
the normal Momentics-style CMake build. The program takes the calibration file as its first argument
(`lab04_perception <path to corridor-camera.json>`) because the QNX target has no copy of the project tree.
Copy the JSON file to the target with the lab runner script once it is available.

## Check your work

```powershell
pwsh codelabs/assess.ps1                # grades your starter code
pwsh codelabs/assess.ps1 -Solutions     # grades the shipped solution
```

## Done when

Your starter ends with `ZG-LAB04 PASS`. The unmodified starter ends with `ZG-LAB04 FAIL`.
