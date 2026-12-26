[CmdletBinding()]
param(
    [ValidatePattern('^[0-9A-Za-z][0-9A-Za-z._-]*\z')]
    [string] $Version = ((Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'rust-host\crates\fo4ide-desktop\tauri.conf.json') | ConvertFrom-Json).version + '-dev.' + (Get-Date -Format 'yyyyMMdd')),
    [string] $BuildDir = $env:FO4IDE_BUILD_DIR,
    [string] $CkWikiPath = $env:CK_WIKI_PATH,
    [string] $AudioToolsDir = $env:FO4IDE_AUDIO_TOOLS_DIR,
    [string] $BaseScriptsPath = $env:FO4IDE_BASE_SCRIPTS_DIR,
    [string] $SignPfx = $env:FO4IDE_SIGN_PFX,
    [string] $SignPassword = $env:FO4IDE_SIGN_PASSWORD,
    [string] $SignThumbprint = $env:FO4IDE_SIGN_THUMBPRINT,
    [string] $SignTimestampUrl = $(if ($env:FO4IDE_SIGN_TIMESTAMP_URL) { $env:FO4IDE_SIGN_TIMESTAMP_URL } else { 'http://timestamp.digicert.com' }),
    [switch] $SkipWeb,
    [switch] $SkipCkWiki,
    [switch] $SkipAudioTools,
    [switch] $SkipUsvfs,
    [switch] $IncludeBaseScripts
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$Root         = $PSScriptRoot
$RadicleSrc   = Join-Path $Root '..\Radicle'
$RadicleBuild = if ($BuildDir) { (Resolve-Path -LiteralPath $BuildDir).Path } else { Join-Path $Root '..\build\radicle-package-win-x64' }
$RustHostDir  = Join-Path $Root 'rust-host'
$FrontendDir  = Join-Path $RustHostDir 'frontend'
$Staging      = Join-Path $Root "dist\FO4RecordEditor-$Version"
$ZipPath      = Join-Path $Root "dist\FO4RecordEditor-$Version.zip"
# Invariant: every zip entry sits under this one folder; the updater accepts exactly one top-level folder.
$ZipRoot      = "FO4IDE-$Version"

function Step($msg) { Write-Host "`n==> $msg" -ForegroundColor Cyan }
function Warn($msg) { Write-Host "    ! $msg" -ForegroundColor Yellow }

Step 'Stopping any running FO4IDE processes'
Get-Process fo4ide-desktop, fo4ide-host, FO4RecordEditor -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 300

if (-not $SkipWeb) {
    Step 'Building the FO4IDE frontend (rust-host/frontend)'
    Push-Location $FrontendDir
    try {
        if (Test-Path 'package-lock.json') { npm ci } else { npm install }
        if ($LASTEXITCODE -ne 0) { throw 'npm install failed.' }
        npm run build
        if ($LASTEXITCODE -ne 0) { throw 'npm run build failed.' }
    } finally { Pop-Location }
} else {
    Warn 'Skipping the frontend build (-SkipWeb). rust-host\frontend\dist\ must already be current.'
}

$WebDist = Join-Path $FrontendDir 'dist'
if (-not (Test-Path $WebDist)) {
    throw "rust-host\frontend\dist\ does not exist. Run without -SkipWeb first."
}

