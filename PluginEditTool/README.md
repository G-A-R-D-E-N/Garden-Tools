# FO4IDE

FO4IDE is a native Rust + Tauri v2 Fallout 4 plugin IDE backed by the C++23 **Radicle** engine
that reads and writes real `.esp`/`.esm`/`.esl` files. Two things live in one application:

- a **desktop editor** for browsing records across your load order, diffing and editing them,
  scanning conflicts, compiling and decompiling Papyrus, inspecting NIFs, and viewing cells
- a **native MCP server** that exposes the same plugin, Papyrus, archive, material, audio, NIF,
  and analysis operations to external AI clients over stdio

Plugin parsing, mutation, FormID/master remapping, conflict analysis, and archive handling are backed
by **Radicle**, the C++ Fallout 4 plugin SDK in this repository. The shipped application does not
require the legacy managed plugin library, xEdit, or the .NET runtime.

## Screenshots

The record editor, the visual Papyrus editor, and the game-asset panels. Click any image for the
full-size version.

| | | |
|---|---|---|
| [<img src="images/editor.png" alt="The record editor" width="300">](images/editor.png)<br>Record editor | [<img src="images/blueprint.png" alt="The blueprint editor: a Papyrus script as a node graph" width="300">](images/blueprint.png)<br>Blueprint editor | [<img src="images/audio-panel.png" alt="The audio panel: convert to XWM, and make or extract FUZ files" width="300">](images/audio-panel.png)<br>Audio panel |
| [<img src="images/archive-panel.png" alt="The archive panel: list, compare, and pack BA2/BSA archives" width="300">](images/archive-panel.png)<br>Archive panel | [<img src="images/nif-viewer.png" alt="The NIF viewer: view, edit, and verify meshes in a live 3D viewport" width="300">](images/nif-viewer.png)<br>NIF viewer | [<img src="images/papyrus-decompile.png" alt="The Papyrus panel: decompile .pex back to source, or compile .psc" width="300">](images/papyrus-decompile.png)<br>Papyrus panel |
| [<img src="images/cell-viewer.png" alt="The cell viewer: inspect placed references in a 3D viewport" width="300">](images/cell-viewer.png)<br>Cell viewer | | |

## Install on Windows

1. Ensure the **Microsoft Edge WebView2 Runtime (x64)** is installed. It is already present on most
   current Windows 10/11 systems.
