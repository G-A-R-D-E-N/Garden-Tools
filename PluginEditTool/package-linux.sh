#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CMAKE_VERSION="$(sed -nE 's/^[[:space:]]*project\([[:space:]]*FO4IDENative[[:space:]]+VERSION[[:space:]]+([0-9]+\.[0-9]+\.[0-9]+).*/\1/p' "$SCRIPT_DIR/native/CMakeLists.txt" | head -n 1)"
if [[ -z "$CMAKE_VERSION" ]]; then
  echo "Could not read the project VERSION from native/CMakeLists.txt" >&2
  exit 1
fi
VERSION="${CMAKE_VERSION}-dev.$(date +%Y%m%d)"
BUILD_DIR="${FO4IDE_BUILD_DIR:-}"
SKIP_WEB=0
SKIP_DEB=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    --version)
      VERSION="$2"
      shift 2
      ;;
    --build-dir)
      BUILD_DIR="$2"
      shift 2
      ;;
    --skip-web)
      SKIP_WEB=1
      shift
      ;;
    --skip-deb)
      SKIP_DEB=1
      shift
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 2
      ;;
  esac
done

if [[ ! "$VERSION" =~ ^[0-9A-Za-z][0-9A-Za-z._-]*$ ]]; then
  echo "Invalid version: $VERSION" >&2
  exit 2
fi

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
NATIVE_DIR="$ROOT/native"
NATIVE_BUILD="${BUILD_DIR:-$NATIVE_DIR/build/package-linux-x64}"
WEB_DIR="$ROOT/web"
DIST_DIR="$ROOT/dist"
PKG_NAME="FO4RecordEditor-${VERSION}-linux-x64"
STAGING="$DIST_DIR/$PKG_NAME"
TAR_PATH="$DIST_DIR/${PKG_NAME}.tar.gz"
DEB_PATH="$DIST_DIR/${PKG_NAME}.deb"

step() {
  printf '\n==> %s\n' "$1"
}

if [[ "$SKIP_WEB" -eq 0 ]]; then
  step "Building the web UI"
  (
    cd "$WEB_DIR"
    if [[ -f package-lock.json ]]; then
      npm ci
    else
      npm install
    fi
    npm run build
  )
fi

WEB_DIST="$WEB_DIR/dist"
if [[ ! -d "$WEB_DIST" ]]; then
  echo "web/dist does not exist. Run without --skip-web first." >&2
  exit 1
fi

step "Writing the web library licences"
node "$WEB_DIR/scripts/write-licenses.mjs" "$WEB_DIST"

step "Configuring and building FO4RecordEditor (Release)"
if [[ -z "$BUILD_DIR" ]]; then
  CONFIGURE_ARGS=(
    -S "$NATIVE_DIR"
    -B "$NATIVE_BUILD"
    -G Ninja
    -DCMAKE_BUILD_TYPE=Release
    -DFO4IDE_BUILD_TESTS=OFF
    -DFO4IDE_BUILD_HTTP=ON
    -DRADICLE_SHARED=OFF
    -DRADICLE_BUILD_TESTS=OFF
    -DRADICLE_BUILD_TOOLS=OFF
    -DRADICLE_CSHARP_TESTS=OFF
    -DRADICLE_WARNINGS_AS_ERRORS=OFF
    -DCMAKE_DISABLE_FIND_PACKAGE_ZLIB=ON
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON
    -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON
    "-DCMAKE_INSTALL_RPATH=\$ORIGIN"
  )
  if [[ -n "${ZLIB_SRC:-}" ]]; then
    CONFIGURE_ARGS+=("-DFETCHCONTENT_SOURCE_DIR_FO4IDE_ZLIB=${ZLIB_SRC}")
  fi
  if command -v ccache >/dev/null 2>&1; then
    CONFIGURE_ARGS+=(
      -DCMAKE_C_COMPILER_LAUNCHER=ccache
      -DCMAKE_CXX_COMPILER_LAUNCHER=ccache
    )
  fi
  configured=0
  for attempt in 1 2 3; do
    if cmake "${CONFIGURE_ARGS[@]}"; then
      configured=1
      break
    fi
    if [[ "$attempt" -lt 3 ]]; then
      sleep $((15 * attempt))
    fi
  done
  if [[ "$configured" -ne 1 ]]; then
    echo "Native CMake configure failed." >&2
    exit 1
  fi

  JOBS="$(nproc 2>/dev/null || echo 4)"
  cmake --build "$NATIVE_BUILD" --target fo4ide --parallel "$JOBS"
fi

NATIVE_BIN="$NATIVE_BUILD/apps/fo4ide/FO4RecordEditor"
if [[ ! -x "$NATIVE_BIN" ]]; then
  NATIVE_BIN="$(find "$NATIVE_BUILD" -type f -name 'FO4RecordEditor' -perm -111 -print -quit 2>/dev/null || true)"
fi
if [[ -z "$NATIVE_BIN" || ! -f "$NATIVE_BIN" ]]; then
  echo "FO4RecordEditor binary was not found under $NATIVE_BUILD" >&2
  exit 1
