#!/bin/bash
# Builds Gridbeat with fm1-base. `./build.sh` makes app/build/gridbeat.fwsc, `./build.sh --host` the simulator.
# Run tools/setup.sh once first.
cd "$(dirname "$0")" || exit 1
root=$PWD
[ -x .venv/bin/python ] || { echo "No .venv. Run tools/setup.sh first."; exit 1; }
export PATH="$root/.venv/bin:$PATH" DYLD_LIBRARY_PATH="$root/.venv/lib/native"
export JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$root/.toolchain/jieli/toolchain}"
export AC79_SDK="${AC79_SDK:-$root/.toolchain/ac79-sdk}"
command -v docker >/dev/null || export PATH="$PATH:$root/tools/podman"
export JIELI_DOCKER_IMAGE="${JIELI_DOCKER_IMAGE:-gcr.io/distroless/cc-debian13:debug-nonroot@sha256:c366020d90478ea2a9deee4bc99aac7517a43728d717cf3b5e1c9b61a996b68f}"
log=$(mktemp)
trap 'rm -f "$log"' EXIT
(cd base && "$root/.venv/bin/python" tools/build.py "$root/app" "$@") 2>&1 | tee "$log"
status=${PIPESTATUS[0]}
# the compiler can read the wrong value here on the device, so such a build is not handed out
if grep -q "64-bit multiplies inlined beside loads" "$log"; then
  rm -f app/build/*.fwsc
  echo "Build refused: 64-bit multiply inlined beside a load."
  exit 1
fi
exit "$status"
