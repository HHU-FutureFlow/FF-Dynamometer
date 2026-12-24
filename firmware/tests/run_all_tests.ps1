$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force -Path build | Out-Null

$tests = @(
    @{ Name = "test_crc_layout"; Src = @("tests/test_crc_layout.c", "Common/Src/fw_crc.c"); Flags = @("-ICommon/Inc") },
    @{ Name = "test_bl_ota"; Src = @("tests/test_bl_ota.c", "Bootloader/Src/bl_ota.c", "Common/Src/fw_crc.c"); Flags = @("-ICommon/Inc", "-IBootloader/Inc") },
    @{ Name = "test_config_and_logger"; Src = @("tests/test_config_and_logger.c", "App/Src/config_store.c", "App/Src/hist_logger.c", "Common/Src/fw_crc.c"); Flags = @("-DHOST_TEST", "-ICommon/Inc", "-IApp/Inc") },
    @{ Name = "test_meter_engine"; Src = @("tests/test_meter_engine.c", "App/Src/meter_engine.c"); Flags = @("-DHOST_TEST", "-ICommon/Inc", "-IApp/Inc") },
    @{ Name = "test_key_input"; Src = @("tests/test_key_input.c", "App/Src/key_input.c"); Flags = @("-DHOST_TEST", "-IApp/Inc") },
    @{ Name = "test_ui_format"; Src = @("tests/test_ui_format.c", "App/Src/ui_frme.c"); Flags = @("-DUI_HOST_TEST", "-ICommon/Inc", "-IApp/Inc") },
    @{ Name = "test_buzzer"; Src = @("tests/test_buzzer.c", "App/Src/buzzer.c"); Flags = @("-DHOST_TEST", "-IApp/Inc") },
    @{ Name = "test_usb_proto"; Src = @("tests/test_usb_proto.c", "App/Src/usb_proto.c", "App/Src/config_store.c", "App/Src/hist_logger.c", "Common/Src/fw_crc.c"); Flags = @("-DHOST_TEST", "-ICommon/Inc", "-IApp/Inc") }
)

foreach ($t in $tests) {
    $exe = "build/$($t.Name).exe"
    & gcc -std=c11 -Wall -Wextra -Werror @($t.Flags) @($t.Src) -o $exe
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $exe
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
Write-Host "ALL $($tests.Count) HOST TEST SUITES PASSED"
