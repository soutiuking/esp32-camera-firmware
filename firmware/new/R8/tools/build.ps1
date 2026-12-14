param(
    [ValidateSet('n16r8_psram')]
    [string]$Profile = 'n16r8_psram',
    [ValidateSet('build', 'menuconfig', 'flash', 'monitor', 'size')]
    [string]$Action = 'build',
    [string]$Port = '',
    [switch]$KeyTest
)

$ErrorActionPreference = 'Stop'
$projectPath = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
# Use the actual ASCII project when invoked through the old Chinese directory entry.
$projectEntry = Get-Item -LiteralPath $projectPath
if ($projectEntry.LinkType -eq 'Junction') { $projectPath = [string]$projectEntry.Target }
$env:PYTHONUTF8 = '1'
$env:PYTHONIOENCODING = 'utf-8'

# Prefer an already activated ESP-IDF shell. On this workstation EIM also
# exposes the activation settings without changing its global selection.
if (-not $env:IDF_PATH) {
    $eimConfig = 'C:\Espressif\tools\eim_idf.json'
    if (-not (Test-Path -LiteralPath $eimConfig)) {
        throw 'Open an ESP-IDF 5.4.4 PowerShell terminal first (IDF_PATH is not set).'
    }
    $installations = Get-Content -LiteralPath $eimConfig -Raw | ConvertFrom-Json
    $installation = $installations.idfInstalled | Where-Object { $_.id -eq $installations.idfSelectedId } | Select-Object -First 1
    if (-not $installation) { throw 'No selected EIM installation found.' }
    $originalPath = $env:PATH
    $settings = & $installation.activationScript -e 6>&1
    foreach ($setting in $settings) {
        if ([string]$setting -match '^([A-Z][A-Z0-9_]*)=(.*)$') {
            $settingName = $Matches[1]
            $settingValue = $Matches[2]
            if ($settingName -eq 'PATH') { $settingValue = $settingValue + ';' + $originalPath }
            if ($settingName -ne 'SYSTEM_PATH') { Set-Item -LiteralPath "Env:$settingName" -Value $settingValue }
        }
    }
}

$idfPython = if ($env:IDF_PYTHON_ENV_PATH) {
    Join-Path $env:IDF_PYTHON_ENV_PATH 'Scripts\python.exe'
} else { (Get-Command python).Source }
$idfScript = Join-Path $env:IDF_PATH 'tools\idf.py'
if (-not (Test-Path -LiteralPath $idfScript)) { throw 'ESP-IDF tools/idf.py not found.' }

# ESP-IDF resolves junctions back to their Unicode paths. Stage a source copy
# in an ASCII directory instead; always edit the original project, not this copy.
$buildProject = $projectPath
if ($projectPath -match '[^\x00-\x7F]') {
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try { $digest = $sha.ComputeHash([System.Text.Encoding]::UTF8.GetBytes($projectPath)) }
    finally { $sha.Dispose() }
    $suffix = ([BitConverter]::ToString($digest) -replace '-', '').Substring(0, 12).ToLowerInvariant()
    $aliasParent = Join-Path $env:LOCALAPPDATA 'esp32-camera-build'
    New-Item -ItemType Directory -Path $aliasParent -Force | Out-Null
    $buildProject = Join-Path $aliasParent "source-$suffix"
    New-Item -ItemType Directory -Path $buildProject -Force | Out-Null
    foreach ($sourceFile in (Get-ChildItem -LiteralPath $projectPath -File)) {
        if ($sourceFile.Name -eq 'CMakeLists.txt' -or $sourceFile.Name -eq 'partitions.csv' -or
            $sourceFile.Name -eq 'dependencies.lock' -or $sourceFile.Name -like 'sdkconfig.defaults*') {
            Copy-Item -LiteralPath $sourceFile.FullName -Destination $buildProject -Force
        }
    }
    if (-not (Test-Path -LiteralPath (Join-Path $buildProject 'managed_components'))) {
        $componentCache = Join-Path $projectPath 'managed_components'
        if (Test-Path -LiteralPath $componentCache) { Copy-Item -LiteralPath $componentCache -Destination $buildProject -Recurse -Force }
    }
    foreach ($sourceFolder in @('main', 'components')) {
        $folder = Join-Path $projectPath $sourceFolder
        if (Test-Path -LiteralPath $folder) {
            Copy-Item -LiteralPath $folder -Destination $buildProject -Recurse -Force
        }
    }
}

$buildName = if ($KeyTest) { "${Profile}_key_test" } else { $Profile }
$buildDir = Join-Path $buildProject "build\$buildName"
New-Item -ItemType Directory -Path $buildDir -Force | Out-Null
$configFile = Join-Path $buildDir 'sdkconfig'
$outputDir = Join-Path $projectPath "build\$buildName"
$savedConfig = Join-Path $outputDir 'sdkconfig'
if ($buildProject -ne $projectPath -and (Test-Path -LiteralPath $savedConfig)) {
    Copy-Item -LiteralPath $savedConfig -Destination $configFile -Force
}
$defaults = "sdkconfig.defaults;sdkconfig.defaults.$Profile"
if ($KeyTest) { $defaults += ';sdkconfig.defaults.key_test' }
$cmakeConfigFile = $configFile.Replace('\', '/')
$idfArguments = @('-C', $buildProject, '-B', $buildDir,
    '-D', 'IDF_TARGET=esp32s3', '-D', "SDKCONFIG=$cmakeConfigFile",
    '-D', "CAMERA_EXPECTED_PROFILE=$Profile",
    '-D', "SDKCONFIG_DEFAULTS=$defaults")
if ($Port) { $idfArguments += @('-p', $Port) }
if ($Action -eq 'flash' -and -not $Port) { throw 'Specify -Port COMx when flashing.' }
# A copied sdkconfig can be older than generated headers. Regenerate explicitly
# so new component Kconfig/defaults and saved configuration cannot diverge.
& $idfPython $idfScript @idfArguments reconfigure
if ($LASTEXITCODE -ne 0) { throw 'ESP-IDF configuration failed.' }
$idfArguments += $Action
Write-Host "Profile: $Profile; action: $Action; project: $buildProject"
& $idfPython $idfScript @idfArguments
if ($LASTEXITCODE -ne 0) { throw "ESP-IDF $Action failed ($LASTEXITCODE)." }

if ($buildProject -ne $projectPath) {
    New-Item -ItemType Directory -Path $outputDir -Force | Out-Null
    foreach ($relativeOutput in @('esp32s3_camera.bin', 'esp32s3_camera.elf',
                                  'esp32s3_camera.map', 'flash_args', 'flasher_args.json',
                                  'bootloader\bootloader.bin', 'partition_table\partition-table.bin')) {
        $builtFile = Join-Path $buildDir $relativeOutput
        if (Test-Path -LiteralPath $builtFile) {
            $destinationFile = Join-Path $outputDir $relativeOutput
            New-Item -ItemType Directory -Path (Split-Path -Parent $destinationFile) -Force | Out-Null
            Copy-Item -LiteralPath $builtFile -Destination $destinationFile -Force
        }
    }
    $lockFile = Join-Path $buildProject 'dependencies.lock'
    if (Test-Path -LiteralPath $lockFile) {
        Copy-Item -LiteralPath $lockFile -Destination (Join-Path $projectPath 'dependencies.lock') -Force
    }
    Write-Host "Build outputs / configuration copied to $outputDir"
}
