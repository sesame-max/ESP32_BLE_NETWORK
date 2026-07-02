@echo off
setlocal enabledelayedexpansion

set "PROJ_ROOT=%~dp0.."
set "BUILD_DIR=%PROJ_ROOT%\build"
set "BIN_DIR=%BUILD_DIR%\bin"

:: Parse project name from CMakeLists.txt (e.g. "project(smart_exhaust)")
set "PROJ_NAME="
for /f "tokens=1,2 delims=() " %%a in (
    'findstr /r /c:"^project(" "%PROJ_ROOT%\CMakeLists.txt" 2^>nul'
) do set "PROJ_NAME=%%b"

:: Fallback: glob for *.bin in build root (excluding known names)
if "%PROJ_NAME%"=="" (
    for %%f in ("%BUILD_DIR%\*.bin") do (
        set "NAME=%%~nf"
        if /i not "!NAME!"=="bootloader" if /i not "!NAME!"=="partition-table" (
            if not exist "%BUILD_DIR%\!NAME!\!NAME!.bin" set "PROJ_NAME=%%~nf"
        )
    )
)

:: Last fallback
if "%PROJ_NAME%"=="" (
    echo [WARN] Could not determine project name, using default
    set "PROJ_NAME=smart_exhaust"
)

echo ========================================
echo   %PROJ_NAME% - Collect build binaries
echo ========================================
echo.

if not exist "%BUILD_DIR%" (
    echo [ERROR] Build directory not found: %BUILD_DIR%
    echo         Run 'idf.py build' first.
    exit /b 1
)

if not exist "%BIN_DIR%" mkdir "%BIN_DIR%"

set ERR=0

:: bootloader.bin
if exist "%BUILD_DIR%\bootloader\bootloader.bin" (
    copy /Y "%BUILD_DIR%\bootloader\bootloader.bin" "%BIN_DIR%\" >nul
    echo [OK] bootloader\bootloader.bin
) else (
    echo [MISSING] bootloader\bootloader.bin
    set ERR=1
)

:: partition-table.bin
if exist "%BUILD_DIR%\partition_table\partition-table.bin" (
    copy /Y "%BUILD_DIR%\partition_table\partition-table.bin" "%BIN_DIR%\" >nul
    echo [OK] partition_table\partition-table.bin
) else (
    echo [MISSING] partition_table\partition-table.bin
    set ERR=1
)

:: project app binary
if exist "%BUILD_DIR%\%PROJ_NAME%.bin" (
    copy /Y "%BUILD_DIR%\%PROJ_NAME%.bin" "%BIN_DIR%\" >nul
    echo [OK] %PROJ_NAME%.bin
) else (
    echo [MISSING] %PROJ_NAME%.bin
    set ERR=1
)

echo.
if %ERR%==0 (
    echo All binaries collected in: %BIN_DIR%
) else (
    echo Some binaries are missing. Run 'idf.py build' first.
)

endlocal
exit /b %ERR%

