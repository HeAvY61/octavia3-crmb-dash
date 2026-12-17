# Builds the sketch with arduino-cli. With -Port COM3 it also writes it to the board.
# -Config: another arduino-cli.yaml, if the libraries are in a separate folder.
param([string]$Port = '', [string]$Config = '')
$ErrorActionPreference = 'Stop'
$found = Get-Command arduino-cli -ErrorAction SilentlyContinue
$cli = if ($found) { $found.Source } else { 'C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe' }
if (-not (Test-Path $cli)) { throw 'arduino-cli was not found. Install it, or the Arduino IDE.' }
$options = @(); if ($Config) { $options = @('--config-file', $Config) }
$user = (& $cli @options config get directories.user | Out-String).Trim()
$libraries = Join-Path $user 'libraries'
if (-not (Test-Path (Join-Path $libraries 'lvgl'))) { throw "LVGL is not in $libraries. See README.md, Building." }

# LVGL looks for its configuration beside its own folder. Another one is kept as lv_conf.h.bak.
$ours = Join-Path $PSScriptRoot 'lv_conf.h'
$there = Join-Path $libraries 'lv_conf.h'
if ((Test-Path $there) -and (Get-FileHash $there).Hash -ne (Get-FileHash $ours).Hash) {
    if (-not (Test-Path "$there.bak")) { Copy-Item $there "$there.bak" }
}
Copy-Item $ours $there -Force

$fqbn = 'esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,LoopCore=1'
$build = Join-Path (Split-Path $PSScriptRoot -Parent) 'build'
& $cli @options compile --fqbn $fqbn --build-path $build --warnings default $PSScriptRoot
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if ($Port) { & $cli @options upload --fqbn $fqbn --port $Port --input-dir $build $PSScriptRoot; exit $LASTEXITCODE }
