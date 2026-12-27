# Copyright 2026 Cedryu Type Contributors
# SPDX-License-Identifier: GPL-3.0-or-later
$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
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
        Write-Host "未設定 CHEWING_LIB_DIR，若連結 chewing.lib 失敗，請先設定該環境變數。"
    }

    Write-Host "==> 編譯共用核心 cedryu_core.dll (release)..."
    cargo build --release

    $DistDir = Join-Path $PSScriptRoot "dist"
    New-Item -ItemType Directory -Force -Path $DistDir | Out-Null

    Copy-Item "target\release\cedryu_core.dll" $DistDir -Force
    if (Test-Path "target\release\cedryu_core.dll.lib") {
        Copy-Item "target\release\cedryu_core.dll.lib" $DistDir -Force
    }
    Copy-Item "src\cedryu_core.h" $DistDir -Force
    Copy-Item "windows\cedryu_core_loader.hpp" $DistDir -Force
    Copy-Item "windows\cedryu_win_config.hpp" $DistDir -Force

    if ($env:CHEWING_DLL_PATH -and (Test-Path $env:CHEWING_DLL_PATH)) {
        Copy-Item $env:CHEWING_DLL_PATH $DistDir -Force
    }

    if (Get-Command cl.exe -ErrorAction SilentlyContinue) {
        Write-Host "==> 編譯 Windows TSF 前端 cedryu_tsf.dll..."
        New-Item -ItemType Directory -Force -Path "target" | Out-Null
        cl.exe /nologo /LD /O2 /MT /std:c++17 /EHsc /utf-8 `
            windows\cedryu_tsf.cpp `
            /Fo:target\cedryu_tsf.obj `
            /Fe:"$DistDir\cedryu_tsf.dll" `
            /link /DEF:windows\cedryu_tsf.def /IMPLIB:target\cedryu_tsf.lib `
            ole32.lib oleaut32.lib uuid.lib advapi32.lib user32.lib gdi32.lib shell32.lib
        if ($LASTEXITCODE -ne 0) {
            throw "cedryu_tsf.dll 編譯失敗 (exit code: $LASTEXITCODE)"
        }

        Write-Host "==> 編譯 Windows 設定程式 cedryu-settings.exe..."
        $verFlags = @()
        $issRaw = Get-Content "windows\cedryu_type.iss" -Raw
        if ($issRaw -match '#define\s+AppVersion\s+"(\d+)\.(\d+)\.(\d+)"') {
            $verFlags = @("/DCEDRYU_VER_MAJOR=$($Matches[1])", "/DCEDRYU_VER_MINOR=$($Matches[2])", "/DCEDRYU_VER_PATCH=$($Matches[3])")
        }
        cl.exe /nologo /O2 /MT /std:c++17 /EHsc /utf-8 @verFlags `
            windows\cedryu_settings.cpp `
            /Fo:target\cedryu_settings.obj `
            /Fe:"$DistDir\cedryu-settings.exe" `
            /link /SUBSYSTEM:WINDOWS `
            user32.lib gdi32.lib comctl32.lib advapi32.lib shell32.lib ole32.lib winhttp.lib bcrypt.lib
        if ($LASTEXITCODE -ne 0) {
            throw "cedryu-settings.exe 編譯失敗 (exit code: $LASTEXITCODE)"
        }
        Copy-Item "windows\register_tsf.ps1" $DistDir -Force
        Copy-Item "LICENSE" $DistDir -Force
        Copy-Item "THIRD_PARTY_NOTICES.md" $DistDir -Force
        New-Item -ItemType Directory -Force -Path "$DistDir\LICENSES" | Out-Null
        Copy-Item "LICENSES\LGPL-2.1.txt" "$DistDir\LICENSES\LGPL-2.1.txt" -Force
    } else {
        Write-Host "未偵測到 cl.exe，略過編譯 cedryu_tsf.dll（請於 MSVC 開發者提示字元執行）。"
    }

    Write-Host "完成！輸出位置：$DistDir"
}
finally {
    Pop-Location
}
