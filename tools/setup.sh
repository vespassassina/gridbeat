#!/bin/bash
# One-time setup: submodule, Python packages, git hook, and the pinned chip toolchain. macOS and Linux.
set -euo pipefail
cd "$(dirname "$0")/.."
git config core.hooksPath .githooks
git submodule update --init --recursive
python3 -m venv .venv
.venv/bin/pip install -q pillow numpy mido python-rtmidi pyusb libusb-package

if [ "$(uname)" = Darwin ]; then   # the simulator's text shaping needs libfribidi
  brew fetch -q fribidi
  tmp=$(mktemp -d)
  tar -xf "$(brew --cache fribidi)" -C "$tmp"
  mkdir -p .venv/lib/native
  cp "$tmp"/fribidi/*/lib/libfribidi.0.dylib .venv/lib/native/
  ln -sf libfribidi.0.dylib .venv/lib/native/libfribidi.dylib
  rm -rf "$tmp"
fi

tc=jieli-linux-toolchains-20260730.1
if [ ! -d .toolchain/jieli/$tc ]; then
  mkdir -p .toolchain/jieli
  curl -fL -o .toolchain/$tc.tar.xz https://jl-update.oss-cn-shenzhen.aliyuncs.com/$tc.tar.xz
  echo "a1545cddbc451a06bac43eb5cd96d831470c42a97c5c0b1f98879a20fc7647bd  .toolchain/$tc.tar.xz" | shasum -a 256 -c -
  tar -xf .toolchain/$tc.tar.xz -C .toolchain/jieli
  ln -sfn $tc .toolchain/jieli/toolchain
  rm .toolchain/$tc.tar.xz
fi

sdk=.toolchain/ac79-sdk
if [ ! -d $sdk ]; then             # only the three files packaging needs
  git clone --filter=blob:none --no-checkout --branch AC79NN_SDK_V1.2.1_2023-12-13 \
    https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK.git $sdk
  git -C $sdk sparse-checkout set --no-cone /cpu/wl82/tools/uboot.boot /cpu/wl82/tools/cfg_tool.bin \
    /cpu/wl82/tools/cfg/eq_cfg_hw.bin
  git -C $sdk checkout -q d179b4484759423312073f5fbb232501aa491047
fi
echo "Ready. Device builds also need docker or podman."
