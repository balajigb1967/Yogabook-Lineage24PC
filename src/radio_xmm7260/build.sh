#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
OUT="$(cd "$ROOT/../.." && pwd)/overlays/system/vendor/bin/hw/android.hardware.radio-service.xmm7260"
NDK="${NDK:-/tmp/tele_check/android-ndk-r27d}"
CXX="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/x86_64-linux-android35-clang++"
AIDL="${AIDL:-/tmp/tele_check/aidl}"
OBJ="/tmp/tele_check/obj_xmm"
GEN_INC="/tmp/tele_check/gen_inc"
GEN_SRC="/tmp/tele_check/gen_src"
LIB_DIR="/tmp/tele_check/device_libs"

mkdir -p "$OBJ" "$(dirname "$OUT")"

python3 - "$ROOT" "$CXX" "$OBJ" "$GEN_INC" "$GEN_SRC" << 'PY'
import sys, os, glob, hashlib, subprocess, concurrent.futures

root, cxx, obj, gen_inc, gen_src = sys.argv[1:]
flags = [
    "-std=c++23", "-O2", "-Wall", "-Wextra", "-fPIE", "-D__ANDROID_VNDK__",
    "-D_LIBCPP_DISABLE_DEPRECATION_WARNINGS",
    "-include", f"{root}/compat_inc/android-base/macros.h",
    f"-I{root}/compat_inc", f"-I{gen_inc}",
    f"-I{root}/libminradio/include", f"-I{root}",
    f"-I{root}/modem_daemon",
]
srcs = (
    glob.glob(f"{gen_src}/**/*.cpp", recursive=True) +
    glob.glob(f"{root}/libminradio/**/*.cpp", recursive=True) +
    glob.glob(f"{root}/impl/*.cpp") +
    glob.glob(f"{root}/modem_daemon/*.cpp") +
    [f"{root}/service.cpp"]
)
jobs = []
objs = []
for s in sorted(srcs):
    h = hashlib.md5(s.encode()).hexdigest()
    o = f"{obj}/{h}.o"
    objs.append(o)
    if not os.path.exists(o) or os.path.getmtime(s) > os.path.getmtime(o):
        jobs.append((s, o))
print(f"Compiling {len(jobs)}/{len(srcs)} files...")
def run(j):
    s, o = j
    p = subprocess.run([cxx, *flags, "-c", s, "-o", o], capture_output=True, text=True)
    return (s, p.stderr) if p.returncode != 0 else None
with concurrent.futures.ThreadPoolExecutor() as ex:
    errs = [r for r in ex.map(run, jobs) if r]
if errs:
    for s, e in errs[:6]:
        print("ERR:", s, "\n", e)
    sys.exit(1)
with open(f"{obj}/link.list", "w") as f:
    f.write("\n".join(objs))
PY

"$CXX" -pie -static-libstdc++ -Wl,-s @"$OBJ/link.list" \
  "$LIB_DIR/libbinder_ndk.so" \
  "$LIB_DIR/liblog.so" \
  -o "$OUT"
ls -lh "$OUT"
