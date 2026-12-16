# One command: get the latest code, build it, flash the Picco's app slot, show the log.
#
#   irm https://raw.githubusercontent.com/harrrylam-cpu/picco-muse-firmware/main-fjunjr/esp32/tools/picco_all.ps1 | iex
#
# Needs Git and ESP-IDF v6.0.3 at C:\esp\idf (tools in C:\esp\tools), as set up before.
# Writes ONLY the app slot at 0xE0000: the Boox bootloader and recovery stay untouched.
# Plug the Picco in by USB-C first. Ctrl+] closes the log at the end.

$ErrorActionPreference = "Stop"
$Repo    = if ($env:PICCO_REPO)   { $env:PICCO_REPO }   else { "$HOME\picco-muse-firmware" }
$Branch  = if ($env:PICCO_BRANCH) { $env:PICCO_BRANCH } else { "main-fjunjr" }
$Url     = "https://github.com/harrrylam-cpu/picco-muse-firmware.git"
$IdfPath = "C:\esp\idf"

function Step($m) { Write-Host "`n==> $m" -ForegroundColor Cyan }

# 1. Code
if (-not (Test-Path "$Repo\.git")) {
    Step "Cloning $Branch into $Repo"
    git clone -b $Branch $Url $Repo
} else {
    Step "Updating $Repo ($Branch)"
    git -C $Repo fetch origin $Branch
    git -C $Repo checkout $Branch
    git -C $Repo merge --ff-only "origin/$Branch"
}
if ($LASTEXITCODE -ne 0) { throw "git failed" }

# 2. ESP-IDF environment
Step "Loading ESP-IDF"
$env:IDF_TOOLS_PATH = "C:\esp\tools"
. "$IdfPath\export.ps1" | Out-Null

# 3. Build
Set-Location "$Repo\esp32"
$cfg = "build-boox-picco\sdkconfig"
if ((Test-Path $cfg) -and ((Get-Item "devices\sdkconfig.boox-picco").LastWriteTime -gt (Get-Item $cfg).LastWriteTime)) {
    Write-Host "Picco settings changed: regenerating the build config"
    Remove-Item $cfg
}
Step "Building (the first build takes a while; later ones are quick)"
idf.py -B build-boox-picco -DIDF_TARGET=esp32s3 "-DSDKCONFIG=$cfg" `
    "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;devices/sdkconfig.muse;devices/sdkconfig.boox-picco" build
if ($LASTEXITCODE -ne 0) { throw "Build failed (see the errors above)" }

# 4. Find the Picco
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
Write-Host "Found it on $Port"

# 5. Flash the app slot only
Step "Flashing the app slot (0xE0000)"
esptool --chip esp32s3 -p $Port -b 921600 write-flash 0xE0000 build-boox-picco\muse-gadget.bin
if ($LASTEXITCODE -ne 0) { throw "Flashing failed" }

# 6. Log
Step "Log (Ctrl+] to quit)"
Start-Sleep -Seconds 2
idf.py -B build-boox-picco -p $Port monitor
