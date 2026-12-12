[CmdletBinding()]
param(
    [ValidatePattern('^[0-9A-Za-z][0-9A-Za-z._-]*\z')]
    [string] $Version = ((Select-String -LiteralPath (Join-Path $PSScriptRoot 'native\CMakeLists.txt') -Pattern '^\s*project\(\s*FO4IDENative\s+VERSION\s+(\d+\.\d+\.\d+)' | Select-Object -First 1).Matches[0].Groups[1].Value + '-dev.' + (Get-Date -Format 'yyyyMMdd')),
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
    [switch] $IncludeBaseScripts
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$Root        = $PSScriptRoot
$NativeDir   = Join-Path $Root 'native'
# -BuildDir stages an existing configured build (CI builds once with Ninja and
# runs this script against that tree). Without it the script configures and
# builds its own Visual Studio tree, which is what a release machine does.
$NativeBuild = if ($BuildDir) { (Resolve-Path -LiteralPath $BuildDir).Path } else { Join-Path $NativeDir 'build\package-win-x64' }
$WebDir      = Join-Path $Root 'web'
$Staging     = Join-Path $Root "dist\FO4RecordEditor-$Version"
$ZipPath     = Join-Path $Root "dist\FO4RecordEditor-$Version.zip"
# Invariant: every zip entry sits under this one folder; the updater accepts exactly one top-level folder.
$ZipRoot     = "FO4IDE-$Version"

function Step($msg) { Write-Host "`n==> $msg" -ForegroundColor Cyan }
function Warn($msg) { Write-Host "    ! $msg" -ForegroundColor Yellow }

Step 'Stopping any running FO4RecordEditor.exe'
Get-Process FO4RecordEditor -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 300

if (-not $SkipWeb) {
    Step 'Building the web UI'
    Push-Location $WebDir
    try {
        if (Test-Path 'package-lock.json') { npm ci } else { npm install }
        if ($LASTEXITCODE -ne 0) { throw 'npm install failed.' }
        npm run build
        if ($LASTEXITCODE -ne 0) { throw 'npm run build failed.' }
    } finally { Pop-Location }
} else {
    Warn 'Skipping the web build (-SkipWeb). web\dist\ must already be current.'
}

$WebDist = Join-Path $WebDir 'dist'
if (-not (Test-Path $WebDist)) {
    throw "web\dist\ does not exist. Run without -SkipWeb; the native window will not render without it."
}

Step 'Writing the web library licences'
node (Join-Path $WebDir 'scripts\write-licenses.mjs') $WebDist
if ($LASTEXITCODE -ne 0) { throw 'write-licenses.mjs failed; run npm ci in web first.' }

Step 'Configuring the native C++ host'
if ($BuildDir) {
    Warn "Staging from the existing build in $NativeBuild (-BuildDir); no configure or build."
} else {
    $Generator = if ($env:FO4IDE_CMAKE_GENERATOR) { $env:FO4IDE_CMAKE_GENERATOR } else { 'Visual Studio 17 2022' }
    $Configure = @(
        '-S', $NativeDir,
        '-B', $NativeBuild,
        '-G', $Generator,
        '-DFO4IDE_BUILD_TESTS=OFF',
        '-DFO4IDE_BUILD_HTTP=ON',
        # Radicle is the editor's backend: build one radicle.dll that carries the
        # C++ API and the C ABI, and link the editor against it.
        '-DRADICLE_SHARED=ON',
        # Force the pinned static fallback so release packages never depend on an
        # arbitrary developer-machine zlib DLL.
        '-DCMAKE_DISABLE_FIND_PACKAGE_ZLIB=ON',
        '-DRADICLE_PRECOMPILE_HEADERS=ON'
    )
    if ($Generator -match 'Visual Studio') {
        $Configure += @('-A', 'x64')
    } else {
        # A single-config generator requires the build type at configure time;
        # --config Release is otherwise a silent no-op and ships a Debug exe.
        $Configure += @('-DCMAKE_BUILD_TYPE=Release')
    }
    if ($env:ZLIB_SRC) {
        # The CI runner must reuse its cached pinned zlib instead of cloning GitHub.
        $Configure += "-DFETCHCONTENT_SOURCE_DIR_FO4IDE_ZLIB=$env:ZLIB_SRC"
    }
    if ($env:CCACHE) {
        # The release lane sets up ccache, so it must actually reach the compilers.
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
    if (-not $Configured) { throw 'Native CMake configure failed.' }

    Step 'Building FO4RecordEditor.exe (Release)'
    cmake --build $NativeBuild --config Release --target fo4ide
    if ($LASTEXITCODE -ne 0) { throw 'Native C++ build failed. Scroll up for the compiler error.' }
}

$NativeExe = Get-ChildItem $NativeBuild -Filter 'FO4RecordEditor.exe' -Recurse -File |
    Sort-Object LastWriteTime -Descending |
    Select-Object -First 1
if ($null -eq $NativeExe) {
    throw "Native build completed but FO4RecordEditor.exe was not found under $NativeBuild"
}

Step 'Locating the Radicle backend library'
# The editor links against radicle.dll (Radicle is its backend), so the linker
# puts the DLL next to the executable it loaded. Look there first, then fall
# back to a search so a changed output directory cannot break packaging.
$RadicleDll = Join-Path (Split-Path $NativeExe.FullName) 'radicle.dll'
if (-not (Test-Path $RadicleDll)) {
    $RadicleDll = Get-ChildItem $NativeBuild -Filter 'radicle.dll' -Recurse -File |
        Sort-Object LastWriteTime -Descending |
        Select-Object -First 1 -ExpandProperty FullName
}
if (-not $RadicleDll -or -not (Test-Path $RadicleDll)) {
    throw "The editor was built against a shared Radicle but radicle.dll was not found under $NativeBuild"
}

Step 'Staging the package'
if (Test-Path $Staging) { Remove-Item $Staging -Recurse -Force }
New-Item -ItemType Directory -Path $Staging -Force | Out-Null
Copy-Item $NativeExe.FullName (Join-Path $Staging 'FO4RecordEditor.exe') -Force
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

$SdkInclude = Join-Path $Staging 'sdk\include\fo4'
New-Item -ItemType Directory -Path $SdkInclude -Force | Out-Null
Copy-Item (Join-Path $Root '..\Radicle\include\fo4\c_api*.h') $SdkInclude -Force
if ((Get-ChildItem $SdkInclude -Filter '*.h' -File).Count -eq 0) {
    throw "The Radicle C ABI headers were not found under $Root\..\Radicle\include\fo4"
}
$RadicleLib = Get-ChildItem $NativeBuild -Filter 'radicle.lib' -Recurse -File |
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
      "command": "C:\\PUT\\THE\\FULL\\PATH\\HERE\\FO4RecordEditor.exe",
      "args": ["--mcp", "--mo2", "C:\\PUT\\YOUR\\MO2\\INSTANCE\\HERE"]
    }
  }
}
'@ | Set-Content (Join-Path $Staging 'mcp.sample.json') -Encoding UTF8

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
    'product=FO4RecordEditor'
    "version=$Version"
    "commit=$Commit"
    "radicle_abi=$Abi"
    "built_at_utc=$((Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ'))"
    'runtime=native C++23; no .NET runtime required'
    'requires=Microsoft Edge WebView2 Runtime (x64); the Visual C++ runtime DLLs ship beside FO4RecordEditor.exe'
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
        foreach ($name in 'FO4RecordEditor.exe', 'radicle.dll') {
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
    $archive.Dispose()
    Remove-Item -LiteralPath $ZipPath -Force
    throw
} finally {
    $archive.Dispose()
}

$sizeMb = [math]::Round((Get-Item $ZipPath).Length / 1MB, 1)
Write-Host "`n============================================================" -ForegroundColor Green
Write-Host " Packaged: $ZipPath" -ForegroundColor Green
Write-Host " Size:     $sizeMb MB"
Write-Host ' Runtime:  native C++23; no .NET runtime required'
Write-Host ' Needs:    Microsoft Edge WebView2 Runtime (x64)'
Write-Host '          (Visual C++ runtime DLLs ship beside the exe)'
Write-Host "============================================================`n" -ForegroundColor Green
