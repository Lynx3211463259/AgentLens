# AgentLens 卸载脚本（PowerShell）
# 用法：powershell -ExecutionPolicy Bypass -File uninstall.ps1
# 删除安装目录与开始菜单快捷方式。默认保留用户数据（%APPDATA%\AgentLens），
# 加 -PurgeData 可一并删除。

param(
    [switch]$PurgeData
)

$ErrorActionPreference = "Stop"

$dest = Join-Path $env:LOCALAPPDATA "AgentLens"
if (Test-Path $dest) {
    Write-Host "删除安装目录: $dest"
    Remove-Item -Path $dest -Recurse -Force
}

$startMenu = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs"
$lnkPath = Join-Path $startMenu "AgentLens.lnk"
if (Test-Path $lnkPath) {
    Write-Host "删除快捷方式: $lnkPath"
    Remove-Item -Path $lnkPath -Force
}

if ($PurgeData) {
    $data = Join-Path $env:APPDATA "AgentLens"
    if (Test-Path $data) {
        Write-Host "删除用户数据: $data"
        Remove-Item -Path $data -Recurse -Force
    }
}

Write-Host "卸载完成。"
