# Copyright 2026 Cedryu Type Contributors
# SPDX-License-Identifier: GPL-3.0-or-later
param(
    [switch]$Uninstall
)
$ErrorActionPreference = "Stop"

$dll = Join-Path $PSScriptRoot "cedryu_tsf.dll"
if (-not (Test-Path $dll)) {
    throw "找不到 $dll，請先執行 build_windows.ps1 編譯。"
}

if ($Uninstall) {
    Start-Process -FilePath "regsvr32.exe" -ArgumentList @("/s", "/u", "`"$dll`"") -Verb RunAs -Wait
    Write-Host "已解除註冊 Cedryu Type TSF。"
} else {
    Start-Process -FilePath "regsvr32.exe" -ArgumentList @("/s", "`"$dll`"") -Verb RunAs -Wait
    Write-Host "已註冊 Cedryu Type TSF！請到 Windows 語言列切換繁體中文輸入法。"
}