fi

step "Staging Linux package in $STAGING"
rm -rf "$STAGING" "$TAR_PATH" "$DEB_PATH"
mkdir -p "$STAGING/web/dist" "$STAGING/data/previs" "$STAGING/docs"

install -m 0755 "$NATIVE_BIN" "$STAGING/FO4RecordEditor"
RADICLE_SO="$NATIVE_BUILD/lib/libradicle.so"
if [[ ! -f "$RADICLE_SO" ]]; then
  RADICLE_SO="$(find "$NATIVE_BUILD" -type f -name 'libradicle.so' -print -quit 2>/dev/null || true)"
fi
if [[ -n "$RADICLE_SO" && -f "$RADICLE_SO" ]]; then
  install -m 0755 "$RADICLE_SO" "$STAGING/libradicle.so"
elif command -v ldd >/dev/null 2>&1 && ldd "$NATIVE_BIN" 2>/dev/null | grep -q 'libradicle\.so'; then
  echo "FO4RecordEditor depends on libradicle.so, but it was not found under $NATIVE_BUILD" >&2
  exit 1
fi
cp -a "$WEB_DIST/." "$STAGING/web/dist/"
mkdir -p "$STAGING/scripts"
cp -a "$ROOT/scripts/." "$STAGING/scripts/"

PREVIS_SRC="$ROOT/../Radicle/testdata/previs/vanilla_1_11_240_broken.tsv"
if [[ ! -f "$PREVIS_SRC" ]]; then
  echo "Missing required previs baseline: $PREVIS_SRC" >&2
  exit 1
fi
install -m 0644 "$PREVIS_SRC" "$STAGING/data/previs/vanilla_1_11_240_broken.tsv"

for f in README.md LICENSE THIRD_PARTY_NOTICES.md; do
  install -m 0644 "$ROOT/$f" "$STAGING/$f"
done
install -m 0644 "$ROOT/docs/MCP_SETUP.md" "$STAGING/docs/MCP_SETUP.md"

cat > "$STAGING/mcp.sample.json" <<'EOF'
{
  "mcpServers": {
    "fo4editor": {
      "type": "stdio",
      "command": "/home/YOUR_USER/.local/bin/fo4ide",
      "args": ["--mcp", "--mo2", "/path/to/your/mo2/instance"]
    }
  }
}
EOF

COMMIT="$(git -C "$ROOT" rev-parse HEAD 2>/dev/null || echo unknown)"
ABI="$(python3 -c 'import pathlib, re; text = pathlib.Path("'"$ROOT/../Radicle/include/fo4/c_api.h"'").read_text(encoding="utf-8"); major = re.search(r"^[ \t]*#define[ \t]+RADICLE_ABI_MAJOR[ \t]+([0-9]+)", text, re.MULTILINE); minor = re.search(r"^[ \t]*#define[ \t]+RADICLE_ABI_MINOR[ \t]+([0-9]+)", text, re.MULTILINE); print(major.group(1) + "." + minor.group(1) if major and minor else "unknown")')"

if [[ -n "${GITHUB_ACTIONS:-}" ]]; then
  if [[ ! "$COMMIT" =~ ^[0-9a-f]{40}$ ]]; then
    echo "CI build metadata: commit '$COMMIT' is not a 40-character hex SHA." >&2
    exit 1
  fi
  if [[ ! "$ABI" =~ ^[0-9]+\.[0-9]+$ ]]; then
    echo "CI build metadata: Radicle ABI '$ABI' is not MAJOR.MINOR." >&2
    exit 1
  fi
fi

cat > "$STAGING/build-info.txt" <<EOF
product=FO4RecordEditor
platform=linux-x64
version=$VERSION
commit=$COMMIT
radicle_abi=$ABI
built_at_utc=$(date -u +%Y-%m-%dT%H:%M:%SZ)
EOF

cat > "$STAGING/fo4ide.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=FO4IDE
GenericName=Fallout 4 Modding Studio
Comment=Inspect and edit Fallout 4 plugins, meshes, Papyrus scripts, SWF interfaces, and archives
Exec=fo4ide
Terminal=false
Categories=Development;Utility;
StartupNotify=true
EOF

cat > "$STAGING/install.sh" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail

SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PREFIX="${FO4IDE_PREFIX:-$HOME/.local}"
APP_DIR="$PREFIX/share/fo4ide"
BIN_DIR="$PREFIX/bin"
DESKTOP_DIR="$PREFIX/share/applications"

mkdir -p "$APP_DIR" "$BIN_DIR" "$DESKTOP_DIR"
rm -rf "$APP_DIR"
mkdir -p "$APP_DIR"
cp -a "$SRC_DIR/." "$APP_DIR/"
chmod 0755 "$APP_DIR/FO4RecordEditor"

cat > "$BIN_DIR/fo4ide" <<LAUNCHER
#!/usr/bin/env sh
exec "$APP_DIR/FO4RecordEditor" "\$@"
LAUNCHER
chmod 0755 "$BIN_DIR/fo4ide"

