#!/bin/bash
# 사용법: ./uninstall.sh [keyswap] [gesturebtn]   (인자 없으면 둘 다)
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
targets=("$@"); [ ${#targets[@]} -eq 0 ] && targets=(keyswap gesturebtn)
for t in "${targets[@]}"; do
  case "$t" in
    keyswap)    "$DIR/keyswap/keyswapctl" uninstall ;;
    gesturebtn) "$DIR/gesturebtn/gesturebtnctl" uninstall ;;
    *) echo "알 수 없는 항목: $t"; exit 2 ;;
  esac
done
