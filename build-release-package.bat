@echo off
setlocal EnableExtensions
title Raptor Portable Release Builder

rem ============================================================
rem RAPTOR PORTABLE RELEASE BUILDER
rem Compiles Java directly from java\src.
rem Does NOT use java\out or precompiled Java classes.
rem ============================================================

set "ROOT=%~dp0"
set "BUILD=%ROOT%Release builds"
set "CMAKE_BUILD=%ROOT%out\build\x64-Release"

set "JAVA_SRC=%ROOT%java\src"
set "CLASSES=%BUILD%\java"

set "DIST=%ROOT%dist\Raptor-Windows-x64"
set "ZIP=%ROOT%dist\Raptor-Windows-x64.zip"

set "MAIN_CLASS=apps.Main"

rem ============================================================
rem FIND JDK 27
rem ============================================================

set "JAVABIN="

if defined JAVA_HOME (
    if exist "%JAVA_HOME%\bin\javac.exe" (
        if exist "%JAVA_HOME%\bin\jar.exe" (
            if exist "%JAVA_HOME%\bin\jlink.exe" (
                set "JAVABIN=%JAVA_HOME%\bin"
            )
        )
    )
)

if defined JAVABIN goto tools_ok

where javac.exe >nul 2>nul || goto no_jdk
where jar.exe >nul 2>nul || goto no_jdk
where jlink.exe >nul 2>nul || goto no_jdk

set "JAVABIN="

:tools_ok

if defined JAVABIN (
    set "JAVAC=%JAVABIN%\javac.exe"
    set "JAR=%JAVABIN%\jar.exe"
    set "JLINK=%JAVABIN%\jlink.exe"
) else (
    set "JAVAC=javac.exe"
    set "JAR=jar.exe"
    set "JLINK=jlink.exe"
)

rem ============================================================
rem CHECK REQUIRED DIRECTORIES AND FILES
rem ============================================================

if not exist "%BUILD%\raptor.dll" (
    echo ERROR: Missing Release raptor.dll.
    goto failed
)

if not exist "%BUILD%\models\" (
    echo ERROR: Missing Release models folder.
    goto failed
)

if not exist "%BUILD%\shaders\" (
    echo ERROR: Missing Release shaders folder.
    goto failed
)

if not exist "%BUILD%\textures\" (
    echo ERROR: Missing Release textures folder.
    goto failed
)

if not exist "%JAVA_SRC%\" (
    echo ERROR: Missing Java source directory:
    echo "%JAVA_SRC%"
    goto failed
)

if not exist "%CMAKE_BUILD%\" (
    echo ERROR: CMake build directory not found:
    echo "%CMAKE_BUILD%"
    goto failed
)

rem ============================================================
rem STEP 1: COMPILE JAVA FROM SOURCE
rem ============================================================

echo.
echo [1/6] Compiling Java 27 sources...

if exist "%CLASSES%" rmdir /s /q "%CLASSES%"
mkdir "%CLASSES%" || goto failed

powershell.exe -NoProfile -ExecutionPolicy Bypass -Command ^
    "$files = @(Get-ChildItem -LiteralPath '%JAVA_SRC%' -Filter '*.java' -Recurse -File | ForEach-Object { $_.FullName });" ^
    "if ($files.Count -eq 0) { Write-Error 'No Java source files found in java\src'; exit 1 };" ^
    "Write-Host ('Found ' + $files.Count + ' Java source files.');" ^
    "& '%JAVAC%' --release 27 -d '%CLASSES%' $files;" ^
    "exit $LASTEXITCODE"

if errorlevel 1 goto failed

rem ============================================================
rem STEP 2: CREATE JAR
rem ============================================================

echo.
echo [2/6] Creating Raptor-Release.jar...

if not exist "%ROOT%dist\" mkdir "%ROOT%dist"

if exist "%DIST%" rmdir /s /q "%DIST%"
mkdir "%DIST%" || goto failed

"%JAR%" --create ^
    --file "%DIST%\Raptor-Release.jar" ^
    --main-class "%MAIN_CLASS%" ^
    -C "%CLASSES%" .

if errorlevel 1 goto failed

rem ============================================================
rem STEP 3: BUILD NATIVE LAUNCHER
rem ============================================================

echo.
echo [3/6] Building native console launcher...

cmake --build "%CMAKE_BUILD%" --config Release --target RaptorJarLauncher

if errorlevel 1 goto failed

if not exist "%BUILD%\RaptorJarLauncher.exe" (
    echo ERROR: RaptorJarLauncher.exe was not created.
    goto failed
)

copy /y "%BUILD%\RaptorJarLauncher.exe" "%DIST%\RaptorJarLauncher.exe" >nul
if errorlevel 1 goto failed

rem ============================================================
rem STEP 4: COPY NATIVE DLL AND ENGINE RESOURCES
rem ============================================================

echo.
echo [4/6] Copying Raptor DLL and resources...

copy /y "%BUILD%\raptor.dll" "%DIST%\raptor.dll" >nul
if errorlevel 1 goto failed

robocopy "%BUILD%\models" "%DIST%\models" /E /R:1 /W:1
if errorlevel 8 goto failed

robocopy "%BUILD%\shaders" "%DIST%\shaders" /E /R:1 /W:1
if errorlevel 8 goto failed

robocopy "%BUILD%\textures" "%DIST%\textures" /E /R:1 /W:1
if errorlevel 8 goto failed

rem ============================================================
rem STEP 5: BUNDLE JAVA RUNTIME
rem ============================================================

echo.
echo [5/6] Creating portable Java runtime...

"%JLINK%" ^
    --add-modules java.base ^
    --strip-debug ^
    --no-header-files ^
    --no-man-pages ^
    --compress=2 ^
    --output "%DIST%\runtime"

if errorlevel 1 goto failed

rem ============================================================
rem STEP 6: CREATE PORTABLE ZIP
rem ============================================================

echo.
echo [6/6] Creating portable ZIP...

if exist "%ZIP%" del /q "%ZIP%"

powershell.exe -NoProfile -ExecutionPolicy Bypass -Command ^
    "Compress-Archive -Path '%DIST%\*' -DestinationPath '%ZIP%' -Force"

if errorlevel 1 goto failed

rem ============================================================
rem SUCCESS
rem ============================================================

echo.
echo ========================================
echo SUCCESS: Portable Raptor package built!
echo.
echo Folder: "%DIST%"
echo ZIP:    "%ZIP%"
echo ========================================
echo.
echo Java sources compiled directly from:
echo "%JAVA_SRC%"
echo.
echo No precompiled classes from java\out were used.
echo.
echo Requirements:
echo - Compatible Windows x64 hardware
echo - Working Vulkan driver
echo - Any non-system DLL dependencies
echo.
pause
exit /b 0

rem ============================================================
rem ERRORS
rem ============================================================

:no_jdk
echo.
echo ERROR: A full JDK 27 is required.
echo Set JAVA_HOME or add javac, jar and jlink to PATH.
pause
exit /b 1

:failed
echo.
echo ========================================
echo ERROR: Release build failed!
echo Review the messages above.
echo ========================================
pause
exit /b 1