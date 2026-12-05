param(
    [ValidateSet('n16r8_psram')]
    [string]$Profile = 'n16r8_psram',
    [Parameter(Mandatory=$true)]
    [ValidateSet('st7735', 'st7789')]
    [string]$Screen,
    [switch]$TestOnly
)
$ErrorActionPreference = 'Stop'
$screenProject = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$screenConfig = Join-Path $screenProject "build\$Profile\sdkconfig"
if (-not (Test-Path -LiteralPath $screenConfig)) {
    throw 'Build once to generate sdkconfig, then select the screen.'
}
$screenBackup = Join-Path $screenProject "build\$Profile\sdkconfig.before-screen-change"
if (-not (Test-Path -LiteralPath $screenBackup)) {
    Copy-Item -LiteralPath $screenConfig -Destination $screenBackup
}
$smallScreen = $Screen -eq 'st7735'
$screenValues = [ordered]@{
    CAMERA_HEADLESS_UI = 'n'
    CAMERA_PREVIEW_QQVGA = 'n'
    CAMERA_PREVIEW_QVGA = $(if ($smallScreen) {'y'} else {'n'})
    CAMERA_PREVIEW_VGA = 'n'
    CAMERA_PREVIEW_HVGA = $(if ($smallScreen) {'n'} else {'y'})
    CAMERA_LCD_ST7735 = $(if ($smallScreen) {'y'} else {'n'})
    CAMERA_LCD_ST7789 = $(if ($smallScreen) {'n'} else {'y'})
    CAMERA_LCD_CLOCK_MHZ = $(if ($smallScreen) {'5'} else {'40'})
    CAMERA_LCD_ROTATE_180 = $(if ($smallScreen) {'n'} else {'y'})
    CAMERA_LCD_BGR = $(if ($smallScreen) {'y'} else {'n'})
    CAMERA_LCD_INVERT = $(if ($smallScreen) {'n'} else {'y'})
    CAMERA_LCD_MIRROR_X = 'y'
    CAMERA_LCD_MIRROR_Y = 'n'
    CAMERA_LCD_X_GAP = $(if ($smallScreen) {'1'} else {'0'})
    CAMERA_LCD_Y_GAP = $(if ($smallScreen) {'2'} else {'0'})
    CAMERA_LCD_TEST_ONLY = $(if ($TestOnly) {'y'} else {'n'})
}
$screenLines = @(Get-Content -LiteralPath $screenConfig | Where-Object {
    $screenLine = $_
    -not @($screenValues.Keys | Where-Object { $screenLine -match ('^(# )?CONFIG_' + $_ + '(=| is not set$)') }).Count
})
foreach ($screenKey in $screenValues.Keys) {
    $screenValue = $screenValues[$screenKey]
    $screenLines += $(if ($screenValue -eq 'n') { "# CONFIG_$screenKey is not set" } else { "CONFIG_$screenKey=$screenValue" })
}
[System.IO.File]::WriteAllLines($screenConfig, $screenLines, (New-Object System.Text.UTF8Encoding($false)))
Write-Host "Selected $Screen for $Profile; test-only=$([bool]$TestOnly). Build and flash the same profile next."
if ($smallScreen) { Write-Host 'ST7735 module offsets/colors vary. Initial landscape gap is 1,2; SPI is 5 MHz.' }
