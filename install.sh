#!/bin/bash
# 사용법: ./install.sh [keyswap] [gesturebtn]   (인자 없으면 둘 다)
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
command -v clang >/dev/null || { echo "Xcode Command Line Tools 가 필요합니다: xcode-select --install"; exit 1; }
targets=("$@"); [ ${#targets[@]} -eq 0 ] && targets=(keyswap gesturebtn)
for t in "${targets[@]}"; do
  case "$t" in
    keyswap)    "$DIR/keyswap/keyswapctl" install ;;
    gesturebtn) "$DIR/gesturebtn/gesturebtnctl" install ;;
    *) echo "알 수 없는 항목: $t (keyswap | gesturebtn)"; exit 2 ;;
  esac
done