Step 'Configuring and building shared Radicle (radicle.dll)'
if ($BuildDir) {
    Warn "Staging radicle.dll from the existing build in $RadicleBuild (-BuildDir); no CMake configure or build."
} else {
    $Generator = if ($env:FO4IDE_CMAKE_GENERATOR) { $env:FO4IDE_CMAKE_GENERATOR } else { 'Visual Studio 17 2022' }
    $Configure = @(
        '-S', $RadicleSrc,
        '-B', $RadicleBuild,
        '-G', $Generator,
        '-DRADICLE_SHARED=ON',
        '-DRADICLE_BUILD_TESTS=OFF',
        '-DRADICLE_BUILD_TOOLS=OFF',
        '-DCMAKE_DISABLE_FIND_PACKAGE_ZLIB=ON',
        '-DRADICLE_PRECOMPILE_HEADERS=ON'
    )
    if ($Generator -match 'Visual Studio') {
        $Configure += @('-A', 'x64')
    } else {
        $Configure += @('-DCMAKE_BUILD_TYPE=Release')
    }
    if ($env:ZLIB_SRC) {
        $Configure += "-DFETCHCONTENT_SOURCE_DIR_RADICLE_ZLIB=$env:ZLIB_SRC"
    }
    if ($env:CCACHE) {
        $Configure += @("-DCMAKE_C_COMPILER_LAUNCHER=$env:CCACHE", "-DCMAKE_CXX_COMPILER_LAUNCHER=$env:CCACHE")
    }
    $Configured = $false
    for ($attempt = 1; $attempt -le 3; $attempt++) {
        & cmake @Configure
        if ($LASTEXITCODE -eq 0) { $Configured = $true; break }
        if ($attempt -lt 3) {
            Write-Warning "CMake configure failed (attempt $attempt); retrying because CI egress is flaky."
            Start-Sleep -Seconds (15 * $attempt)
        }
    }
    if (-not $Configured) { throw 'Radicle CMake configure failed.' }

    cmake --build $RadicleBuild --config Release --target fo4
    if ($LASTEXITCODE -ne 0) { throw 'Radicle C++ build failed. Scroll up for the compiler error.' }
}

Step 'Building FO4IDE Rust + Tauri v2 workspace (Release)'
Push-Location $RustHostDir
try {
    cargo build --release --workspace --features fo4ide-desktop/custom-protocol
    if ($LASTEXITCODE -ne 0) { throw 'Rust workspace build failed.' }
} finally { Pop-Location }

$CargoTarget = if ($env:CARGO_TARGET_DIR) { $env:CARGO_TARGET_DIR } else { Join-Path $RustHostDir 'target' }
$DesktopExe = Join-Path $CargoTarget 'release\fo4ide-desktop.exe'
$HostExe    = Join-Path $CargoTarget 'release\fo4ide-host.exe'
if (-not (Test-Path -LiteralPath $DesktopExe -PathType Leaf)) {
    throw "fo4ide-desktop.exe was not found at $DesktopExe"
}
if (-not (Test-Path -LiteralPath $HostExe -PathType Leaf)) {
    throw "fo4ide-host.exe was not found at $HostExe"
}

Step 'Locating the Radicle backend library'
$RadicleDll = Get-ChildItem $RadicleBuild -Filter 'radicle.dll' -Recurse -File |
    Sort-Object LastWriteTime -Descending |
    Select-Object -First 1 -ExpandProperty FullName
if (-not $RadicleDll -or -not (Test-Path $RadicleDll)) {
    throw "radicle.dll was not found under $RadicleBuild"
}

Step 'Staging the package'
if (Test-Path $Staging) { Remove-Item $Staging -Recurse -Force }
New-Item -ItemType Directory -Path $Staging -Force | Out-Null
Copy-Item $DesktopExe (Join-Path $Staging 'fo4ide-desktop.exe') -Force
Copy-Item $HostExe (Join-Path $Staging 'fo4ide-host.exe') -Force
Copy-Item $RadicleDll (Join-Path $Staging 'radicle.dll') -Force

