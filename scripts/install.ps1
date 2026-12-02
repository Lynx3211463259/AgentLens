# AgentLens 安装脚本（PowerShell）
# 用法：右键"以 PowerShell 运行"，或在 PowerShell 中执行：
#   powershell -ExecutionPolicy Bypass -File install.ps1
# 将本目录下的 app\ 安装到 %LOCALAPPDATA%\AgentLens，并创建开始菜单快捷方式。

$ErrorActionPreference = "Stop"

$src = Join-Path $PSScriptRoot "app"
if (-not (Test-Path $src)) {
    Write-Error "未找到 app 目录（请与 install.ps1 放在同一目录的 app\\ 下）。"
    exit 1
}

$dest = Join-Path $env:LOCALAPPDATA "AgentLens"
Write-Host "安装到: $dest"
New-Item -ItemType Directory -Force -Path $dest | Out-Null

# 复制程序文件（保留已存在的数据目录 data\ 不动）
Get-ChildItem -Path $src -Force | ForEach-Object {
    if ($_.Name -ne "data") {
        Copy-Item -Path $_.FullName -Destination $dest -Recurse -Force
    }
}

# 创建开始菜单快捷方式
$startMenu = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs"
$lnkPath = Join-Path $startMenu "AgentLens.lnk"
$exe = Join-Path $dest "agentlens.exe"
$ws = New-Object -ComObject WScript.Shell
$lnk = $ws.CreateShortcut($lnkPath)
$lnk.TargetPath = $exe
$lnk.WorkingDirectory = $dest
$lnk.IconLocation = $exe
$lnk.Description = "AgentLens - AI Agent API Inspector"
$lnk.Save()

Write-Host "完成。开始菜单中已创建 AgentLens 快捷方式。"
Write-Host "运行: $exe"
