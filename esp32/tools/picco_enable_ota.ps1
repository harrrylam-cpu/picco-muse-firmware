# ONE TIME: give the Picco a second app slot so it can update itself over Wi-Fi.
#
#   irm https://raw.githubusercontent.com/harrrylam-cpu/picco-muse-firmware/main-fjunjr/esp32/tools/picco_enable_ota.ps1 | iex
#
# Writes only the 3 KB partition table at 0x8000. The bootloader, your settings
# (NVS), Boox's safeboot recovery and the firmware at 0xE0000 stay as they are,
# and the firmware keeps booting. The current table is saved first, and your
# full backup (boox_picco_stock_backup.bin) still restores everything.

$ErrorActionPreference = "Stop"
$Base   = "https://github.com/harrrylam-cpu/picco-muse-firmware/releases/download/picco-latest"
$Dir    = Join-Path $HOME "picco-ota"
$Backup = Join-Path $HOME "Desktop\boox_picco_stock_backup.bin"
function Step($m) { Write-Host "`n==> $m" -ForegroundColor Cyan }

if (-not (Test-Path $Backup)) {
    Write-Host "No full backup at $Backup." -ForegroundColor Yellow
    if ((Read-Host "Continue anyway? (yes/no)") -ne "yes") { return }
}

Step "Downloading the two-slot partition table"
New-Item -ItemType Directory -Force -Path $Dir | Out-Null
$new = Join-Path $Dir "picco-partition-table.bin"
Invoke-WebRequest "$Base/picco-partition-table.bin" -OutFile $new -UseBasicParsing
$shaFile = Join-Path $Dir "picco-partition-table.bin.sha256"
Invoke-WebRequest "$Base/picco-partition-table.bin.sha256" -OutFile $shaFile -UseBasicParsing
$want = ((Get-Content $shaFile -Raw).Trim() -split '\s+')[0].ToLower()
if ((Get-FileHash $new -Algorithm SHA256).Hash.ToLower() -ne $want) { throw "Download damaged (checksum). Try again." }

Step "Loading esptool"
$env:IDF_TOOLS_PATH = "C:\esp\tools"
. "C:\esp\idf\export.ps1" | Out-Null

Step "Looking for the Picco on USB"
$Port = $null
for ($i = 0; $i -lt 30 -and -not $Port; $i++) {
    $dev = Get-PnpDevice -PresentOnly -Class Ports -ErrorAction SilentlyContinue |
        Where-Object { $_.InstanceId -match "VID_303A" -and $_.FriendlyName -match "\((COM\d+)\)" } |
        Select-Object -First 1
    if ($dev) { $Port = $Matches[1] } else {
        if ($i -eq 0) { Write-Host "Not found yet. Plug it in, or press Power if it's asleep..." }
        Start-Sleep -Seconds 2
    }
}
if (-not $Port) { throw "No Picco found on USB." }

Step "Saving the current table"
$old = Join-Path $Dir "partition-table-before-ota.bin"
esptool --chip esp32s3 -p $Port -b 921600 read-flash 0x8000 0x1000 $old
if ($LASTEXITCODE -ne 0) { throw "Couldn't read the current table; nothing was changed." }
Write-Host "Saved to $old"

Step "Writing the two-slot table"
esptool --chip esp32s3 -p $Port -b 921600 write-flash 0x8000 $new
if ($LASTEXITCODE -ne 0) {
    Write-Host "Writing failed. To put the old table back:" -ForegroundColor Yellow
    Write-Host "  esptool --chip esp32s3 -p $Port write-flash 0x8000 `"$old`""
    throw "Partition table not written"
}

Write-Host ""
Write-Host "Done. The Picco restarts on its current firmware." -ForegroundColor Green
Write-Host "From now on: Connect > Updates installs new builds over Wi-Fi, and it also"
Write-Host "updates by itself during its hourly wake while asleep."
Write-Host ""
Write-Host "To undo: esptool --chip esp32s3 -p $Port write-flash 0x8000 `"$old`""