Step 'Staging the Visual C++ runtime (app-local deployment)'
$RedistRoot = $env:VCToolsRedistDir
if (-not $RedistRoot -or -not (Test-Path -LiteralPath $RedistRoot -PathType Container)) {
    $VsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $RedistRoot = $null
    if (Test-Path -LiteralPath $VsWhere) {
        $VsPath = & $VsWhere -latest -products * -property installationPath
        if ($VsPath) {
            $RedistRoot = Get-ChildItem -LiteralPath (Join-Path $VsPath.Trim() 'VC\Redist\MSVC') -Directory -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -match '^\d+\.\d+\.\d+$' } |
                Sort-Object { [version]$_.Name } -Descending |
                Select-Object -First 1 -ExpandProperty FullName
        }
    }
}
$CrtDir = $null
if ($RedistRoot) {
    $CrtDir = Get-ChildItem -LiteralPath (Join-Path $RedistRoot 'x64') -Directory -Filter 'Microsoft.VC14*.CRT' -ErrorAction SilentlyContinue |
        Select-Object -First 1 -ExpandProperty FullName
}
if (-not $CrtDir) {
    throw 'The Visual C++ runtime DLLs were not found (VCToolsRedistDir unset and vswhere found no VC\Redist\MSVC\<version>\x64\Microsoft.VC14*.CRT). Run from a Visual Studio developer shell or install the C++ x64 tools; without them the zip would need the VC++ Redistributable again.'
}
$CrtDlls = @(Get-ChildItem -LiteralPath $CrtDir -Filter '*.dll' -File)
foreach ($required in 'vcruntime140.dll', 'vcruntime140_1.dll', 'msvcp140.dll') {
    if ($CrtDlls.Name -notcontains $required) { throw "$required is missing from $CrtDir" }
}
$CrtDlls | Copy-Item -Destination $Staging -Force
Write-Host "    $($CrtDlls.Count) runtime DLLs from $CrtDir"

$PrevisBaseline = Join-Path $Root '..\Radicle\testdata\previs\vanilla_1_11_240_broken.tsv'
if (-not (Test-Path -LiteralPath $PrevisBaseline -PathType Leaf)) {
    throw "The pinned vanilla broken-cell list was not found at $PrevisBaseline"
}
$PrevisStage = Join-Path $Staging 'data\previs'
New-Item -ItemType Directory -Path $PrevisStage -Force | Out-Null
Copy-Item -LiteralPath $PrevisBaseline $PrevisStage -Force

$DictionaryStage = Join-Path $Staging 'data\cmudict'
New-Item -ItemType Directory -Path $DictionaryStage -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $RustHostDir 'crates\fo4ide-host\assets\cmudict\LICENSE') $DictionaryStage -Force

$SdkInclude = Join-Path $Staging 'sdk\include\fo4'
New-Item -ItemType Directory -Path $SdkInclude -Force | Out-Null
Copy-Item (Join-Path $Root '..\Radicle\include\fo4\c_api*.h') $SdkInclude -Force
if ((Get-ChildItem $SdkInclude -Filter '*.h' -File).Count -eq 0) {
    throw "The Radicle C ABI headers were not found under $Root\..\Radicle\include\fo4"
}
$RadicleLib = Get-ChildItem $RadicleBuild -Filter 'radicle.lib' -Recurse -File |
    Sort-Object LastWriteTime -Descending |
    Select-Object -First 1 -ExpandProperty FullName
if ($RadicleLib) {
    $SdkLib = New-Item -ItemType Directory -Path (Join-Path $Staging 'sdk\lib') -Force
    Copy-Item $RadicleLib $SdkLib -Force
} else {
    Warn 'radicle.lib was not found; C++ consumers will need it from a local build.'
}

$WebStage = Join-Path $Staging 'web\dist'
New-Item -ItemType Directory -Path $WebStage -Force | Out-Null
Copy-Item (Join-Path $WebDist '*') $WebStage -Recurse -Force

$ScriptsStage = Join-Path $Staging 'scripts'
New-Item -ItemType Directory -Path $ScriptsStage -Force | Out-Null
Copy-Item (Join-Path $Root 'scripts\*') $ScriptsStage -Recurse -Force

Step 'Bundling optional external tools'

