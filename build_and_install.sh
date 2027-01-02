#!/usr/bin/env bash
# Copyright 2026 Cedryu Type Contributors
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

CXX="${CXX:-c++}"
DESTDIR="${DESTDIR:-}"
SUDO=""
if [ -z "${DESTDIR}" ] && [ "$(id -u)" -ne 0 ]; then
    SUDO="sudo"
fi

need_cmd() {
    command -v "$1" >/dev/null 2>&1 || {
        echo "缺少必要指令：$1（請直接執行 ./install.sh 自動安裝相依套件）" >&2
        exit 1
    }
}

need_cmd pkg-config
if ! pkg-config --exists Fcitx5Core Fcitx5Config Fcitx5Utils chewing; then
    echo "找不到 Fcitx5 / libchewing 開發套件，請執行 ./install.sh 自動補齊。" >&2
    exit 1
fi

LIBDIR="${LIBDIR:-$(pkg-config --variable=libdir Fcitx5Core)}"
PREFIX="${PREFIX:-$(pkg-config --variable=prefix Fcitx5Core)}"
ICON_DIR="${PREFIX}/share/icons/hicolor/scalable/apps"
LICENSE_DIR="${PREFIX}/share/licenses/cedryu-type"

if [ "${1:-}" = "--uninstall" ]; then
    ${SUDO} rm -f \
        "${DESTDIR}${LIBDIR}/fcitx5/cedryu_type.so" \
        "${DESTDIR}${PREFIX}/share/fcitx5/addon/cedryu_type.conf" \
        "${DESTDIR}${PREFIX}/share/fcitx5/inputmethod/cedryu-type.conf" \
        "${DESTDIR}${ICON_DIR}/fcitx-cedryu-type.svg" \
        "${DESTDIR}${ICON_DIR}/org.fcitx.Fcitx5.fcitx-cedryu-type.svg" \
        "${DESTDIR}${PREFIX}/bin/cedryu-type-ctl" \
        "${DESTDIR}${PREFIX}/bin/cedryu-settings" \
        "${DESTDIR}${PREFIX}/share/applications/cedryu-type-settings.desktop"
    ${SUDO} rm -rf "${DESTDIR}${LICENSE_DIR}"

    if [ -L "${DESTDIR}${PREFIX}/bin/cedryu-ctl" ]; then
        target="$(readlink "${DESTDIR}${PREFIX}/bin/cedryu-ctl" 2>/dev/null || true)"
        if [ "${target}" = "cedryu-type-ctl" ] || [ "${target}" = "${PREFIX}/bin/cedryu-type-ctl" ]; then
            ${SUDO} rm -f "${DESTDIR}${PREFIX}/bin/cedryu-ctl"
        fi
    fi

    if [ -z "${DESTDIR}" ]; then
        command -v gtk-update-icon-cache >/dev/null 2>&1 && \
            ${SUDO} gtk-update-icon-cache -f -t "${PREFIX}/share/icons/hicolor" >/dev/null 2>&1 || true
        fcitx5 -rd >/dev/null 2>&1 || true
    fi
    echo "已完整移除 Cedryu Type。"
    exit 0
fi

need_cmd cargo
need_cmd "${CXX}"

cargo build --release
"${CXX}" -std=c++20 -O2 -shared -fPIC \
    src/cedryu_engine.cpp \
    target/release/libcedryu_core.a \
    -Isrc \
    $(pkg-config --cflags --libs Fcitx5Core Fcitx5Config Fcitx5Utils chewing) \
    -lpthread -ldl -lm \
    -o target/release/cedryu_type.so

${SUDO} install -Dm755 target/release/cedryu_type.so "${DESTDIR}${LIBDIR}/fcitx5/cedryu_type.so"
${SUDO} install -Dm644 data/cedryu_type.conf "${DESTDIR}${PREFIX}/share/fcitx5/addon/cedryu_type.conf"
${SUDO} install -Dm644 data/cedryu-type.conf "${DESTDIR}${PREFIX}/share/fcitx5/inputmethod/cedryu-type.conf"
${SUDO} install -Dm644 data/icons/fcitx-cedryu-type.svg "${DESTDIR}${ICON_DIR}/fcitx-cedryu-type.svg"
${SUDO} install -Dm644 data/icons/fcitx-cedryu-type.svg "${DESTDIR}${ICON_DIR}/org.fcitx.Fcitx5.fcitx-cedryu-type.svg"
${SUDO} install -Dm755 bin/cedryu-type-ctl "${DESTDIR}${PREFIX}/bin/cedryu-type-ctl"
${SUDO} install -Dm755 bin/cedryu-settings "${DESTDIR}${PREFIX}/bin/cedryu-settings"
${SUDO} install -Dm644 data/cedryu-type-settings.desktop "${DESTDIR}${PREFIX}/share/applications/cedryu-type-settings.desktop"
${SUDO} install -Dm644 LICENSE "${DESTDIR}${LICENSE_DIR}/LICENSE"
${SUDO} install -Dm644 THIRD_PARTY_NOTICES.md "${DESTDIR}${LICENSE_DIR}/THIRD_PARTY_NOTICES.md"
${SUDO} install -Dm644 LICENSES/LGPL-2.1.txt "${DESTDIR}${LICENSE_DIR}/LGPL-2.1.txt"

if [ -z "${DESTDIR}" ]; then
    command -v gtk-update-icon-cache >/dev/null 2>&1 && \
        ${SUDO} gtk-update-icon-cache -f -t "${PREFIX}/share/icons/hicolor" >/dev/null 2>&1 || true
    command -v update-desktop-database >/dev/null 2>&1 && \
        ${SUDO} update-desktop-database -q "${PREFIX}/share/applications" >/dev/null 2>&1 || true
    fcitx5 -rd >/dev/null 2>&1 || true
fi

echo "安裝完成：${DESTDIR}${LIBDIR}/fcitx5/cedryu_type.so"
