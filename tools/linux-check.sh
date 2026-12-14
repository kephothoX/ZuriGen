#!/usr/bin/env bash
# ---------------------------------------------------------------------------
# tools/linux-check.sh -- Linux (or WSL) verification for release hardening.
#
#   tools/linux-check.sh build      build everything + dashboard, run all tests
#   tools/linux-check.sh sanitize   ASan + UBSan build, run all tests
#   tools/linux-check.sh analyze    clang-tidy + cppcheck over project sources
#   tools/linux-check.sh all        all three, in that order
#
# Needs: g++ (C++20), cmake >= 3.25, ninja, clang-tidy, cppcheck
#   sudo apt-get install -y g++ cmake ninja-build clang-tidy cppcheck
# Build trees go to $ZG_BUILD_ROOT (default ~/zg-build), never into the source tree.
# ---------------------------------------------------------------------------
set -euo pipefail

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ROOT="${ZG_BUILD_ROOT:-$HOME/zg-build}"
JOBS="$(nproc)"
mkdir -p "$ROOT"

configure_build_test() {   # <name> <extra cmake args...>
    local name="$1"; shift
    local dir="$ROOT/$name"
    echo "== [$name] configure"
    cmake -S "$SRC" -B "$dir" -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
          -DZURIGENMEDASSIST_BUILD_UI=ON "$@" \
          > "$dir.configure.log" 2>&1 || { tail -40 "$dir.configure.log"; return 1; }
    echo "== [$name] build"
    cmake --build "$dir" -j "$JOBS" > "$dir.build.log" 2>&1 || { grep -E 'error' "$dir.build.log" | head -40; return 1; }
    local warnings
    warnings="$(grep -c 'warning:' "$dir.build.log" || true)"
    echo "   compiler warnings: $warnings"
    echo "== [$name] test"
    ctest --test-dir "$dir" -j "$JOBS" --output-on-failure > "$dir.test.log" 2>&1 \
        || { grep -E 'Failed|FAIL|ERROR|runtime error' "$dir.test.log" | head -40; tail -5 "$dir.test.log"; return 1; }
    grep -E 'tests passed' "$dir.test.log"
}

run_build() {
    configure_build_test linux-build -DCMAKE_BUILD_TYPE=RelWithDebInfo
}

run_sanitize() {
    # halt_on_error + no recovery: any memory error or UB fails the test that hit it.
    export ASAN_OPTIONS="detect_leaks=1:halt_on_error=1:strict_string_checks=1"
    export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"
    local flags="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"
    configure_build_test linux-asan-ubsan -DCMAKE_BUILD_TYPE=Debug \
        -DCMAKE_CXX_FLAGS="$flags" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
}

run_analyze() {
    local db="$ROOT/linux-build"
    [ -f "$db/compile_commands.json" ] || run_build
    local out="$ROOT/analysis"
    mkdir -p "$out"

    # Project sources only (no third-party code, no generated files).
    mapfile -t files < <(cd "$SRC" && find libs apps targets/qnx/agent codelabs -name '*.cpp' \
        -not -path '*/tests/*' -not -path 'targets/*' -not -path 'codelabs/01-*' -not -path 'codelabs/02-*' | sort)
    # (QNX-only sources need the QNX headers and are analysed by compiling them with qcc -Wall.)
    echo "== [analyze] clang-tidy on ${#files[@]} files, $JOBS in parallel (config: .clang-tidy)"
    # One clang-tidy process per file; each writes its own report, merged afterwards.
    rm -rf "$out/tidy" && mkdir -p "$out/tidy"
    (cd "$SRC" && printf '%s\n' "${files[@]}" | xargs -P "$JOBS" -I{} sh -c \
        'clang-tidy -p "$1" --quiet "$2" > "$3/$(echo "$2" | tr / _).txt" 2>/dev/null || true' \
        _ "$db" {} "$out/tidy")
    cat "$out"/tidy/*.txt > "$out/clang-tidy.txt"
    echo "   clang-tidy findings by check:"
    grep -oE '\[[a-z0-9.,-]+\]$' "$out/clang-tidy.txt" | sort | uniq -c | sort -rn | head -40 || true

    echo "== [analyze] cppcheck"
    cppcheck --project="$db/compile_commands.json" --enable=warning,performance,portability \
             --inline-suppr --quiet -i "$db/_deps" --suppress='*:*/_deps/*' \
             --template='{file}:{line}: {severity}: {id}: {message}' 2> "$out/cppcheck.txt" || true
    echo "   cppcheck findings: $(grep -c ': ' "$out/cppcheck.txt" || true)"
    cut -d: -f3-4 "$out/cppcheck.txt" | sort | uniq -c | sort -rn | head -20 || true
    echo "   reports: $out/clang-tidy.txt $out/cppcheck.txt"
}

case "${1:-all}" in
    build)    run_build ;;
    sanitize) run_sanitize ;;
    analyze)  run_analyze ;;
    all)      run_build; run_sanitize; run_analyze ;;
    *) echo "usage: $0 build|sanitize|analyze|all" >&2; exit 2 ;;
esac
echo "linux-check: ${1:-all} done"