if (-not $SkipCkWiki) {
    if ($CkWikiPath -and (Test-Path -LiteralPath $CkWikiPath -PathType Container)) {
        $dest = Join-Path $Staging 'tools\ckwiki\fallout4'
        New-Item -ItemType Directory -Path $dest -Force | Out-Null
        Copy-Item -Path (Join-Path ([WildcardPattern]::Escape($CkWikiPath)) '*') $dest -Recurse -Force
        $count = (Get-ChildItem $dest -Filter '*.html' -Recurse -File).Count
        Write-Host "    CK Wiki mirror ($count pages)"
    } else {
        Warn "CK wiki mirror not bundled: -CkWikiPath / CK_WIKI_PATH is unset or not a folder ('$CkWikiPath'); offline wiki lookups then need CK_WIKI_PATH on the target machine."
    }
} else {
    Warn 'Skipping the CK Wiki mirror (-SkipCkWiki).'
}

if (-not $SkipAudioTools) {
    $audioDest = Join-Path $Staging 'tools\audio'
    New-Item -ItemType Directory -Path $audioDest -Force | Out-Null
    $audioDirGiven = $AudioToolsDir -and (Test-Path -LiteralPath $AudioToolsDir -PathType Container)
    if ($audioDirGiven -and (Test-Path -LiteralPath (Join-Path $AudioToolsDir 'ffmpeg.exe') -PathType Leaf)) {
        Copy-Item -LiteralPath (Join-Path $AudioToolsDir 'ffmpeg.exe') $audioDest -Force
        Write-Host "    ffmpeg.exe override ($AudioToolsDir)"
    } else {
        & (Join-Path $Root 'tools\fetch-bundled-tools.ps1') -StagingDir $Staging -Id ffmpeg
    }
    if ($audioDirGiven) {
        $missing = @()
        foreach ($exe in 'xWMAEncode.exe', 'BmlFuzEncode.exe', 'BmlFuzDecode.exe') {
            $src = Join-Path $AudioToolsDir $exe
            if (Test-Path $src) { Copy-Item $src $audioDest -Force } else { $missing += $exe }
        }
        if ($missing.Count -eq 0) {
            Write-Host '    xWMAEncode.exe, BmlFuzEncode.exe, BmlFuzDecode.exe'
        } else {
            Warn "Missing from ${AudioToolsDir}: $($missing -join ', ')"
        }
    } else {
        Warn "xWMAEncode.exe and BmlFuz*.exe not bundled: -AudioToolsDir / FO4IDE_AUDIO_TOOLS_DIR is unset or not a folder ('$AudioToolsDir'); configure XWMAENCODE_PATH and BMLFUZ*_PATH on the target machine if needed."
    }
} else {
    Warn 'Skipping the audio tools (-SkipAudioTools).'
}

if (-not $SkipUsvfs) {
    & (Join-Path $Root 'tools\fetch-bundled-tools.ps1') -StagingDir $Staging -Id usvfs
    Copy-Item -LiteralPath (Join-Path $Root 'licenses\usvfs-dependencies.md') (Join-Path $Staging 'tools\usvfs') -Force
} else {
    Warn 'Skipping usvfs (-SkipUsvfs); the mod manager then cannot launch through the virtual file system.'
}

if ($IncludeBaseScripts) {
    if ($BaseScriptsPath -and (Test-Path -LiteralPath $BaseScriptsPath -PathType Container)) {
        $dest = Join-Path $Staging 'tools\papyrus\Base'
        New-Item -ItemType Directory -Path $dest -Force | Out-Null
        Copy-Item -Path (Join-Path ([WildcardPattern]::Escape($BaseScriptsPath)) '*') $dest -Recurse -Force
        Warn 'Bundled vanilla Papyrus base scripts. These are Bethesda assets; do not redistribute this build.'
    } else {
        Warn "-IncludeBaseScripts was set but -BaseScriptsPath / FO4IDE_BASE_SCRIPTS_DIR is unset or not a folder ('$BaseScriptsPath')."
    }
}

Step 'Adding docs and the sample MCP config'
foreach ($f in 'README.md', 'LICENSE', 'THIRD_PARTY_NOTICES.md') {
    Copy-Item (Join-Path $Root $f) $Staging -Force
}

