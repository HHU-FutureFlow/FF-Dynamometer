#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
FW_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
cd "${FW_DIR}"

mkdir -p build

run_test() {
  local name="$1"
  shift
  local exe="build/${name}"
  echo "[BUILD] ${name}"
  gcc -std=c11 -Wall -Wextra -Werror "$@" -o "${exe}"
  echo "[RUN]   ${name}"
  "./${exe}"
}

run_test test_crc_layout        -ICommon/Inc tests/test_crc_layout.c Common/Src/fw_crc.c
run_test test_bl_ota            -ICommon/Inc -IBootloader/Inc tests/test_bl_ota.c Bootloader/Src/bl_ota.c Common/Src/fw_crc.c
run_test test_config_and_logger -DHOST_TEST -ICommon/Inc -IApp/Inc tests/test_config_and_logger.c App/Src/config_store.c App/Src/hist_logger.c Common/Src/fw_crc.c
run_test test_meter_engine      -DHOST_TEST -ICommon/Inc -IApp/Inc tests/test_meter_engine.c App/Src/meter_engine.c
run_test test_key_input         -DHOST_TEST -IApp/Inc tests/test_key_input.c App/Src/key_input.c
run_test test_ui_format         -DUI_HOST_TEST -ICommon/Inc -IApp/Inc tests/test_ui_format.c App/Src/ui_frme.c
run_test test_buzzer            -DHOST_TEST -IApp/Inc tests/test_buzzer.c App/Src/buzzer.c
run_test test_usb_proto         -DHOST_TEST -ICommon/Inc -IApp/Inc tests/test_usb_proto.c App/Src/usb_proto.c App/Src/config_store.c App/Src/hist_logger.c Common/Src/fw_crc.c

echo "ALL 8 HOST TEST SUITES PASSED"
