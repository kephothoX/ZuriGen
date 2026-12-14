#pragma once
// ---------------------------------------------------------------------------
// zg/drive/drive_presets.hpp
//
// The scenarios zg-drive can run.  Ids, points and scheduled faults are the
// same as the dashboard's presets (apps/zg-dashboard); a test in the dashboard
// tests compares the two lists so they cannot drift apart.
// SIMULATION ONLY.
// ---------------------------------------------------------------------------
#include <cstdint>
#include <string>
#include <vector>

namespace zg::drive {

struct DriveFault {
    int64_t     at_step;   ///< applied just before this step runs (0 = first step)
    std::string kind;      ///< person | obstacle | stale | emergency | clear-emergency | localization | site-stop | clear-site-stop
    double      x_m{0.0};
    double      y_m{0.0};
};

struct DrivePreset {
    std::string id;
    std::string summary;               ///< one line, shown by --list
    std::string start_point;
    std::string destination_point;
    std::vector<DriveFault> faults;
};

[[nodiscard]] const std::vector<DrivePreset>& drive_presets();

// ── Several robots ──────────────────────────────────────────────────────────
// Multi-robot scenarios are a separate list: drive_presets() above is the
// single-robot list the dashboard also offers.  Each robot proposes its own
// moves; the others are obstacles to it.  Nobody coordinates anybody.

struct DriveRobot {
    std::string id;                  ///< robot ID the agent keys its state on
    std::string start_point;
    std::string destination_point;
};

struct MultiDriveFault {
    int64_t     at_step;   ///< applied just before this step runs (0 = first step)
    std::string kind;      ///< person | obstacle (world) | stale | emergency | clear-emergency | localization (one robot) | site-stop | clear-site-stop (every robot)
    std::string robot;     ///< robot the fault applies to; empty for world and site-wide faults
    double      x_m{0.0};
    double      y_m{0.0};
};

struct MultiDrivePreset {
    std::string id;
    std::string summary;
    std::vector<DriveRobot>      robots;
    std::vector<MultiDriveFault> faults;
};

[[nodiscard]] const std::vector<MultiDrivePreset>& multi_drive_presets();

/// nullptr when the id is unknown.
[[nodiscard]] const MultiDrivePreset* find_multi_preset(const std::string& id);

/// nullptr when the id is unknown.
[[nodiscard]] const DrivePreset* find_preset(const std::string& id);

}  // namespace zg::drive