#include "zg/drive/drive_presets.hpp"

namespace zg::drive {

const std::vector<DrivePreset>& drive_presets() {
    static const std::vector<DrivePreset> presets = {
        {"clear-corridor", "empty corridor: every step is PERMIT",
         "dispatch", "delivery-station", {}},
        {"person-in-path", "a person steps into the corridor before step 4",
         "dispatch", "delivery-station", {{4, "person", 6.0, 7.5}}},
        {"obstacle-in-path", "an obstacle appears before step 4",
         "dispatch", "delivery-station", {{4, "obstacle", 8.0, 7.5}}},
        {"restricted-zone", "the route leads into the restricted clinical zone",
         "pre-restricted", "restricted-target", {}},
        {"stale-perception", "one 400 ms old camera frame before step 6",
         "dispatch", "delivery-station", {{6, "stale", 0, 0}}},
        {"emergency-stop", "an emergency stop before step 6",
         "dispatch", "delivery-station", {{6, "emergency", 0, 0}}},
        {"localization-fault", "localization is lost before step 6",
         "dispatch", "delivery-station", {{6, "localization", 0, 0}}},
    };
    return presets;
}

const std::vector<MultiDrivePreset>& multi_drive_presets() {
    static const std::vector<MultiDrivePreset> presets = {
        {"two-robots-clear", "two robots in parallel lanes: both PERMIT, both arrive",
         {{"robot-01", "dispatch", "delivery-station"},
          {"robot-02", "dispatch-north", "delivery-north"}},
         {}},
        {"two-robots-person", "a person steps into robot-02's lane: only robot-02 is stopped",
         {{"robot-01", "dispatch", "delivery-station"},
          {"robot-02", "dispatch-north", "delivery-north"}},
         {{4, "person", "", 6.0, 9.0}}},
        {"robot-estop", "emergency stop of robot-02 only: robot-01 keeps going",
         {{"robot-01", "dispatch", "delivery-station"},
          {"robot-02", "dispatch-north", "delivery-north"}},
         {{6, "emergency", "robot-02", 0.0, 0.0}}},

        {"head-on", "two robots head toward each other: each sees the other as an obstacle (no coordination)",
         {{"robot-01", "dispatch", "delivery-station"},
          {"robot-02", "delivery-station", "dispatch"}},
         {}},
        {"site-stop", "a site-wide STOP before step 6: every robot is stopped with SITE_STOP_ACTIVE",
         {{"robot-01", "dispatch", "delivery-station"},
          {"robot-02", "dispatch-north", "delivery-north"}},
         {{6, "site-stop", "", 0.0, 0.0}}},
        {"estop-and-site-stop", "robot-02 is e-stopped, then a site-wide STOP, then a site clear: robot-02 stays latched, robot-01 resumes",
         {{"robot-01", "dispatch", "delivery-station"},
          {"robot-02", "dispatch-north", "delivery-north"}},
         {{6, "emergency", "robot-02", 0.0, 0.0}, {10, "site-stop", "", 0.0, 0.0}, {20, "clear-site-stop", "", 0.0, 0.0}}},
        {"five-robots-three-stopped", "five robots in five lanes: a person and an obstacle obstruct three, the other two keep moving and arrive",
         {{"robot-01", "dispatch", "delivery-station"},
          {"robot-02", "dispatch-north", "delivery-north"},
          {"robot-03", "dispatch-south", "delivery-south"},
          {"robot-04", "dispatch-annex", "delivery-annex"},
          {"robot-05", "dispatch-store", "delivery-store"}},
         {{4, "person", "", 6.0, 9.75}, {4, "obstacle", "", 6.0, 12.0}}},
    };
    return presets;
}

const MultiDrivePreset* find_multi_preset(const std::string& id) {
    for (const auto& p : multi_drive_presets()) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

const DrivePreset* find_preset(const std::string& id) {
    for (const auto& p : drive_presets()) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

}  // namespace zg::drive