#!/bin/bash
# Sets up clangd (Emacs lsp-mode, VS Code, ...) for this project. The firmware is only ever built inside docker, so clangd cannot see the
# ESP-IDF headers, the generated sdkconfig.h, or the Xtensa toolchain's C and C++ libraries. This copies those headers out once, then
# writes compile_commands.json and .clangd with local paths. Rerun it after adding a component or a source file.
#
#   ESP-IDF and toolchain headers -> ~/.cache/esp-idf-lsp/<image tag>/   (shared by every project on the same image)
#   sdkconfig.h                   -> .lsp/config/
#
# clangd has no Xtensa backend, so it parses the code as a 32-bit little-endian target with the same type sizes. Diagnostics about
# Xtensa inline assembly or chip-specific builtins are therefore possible, but none occur in this project's code.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
IMAGE=espressif/idf:v5.5.1
CACHE=${XDG_CACHE_HOME:-$HOME/.cache}/esp-idf-lsp/${IMAGE##*:}
[ -f "$ROOT/main/secrets.h" ] || { echo "main/secrets.h is missing: run python3 scripts/setup_secrets.py" >&2; exit 1; }

C=ws-poc-lsp-$$
trap 'docker rm -f "$C" >/dev/null 2>&1 || true' EXIT
docker create --name "$C" -w /project "$IMAGE" bash -c '
  set -euo pipefail
  . "$IDF_PATH/export.sh" >/dev/null 2>&1
  idf.py set-target esp32 >/dev/null
  idf.py reconfigure >/dev/null                           # writes build/compile_commands.json and build/config/sdkconfig.h
  CXX=$(command -v xtensa-esp32-elf-g++)
  echo | "$CXX" -xc++ -E -v - 2>&1 | sed -n "/<...> search starts here:/,/End of search list/p" | sed -n "s/^ //p" \
    | xargs -n1 realpath > build/sysincludes.txt          # the toolchain C++ and C library headers, in search order
  { find "$IDF_PATH/components" -type f \( -name "*.h" -o -name "*.hpp" -o -name "*.inc" \); cat build/sysincludes.txt; } \
    | tar -cf build/headers.tar -T - 2>/dev/null' >/dev/null
for f in CMakeLists.txt sdkconfig.defaults partitions.csv main components; do docker cp -q "$ROOT/$f" "$C:/project/$f"; done
echo "running cmake in $IMAGE ..."
docker start -a "$C"

TMP=$(mktemp -d)
trap 'docker rm -f "$C" >/dev/null 2>&1 || true; rm -rf "$TMP"' EXIT
for f in compile_commands.json sysincludes.txt headers.tar config/sdkconfig.h; do docker cp -q "$C:/project/build/$f" "$TMP/"; done

if [ ! -f "$CACHE/.complete" ]; then
  echo "copying ESP-IDF and toolchain headers to $CACHE ..."
  rm -rf "$CACHE" && mkdir -p "$CACHE"
  tar -xf "$TMP/headers.tar" -C "$CACHE"
  touch "$CACHE/.complete"
fi
mkdir -p "$ROOT/.lsp/config"
cp "$TMP/sdkconfig.h" "$ROOT/.lsp/config/"

python3 - "$ROOT" "$CACHE" "$TMP" <<'PY'
import json, sys
root, cache, tmp = sys.argv[1:]

def local(s):
    return (s.replace("/project/build/config", f"{root}/.lsp/config")
             .replace("/project/", f"{root}/")
             .replace("/opt/esp/", f"{cache}/opt/esp/"))

# Only this project's files: clangd works out the flags for headers from them.
cmds = [c for c in json.load(open(f"{tmp}/compile_commands.json")) if c["file"].startswith(("/project/main/", "/project/components/"))]
for c in cmds:
    c["directory"] = root           # the paths in the commands are absolute; build/ only exists in docker
    c["file"] = local(c["file"])
    c["command"] = local(c["command"])
# linux/ from the Linux server's own build (scripts/linux.sh), when there is one. hotel_core's files keep the ESP32's commands.
try:
    cmds += [c for c in json.load(open(f"{root}/build-linux/compile_commands.json")) if c["file"].startswith(f"{root}/linux/")]
except FileNotFoundError:
    print("no build-linux/compile_commands.json: run scripts/linux.sh first for linux/")
# test/host and test/fuzz with the host flags scripts/host_test.sh builds them with; without these, clangd would borrow a firmware
# file's Xtensa command for them.
import glob, os
cjson = f"{root}/build-linux/_deps/cjson-src"
host = ["g++", "-std=gnu++20", "-Wall", "-Wextra", "-D_GLIBCXX_ASSERTIONS", f"-I{root}/test/host",
        f"-I{root}/components/hotel_core", f"-I{cjson}", f"-I{root}/components/nanopb", f"-I{root}/components/hotel_commands",
        f"-I{root}/components/hotel_staff", "-DPB_FIELD_32BIT", "-DPB_ENABLE_MALLOC"]
for d in ("test/host", "test/fuzz"):
    for f in sorted(glob.glob(f"{root}/{d}/*.cpp")):
        extra = [f"-I{root}/test/fuzz"] if d == "test/fuzz" else []
        cmds.append({"directory": root, "file": f, "arguments": host + extra + ["-c", f]})
if not os.path.isdir(cjson):
    print("no build-linux/_deps/cjson-src: run scripts/linux.sh first for the tests' cJSON")
json.dump(cmds, open(f"{root}/compile_commands.json", "w"), indent=1)

# libstdc++ and newlib only. GCC's own compiler headers (lib/gcc/.../include, stddef.h and friends) would shadow clang's built-in ones.
sysincludes = [local(line.strip()) for line in open(f"{tmp}/sysincludes.txt")
               if line.strip() and "/lib/gcc/" not in line]
add = ["--target=i686-unknown-none-elf",   # 32-bit little-endian, like the ESP32; clangd has no Xtensa target
       "-nostdlibinc",                     # not the host's /usr/include: the toolchain's newlib and libstdc++ below instead
       "-D__XTENSA__", "-D__XTENSA_WINDOWED_ABI__", "-D__XCHAL_HAVE_DEBUG=1"]
add += [f"-isystem{d}" for d in sysincludes]
remove = ["-mlongcalls", "-mtext-section-literals", "-mdisable-hardware-atomics", "-fstrict-volatile-bitfields",
          "-fno-shrink-wrap", "-fno-tree-switch-conversion", "-fzero-init-padding-bits=*", "-specs=*", "-Werror*"]
with open(f"{root}/.clangd", "w") as f:
    f.write("# Generated by scripts/lsp_setup.sh. The ESP32 flags apply to the firmware's files only, not to linux/.\n")
    f.write("If:\n  PathMatch: (main|components)/.*\nCompileFlags:\n")
    f.write("  Add:\n" + "".join(f"    - {json.dumps(a)}\n" for a in add))
    f.write("  Remove:\n" + "".join(f"    - {json.dumps(r)}\n" for r in remove))
    f.write("---\nDiagnostics:\n  Suppress:\n    - drv_unknown_argument\n    - drv_unsupported_opt_for_target\n")
print(f"wrote compile_commands.json ({len(cmds)} files) and .clangd")
PY