2. No Visual C++ Redistributable install is needed: the runtime DLLs ship beside `FO4RecordEditor.exe`.
3. Extract the zip anywhere that is not inside Program Files. It unpacks into one `FO4IDE-<version>`
   folder, so there is no need to make a folder first. Keep that folder together: the executable
   loads `web\dist\`, `radicle.dll` and optional helper tools from beside itself.
4. Run `FO4RecordEditor.exe`.

Windows SmartScreen may warn about an unrecognised app because the executable is not code-signed.
Compare the zip's SHA256 with the value on the release page (`Get-FileHash FO4RecordEditor-<version>.zip`),
then choose **More info -> Run anyway**.

`FO4RecordEditor.exe` is the native C++ host. The executable name is kept so existing MO2 launch
entries and MCP client configurations keep working.

If you are editing a plugin that overrides mods, launch FO4IDE through **Mod Organizer 2**
(Settings -> Executables -> Add from file). The native MO2 profile loader reads the active profile,
resolves the real mod paths in priority order, and uses a new-plugin folder as the only trusted
location for automatically-created patch plugins: `<MO2 mods>/FO4IDE New Plugins` by default, or the
`NewPluginFolder` setting.

No .NET runtime is required.

## Install on Linux and Steam Deck

Linux has no embedded window: `fo4ide` starts the same backend, serves the UI on a loopback port and
opens it in your default browser. Pick one package from the release page:

- **Debian, Ubuntu, Mint, Pop!_OS**: `sudo apt install ./FO4RecordEditor-<version>-linux-x64.deb`.
  It installs to `/opt/fo4ide`, with the launcher `/usr/bin/fo4ide` and an application-menu entry.
- **Any other distro, including Steam Deck / SteamOS, Arch and Fedora**: extract
  `FO4RecordEditor-<version>-linux-x64.tar.gz` and run `./install.sh`. It installs for your user into
  `~/.local/share/fo4ide` with the launcher `~/.local/bin/fo4ide`; `./uninstall.sh` removes it.
  On SteamOS this needs no root access and survives system updates.

Run `fo4ide` or launch FO4IDE from the application menu. In the sample MCP configs
(`mcp.sample.json` and `opencode.sample.json`), replace `/home/YOUR_USER/.local/bin/fo4ide` with the launcher path for your
install (`/usr/bin/fo4ide` for the `.deb`).

Archive wildcard and regex filters require Linux 5.4 or newer and a sandbox that permits pidfd operations, `clone3` and `close_range`. A sandbox that answers `clone3` with ENOSYS needs `clone` instead; one that answers `close_range` with ENOSYS or EINVAL needs a mounted `/proc`.

A few optional helper tools such as texconv, Archive2, PapyrusCompiler, or xWMAEncode may still be
Windows-only. Wine can be useful for panels that invoke those external programs. Plugin editing,
load-order analysis, Radicle archive support, the built-in Papyrus engine, and MCP do not require
Wine.

## AI integration through MCP

The native host does not embed a model-provider/session backend. AI inference and conversation
storage belong to the external client. FO4IDE exposes its native tool surface over MCP instead.

Start the stdio server with:

```text
fo4ide-host.exe --mcp
```

The full setup guide is in **[docs/MCP_SETUP.md](docs/MCP_SETUP.md)**. A minimal client config looks
like this:

```jsonc
{
  "mcpServers": {
    "fo4editor": {
      "type": "stdio",
      "command": "C:\\Tools\\FO4RecordEditor\\fo4ide-host.exe",
      "args": ["--mcp"]
    }
  }
}
```

- `--mcp` runs the host headless as a stdio MCP server.
- The server starts with no load order; the `open_plugin` tool loads a plugin by path.

The editor's AI panel is a handoff panel for this native MCP workflow. Actions such as
`Ask AI: what breaks?` place their generated prompt there for copying into an MCP-connected client.

## Modding tools

Mod Project, Image Tools, Creation Posts, weight painting and the PBR upgrade are described in
**[docs/MODDING_TOOLS.md](docs/MODDING_TOOLS.md)**.

## Command line

`fo4ide-host.exe` runs these without a window or a server. Run one per call.

```text
fo4ide-host.exe --check MyMod.esp [--contract contract.json] [--strict] [--scripts <dir>] [--data <dir>] [--plugins <plugins.txt>]
fo4ide-host.exe --quick-auto-clean MyMod.esp [--dry-run] [--data <dir>] [--plugins <plugins.txt>] [--allow-direct-saves]
fo4ide-host.exe --generate-previs Patch.esp (--cell <FormKey|EditorID>)... [--worldspace <FormKey|EditorID>] [--source <plugin>] [--dry-run]
fo4ide-host.exe --build-cdx <patch.esp> [--cell <FormKey|EditorID>]... [--worldspace <FormKey|EditorID>] [--dry-run]
fo4ide-host.exe --compile-papyrus <script.psc|folder> [--imports <dirs;...>] [--output <dir>] [--flags <file>] [--release] [--no-debug-info]
fo4ide-host.exe --compress-psg <plugin|file.psg> [--output <dir|file.csg>] [--dry-run]
```

- Every job takes `--json`. `--generate-precombined` is the same job as `--generate-previs`.
- Exit status is `0` when clean, `1` for findings or a partly done job, and `2` when it could not run.
- A FormKey is written `00ABCD:Plugin.esp`.
- Writes go through the same guards as the editor. Plugins and scripts must be under a configured
  workspace root, official content is never written, and editing a plugin inside Data needs
  `--allow-direct-saves`. A saved plugin is backed up beside it, and so is a `.cdx` that `--build-cdx` replaces: `.bak` keeps the first
  version replaced and `.bak1` the last. `--generate-previs` keeps no copy of the `.cdx` it rewrites.
- `--check` reads the plugin with its masters from the Data folder or the plugin's own folder. With
  `--data` or `--plugins` it uses that load order, and a master missing from it is an error. `--strict`
  also fails on warnings.
- `fo4ide-desktop.exe --vqsc` (or `--conflicts`) opens the window on the conflicts view.
  `fo4ide-host.exe --vqsc` opens no window; it serves the editor and prints an address that starts there.

The check reports duplicate and out-of-range FormIDs, a `nextObjectId` that disagrees with the file,
missing required subrecords, VMAD scripts that disagree with their compiled `.pex`, and any contract
you pin in JSON. The finding codes and the contract format are in [docs/MCP_SETUP.md](docs/MCP_SETUP.md).

## Visual scripting

Papyrus scripts can be edited as node graphs: events, branches, calls, variables, and execution
flow wired together instead of edited only as text. The native Papyrus engine handles parsing,
analysis, PEX generation/decompilation, and graph integration.

## Tool guides

- [Mod Manager](docs/MOD_MANAGER.md)
- [Plugin checks](docs/PLUGIN_CHECKS.md)
- [Voice Studio](docs/VOICE_STUDIO.md)
- [Papyrus language server](docs/PAPYRUS_LANGUAGE_SERVER.md)
- [Editing ActionScript 3](docs/ACTIONSCRIPT.md)
- [Import an image as a vector shape](docs/PNG_TO_SWF.md)

## Configuration

Settings live in `%APPDATA%\FO4RecordEditor\settings.json` on Windows and the normal XDG config
location on Linux. Paths are optional and can be configured from the UI. Tool-specific environment
variables include `PAPYRUS_COMPILER_PATH`,
`PAPYRUS_BASE_IMPORTS`, `CK_WIKI_PATH`, `FFMPEG_PATH`, `XWMAENCODE_PATH`, and `ARCHIVE2_PATH`.

The built-in Papyrus compiler does not require `PapyrusCompiler.exe`, but compiling scripts that
import vanilla game scripts still requires those `.psc` sources on the import path.

## Logs, backups and bug reports

- **Logs** are in `%APPDATA%\FO4RecordEditor\logs` on Windows and `~/.config/FO4RecordEditor/logs`
  on Linux. If FO4IDE crashes it writes a `FO4IDE-crash-*.dmp` file into the same folder.
- **Backups**: before FO4IDE first overwrites a plugin in a session, it saves a backup copy of that
  plugin. Keep your own backups of anything important regardless; this is alpha software.

### Reporting bugs

Open an issue at <https://github.com/G-A-R-D-E-N/Garden-Tools/issues>. Include what you did, the
FO4IDE version (shown in `build-info.txt` beside the executable), the newest log file from the logs
folder and, after a crash, the `.dmp` file.

## Package layout

Windows release packages use this layout:

```text
FO4RecordEditor.exe     native C++ editor + MCP server
radicle.dll             Radicle backend (C++ API + C ABI); must stay beside the exe
web\dist\               React UI loaded by WebView2
tools\                  optional external helper programs
sdk\                    Radicle C ABI headers and the import library
mcp.sample.json         sample MCP client configuration
opencode.sample.json    sample OpenCode MCP configuration
docs\MCP_SETUP.md       MCP setup and tool-surface documentation
THIRD_PARTY_NOTICES.md  component licences (web libraries: web\dist\THIRD_PARTY_LICENSES.txt)
build-info.txt          version, commit and Radicle ABI of this build
```

The executable looks for `web\dist\` beside itself first, which keeps packaged builds independent
of the source checkout. Radicle is linked as `radicle.dll`, so the editor starts only when that DLL
is in the same folder.

## Building from source

### Windows

Build prerequisites:

- Visual Studio 2022 with the Desktop development with C++ workload
- CMake 3.25+
- Rust toolchain (`cargo` / `rustc`)
- Python 3
- Node.js/npm
- Git and internet access for pinned dependencies

Build `radicle.dll`, the React UI (`rust-host/frontend/`), and the Rust + Tauri v2 desktop host
(`rust-host/`) with `publish.bat`, or create a release zip with `package.ps1`.
Both scripts build standalone Radicle + Rust/Tauri and do not invoke `dotnet`.

`publish.bat [deploy-folder]` also copies the build into that folder (for example an MO2 tools
folder); the folder can come from `FO4IDE_DEPLOY_DIR` instead, and with neither it only builds.
`package.ps1` bundles helper programs. ffmpeg is always included: when
`-AudioToolsDir` (`FO4IDE_AUDIO_TOOLS_DIR`) has no `ffmpeg.exe`, the
build downloads the pinned version listed in `tools/bundled-tools.json` and checks its SHA256. An
override that is not a file stops the build. The other helpers come from `-CkWikiPath`
(`CK_WIKI_PATH`), the rest of `-AudioToolsDir`, and, with
`-IncludeBaseScripts`, `-BaseScriptsPath` (`FO4IDE_BASE_SCRIPTS_DIR`). Any of those that is unset is
skipped with a warning, and the package still works without it.

A direct build is also available:

```powershell
# 1. Build standalone Radicle (produces radicle.dll)
cmake -S ../Radicle -B ../build/radicle-release -G "Visual Studio 17 2022" -A x64 -DRADICLE_BUILD_TESTS=OFF
cmake --build ../build/radicle-release --config Release --target radicle

# 2. Build the frontend
npm --prefix rust-host/frontend ci
npm --prefix rust-host/frontend run build

# 3. Build the Rust + Tauri v2 desktop host
cargo build --manifest-path rust-host/Cargo.toml --release -p fo4ide-desktop --features custom-protocol
```

### Linux

Install a C++23 toolchain, CMake/Ninja, Rust (`cargo`), Python 3, Node/npm, and WebKitGTK/Tauri
dependencies (plus `dpkg-deb` for the `.deb`), then run `./package-linux.sh`, which writes the
`.tar.gz` and `.deb` into `dist/`.

## License

FO4IDE is licensed GPL-3.0. See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for the
component list. The package contains no Bethesda game assets; it reads the files from the user's
installed game and mod setup.
