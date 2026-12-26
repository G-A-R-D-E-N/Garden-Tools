@echo off
setlocal EnableExtensions EnableDelayedExpansion

REM Builds and deploys the FO4IDE Rust + Tauri v2 desktop host + shared Radicle DLL.
REM Requires Visual Studio 2022 C++ tools, CMake, Rust (cargo), Python 3, and Node/npm.
REM Usage: publish.bat [deploy-folder]. The folder can also come from FO4IDE_DEPLOY_DIR; with neither, the build is made but not copied anywhere.

set "ROOT=%~dp0"
set "RADICLE_BUILD=%ROOT%..\build\radicle-publish-win-x64"
set "DEPLOY=%~1"
if not defined DEPLOY set "DEPLOY=%FO4IDE_DEPLOY_DIR%"

pushd "%ROOT%"

REM Stop any running binaries so Windows does not keep the old exe locked.
taskkill /IM fo4ide-desktop.exe /F >nul 2>nul
taskkill /IM fo4ide-host.exe /F >nul 2>nul

pushd "rust-host\frontend"
if exist "package-lock.json" (
  call npm ci
) else (
  call npm install
)
if errorlevel 1 ( popd & echo FRONTEND DEPENDENCY INSTALL FAILED. & popd & exit /b 1 )
call npm run build
if errorlevel 1 ( popd & echo FRONTEND BUILD FAILED. & popd & exit /b 1 )
popd

if not exist "rust-host\frontend\dist\" (
  echo rust-host\frontend\dist was not produced.
  popd
  exit /b 1
)

echo Configuring shared Radicle (radicle.dll)...
cmake -S "..\Radicle" -B "%RADICLE_BUILD%" -G "Visual Studio 17 2022" -A x64 ^
  -DRADICLE_SHARED=ON ^
  -DRADICLE_BUILD_TESTS=OFF ^
  -DRADICLE_BUILD_TOOLS=OFF ^
  -DCMAKE_DISABLE_FIND_PACKAGE_ZLIB=ON
if errorlevel 1 (
  echo RADICLE CMAKE CONFIGURE FAILED.
  popd
  exit /b 1
)

echo Building shared Radicle (radicle.dll)...
cmake --build "%RADICLE_BUILD%" --config Release --target fo4
if errorlevel 1 (
  echo RADICLE BUILD FAILED.
  popd
  exit /b 1
)

echo Building FO4IDE Rust + Tauri v2 workspace...
pushd "rust-host"
cargo build --release --workspace --features fo4ide-desktop/custom-protocol
if errorlevel 1 ( popd & echo RUST WORKSPACE BUILD FAILED. & popd & exit /b 1 )
popd

set "DESKTOP_EXE=%ROOT%rust-host\target\release\fo4ide-desktop.exe"
set "HOST_EXE=%ROOT%rust-host\target\release\fo4ide-host.exe"
if not exist "!DESKTOP_EXE!" (
  echo fo4ide-desktop.exe was not found at !DESKTOP_EXE!.
  popd
  exit /b 1
)

set "RADICLE_DLL="
for /r "%RADICLE_BUILD%" %%F in (radicle.dll) do set "RADICLE_DLL=%%~fF"
if not defined RADICLE_DLL (
  echo radicle.dll was not found under %RADICLE_BUILD%.
  popd
  exit /b 1
)

echo Desktop executable: !DESKTOP_EXE!

if not defined DEPLOY (
  echo No deploy folder given; skipping the deploy step. Pass one as the first argument or set FO4IDE_DEPLOY_DIR.
) else if exist "%DEPLOY%\" (
  echo Deploying to folder: !DEPLOY!
  copy /Y "!DESKTOP_EXE!" "%DEPLOY%\fo4ide-desktop.exe" >nul
  if errorlevel 1 ( echo Failed to copy fo4ide-desktop.exe. & popd & exit /b 1 )
  copy /Y "!HOST_EXE!" "%DEPLOY%\fo4ide-host.exe" >nul
  if errorlevel 1 ( echo Failed to copy fo4ide-host.exe. & popd & exit /b 1 )
  copy /Y "!RADICLE_DLL!" "%DEPLOY%\radicle.dll" >nul
  if errorlevel 1 ( echo Failed to copy radicle.dll. & popd & exit /b 1 )

  if exist "%DEPLOY%\sdk\include\fo4\" rmdir /S /Q "%DEPLOY%\sdk\include\fo4"
  mkdir "%DEPLOY%\sdk\include\fo4" >nul 2>nul
  copy /Y "%ROOT%..\Radicle\include\fo4\c_api*.h" "%DEPLOY%\sdk\include\fo4\" >nul
  if errorlevel 1 ( echo Failed to copy Radicle C ABI headers. & popd & exit /b 1 )

  if exist "%DEPLOY%\web\dist\" rmdir /S /Q "%DEPLOY%\web\dist"
  mkdir "%DEPLOY%\web\dist" >nul 2>nul
  robocopy "rust-host\frontend\dist" "%DEPLOY%\web\dist" /MIR /NJH /NJS /NDL /NC /NS /NP >nul
  if errorlevel 8 ( echo Failed to deploy frontend dist. & popd & exit /b 1 )
) else (
  echo Deploy folder does not exist: !DEPLOY!
  popd
  exit /b 1
)

echo.
echo ============================================================
echo FO4IDE published successfully.
echo Executable: !DESKTOP_EXE!
echo No .NET runtime is required.
echo ============================================================

popd
endlocal
