
@echo off
title RAPTOR JAVA BUILD SYSTEM
cd /d "%~dp0"

echo ========================================
echo        RAPTOR JAVA BUILD SYSTEM
echo ========================================
echo.

REM Check JDK
where javac >nul 2>&1
if errorlevel 1 (
    echo ERROR: javac not found. Check your JDK PATH.
    pause
    exit /b 1
)

where java >nul 2>&1
if errorlevel 1 (
    echo ERROR: java not found. Check your JDK PATH.
    pause
    exit /b 1
)

REM Check source directory
if not exist "src\" (
    echo ERROR: src directory not found!
    pause
    exit /b 1
)

echo [1/4] Checking Java version...

java -version
if errorlevel 1 (
    echo ERROR: Java installation is not working!
    pause
    exit /b 1
)

echo.
echo [2/4] Preparing output directory...

REM Create out if it does not exist.
REM DO NOT DELETE IT: DLLs and resources live here.

if not exist "out\" mkdir "out"

echo.
echo [3/4] Finding and compiling Java sources...

powershell -NoProfile -ExecutionPolicy Bypass -Command ^
 "$files = @(Get-ChildItem -Path '.\src' -Filter '*.java' -Recurse | ForEach-Object { $_.FullName });" ^
 "if ($files.Count -eq 0) { Write-Error 'No Java source files found'; exit 1 };" ^
 "& javac --release 27 -d '.\out' -sourcepath '.\src' $files;" ^
 "exit $LASTEXITCODE"

if errorlevel 1 (
    echo.
    echo ========================================
    echo           BUILD FAILED!
    echo ========================================
    pause
    exit /b 1
)

echo.
echo [4/4] Compilation complete!

echo.
echo ========================================
echo       COMPILATION SUCCESSFUL!
echo ========================================
echo.
echo Output directory: out\
echo Existing DLLs and resources preserved.
echo.

echo To run Raptor with native access:
echo java --enable-native-access=ALL-UNNAMED -cp out apps.Main
echo.

pause