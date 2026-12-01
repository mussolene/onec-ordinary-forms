#!/usr/bin/env bash
# Run an in-process SCOM/FormDocument probe inside the 1C platform process.
set -euo pipefail
if [[ $# -lt 1 || $# -gt 2 || -z "${OOF_PLATFORM_CONTAINER:-}" ]]; then
  echo "Usage: OOF_PLATFORM_CONTAINER=<running-container> [OOF_NATIVE_TRACE=1] [OOF_NATIVE_AUTHORING=1] [OOF_NATIVE_SNAPSHOT=1] $0 <Form.xml|input.epf|input.erf> [out-dir]" >&2
  exit 2
fi
if [[ "$(docker inspect -f '{{.State.Running}}' "$OOF_PLATFORM_CONTAINER" 2>/dev/null || true)" != "true" ]]; then
  echo "OOF_PLATFORM_CONTAINER is not running" >&2
  exit 2
fi
input_abs=$(python3 - "$1" <<'PY_INPUT'
import pathlib, sys
if any(ord(ch) < 32 for ch in sys.argv[1]):
    raise SystemExit("input path must not contain control characters")
p = pathlib.Path(sys.argv[1]).resolve(strict=True)
if not p.is_file():
    raise SystemExit("input must be a regular file")
print(p)
PY_INPUT
)
case "$input_abs" in
  *.xml|*.XML) extension=xml; native_mode=1 ;;
  *.epf|*.EPF) extension=epf; native_mode=0 ;;
  *.erf|*.ERF) extension=erf; native_mode=0 ;;
  *) echo "Input must be Form.xml, EPF or ERF" >&2; exit 2 ;;
esac
out_dir=${2:-scan-output/platform-scom-formdocument-probe}
repo_root=$(cd "$(dirname "$0")/.." && pwd -P)
if ! out_abs=$(python3 - "$repo_root" "$out_dir" <<'PY_PATH'
import pathlib, sys
repo = pathlib.Path(sys.argv[1]).resolve()
scan = repo / "scan-output"
if scan.is_symlink():
    raise SystemExit("scan-output must not be a symbolic link")
if any(ord(ch) < 32 for ch in sys.argv[2]):
    raise SystemExit("output path must not contain control characters")
candidate = pathlib.Path(sys.argv[2])
if not candidate.is_absolute():
    candidate = repo / candidate
if candidate.is_symlink():
    raise SystemExit("output must not be a symbolic link")
resolved = candidate.resolve(strict=False)
try:
    relative = resolved.relative_to(scan)
except ValueError:
    raise SystemExit("output must resolve below scan-output")
if not relative.parts or resolved.exists():
    raise SystemExit("output must be a new directory below scan-output")
print(resolved)
PY_PATH
); then
  exit 2
fi
mkdir -p "$out_abs"
if [[ "$native_mode" -eq 1 ]]; then
  python3 "$repo_root/tools/native_form_xml_commands.py" "$input_abs" "$out_abs/commands.bin" >"$out_abs/xml-input-summary.txt"
  python3 - "$input_abs" "$out_abs/Module.bsl" <<'MODULE'
import pathlib, sys
root = pathlib.Path(sys.argv[1]).with_suffix('')
module = root / 'Module.bsl'
if root.is_symlink() or module.is_symlink():
    raise SystemExit('Module.bsl must not be a symbolic link')
if not module.exists():
    raise SystemExit('Module.bsl sidecar is required; an explicitly empty file is allowed')
content = b''
if module.exists():
    if not module.is_file() or module.stat().st_size > 64 * 1024 * 1024:
        raise SystemExit('invalid Module.bsl')
    module.resolve().relative_to(root.resolve())
    content = module.read_bytes()
text = content.decode('utf-8-sig')
pathlib.Path(sys.argv[2]).write_bytes(b'\xef\xbb\xbf' + text.encode('utf-8'))
MODULE
fi
base=$(docker exec "$OOF_PLATFORM_CONTAINER" mktemp -d /tmp/oof-scom-formdocument-probe.XXXXXX)
trap 'docker exec "$OOF_PLATFORM_CONTAINER" rm -rf -- "$base" >/dev/null 2>&1 || true' EXIT
docker exec "$OOF_PLATFORM_CONTAINER" mkdir -p -- "$base/input" "$base/out/dump" "$base/dbroot" "$base/include/oof/storage"
for file in oof_scom_formdocument_probe.c native_form_runtime.cpp native_form_container.cpp; do
  docker cp "$repo_root/tools/$file" "$OOF_PLATFORM_CONTAINER:$base/$file" >/dev/null
