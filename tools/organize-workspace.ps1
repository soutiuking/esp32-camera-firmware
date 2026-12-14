param([string]$HubPath = 'D:\esp32相机')
$ErrorActionPreference = 'Stop'
$repository = [IO.Path]::GetFullPath((Split-Path -Parent $PSScriptRoot))
$hubRoot = [IO.Path]::GetFullPath((Resolve-Path -LiteralPath $HubPath).Path)
if ($hubRoot -eq $repository -or $hubRoot.StartsWith($repository + '\',[StringComparison]::OrdinalIgnoreCase)) {
    throw 'The navigation folder must be separate from the source repository.'
}
$firmwareFolder = Join-Path $hubRoot '01-固件工程'
$toolsFolder = Join-Path $hubRoot '02-电脑工具'
$historyFolder = Join-Path $hubRoot '04-历史归档'
$cacheFolder = Join-Path $hubRoot '90-本地缓存'
foreach ($folder in @($firmwareFolder,$toolsFolder,$historyFolder,$cacheFolder)) {
    New-Item -ItemType Directory -Path $folder -Force | Out-Null
}
$recordPath = Join-Path $historyFolder '整理记录.json'
$records = @()
if (Test-Path -LiteralPath $recordPath) {
    $records = @((Get-Content -LiteralPath $recordPath -Raw -Encoding utf8 | ConvertFrom-Json).moves)
}
function Save-Records {
    @{sourceRepository=$repository;hub=$hubRoot;moves=@($script:records)} |
        ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $recordPath -Encoding utf8
}
function Move-LocalOriginal([string]$Name,[string]$Category) {
    $source = [IO.Path]::GetFullPath((Join-Path $hubRoot $Name))
    $destination = [IO.Path]::GetFullPath((Join-Path (Join-Path $historyFolder $Category) $Name))
    if ($Category -eq 'cache') { $destination = [IO.Path]::GetFullPath((Join-Path $cacheFolder $Name)) }
    # Native PowerShell only. Verify both absolute paths before any directory move.
    foreach ($checked in @($source,$destination)) {
        if (-not $checked.StartsWith($hubRoot + '\',[StringComparison]::OrdinalIgnoreCase)) { throw "Move outside navigation folder: $checked" }
    }
    if (@($script:records | Where-Object { $_.source -eq $source }).Count) { return }
    $item = Get-Item -LiteralPath $source -Force -ErrorAction SilentlyContinue
    if (-not $item) { return }
    if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Refusing to move a directory link: $source" }
    if (Test-Path -LiteralPath $destination) { throw "Archive destination already exists: $destination" }
    New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
    Move-Item -LiteralPath $source -Destination $destination
    $script:records += @{source=$source;destination=$destination}
    Save-Records
}
foreach ($name in @('simulator','sd-card-manager','serial-flasher','camera-lab-plugin','archive','research')) {
    Move-LocalOriginal $name '整理前副本'
}
foreach ($name in @('摄像头2.8V上拉修正版_N16R2_20261130','相机排查与读卡工具_20261130','新板固件_已同步IIC与SD_20261130',
                    'ESP32相机_离线烧录包_20261129','SD读卡诊断_N16R2_20261130',
                    '相机排查与读卡工具_20261130.zip','新板固件_已同步IIC与SD_20261130.zip',
                    'ESP32相机_离线烧录包_20261129.zip','serial-flasher.zip')) {
    Move-LocalOriginal $name '历史发行包'
}
foreach ($name in @('20250415122445894429696.pdf','复盘.docx','引脚核对与待确认方案.md','BOM_Board1_PCB1_2026-11-18.xlsx',
                    'esp32相机.epro','esp相机.pdf','esp相机2.pdf','esp相机2-page1.png','VSCode编译说明.md',
                    '打开R2工程.code-workspace','打开R8工程.code-workspace','open-r2-vscode.cmd','open-r8-vscode.cmd','README.md')) {
    Move-LocalOriginal $name '原始根目录资料'
}
Move-LocalOriginal 'tmp' 'cache'
function Ensure-ProjectLink([string]$Path,[string]$Target) {
    $fullTarget = [IO.Path]::GetFullPath((Resolve-Path -LiteralPath $Target).Path)
    if (-not $fullTarget.StartsWith($repository + '\',[StringComparison]::OrdinalIgnoreCase) -and
        -not $fullTarget.StartsWith($hubRoot + '\',[StringComparison]::OrdinalIgnoreCase)) { throw "Unexpected link target: $fullTarget" }
    $entry = Get-Item -LiteralPath $Path -Force -ErrorAction SilentlyContinue
    if ($entry) {
        if ($entry.LinkType -ne 'Junction') { throw "A real file/directory occupies link path: $Path" }
        if ([IO.Path]::GetFullPath([string]$entry.Target) -eq $fullTarget) { return }
        # Only remove the junction entry, without recursion; never remove its target.
        Remove-Item -LiteralPath $Path -Force
    }
    New-Item -ItemType Junction -Path $Path -Target $fullTarget | Out-Null
}
$projects = Get-Content -LiteralPath (Join-Path $repository 'workspaces/projects.json') -Raw -Encoding utf8 | ConvertFrom-Json
foreach ($project in $projects) {
    $target = Join-Path $repository $project.path
    if ($project.kind -eq 'hardware') { $parent=$hubRoot;$label='03-硬件资料' }
    elseif ($project.kind -eq 'firmware') { $parent=$firmwareFolder;$label=$project.title }
    else { $parent=$toolsFolder;$label=$project.title }
    Ensure-ProjectLink (Join-Path $parent $label) $target
    $workspace = Get-Content -LiteralPath (Join-Path $repository "workspaces/$($project.id).code-workspace") -Raw -Encoding utf8 | ConvertFrom-Json
    $workspace.folders[0].path=$target.Replace('\','/')
    $workspace | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $parent "$label.code-workspace") -Encoding utf8
    $command = "@echo off`r`npowershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$repository\tools\open-project.ps1`" -Project $($project.id)`r`n"
    Set-Content -LiteralPath (Join-Path $parent "打开-$label.cmd") -Value $command -Encoding ascii
}
# Old absolute plugin/skill links keep resolving to the single maintained copy.
foreach ($name in @('simulator','sd-card-manager','serial-flasher','camera-lab-plugin')) {
    Ensure-ProjectLink (Join-Path $hubRoot $name) (Join-Path $repository $name)
}
Ensure-ProjectLink (Join-Path $hubRoot 'firmware-n16r2_psram') (Join-Path $repository 'firmware/old/R2')
Ensure-ProjectLink (Join-Path $hubRoot 'firmware-n16r8_dram') (Join-Path $repository 'firmware/old/R8')
if (Test-Path -LiteralPath (Join-Path $cacheFolder 'tmp')) { Ensure-ProjectLink (Join-Path $hubRoot 'tmp') (Join-Path $cacheFolder 'tmp') }
foreach ($name in @('README.md','AGENTS.md','给Codex的任务模板.md','.rgignore')) {
    Copy-Item -LiteralPath (Join-Path $repository "workspace-hub/$name") -Destination (Join-Path $hubRoot $name) -Force
}
foreach ($pair in @(@('启动SD卡管理','sd-card-manager','SD卡图片管理工具.exe'),@('启动串口烧录工具','serial-flasher','ESP32烧录工具.exe'))) {
    $exe=Join-Path (Join-Path (Join-Path $historyFolder '整理前副本') $pair[1]) $pair[2]
    $localExe=Join-Path (Join-Path $repository $pair[1]) $pair[2]
    if ((Test-Path -LiteralPath $exe) -and -not (Test-Path -LiteralPath $localExe)) {
        # Keep pinned legacy EXE paths working. Binaries remain Git-ignored;
        # the archived original is a separate copy, never a writable hard link.
        Copy-Item -LiteralPath $exe -Destination $localExe
    }
    $command="@echo off`r`npowershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$repository\tools\open-local-tool.ps1`" -Tool $($pair[1])`r`n"
    Set-Content -LiteralPath (Join-Path $toolsFolder "$($pair[0]).cmd") -Value $command -Encoding ascii
}
Save-Records
Write-Output "Organized navigation folder: $hubRoot; saved moves: $($records.Count); source repository unchanged: $repository"