$ShippedDocs = 'MCP_SETUP.md'
$DocsDest = New-Item -ItemType Directory -Path (Join-Path $Staging 'docs') -Force
foreach ($d in $ShippedDocs) {
    $src = Join-Path $Root "docs\$d"
    if (-not (Test-Path $src)) { throw "Shipped doc missing: $src" }
    Copy-Item $src $DocsDest -Force
}

@'
{
  "mcpServers": {
    "fo4editor": {
      "type": "stdio",
      "command": "C:\\PUT\\THE\\FULL\\PATH\\HERE\\fo4ide-host.exe",
      "args": ["--mcp"]
    }
  }
}
'@ | Set-Content (Join-Path $Staging 'mcp.sample.json') -Encoding UTF8

@'
{
  "$schema": "https://opencode.ai/config.json",
  "mcp": {
    "fo4editor": {
      "type": "local",
      "command": [
        "C:\\PUT\\THE\\FULL\\PATH\\HERE\\fo4ide-host.exe",
        "--mcp"
      ],
      "enabled": true,
      "timeout": 360000
    }
  }
}
'@ | Set-Content (Join-Path $Staging 'opencode.sample.json') -Encoding UTF8

Step 'Writing build metadata'
$Commit = 'unknown'
try {
    $resolved = (& git -C $Root rev-parse HEAD 2>$null)
    if ($LASTEXITCODE -eq 0 -and $resolved) { $Commit = $resolved.Trim() }
} catch {
    $Commit = 'unknown'
}
$Abi = 'unknown'
$AbiHeader = Join-Path $Root '..\Radicle\include\fo4\c_api.h'
if (Test-Path -LiteralPath $AbiHeader) {
    $major = Select-String -LiteralPath $AbiHeader -Pattern '^\s*#define\s+RADICLE_ABI_MAJOR\s+(\d+)u?\s*$' |
        Select-Object -First 1
    $minor = Select-String -LiteralPath $AbiHeader -Pattern '^\s*#define\s+RADICLE_ABI_MINOR\s+(\d+)u?\s*$' |
        Select-Object -First 1
    if ($major -and $minor) { $Abi = $major.Matches[0].Groups[1].Value + '.' + $minor.Matches[0].Groups[1].Value }
}
if ($env:GITHUB_ACTIONS) {
    if ($Commit -notmatch '^[0-9a-f]{40}$') { throw "CI build metadata: commit '$Commit' is not a 40-character hex SHA." }
    if ($Abi -notmatch '^[0-9]+\.[0-9]+$') { throw "CI build metadata: Radicle ABI '$Abi' is not MAJOR.MINOR." }
}
$BuildInfo = @(
    'product=FO4IDE'
    "version=$Version"
    "commit=$Commit"
    "radicle_abi=$Abi"
    "built_at_utc=$((Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ'))"
    'runtime=Rust + Tauri v2 + Radicle C++23; no .NET runtime required'
    'requires=Microsoft Edge WebView2 Runtime (x64); the Visual C++ runtime DLLs ship beside fo4ide-desktop.exe'
)
Set-Content -LiteralPath (Join-Path $Staging 'build-info.txt') -Value $BuildInfo -Encoding ascii
Write-Host "    version=$Version commit=$Commit"

