#!/usr/bin/env bash
# Copyright 2026 Cedryu Type Contributors
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

REPO_URL="${CEDRYU_REPO_URL:-https://github.com/cedryu-dev/cedryu-type.git}"
SUDO=""
[ "$(id -u)" -ne 0 ] && SUDO="sudo"

echo "==> Cedryu Type 一鍵安裝程式"

# 1. 自動偵測發行版並安裝所需開發套件
install_distro_deps() {
    if command -v apt-get >/dev/null 2>&1; then
        echo "==> 偵測到 Debian / Ubuntu / Linux Mint，安裝相依套件..."
        ${SUDO} apt-get update && ${SUDO} apt-get install -y git curl python3 build-essential pkg-config \
            fcitx5 fcitx5-configtool libfcitx5core-dev libfcitx5config-dev \
            libfcitx5utils-dev libchewing3-dev python3-gi gir1.2-gtk-3.0
        ${SUDO} apt-get install -y gir1.2-gtk-4.0 >/dev/null 2>&1 || true
    elif command -v pacman >/dev/null 2>&1; then
        echo "==> 偵測到 Arch / Manjaro / EndeavourOS，安裝相依套件..."
        ${SUDO} pacman -S --needed --noconfirm git curl python base-devel pkgconf \
            fcitx5 fcitx5-configtool libchewing python-gobject gtk4 gtk3
    elif command -v dnf >/dev/null 2>&1; then
        echo "==> 偵測到 Fedora，安裝相依套件..."
        ${SUDO} dnf install -y git curl python3 gcc-c++ pkgconf-pkg-config \
            fcitx5 fcitx5-configtool fcitx5-devel libchewing-devel python3-gobject gtk4 gtk3
    elif command -v zypper >/dev/null 2>&1; then
        echo "==> 偵測到 openSUSE，安裝相依套件..."
        ${SUDO} zypper --non-interactive install git curl python3 gcc-c++ pkg-config \
            fcitx5 fcitx5-configtool fcitx5-devel libchewing-devel python3-gobject gtk4 gtk3
    else
        echo "⚠️  無法辨識套件管理員，將略過自動安裝相依套件並嘗試直接編譯。"
    fi
}

# 2. 確保 Rust 工具鏈就緒
ensure_rust() {
    if [ -f "$HOME/.cargo/env" ]; then
        # shellcheck disable=SC1091
        source "$HOME/.cargo/env"
    fi
    if ! command -v cargo >/dev/null 2>&1; then
        echo "==> 未偵測到 Rust，自動安裝 rustup（minimal）..."
        curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh -s -- -y --profile minimal
        # shellcheck disable=SC1091
        source "$HOME/.cargo/env"
    fi
}

install_distro_deps
ensure_rust

# 3. 判斷是否已在專案目錄內，否則自動下載至暫存資料夾編譯
TMP_DIR=""
cleanup() { [ -n "${TMP_DIR}" ] && rm -rf "${TMP_DIR}"; }
trap cleanup EXIT

if [ -f "./Cargo.toml" ] && grep -q 'name = "cedryu_core"' "./Cargo.toml" 2>/dev/null; then
    SRC_DIR="$(pwd)"
else
    TMP_DIR="$(mktemp -d)"
    echo "==> 下載最新原始碼..."
    git clone --depth 1 "${REPO_URL}" "${TMP_DIR}/cedryu-type"
    SRC_DIR="${TMP_DIR}/cedryu-type"
fi

# 4. 編譯安裝並自動加入 Fcitx 5 輸入法清單
echo "==> 編譯並安裝 Cedryu Type..."
(cd "${SRC_DIR}" && ./build_and_install.sh)

# 5. 非 Cedryu OS 環境才建立相容軟連結 cedryu-ctl -> cedryu-type-ctl
PREFIX="${PREFIX:-$(pkg-config --variable=prefix Fcitx5Core 2>/dev/null || echo /usr)}"
if [ ! -e "/etc/cedryu/cedryu.toml" ]; then
    LINK_PATH="${PREFIX}/bin/cedryu-ctl"
    if [ ! -e "${LINK_PATH}" ] && [ ! -L "${LINK_PATH}" ]; then
        ${SUDO} ln -s "cedryu-type-ctl" "${LINK_PATH}"
    elif [ -L "${LINK_PATH}" ]; then
        CUR_TARGET="$(readlink "${LINK_PATH}" 2>/dev/null || true)"
        if [ "${CUR_TARGET}" = "cedryu-type-ctl" ] || [ "${CUR_TARGET}" = "${PREFIX}/bin/cedryu-type-ctl" ]; then
            ${SUDO} ln -sfn "cedryu-type-ctl" "${LINK_PATH}"
        fi
    fi
fi

if command -v cedryu-type-ctl >/dev/null 2>&1; then
    cedryu-type-ctl enable
fi

echo ""
echo "🎉 Cedryu Type 安裝與設定完成！"
echo "   • 按 Ctrl + Space 即可切換使用 Cedryu Type"
echo "   • 執行 cedryu-type-ctl 或在應用程式選單搜尋「Cedryu Type」即可開啟設定中心"
