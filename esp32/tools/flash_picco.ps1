# Flash the Picco app slot only (ota_0 at 0xE0000), then open the log.
#
# Do NOT use `idf.py flash` or `idf.py app-flash` for the Picco: the retail
# partition table lists `safeboot` (factory) first, so IDF writes the app to
# 0x20000 and wipes Boox recovery (the 2 MB image overflows its 768 KB slot).
# `idf.py flash` would also replace the vendor bootloader and partition table.
#
# Usage (from the esp32 folder, after `. C:\esp\idf\export.ps1`):
#   .\tools\flash_picco.ps1            # auto-detects the port
#   .\tools\flash_picco.ps1 -Port COM3
param(
    [string]$Port = "",
    [string]$Build = "build-boox-picco",
    [switch]$NoMonitor
)
$ErrorActionPreference = "Stop"

$bin = Join-Path $Build "muse-gadget.bin"
if (-not (Test-Path $bin)) { throw "No $bin. Build first." }

if (-not $Port) {
    $dev = Get-PnpDevice -PresentOnly -Class Ports -ErrorAction SilentlyContinue |
        Where-Object { $_.InstanceId -match "VID_303A" } | Select-Object -First 1
    if (-not $dev -or $dev.FriendlyName -notmatch "\((COM\d+)\)") {
        throw "No ESP32-S3 USB port found. Plug the Picco in (hold Power if it is asleep) or pass -Port COMn."
    }
    $Port = $Matches[1]
}

Write-Host "Writing $bin to the app slot (0xE0000) on $Port ..."
esptool --chip esp32s3 -p $Port -b 921600 write-flash 0xE0000 $bin
if ($LASTEXITCODE -ne 0) { throw "esptool failed" }

if (-not $NoMonitor) {
    Start-Sleep -Seconds 2
    idf.py -B $Build -p $Port monitor
}