Step 'Authenticode signing'
function Find-SignTool {
    $cmd = Get-Command signtool.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $kits = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin'
    if (Test-Path -LiteralPath $kits) {
        $found = Get-ChildItem -LiteralPath $kits -Filter signtool.exe -Recurse -File -ErrorAction SilentlyContinue |
            Where-Object { $_.FullName -match '\\x64\\signtool\.exe$' } |
            Sort-Object FullName -Descending |
            Select-Object -First 1
        if ($found) { return $found.FullName }
    }
    return $null
}
if (-not $SignPfx -and -not $SignThumbprint) {
    Write-Host '    No signing certificate configured (FO4IDE_SIGN_PFX / FO4IDE_SIGN_THUMBPRINT unset); leaving the binaries unsigned.'
} else {
    $signTool = Find-SignTool
    if (-not $signTool) { throw 'Signing was requested but signtool.exe was not found (install the Windows SDK).' }
    $tempPfx = $null
    try {
        $certArgs = @()
        if ($SignPfx) {
            $pfxPath = $SignPfx
            if (-not (Test-Path -LiteralPath $SignPfx -PathType Leaf)) {
                try { $pfxBytes = [Convert]::FromBase64String($SignPfx.Trim()) }
                catch { throw 'FO4IDE_SIGN_PFX is neither an existing file nor valid base64.' }
                $tempPfx = Join-Path ([IO.Path]::GetTempPath()) ([IO.Path]::GetRandomFileName() + '.pfx')
                [IO.File]::WriteAllBytes($tempPfx, $pfxBytes)
                $pfxPath = $tempPfx
            }
            $certArgs = @('/f', $pfxPath)
            if ($SignPassword) { $certArgs += @('/p', $SignPassword) }
        } else {
            $certArgs = @('/sha1', $SignThumbprint)
        }
        foreach ($name in 'fo4ide-desktop.exe', 'fo4ide-host.exe', 'radicle.dll') {
            $target = Join-Path $Staging $name
            $signed = $false
            for ($attempt = 1; $attempt -le 3 -and -not $signed; $attempt++) {
                $previousPreference = $ErrorActionPreference
                $ErrorActionPreference = 'Continue'
                $signOut = & $signTool sign /fd SHA256 /td SHA256 /tr $SignTimestampUrl @certArgs $target 2>&1
                $signExit = $LASTEXITCODE
                $ErrorActionPreference = $previousPreference
                if ($signExit -eq 0) { $signed = $true }
                else {
                    $signOut | ForEach-Object { Write-Host "    signtool: $_" }
                    if ($attempt -lt 3) { Start-Sleep -Seconds (5 * $attempt) }
                }
            }
            if (-not $signed) { throw "signtool failed to sign $name after 3 attempts (certificate or timestamp server $SignTimestampUrl)." }
            Write-Host "    signed $name"
        }
    } finally {
        if ($tempPfx -and (Test-Path -LiteralPath $tempPfx)) { Remove-Item -LiteralPath $tempPfx -Force }
    }
}

Step 'Zipping'
if (Test-Path $ZipPath) { Remove-Item $ZipPath -Force }
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$stagePrefix = (Get-Item -LiteralPath $Staging).FullName.TrimEnd('\') + '\'
$archive = [System.IO.Compression.ZipFile]::Open($ZipPath, [System.IO.Compression.ZipArchiveMode]::Create)
try {
    Get-ChildItem -LiteralPath $Staging -Recurse -File -Force | ForEach-Object {
        $entry = $ZipRoot + '/' + $_.FullName.Substring($stagePrefix.Length).Replace('\', '/')
        [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
            $archive, $_.FullName, $entry, [System.IO.Compression.CompressionLevel]::Optimal)
    }
} catch {
    $failure = $_
    try { $archive.Dispose() } catch { Warn "could not close the zip: $($_.Exception.Message)" }
    try { Remove-Item -LiteralPath $ZipPath -Force } catch { Warn "could not remove the partial zip $ZipPath" }
    throw $failure
} finally {
    $archive.Dispose()
}

$sizeMb = [math]::Round((Get-Item $ZipPath).Length / 1MB, 1)
Write-Host "`n============================================================" -ForegroundColor Green
Write-Host " Packaged: $ZipPath" -ForegroundColor Green
Write-Host " Size:     $sizeMb MB"
Write-Host ' Runtime:  Rust + Tauri v2 + Radicle C++23; no .NET runtime required'
Write-Host ' Needs:    Microsoft Edge WebView2 Runtime (x64)'
Write-Host '          (Visual C++ runtime DLLs ship beside the exe)'
Write-Host "============================================================`n" -ForegroundColor Green
