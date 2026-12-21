# Flash the newest cloud build onto the Picco: no compiling, about 30 seconds.
#
#   irm https://raw.githubusercontent.com/harrrylam-cpu/picco-muse-firmware/main-fjunjr/esp32/tools/picco_flash_latest.ps1 | iex
#
# The cloud build has no private settings in it. Your Picco keeps the sync key and
# Muse token in its own memory once you've flashed one build made by picco_all.ps1,
# and Wi-Fi once you've joined it in Settings. Writes the app slot at 0xE0000
# (ota_0) plus an otadata entry selecting ota_0, in ONE esptool session (the
# USB port drops on every reset, so a second step can miss it; erased otadata
# would boot the OEM factory recovery instead).

$ErrorActionPreference = "Stop"
$Base = "https://github.com/harrrylam-cpu/picco-muse-firmware/releases/download/picco-latest"
$Dir  = Join-Path $env:TEMP "picco-latest"
function Step($m) { Write-Host "`n==> $m" -ForegroundColor Cyan }

Step "Downloading the newest build"
New-Item -ItemType Directory -Force -Path $Dir | Out-Null
$bin = Join-Path $Dir "picco-firmware.bin"
Invoke-WebRequest "$Base/picco-firmware.bin" -OutFile $bin -UseBasicParsing
# GitHub serves .sha256 as binary, so PowerShell 5.1's .Content is bytes: save it, read it as text.
$shaFile = Join-Path $Dir "picco-firmware.bin.sha256"
Invoke-WebRequest "$Base/picco-firmware.bin.sha256" -OutFile $shaFile -UseBasicParsing
$want = ((Get-Content $shaFile -Raw).Trim() -split '\s+')[0].ToLower()
$have = (Get-FileHash $bin -Algorithm SHA256).Hash.ToLower()
if ($want -ne $have) { throw "Download is damaged (checksum mismatch). Try again." }
Write-Host ("OK, {0:N1} MB, checksum matches" -f ((Get-Item $bin).Length / 1MB))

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

Step "Flashing the app slot (0xE0000) on $Port"
for ($try = 1; $try -le 3; $try++) {
    # otadata: entry0 seq=1 (slot (1-1)%2 = ota_0), state=valid, crc of seq;
    # entry1 erased. Written in the same esptool session as the app.
    $ota = Join-Path $Dir "otadata.bin"
    python -c "import binascii,struct,sys; seq=1; e=struct.pack('<I20sII',seq,b'',2,binascii.crc32(struct.pack('<I',seq),0xFFFFFFFF)%(1<<32)); open(sys.argv[1],'wb').write(e+b'\xff'*(8192-len(e)))" $ota
    if ($LASTEXITCODE -ne 0) { throw "Could not build otadata.bin" }
    esptool --chip esp32s3 -p $Port -b 921600 write-flash 0x15000 $ota 0xE0000 $bin
    if ($LASTEXITCODE -eq 0) { break }
    if ($try -eq 3) { throw "Flashing failed" }
    Write-Host "Couldn't open $Port. Close any other window showing the Picco's log (Ctrl+])," -ForegroundColor Yellow
    Read-Host "unplug and replug the Picco, then press Enter to try again"
}

Step "Log (Ctrl+] to quit)"
Start-Sleep -Seconds 2
# Not "idf.py monitor": that wants a project build in the current folder. The
# monitor alone just shows the log (no symbol names in backtraces; paste them anyway).
python -m esp_idf_monitor -p $Port -b 115200
