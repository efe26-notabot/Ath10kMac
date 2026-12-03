#!/bin/sh
# Production scan/decoder/connection regressions; host mocks, not RF tests.
set -eu
cd "$(dirname "$0")/.."
scan_test_tmp=$(mktemp -d)
trap 'rm -rf "$scan_test_tmp"' EXIT HUP INT TERM
mkdir -p "$scan_test_tmp/IOKit"
cp tests/mock_iolib.h "$scan_test_tmp/IOKit/IOLib.h"
cat > "$scan_test_tmp/IOKit/IOTypes.h" <<'EOF'
#pragma once
#include <cstdint>
using UInt8=uint8_t;
using UInt16=uint16_t;
using UInt32=uint32_t;
using UInt64=uint64_t;
EOF
python3 tests/extract-production.py "$scan_test_tmp/driver_methods.inc"
for target in bss_channels wmi_bss wmi_scan wmi_channels regulatory wmi_reg_caps connection control recovery; do
    "${CXX:-c++}" -std=c++17 "${ATH10K_HOST_TEST_OPT:--O1}" -pthread -Wall -Wextra -Werror \
        -fsanitize=address,undefined -I"$scan_test_tmp" -Isrc/kext \
        "tests/test_${target}.cpp" -o "$scan_test_tmp/$target"
    ASAN_OPTIONS=detect_leaks=0 "$scan_test_tmp/$target"
    echo "Scan regression passed: $target"
done
echo 'Scan host regressions passed; physical 5 GHz reception was not exercised.'
