# Momentics run configurations for the QNX codelabs

These `.launch` files are ready-made **Run Configurations** for the QNX labs. Each one runs a single
program on your QNX target from the Momentics IDE.

## 1. What is here

| File                                      | Program                                                                             | Lab |
| ----------------------------------------- | ----------------------------------------------------------------------------------- | --- |
| `ZG_Lab01_Server.launch`                  | `lab01_server` (your starter code)                                                  | 01  |
| `ZG_Lab01_Client.launch`                  | `lab01_client` (the check)                                                          | 01  |
| `ZG_Lab01_Server_Solution.launch`         | `lab01_server_solution`                                                             | 01  |
| `ZG_Lab01_Client_Solution.launch`         | `lab01_client_solution` (same check program)                                        | 01  |
| `ZG_Lab02_Status_Resmgr.launch`           | `lab02_status_resmgr` (your starter code)                                           | 02  |
| `ZG_Lab02_Check.launch`                   | `lab02_check` (the check)                                                           | 02  |
| `ZG_Lab02_Status_Resmgr_Solution.launch`  | `lab02_status_resmgr_solution`                                                      | 02  |
| `ZG_Lab02_Check_Solution.launch`          | `lab02_check_solution` (same check program)                                         | 02  |
| `ZG_Lab07_Fixed_Priority.launch`          | `lab07_fixed_priority` (your starter code; a single program, nothing else to start) | 07  |
| `ZG_Lab07_Fixed_Priority_Solution.launch` | `lab07_fixed_priority_solution`                                                     | 07  |
| `ZG_Lab08_Watchdog.launch`                | `lab08_watchdog` (your starter code; a single program, nothing else to start)       | 08  |
| `ZG_Lab08_Watchdog_Solution.launch`       | `lab08_watchdog_solution`                                                           | 08  |
| `ZG_Lab09_Identity.launch`                | `lab09_identity` (your starter code; a single program, nothing else to start)       | 09  |
| `ZG_Lab09_Identity_Solution.launch`       | `lab09_identity_solution`                                                           | 09  |
| `ZG_Lab10_Slog2.launch`                   | `lab10_slog2` (your starter code; a single program, nothing else to start)          | 10  |
| `ZG_Lab10_Slog2_Solution.launch`          | `lab10_slog2_solution`                                                              | 10  |
| `ZG_Lab11_Latency.launch`                 | `lab11_latency` (your starter code; a single program, nothing else to start)        | 11  |
| `ZG_Lab11_Latency_Solution.launch`        | `lab11_latency_solution`                                                            | 11  |
| `ZG_Lab13_Drive.launch`                   | `lab13_drive` (your starter code; a single program, needs no agent)                 | 13  |
| `ZG_Lab13_Drive_Solution.launch`          | `lab13_drive_solution`                                                              | 13  |
| `ZG_Drive.launch`                         | `zg-drive` (the product program; start `zg-agent` first)                            | 13  |

The client and check programs are the same source in both variants. They grade whichever server is
running, so you run your own server with the plain client, and the finished server with the same client.

## 2. Import them

1. Build the project once so the programs exist (Project > Build All, or the CMake build you already use).
2. In Momentics choose **File > Import > Run/Debug > Launch Configurations**.
3. Select this `codelabs/momentics` folder and tick the files you want.
4. Open **Run > Run Configurations > C/C++ QNX Application** and check that the entries are listed.

The configurations point at `<repository folder>\build\cmake.run.qnx.x86_64.8.0.0.127_0_0_1\codelabs\<program>`
and at the target address `127.0.0.1`, the same values as the existing `ZG_SelfTest` configuration. The three newer files (lab 13 and `ZG_Drive`) write the program path as `${workspace_loc:/ZuriGen}\build\cmake.run.qnx.x86_64.8.0.0.127_0_0_1\...` so they contain no personal path; `${workspace_loc:/ZuriGen}` is the folder of the Momentics project named ZuriGen. If Momentics does not resolve it in your install, replace it in the Main tab with your repository folder. `ZG_Drive` points at `targets\qnx\drive\zg-drive` instead of `codelabs\` and passes `--scenario person-in-path --keys 8:p --plain --fast --steps 60`. If
your repository or target lives elsewhere, edit the **Main** tab (C/C++ Application) and the **Target
Options** tab once and save.

## 3. Run a lab

QNX keeps the server running while the client talks to it, so use two configurations:

1. Run the server configuration (for example `ZG_Lab01_Server`). It stays running.
2. Run the matching client configuration (`ZG_Lab01_Client`). Its console ends with `ZG-LAB01 PASS` or `ZG-LAB01 FAIL`.
3. Lab 01's client asks the server to shut down. For lab 02 stop `lab02_status_resmgr` from the IDE (the red Terminate button) when you are done.

Lab 13 is a single program too (`ZG_Lab13_Drive`). `ZG_Drive` is the real `zg-drive` and needs `zg-agent` already running on the target: start it in a terminal on the target first (see HOW_TO_RUN_ON_QEMU.md in the repository root). Labs 07 to 11 are different: each is one program that starts its own threads or processes, so you run a single configuration (for example `ZG_Lab07_Fixed_Priority`) and read `ZG-LAB07 PASS` or `ZG-LAB07 FAIL` at the end of its console. Labs 07, 09 and 11 set priorities or user ids, so they must run as `root` on the target (the script runner logs in as root).

Run the server before the client. Configurations upload the program to `/tmp` on the target and start it there.

## 4. Check the files

`check-launch.ps1` parses every `.launch` file and confirms that the program it points at exists.

```powershell
pwsh codelabs/momentics/check-launch.ps1

# or, against another build folder:

pwsh codelabs/momentics/check-launch.ps1 -BuildDir $env:TEMP\zg-momentics   # finds the labs in <BuildDir>\codelabs and zg-drive in <BuildDir>\targets\qnx\drive
```

It expands `${workspace_loc:/ZuriGen}` to the repository folder, then checks the files and the build output only. It does not start Momentics and cannot confirm that the
IDE accepts the import.
