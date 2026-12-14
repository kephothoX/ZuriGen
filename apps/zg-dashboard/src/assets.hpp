#pragma once
// ---------------------------------------------------------------------------
// assets.hpp -- the web UI files, compiled into the binary.
//
// The definitions are generated at build time from apps/zg-dashboard/web/
// by cmake/embed_assets.cmake, so the dashboard is a single executable with
// no runtime file lookups.
// ---------------------------------------------------------------------------

#include <optional>
#include <string_view>

namespace zg::dashboard {

struct Asset {
    std::string_view content_type;
    std::string_view body;
};

/// "/" maps to index.html.  nullopt for anything that is not a known asset.
[[nodiscard]] std::optional<Asset> find_asset(std::string_view path);

}  // namespace zg::dashboard
