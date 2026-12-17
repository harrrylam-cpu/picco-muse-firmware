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

# 3. Personal settings: asked once, kept only on this PC (git ignores the file).
#    Delete esp32\devices\sdkconfig.picco-local to answer again.
Set-Location "$Repo\esp32"
$local = "devices\sdkconfig.picco-local"
function Q($v) { '"' + ($v -replace '\\', '\\' -replace '"', '\"') + '"' }
if (-not (Test-Path $local)) {
    Step "One-time personal setup (saved only on this PC, never uploaded)"
    $b = New-Object byte[] 16
    [Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($b)
    $key = ($b | ForEach-Object { $_.ToString("x2") }) -join ""
    $ssid = Read-Host "Wi-Fi name for the Picco (Enter to skip)"
    $pass = if ($ssid) { Read-Host "Wi-Fi password" } else { "" }
    $muse = Read-Host "Muse SDK token, mgst_... from gadgets.muse.ai (Enter to skip)"
    $lines = @("# Private Picco settings. Never commit this file.", "CONFIG_PICCO_SYNC_TOKEN=$(Q $key)")
    if ($ssid) { $lines += "CONFIG_HOMEHUB_WIFI_SSID=$(Q $ssid)"; $lines += "CONFIG_HOMEHUB_WIFI_PASSWORD=$(Q $pass)" }
    if ($muse) { $lines += "CONFIG_GADGET_SDK_TOKEN=$(Q $muse.Trim())" }
    Set-Content -Path $local -Value $lines -Encoding ascii
    Write-Host ""
    Write-Host "Your Picco's key:  $key" -ForegroundColor Yellow
    Write-Host "Add it to your Apps Script once: Project Settings (gear) > Script Properties >"
    Write-Host "Add property  PICCO_SYNC_TOKEN  =  the key above  > Save. No redeploy needed."
    Write-Host "(It's also saved in $Repo\esp32\$local)"
    Read-Host "Press Enter to continue building"
}

# 4. Build
$cfg = "build-boox-picco\sdkconfig"
if (Test-Path $cfg) {
    $built = (Get-Item $cfg).LastWriteTime
    if ((Get-Item "devices\sdkconfig.boox-picco").LastWriteTime -gt $built -or (Get-Item $local).LastWriteTime -gt $built) {
        Write-Host "Picco settings changed: regenerating the build config"
        Remove-Item $cfg
    }
}
Step "Building (the first build takes a while; later ones are quick)"
idf.py -B build-boox-picco -DIDF_TARGET=esp32s3 "-DSDKCONFIG=$cfg" `
    "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;devices/sdkconfig.muse;devices/sdkconfig.boox-picco;devices/sdkconfig.picco-local" build
if ($LASTEXITCODE -ne 0) { throw "Build failed (see the errors above)" }

# 5. Find the Picco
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

# 6. Flash the app slot only
Step "Flashing the app slot (0xE0000)"
for ($try = 1; $try -le 3; $try++) {
    esptool --chip esp32s3 -p $Port -b 921600 write-flash 0xE0000 build-boox-picco\muse-gadget.bin
    if ($LASTEXITCODE -eq 0) { break }
    if ($try -eq 3) { throw "Flashing failed" }
    Write-Host "Couldn't open $Port. Close any other window showing the Picco's log (Ctrl+])," -ForegroundColor Yellow
    Read-Host "unplug and replug the Picco, then press Enter to try again"
}

# 7. Log
Step "Log (Ctrl+] to quit)"
Start-Sleep -Seconds 2
idf.py -B build-boox-picco -p $Port monitor
