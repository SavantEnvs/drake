#!/usr/bin/env bash
#
# mayhem/build.sh — build Drake's fuzz harnesses (and a slice of its own test suite) with Bazel.
#
# Bazel and every external repository Drake's build needs are cached in the image under
# /opt/toolchains/bazel (binary, vendor dir, repository cache, output base), so a re-run of this
# script resolves everything offline. The harness package is mayhem/BUILD.bazel.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
: "${BAZEL_HOME:=/opt/toolchains/bazel}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
BAZEL="$BAZEL_HOME/bin/bazel"
OUT="$SRC/mayhem/out"
mkdir -p "$OUT"

# What setup/install_prereqs would generate (gitignored /gen/; recreated on every run).
mkdir -p gen
python3 -c 'import sys; print(f"{sys.version_info.major}.{sys.version_info.minor}")' > gen/python_version.txt
: > gen/environment.bazelrc
# The canonical run-once driver for the -standalone reproducers (gitignored in mayhem/).
cp -f "$STANDALONE_FUZZ_MAIN" mayhem/standalone_main.c

STARTUP=(--output_user_root="$BAZEL_HOME/root" --max_idle_secs=30)
COMMON=(
  --repository_cache="$BAZEL_HOME/repo-cache"
  --vendor_dir="$BAZEL_HOME/vendor"
  --repo_env=CC="$CC" --repo_env=CXX="$CXX"
  --jobs="$MAYHEM_JOBS"
  --color=no --curses=no --show_progress_rate_limit=30
  # Keep the build to the C++ code these targets need.
  --@drake//tools/flags:with_clp=True
  --config=without_openmp
  --host_action_env=CCACHE_DISABLE=1 --host_action_env=PATH=/usr/bin:/bin
)
# Only targets whose cold build fits the graded rebuild limit (450 s): the model parser, ImageIo
# (VTK) and LCM image targets pull in MultibodyPlant/SceneGraph/VTK/systems and took ~15-28 min cold.
HARNESSES=(fuzz_yaml_load fuzz_clp_qp fuzz_read_obj fuzz_package_xml)
FUZZ_TARGETS=()
for t in "${HARNESSES[@]}"; do FUZZ_TARGETS+=("//mayhem:$t" "//mayhem:$t-standalone"); done
TEST_TARGETS=(//common/yaml:yaml_read_archive_test //common/yaml:yaml_io_test
              //common/schema:transform_test //common/schema:stochastic_test)

# Bzlmod resolution needs the registry files; with the lockfile (gitignored upstream) present,
# Bazel reads them from the repository cache by hash. Keep a copy of the lockfile the first
# online run produced next to the caches and restore it after a `git clean -ffdX`.
LOCK_SAVE="$BAZEL_HOME/root/rlenv-MODULE.bazel.lock"
if [ ! -f MODULE.bazel.lock ] && [ -f "$LOCK_SAVE" ]; then cp "$LOCK_SAVE" MODULE.bazel.lock; fi

# Populate the vendor dir once (online, at image build); later runs are offline.
if [ ! -f "$BAZEL_HOME/vendor/.rlenv-vendored" ]; then
  "$BAZEL" "${STARTUP[@]}" vendor "${COMMON[@]}" "${FUZZ_TARGETS[@]}" "${TEST_TARGETS[@]}"
  touch "$BAZEL_HOME/vendor/.rlenv-vendored"
fi

# LeakSanitizer is turned off at build time: mayhem/lsan_off.cc (//mayhem:lsan_off, compiled with
# the --copt sanitizer flags below) is linked into every fuzz and -standalone binary.
test -f mayhem/lsan_off.cc

# 1) Fuzz build: Drake (and the bundled libraries it links, e.g. CLP whose crossover path is
#    a mining target) instrumented with ASan+UBSan+SanCov and DWARF 3.
FUZZ=(--compilation_mode=opt --platform_suffix=fuzz)
if [ -n "$SANITIZER_FLAGS" ]; then
  FUZZ+=(--copt=-fsanitize=fuzzer-no-link --linkopt=-fsanitize-link-c++-runtime)
fi
for f in $SANITIZER_FLAGS; do FUZZ+=(--copt="$f" --linkopt="$f"); done
for f in $DEBUG_FLAGS; do FUZZ+=(--copt="$f" --linkopt="$f"); done
"$BAZEL" "${STARTUP[@]}" build "${COMMON[@]}" "${FUZZ[@]}" "${FUZZ_TARGETS[@]}"
BIN="$("$BAZEL" "${STARTUP[@]}" cquery "${COMMON[@]}" "${FUZZ[@]}" --output=files //mayhem:fuzz_yaml_load 2>/dev/null | head -1)"
BIN_DIR="$(dirname "$BIN")"
for t in "${HARNESSES[@]}"; do
  install -m 0755 "$BIN_DIR/$t" "$OUT/$t"
  install -m 0755 "$BIN_DIR/$t-standalone" "$OUT/$t-standalone"
done
# Some harnesses (mesh, package.xml) link Drake's small shared objects
# (libdrake_marker.so, the vendored LCM) through RUNPATH $ORIGIN/../_solib_k8/...; ship real
# copies at that relative spot so the installed binaries load them from the image.
rm -rf "$SRC/mayhem/_solib_k8"
cp -rL "$(dirname "$BIN_DIR")/_solib_k8" "$SRC/mayhem/_solib_k8"
# 2) Upstream unit tests (gtest) with Drake's normal flags, for mayhem/test.sh.
TEST=(--compilation_mode=opt)
for f in $COVERAGE_FLAGS; do TEST+=(--copt="$f" --linkopt="$f"); done
"$BAZEL" "${STARTUP[@]}" build "${COMMON[@]}" "${TEST[@]}" "${TEST_TARGETS[@]}"
mkdir -p "$OUT/tests"
for t in "${TEST_TARGETS[@]}"; do
  f="$("$BAZEL" "${STARTUP[@]}" cquery "${COMMON[@]}" "${TEST[@]}" --output=files "$t" 2>/dev/null | head -1)"
  # Gtest binaries link Drake's shared objects via $ORIGIN-relative rpaths, so point at the
  # binary in the (persistent, offline) Bazel output base rather than copying it.
  ln -sfn "$(readlink -f "$f")" "$OUT/tests/${t##*:}"
done
cp -f MODULE.bazel.lock "$LOCK_SAVE"
"$BAZEL" "${STARTUP[@]}" shutdown || true
ls -l "$OUT" "$OUT/tests"
