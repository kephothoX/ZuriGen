#pragma once
// ---------------------------------------------------------------------------
// lab_check.hpp -- the tiny "assessment" helper every codelab program uses.
//
//   lab::check("clear corridor is permitted", verdict == Verdict::PERMIT);
//   return lab::finish("LAB03");
//
// Each check prints one [PASS]/[FAIL] line, and finish() prints a final
// "ZG-LAB03 PASS|FAIL" line and returns the process exit code.  The
// automated assessment (codelabs/assess.ps1) only reads those lines and
// exit codes, so a learner sees exactly what the grader sees.
// ---------------------------------------------------------------------------

#include <cstdio>
#include <string>

namespace lab {

inline int& failures() {
    static int count = 0;
    return count;
}

/// Print a section heading so the program output reads like the lab steps.
inline void step(const std::string& title) { std::printf("\n== %s\n", title.c_str()); }

/// Record one check.  `detail` is printed after the result to explain it.
inline bool check(const std::string& what, bool ok, const std::string& detail = "") {
    std::printf("[%s] %s%s%s\n", ok ? "PASS" : "FAIL", what.c_str(),
                detail.empty() ? "" : "  -- ", detail.c_str());
    if (!ok) ++failures();
    return ok;
}

/// Final verdict line + exit code (0 = every check passed).
inline int finish(const std::string& lab_id) {
    std::printf("\nZG-%s %s (%d failed check(s))\n", lab_id.c_str(),
                failures() == 0 ? "PASS" : "FAIL", failures());
    std::fflush(stdout);
    return failures() == 0 ? 0 : 1;
}

}  // namespace lab
