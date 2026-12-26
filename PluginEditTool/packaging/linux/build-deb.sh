#!/usr/bin/env bash
set -euo pipefail

VERSION="${1:-0.1.0}"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
RADICLE_SRC="$ROOT/../Radicle"
RUST_HOST="$ROOT/rust-host"
FRONTEND="$RUST_HOST/frontend"
OUT="$HERE/out"
RADICLE_BUILD="$OUT/radicle"
STAGE_ROOT="$(mktemp -d)"
STAGE="$STAGE_ROOT/fo4recordeditor_${VERSION}_amd64"
trap 'rm -rf "$STAGE_ROOT"' EXIT

echo ">> building the React frontend (rust-host/frontend)"
(
  cd "$FRONTEND"
  [ -d node_modules ] || npm ci
  npm run build
)

echo ">> building shared Radicle (libradicle.so)"
rm -rf "$OUT"
cmake -S "$RADICLE_SRC" -B "$RADICLE_BUILD" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DRADICLE_SHARED=ON \
  -DRADICLE_BUILD_TESTS=OFF \
  -DRADICLE_BUILD_TOOLS=OFF
cmake --build "$RADICLE_BUILD" --target fo4

echo ">> building Rust + Tauri v2 host"
(
  cd "$RUST_HOST"
  cargo build --release --workspace --features fo4ide-desktop/custom-protocol
)

CARGO_TARGET="${CARGO_TARGET_DIR:-$RUST_HOST/target}"
test -x "$CARGO_TARGET/release/fo4ide-desktop"
test -x "$CARGO_TARGET/release/fo4ide-host"
RADICLE_SO="$(find "$RADICLE_BUILD" -type f -name 'libradicle.so' -print -quit 2>/dev/null || true)"
REGEX_WORKER="$(find "$RADICLE_BUILD" -type f -name 'radicle-regex-worker' -print -quit 2>/dev/null || true)"
REGEX_RUNTIME="$(find "$RADICLE_BUILD" -type f -name 'libradicle-regex-runtime.so' -print -quit 2>/dev/null || true)"
test -n "$RADICLE_SO" -a -f "$RADICLE_SO"
test -n "$REGEX_WORKER" -a -x "$REGEX_WORKER"
test -n "$REGEX_RUNTIME" -a -f "$REGEX_RUNTIME"
test -d "$FRONTEND/dist"

echo ">> staging the package tree"
install -d "$STAGE/DEBIAN" \
           "$STAGE/opt/fo4recordeditor/web/dist" \
           "$STAGE/usr/bin" \
           "$STAGE/usr/share/applications" \
           "$STAGE/usr/share/doc/fo4recordeditor"

install -m 0755 "$CARGO_TARGET/release/fo4ide-desktop" \
                "$STAGE/opt/fo4recordeditor/fo4ide-desktop"
install -m 0755 "$CARGO_TARGET/release/fo4ide-host" \
                "$STAGE/opt/fo4recordeditor/fo4ide-host"
install -m 0755 "$RADICLE_SO" \
                "$STAGE/opt/fo4recordeditor/libradicle.so"
install -m 0755 "$REGEX_WORKER" \
                "$STAGE/opt/fo4recordeditor/radicle-regex-worker"
install -m 0755 "$REGEX_RUNTIME" \
                "$STAGE/opt/fo4recordeditor/libradicle-regex-runtime.so"
cp -a "$FRONTEND/dist/." "$STAGE/opt/fo4recordeditor/web/dist/"
cp -r "$ROOT/scripts" "$STAGE/opt/fo4recordeditor/"

install -m 0755 "$HERE/fo4recordeditor.sh" "$STAGE/usr/bin/fo4recordeditor"
install -m 0644 "$HERE/fo4recordeditor.desktop" "$STAGE/usr/share/applications/fo4recordeditor.desktop"
install -m 0644 "$ROOT/LICENSE" "$STAGE/usr/share/doc/fo4recordeditor/copyright"
install -m 0644 "$ROOT/THIRD_PARTY_NOTICES.md" "$STAGE/usr/share/doc/fo4recordeditor/"
install -m 0644 "$ROOT/README.md" "$STAGE/usr/share/doc/fo4recordeditor/README.md"

INSTALLED_KB="$(du -ks "$STAGE" | cut -f1)"

cat > "$STAGE/DEBIAN/control" <<EOF
Package: fo4recordeditor
Version: ${VERSION}
Section: devel
Priority: optional
Architecture: amd64
Maintainer: Garden Engine <noreply@nomadicinteractive.dev>
Installed-Size: ${INSTALLED_KB}
Depends: libc6 (>= 2.34), libgcc-s1, libstdc++6, zlib1g
Recommends: zenity, wine
Homepage: https://github.com/G-A-R-D-E-N/GardenTools
Description: Fallout 4 plugin editor and conflict resolver
 A native Rust + Tauri v2 editor for Fallout 4 plugins backed by Radicle:
 browse and edit records, resolve conflicts across a Mod Organizer 2 load
 order, inspect cells in 3D, read BA2 archives, compile and decompile Papyrus,
 and expose the same tools over MCP.
EOF

cat > "$STAGE/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
    command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database -q || true
    command -v gtk-update-icon-cache >/dev/null 2>&1 && \
        gtk-update-icon-cache -q /usr/share/icons/hicolor 2>/dev/null || true
fi
EOF
chmod 0755 "$STAGE/DEBIAN/postinst"

echo ">> building the .deb"
DEB="$OUT/fo4recordeditor_${VERSION}_amd64.deb"
fakeroot dpkg-deb --build --root-owner-group "$STAGE" "$DEB" > /dev/null

echo
echo "Built: $DEB"
ls -lh "$DEB" | awk '{print "Size:  " $5}'
echo
echo "Install with:  sudo apt install \"$DEB\""