done
docker cp "$repo_root/sidecars/onec-form-native/include/oof/storage/form_bin_container.hpp" "$OOF_PLATFORM_CONTAINER:$base/include/oof/storage/form_bin_container.hpp" >/dev/null
if [[ "$native_mode" -eq 1 ]]; then
  docker cp "$out_abs/commands.bin" "$OOF_PLATFORM_CONTAINER:$base/commands.bin" >/dev/null
  docker cp "$out_abs/Module.bsl" "$OOF_PLATFORM_CONTAINER:$base/Module.bsl" >/dev/null
  docker cp "$repo_root/sidecars/onec-form-native/tests/fixtures/native-validation" "$OOF_PLATFORM_CONTAINER:$base/source" >/dev/null
else
  docker cp "$input_abs" "$OOF_PLATFORM_CONTAINER:$base/input/input.$extension" >/dev/null
fi
set +e
docker exec -e "OOF_NATIVE_TRACE=${OOF_NATIVE_TRACE:-0}" -e "OOF_NATIVE_AUTHORING=${OOF_NATIVE_AUTHORING:-0}" \
  -e "OOF_NATIVE_SNAPSHOT=${OOF_NATIVE_SNAPSHOT:-0}" -i "$OOF_PLATFORM_CONTAINER" sh -s -- "$base" "$extension" "$native_mode" <<'REMOTE'
set -eu
base=$1
extension=$2
native_mode=$3
platform=/opt/1cv8/x86_64/8.5.1.1343
if [ "$native_mode" -eq 1 ] || [ "$OOF_NATIVE_TRACE" = 1 ] || [ "$OOF_NATIVE_AUTHORING" = 1 ] ||
   [ "$OOF_NATIVE_SNAPSHOT" = 1 ]; then
  printf '%s  %s\n' \
    d696135e088a25bf1c88ba9179b4d5673cb4bb072e55f5fc062f4cd1b652aae7 "$platform/frame.so" \
    38a37bf3f00e983ceea91e71d126b92985918df632a8f4bf17b335f3daaf59a1 "$platform/core85.so" \
    416f3d4317a9c18949a4527f1ccc817dc8bf067f87a2414f99a469ca32574523 "$platform/dsgnfrm.so" \
    cb8fe337d9175d3736ea114976b7c7f5042a8a1ce17413db02ddc57b17b18471 "$platform/richui.so" \
    954ce4932a9ed0b958e248934f6e5cda482a1802f6a5204dee123c5ed00577e7 "$platform/1cv8" \
    | sha256sum -c - >"$base/out/native-library-check.txt"
fi
gcc -fexceptions -fPIC -O2 -c "$base/oof_scom_formdocument_probe.c" -o "$base/probe.o"
set --
if [ "$OOF_NATIVE_TRACE" = 1 ]; then set -- -DOOF_TRACE_NATIVE_STREAMS; fi
g++ -shared -fPIC -O2 "$@" "$base/native_form_runtime.cpp" "$base/probe.o" -ldl -o "$base/probe.so"
"$platform/ibcmd" infobase --data="$base/dbroot" --database-path=db create --locale=ru_RU >"$base/out/create.log" 2>&1
if [ "$native_mode" -eq 0 ]; then
  set +e
  create_document=1
  if [ "$OOF_NATIVE_AUTHORING" = 1 ] || [ "$OOF_NATIVE_SNAPSHOT" = 1 ]; then create_document=0; fi
  OOF_PROXY_FORMDOCUMENT_FACTORY=1 OOF_CREATE_FORMDOCUMENT="$create_document" LD_PRELOAD="$base/probe.so" \
    xvfb-run -a timeout 120 "$platform/1cv8" DESIGNER /F "$base/dbroot/db" \
    /DumpExternalDataProcessorOrReportToFiles "$base/out/dump/root.xml" "$base/input/input.$extension" \
    -Format Hierarchical /Out "$base/out/platform-dump.log" -NoTruncate /DisableStartupDialogs \
    >"$base/out/stdout.log" 2>"$base/out/stderr.log"
  code=$?
  if [ "$code" -eq 0 ] && [ "$OOF_NATIVE_AUTHORING" = 1 ] && [ "$OOF_NATIVE_SNAPSHOT" != 1 ]; then
    grep -q '^OOF_NATIVE_AUTHORING_ROOT ' "$base/out/stderr.log" || code=1
  fi
  if [ "$code" -eq 0 ] && [ "$OOF_NATIVE_SNAPSHOT" = 1 ]; then
    grep -q '^OOF_NATIVE_SNAPSHOT_END ' "$base/out/stderr.log" || code=1
  fi
  printf '%s\n' "$code" >"$base/out/code.txt"
  exit "$code"
