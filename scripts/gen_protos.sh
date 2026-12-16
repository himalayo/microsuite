#!/bin/bash
# Writes the C++ for every .proto of the hotel's API (components/hotel_core/hotel/**/<module>.proto), next to it, committed, so no
# build needs protoc or a generator. Run it after changing a .proto; scripts/host_test.sh fails when what is committed is not what
# this writes.
#   <module>.pb.h, <module>.pb.cpp   nanopb's: the wire format, C structs
#   <module>.api.hpp, <module>.api.cpp   scripts/gen_api.py's: the module's typed API over them (plain C++ types, its calls)
#   hotel/api/client.hpp, client.cpp   a client with every module's calls
#
# Every string, bytes and repeated field is a pointer (nanopb's FT_POINTER), whatever its size: within the hotel, a message points at
# the hotel's own data, valid while it is being handled, and nothing is copied or sized in advance; one decoded from a socket
# (Linux) is allocated, and pb_release frees it. The options saying so are worked out from the .proto files themselves, so there is
# no options file to keep in step.
#
#   scripts/gen_protos.sh           regenerate
#   scripts/gen_protos.sh --check   only say whether the committed files are current (exit 1 if not)
#
# Needs protoc and Python's protobuf; nanopb's generator (NANOPB_VERSION, the version of components/nanopb's runtime) is fetched into
# .cache/nanopb, or taken from NANOPB_DIR.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
CORE_DIR="$ROOT/components/hotel_core"
NANOPB_VERSION=0.4.9.1
NANOPB_DIR=${NANOPB_DIR:-$ROOT/.cache/nanopb-$NANOPB_VERSION}
if [ ! -f "$NANOPB_DIR/generator/nanopb_generator.py" ]; then
    git clone -q --depth 1 --branch "$NANOPB_VERSION" https://github.com/nanopb/nanopb.git "$NANOPB_DIR"
fi
check=0
[ "${1:-}" = "--check" ] && check=1

mapfile -t PROTOS < <(cd "$CORE_DIR" && find hotel -name '*.proto' | sort)
[ ${#PROTOS[@]} -gt 0 ] || { echo "no .proto files"; exit 0; }
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

# The options: FT_POINTER for each string, bytes or repeated field, read from the descriptors.
protoc -I"$CORE_DIR" -I"$NANOPB_DIR/generator/proto" --include_imports --include_source_info --descriptor_set_out="$OUT/all.desc" "${PROTOS[@]/#/$CORE_DIR/}"
python3 - "$OUT/all.desc" > "$OUT/pointers.options" <<'EOF'
import sys
from google.protobuf import descriptor_pb2
fds = descriptor_pb2.FileDescriptorSet()
fds.ParseFromString(open(sys.argv[1], "rb").read())
F = descriptor_pb2.FieldDescriptorProto
def walk(prefix, messages):
    for m in messages:
        name = f"{prefix}.{m.name}"
        for f in m.field:
            if f.label == F.LABEL_REPEATED or f.type in (F.TYPE_STRING, F.TYPE_BYTES):
                print(f"{name}.{f.name} type:FT_POINTER")
        walk(name, m.nested_type)
for fd in fds.file:
    if fd.name.startswith("hotel/"):
        walk(fd.package, fd.message_type)
EOF

mkdir -p "$OUT/gen"
(cd "$CORE_DIR" && python3 "$NANOPB_DIR/generator/nanopb_generator.py" -q -I. -D "$OUT/gen" -S .cpp -f "$OUT/pointers.options" "${PROTOS[@]}")
python3 "$ROOT/scripts/gen_api.py" "$OUT/all.desc" "$OUT/gen"

stale=0
while IFS= read -r rel; do
    generated="$OUT/gen/$rel"
    committed="$CORE_DIR/$rel"
    if ! cmp -s "$generated" "$committed"; then
        stale=1
        if [ $check -eq 1 ]; then echo "stale: ${committed#"$ROOT"/}"; else cp "$generated" "$committed"; echo "wrote ${committed#"$ROOT"/}"; fi
    fi
done < <(cd "$OUT/gen" && find . -type f -printf '%P\n' | sort)
if [ $check -eq 1 ] && [ $stale -eq 1 ]; then
    echo "the API's generated code is not what its .proto files say: run scripts/gen_protos.sh" >&2
    exit 1
fi
