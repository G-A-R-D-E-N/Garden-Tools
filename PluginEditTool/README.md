# FO4IDE

FO4IDE is a native C++23 Fallout 4 plugin IDE that reads and writes real `.esp`/`.esm`/`.esl`
files. Two things live in one executable:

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

Run `fo4ide` or launch FO4IDE from the application menu. In the sample MCP config
(`mcp.sample.json`), replace `/home/YOUR_USER/.local/bin/fo4ide` with the launcher path for your
install (`/usr/bin/fo4ide` for the `.deb`).

Archive wildcard and regex filters require Linux 5.11 or newer and a sandbox that permits `clone3`, pidfd operations and `close_range`.

A few optional helper tools such as texconv, Archive2, PapyrusCompiler, or xWMAEncode may still be
Windows-only. Wine can be useful for panels that invoke those external programs. Plugin editing,
load-order analysis, Radicle archive support, the built-in Papyrus engine, and MCP do not require
Wine.

## AI integration through MCP

The native host does not embed a model-provider/session backend. AI inference and conversation
storage belong to the external client. FO4IDE exposes its native tool surface over MCP instead.

Start the stdio server with:

```text
FO4RecordEditor.exe --mcp
```

The full setup guide is in **[docs/MCP_SETUP.md](docs/MCP_SETUP.md)**. A minimal client config looks
like this:

```jsonc
{
  "mcpServers": {
    "fo4editor": {
      "type": "stdio",
      "command": "C:\\Tools\\FO4RecordEditor\\FO4RecordEditor.exe",
      "args": ["--mcp", "--mo2", "C:\\Modlists\\My Modlist"]
    }
  }
}
```

- `--mcp` runs the C++ host headless as a stdio MCP server.
- `--mo2 <instance>` points it at an MO2 instance and active profile.
- Without `--mo2` the server starts empty; the `open_plugin` tool loads a plugin by path.

The editor's AI panel is a handoff panel for this native MCP workflow. Actions such as
`Ask AI: what breaks?` place their generated prompt there for copying into an MCP-connected client.

## Checking a plugin without an editor

The same validation the `validate_plugin` tool runs is available from the command line, so a build
script or a mod's CI can gate on it:

```text
FO4RecordEditor.exe --check MyMod.esp [--contract contract.json] [--json] [--strict] [--scripts <dir>]
```

It opens no window and needs no MO2 profile. It reports duplicate and out-of-range FormIDs, a
`nextObjectId` that disagrees with the file, missing required subrecords, VMAD scripts that disagree with
their compiled `.pex`, and any contract you pin in JSON. A HEDR count that disagrees, empty magic-effect
lists, unbound script objects and unresolved scripts are warnings, and a quest script that is not Start
Game Enabled is a note. Every field reading behind those checks matches the Radicle plugin reader and writer.

Exit status is `0` when clean, `1` when there are errors, and `2` when the check could not run.
`--strict` also fails on warnings, and `--json` prints the machine-readable report. Without a profile
the master and load-order checks are reported as skipped instead of guessed. The finding codes, the
contract format and the CLI are documented in [docs/MCP_SETUP.md](docs/MCP_SETUP.md).

## Visual scripting

Papyrus scripts can be edited as node graphs: events, branches, calls, variables, and execution
flow wired together instead of edited only as text. The native Papyrus engine handles parsing,
analysis, PEX generation/decompilation, and graph integration.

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
- Python 3
- Node.js/npm
- Git and internet access for pinned CMake FetchContent dependencies

Build the UI and native host with `publish.bat`, or create a release zip with `package.ps1`.
Both scripts build C++ with CMake and do not invoke `dotnet`.

`publish.bat [deploy-folder]` also copies the build into that folder (for example an MO2 tools
folder); the folder can come from `FO4IDE_DEPLOY_DIR` instead, and with neither it only builds.
`package.ps1` bundles helper programs. ffmpeg is always included: when
`-AudioToolsDir` (`FO4IDE_AUDIO_TOOLS_DIR`) has no `ffmpeg.exe`, the
build downloads the pinned version listed in `tools/bundled-tools.json` and checks its SHA256. An
override that is not a file stops the build. The other helpers come from `-CkWikiPath`
(`CK_WIKI_PATH`), the rest of `-AudioToolsDir`, and, with
`-IncludeBaseScripts`, `-BaseScriptsPath` (`FO4IDE_BASE_SCRIPTS_DIR`). Any of those that is unset is
skipped with a warning, and the package still works without it.

A direct native build is also available:

```powershell
cmake -S native -B native/build/release -G "Visual Studio 17 2022" -A x64 `
  -DFO4IDE_BUILD_TESTS=OFF
cmake --build native/build/release --config Release --target fo4ide
```

### Linux

Install a C++23 toolchain, CMake/Ninja, Python 3 and Node/npm (plus `dpkg-deb` for the `.deb`), then
run `./package-linux.sh`, which writes the `.tar.gz` and `.deb` into `dist/`. No GTK or WebKit
packages are needed.

## License

FO4IDE is licensed GPL-3.0. See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for the
component list. The package contains no Bethesda game assets; it reads the files from the user's
installed game and mod setup.