fi
export OOF_NATIVE_COMMANDS="$base/commands.bin"
set +e
OOF_NATIVE_OUTPUT="$base/out/form.utf8" OOF_PROXY_FORMDOCUMENT_FACTORY=1 OOF_CREATE_FORMDOCUMENT=0 \
  LD_PRELOAD="$base/probe.so" xvfb-run -a timeout 120 "$platform/1cv8" DESIGNER /F "$base/dbroot/db" \
  /CheckConfig /Out "$base/out/platform-build.log" -NoTruncate /DisableStartupDialogs \
  >"$base/out/stdout.log" 2>"$base/out/stderr.log"
code=$?
printf '%s\n' "$code" >"$base/out/code.txt"
if [ "$code" -ne 0 ]; then exit "$code"; fi
set -e
grep -q 'OOF_STANDALONE saved=yes source_bin=no' "$base/out/stderr.log"
test -s "$base/out/form.utf8"
g++ -std=c++20 -O2 -I "$base/include" "$base/native_form_container.cpp" -o "$base/pack"
"$base/pack" "$base/out/form.utf8" "$base/Module.bsl" "$base/out/Form.bin"
mkdir -p "$base/source/root/Forms/NativeForm/Ext" "$base/out/cold"
cp "$base/out/Form.bin" "$base/source/root/Forms/NativeForm/Ext/Form.bin"
set +e
xvfb-run -a timeout 120 "$platform/1cv8" DESIGNER /F "$base/dbroot/db" \
  /LoadExternalDataProcessorOrReportFromFiles "$base/source/root.xml" "$base/result.epf" \
  /Out "$base/out/native-build.log" -NoTruncate /DisableStartupDialogs \
  >"$base/out/native-build-stdout.log" 2>"$base/out/native-build-stderr.log"
code=$?
printf '%s\n' "$code" >"$base/out/native-build-code.txt"
if [ "$code" -ne 0 ]; then exit "$code"; fi
OOF_NATIVE_COLD=1 OOF_PROXY_FORMDOCUMENT_FACTORY=1 OOF_CREATE_FORMDOCUMENT=0 LD_PRELOAD="$base/probe.so" \
  xvfb-run -a timeout 120 "$platform/1cv8" DESIGNER /F "$base/dbroot/db" \
  /DumpExternalDataProcessorOrReportToFiles "$base/out/cold/root.xml" "$base/result.epf" \
  -Format Hierarchical /Out "$base/out/native-cold.log" -NoTruncate /DisableStartupDialogs \
  >"$base/out/native-cold-stdout.log" 2>"$base/out/native-cold-stderr.log"
code=$?
printf '%s\n' "$code" >"$base/out/native-cold-code.txt"
if [ "$code" -eq 0 ]; then
  if ! grep -q 'OOF_NATIVE_XML mode=cold .*verified=yes' "$base/out/native-cold-stderr.log"; then code=1; fi
fi
if [ "$code" -eq 0 ] && [ "$OOF_NATIVE_AUTHORING" = 1 ] && [ "$OOF_NATIVE_SNAPSHOT" != 1 ]; then
  grep -q '^OOF_NATIVE_AUTHORING_ROOT ' "$base/out/native-cold-stderr.log" || code=1
fi
if [ "$code" -eq 0 ] && [ "$OOF_NATIVE_SNAPSHOT" = 1 ]; then
  grep -q '^OOF_NATIVE_SNAPSHOT_END ' "$base/out/native-cold-stderr.log" || code=1
fi
if [ "$code" -eq 0 ]; then
  "$base/pack" --verify-module "$base/out/cold/root/Forms/NativeForm/Ext/Form.bin" "$base/Module.bsl" >"$base/out/module-check.txt" || code=1
fi
exit "$code"
REMOTE
code=$?
set -e
docker cp "$OOF_PLATFORM_CONTAINER:$base/out/." "$out_abs/" >/dev/null
exit "$code"
