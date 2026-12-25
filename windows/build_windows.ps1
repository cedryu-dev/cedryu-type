# Copyright 2026 Cedryu Type Contributors
# SPDX-License-Identifier: GPL-3.0-or-later
$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent$PSScriptRoot
Push-Location $Root

try {
    if (-not (Get-Command cargo -ErrorAction SilentlyContinue)) {
        throw "找不到 cargo，請先在 Windows 安裝 Rust (rustup)。"
    }

    if ($env:CHEWING_LIB_DIR) {
        if (-not (Test-Path $env:CHEWING_LIB_DIR)) {
            throw "CHEWING_LIB_DIR 路徑不存在：$env:CHEWING_LIB_DIR"
        }
        $env:RUSTFLAGS = "$($env:RUSTFLAGS) -L native=$($env:CHEWING_LIB_DIR)"
        Write-Host "==> 使用 libchewing 連結目錄：$env:CHEWING_LIB_DIR"
    } else {
        Write-Host "⚠️  未設定 CHEWING_LIB_DIR，若連結 chewing.lib 失敗，請先設定該環境變數指向 chewing.lib 所在資料夾。"
    }

    Write-Host "==> 編譯共用核心 cedryu_core.dll (release)..."
    cargo build --release

    $DistDir = Join-Path$PSScriptRoot "dist"
    New-Item -ItemType Directory -Force -Path $DistDir | Out-Null

    Copy-Item "target\release\cedryu_core.dll" $DistDir -Force
    if (Test-Path "target\release\cedryu_core.dll.lib") {
        Copy-Item "target\release\cedryu_core.dll.lib" $DistDir -Force
    }
    Copy-Item "src\cedryu_core.h" $DistDir -Force
    Copy-Item "windows\cedryu_core_loader.hpp" $DistDir -Force

    if ($env:CHEWING_DLL_PATH -and (Test-Path$env:CHEWING_DLL_PATH)) {
        Copy-Item $env:CHEWING_DLL_PATH$DistDir -Force
    }

    Write-Host "✅ 完成！輸出位置：$DistDir"
    Write-Host "   執行時期請確保 chewing.dll 與 libchewing 字典目錄 (CHEWING_PATH) 一併部署。"
}
finally {
    Pop-Location
}
