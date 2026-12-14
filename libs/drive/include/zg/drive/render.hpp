#pragma once
// ---------------------------------------------------------------------------
// zg/drive/render.hpp
//
// The text map and status block zg-drive prints.  Pure text, at most 79
// columns, no terminal codes (the caller adds those).
//
//   R robot   P person   X obstacle   D dispatch   T delivery station
//   . public corridor   # restricted clinical zone   - storage area
// ---------------------------------------------------------------------------
#include "zg/drive/drive_session.hpp"
#include "zg/drive/multi_drive.hpp"

#include <string>

namespace zg::drive {

constexpr int kMapCols = 40;   ///< one column = 0.5 m (x 0..20 m)
constexpr int kMapRows = 15;   ///< one row = 1 m   (y 0..15 m, y grows upward)

struct FrameInfo {
    bool show_keys{true};   ///< append the key legend
};

[[nodiscard]] std::string render_frame(const DriveSession& session, const FrameInfo& info = {});

/// Several robots on one map: robots are drawn 1, 2, 3 ... (in preset order),
/// then one status line per robot.
[[nodiscard]] std::string render_multi_frame(const MultiDriveSession& session,
                                             const FrameInfo& info = {});

}  // namespace zg::drive
