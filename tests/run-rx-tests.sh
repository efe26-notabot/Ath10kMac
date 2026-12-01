#!/bin/sh
# Focused production RX/DMA and sleep/recovery host regressions.
set -eu
cd "$(dirname "$0")/.."
rx_test_tmp=$(mktemp -d)
trap 'rm -rf "$rx_test_tmp"' EXIT HUP INT TERM
mkdir -p "$rx_test_tmp/IOKit"
cp tests/mock_iolib.h "$rx_test_tmp/IOKit/IOLib.h"
cat > "$rx_test_tmp/IOKit/IOTypes.h" <<'EOF'
#pragma once
#include <cstdint>
using UInt8=uint8_t;
using UInt16=uint16_t;
using UInt32=uint32_t;
using UInt64=uint64_t;
EOF
python3 tests/extract-production.py "$rx_test_tmp/driver_methods.inc"
for target in dma_policy htt_rx_buffers rx_setup rx_refill connection control recovery power runtime_irq rx_reserve dma_radio; do
    "${CXX:-c++}" -std=c++17 "${ATH10K_HOST_TEST_OPT:--O1}" -pthread -Wall -Wextra -Werror \
        -fsanitize=address,undefined -I"$rx_test_tmp" -Isrc/kext \
        "tests/test_${target}.cpp" -o "$rx_test_tmp/$target"
    ASAN_OPTIONS=detect_leaks=0 "$rx_test_tmp/$target"
    echo "RX/recovery regression passed: $target"
done
"${CXX:-c++}" -std=c++17 "${ATH10K_HOST_TEST_OPT:--O1}" -Wall -Wextra -Werror \
    -DATH10K_PAYLOAD_CACHE=0 -fsanitize=address,undefined -I"$rx_test_tmp" -Isrc/kext \
    tests/test_htt_rx_buffers.cpp -o "$rx_test_tmp/htt-rx-uncached"
ASAN_OPTIONS=detect_leaks=0 "$rx_test_tmp/htt-rx-uncached"
echo 'HTT RX host regressions passed; macOS hardware sleep/wake was not exercised.'