sed "s|^Exec=.*|Exec=$BIN_DIR/fo4ide|" "$APP_DIR/fo4ide.desktop" > "$DESKTOP_DIR/fo4ide.desktop"
chmod 0644 "$DESKTOP_DIR/fo4ide.desktop"
rm -f "$APP_DIR/install.sh" "$APP_DIR/fo4ide.desktop"

echo "Installed FO4IDE to $APP_DIR"
echo "Launcher created at $BIN_DIR/fo4ide"
echo "Run 'fo4ide' (or launch FO4IDE from your application menu)."
EOF
chmod 0755 "$STAGING/install.sh"

cat > "$STAGING/uninstall.sh" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail

PREFIX="${FO4IDE_PREFIX:-$HOME/.local}"
rm -rf "$PREFIX/share/fo4ide"
rm -f "$PREFIX/bin/fo4ide" "$PREFIX/share/applications/fo4ide.desktop"
echo "Removed FO4IDE from $PREFIX"
EOF
chmod 0755 "$STAGING/uninstall.sh"

step "Creating portable tarball $TAR_PATH"
tar -C "$DIST_DIR" -czf "$TAR_PATH" "$PKG_NAME"
test -f "$TAR_PATH"

if [[ "$SKIP_DEB" -eq 0 ]] && command -v dpkg-deb >/dev/null 2>&1; then
  step "Building Debian/Ubuntu package $DEB_PATH"
  DEB_ROOT="$DIST_DIR/.deb-stage-$VERSION"
  rm -rf "$DEB_ROOT"
  mkdir -p "$DEB_ROOT/DEBIAN" "$DEB_ROOT/opt/fo4ide" "$DEB_ROOT/usr/bin" "$DEB_ROOT/usr/share/applications"

  cp -a "$STAGING/." "$DEB_ROOT/opt/fo4ide/"
  rm -f "$DEB_ROOT/opt/fo4ide/install.sh" "$DEB_ROOT/opt/fo4ide/uninstall.sh" "$DEB_ROOT/opt/fo4ide/fo4ide.desktop"

  cat > "$DEB_ROOT/usr/bin/fo4ide" <<'EOF'
#!/usr/bin/env sh
exec /opt/fo4ide/FO4RecordEditor "$@"
EOF
  chmod 0755 "$DEB_ROOT/usr/bin/fo4ide"

  sed 's|^Exec=.*|Exec=/usr/bin/fo4ide|' "$STAGING/fo4ide.desktop" > "$DEB_ROOT/usr/share/applications/fo4ide.desktop"
  chmod 0644 "$DEB_ROOT/usr/share/applications/fo4ide.desktop"

  DEB_VERSION="$(echo "$VERSION" | sed -E 's/-([A-Za-z])/~\1/g; s/_/./g')"
  if [[ ! "$DEB_VERSION" =~ ^[0-9] ]]; then
    DEB_VERSION="0.0.0~${DEB_VERSION}"
  fi
  INSTALLED_KB="$(du -sk "$DEB_ROOT/opt/fo4ide" | awk '{print $1}')"
  LIBC_DEP="libc6"
  if command -v objdump >/dev/null 2>&1; then
    GLIBC_FLOOR="$(objdump -T "$NATIVE_BIN" 2>/dev/null | grep -oE 'GLIBC_[0-9]+\.[0-9]+' | sed 's/GLIBC_//' | sort -V | tail -n 1 || true)"
    if [[ -n "$GLIBC_FLOOR" ]]; then
      LIBC_DEP="libc6 (>= ${GLIBC_FLOOR})"
    fi
  fi

  cat > "$DEB_ROOT/DEBIAN/control" <<EOF
Package: fo4ide
Version: $DEB_VERSION
Section: devel
Priority: optional
Architecture: amd64
Installed-Size: $INSTALLED_KB
Depends: $LIBC_DEP, libstdc++6, libgcc-s1, xdg-utils
Maintainer: Garden Engine <noreply@nomadicinteractive.dev>
Description: FO4IDE Fallout 4 Modding Studio
 Native Fallout 4 plugin editor, 3D cell/NIF inspector, Papyrus/Blueprint
 compiler, SWF/archive browser, and save cleaner powered by Radicle.
EOF

  dpkg-deb --build --root-owner-group "$DEB_ROOT" "$DEB_PATH"
  rm -rf "$DEB_ROOT"
  test -f "$DEB_PATH"
elif [[ "$SKIP_DEB" -eq 0 ]]; then
  if [[ -n "${GITHUB_ACTIONS:-}" ]]; then
    echo "dpkg-deb is required to build the Linux .deb package in CI." >&2
    exit 1
  fi
  echo "Warning: dpkg-deb not found; skipping .deb package (pass --skip-deb to silence)." >&2
fi

echo "Linux package ready:"
echo "  Tarball: $TAR_PATH"
if [[ -f "$DEB_PATH" ]]; then
  echo "  Debian : $DEB_PATH"
fi
