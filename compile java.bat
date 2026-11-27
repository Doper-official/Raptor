@echo off
setlocal EnableExtensions

title RAPTOR JAVA TEST BUILD
set "ROOT=%~dp0"
set "JAVA_DIR=%ROOT%java"
set "SRC=%JAVA_DIR%\src"
set "TEST=%ROOT%Test builds"
set "JAVA_OUT=%TEST%\java"

rem ============================================================
rem FIND JDK 27
rem ============================================================

set "JAVABIN="

if defined JAVA_HOME (
    if exist "%JAVA_HOME%\bin\javac.exe" (
        if exist "%JAVA_HOME%\bin\java.exe" (
            set "JAVABIN=%JAVA_HOME%\bin"
        )
    )
)

if not defined JAVABIN (
    for %%I in (javac.exe) do set "JAVAC_PATH=%%~$PATH:I"
    for %%I in (java.exe) do set "JAVA_PATH=%%~$PATH:I"

    if defined JAVAC_PATH for %%I in ("%JAVAC_PATH%") do set "JAVABIN=%%~dpI"
)

if not defined JAVABIN (
    echo ERROR: JDK not found.
    echo Set JAVA_HOME to your JDK 27 folder or add its bin folder to PATH.
    pause
    exit /b 1
)

set "JAVAC=%JAVABIN%\javac.exe"
set "JAVA=%JAVABIN%\java.exe"

if not exist "%JAVAC%" (
    echo ERROR: javac.exe not found: "%JAVAC%"
    pause
    exit /b 1
)

if not exist "%JAVA%" (
    echo ERROR: java.exe not found: "%JAVA%"
    pause
    exit /b 1
)

rem ============================================================
rem CHECK TEST BUILD AND JAVA SOURCES
rem ============================================================

if not exist "%SRC%\" (
    echo ERROR: Java source directory not found:
    echo "%SRC%"
    pause
    exit /b 1
)

if not exist "%TEST%\raptor.dll" (
    echo ERROR: Test build raptor.dll not found:
    echo "%TEST%\raptor.dll"
    echo Build the native Debug/Test target first.
    pause
    exit /b 1
)

echo.
echo ========================================
echo       RAPTOR JAVA TEST BUILD
echo ========================================
echo.
echo Java compiler:
"%JAVAC%" -version
if errorlevel 1 goto failed

rem ============================================================
rem COMPILE ALL JAVA SOURCES
rem ============================================================

echo.
echo [1/2] Compiling Java sources...

if not exist "%JAVA_OUT%\" mkdir "%JAVA_OUT%"

powershell.exe -NoProfile -ExecutionPolicy Bypass -Command ^
    "$files = @(Get-ChildItem -LiteralPath '%SRC%' -Filter '*.java' -Recurse -File | ForEach-Object { $_.FullName });" ^
    "if ($files.Count -eq 0) { Write-Error 'No Java source files found'; exit 1 };" ^
    "Write-Host ('Found ' + $files.Count + ' Java source files.');" ^
    "& '%JAVAC%' --release 27 -d '%JAVA_OUT%' -sourcepath '%SRC%' $files;" ^
    "exit $LASTEXITCODE"

if errorlevel 1 goto failed

rem ============================================================
rem RUN FROM TEST BUILD DIRECTORY
rem This lets Raptor find raptor.dll and its runtime resources.
rem ============================================================

echo.
echo [2/2] Launching Raptor Test build...
echo.

cd /d "%TEST%"
"%JAVA%" --enable-native-access=ALL-UNNAMED -Djava.library.path="%TEST%" -cp "%JAVA_OUT%" apps.Main

set "RESULT=%ERRORLEVEL%"

echo.
echo ========================================
echo Raptor exited with code %RESULT%.
echo ========================================
pause
exit /b %RESULT%

:failed
echo.
echo ========================================
echo          JAVA BUILD FAILED
echo ========================================
pause
exit /b 1
