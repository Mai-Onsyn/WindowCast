@echo off
setlocal
cd /d "%~dp0"

rem Build the standalone runnable jar (Gradle caches everything, so this is fast).
echo [run-desktop] Building, please wait (first run may take up to a minute)...
call gradlew.bat -q :desktopApp:packageUberJarForCurrentOS
if errorlevel 1 (
  echo [run-desktop] Gradle build failed.
  exit /b 1
)

set "JAR="
for %%F in ("desktopApp\build\compose\jars\*.jar") do set "JAR=%%~fF"
if not defined JAR (
  echo [run-desktop] Standalone jar not found.
  exit /b 1
)

set "JAVA_EXE="
if defined JAVA_HOME if exist "%JAVA_HOME%\bin\java.exe" set "JAVA_EXE=%JAVA_HOME%\bin\java.exe"
if not defined JAVA_EXE if exist "D:\java\ms-21.0.10\bin\java.exe" set "JAVA_EXE=D:\java\ms-21.0.10\bin\java.exe"
if not defined JAVA_EXE set "JAVA_EXE=java"

echo [run-desktop] Build done, starting WindowCast...
"%JAVA_EXE%" -jar "%JAR%"
set "CODE=%ERRORLEVEL%"
if not "%CODE%"=="0" echo [run-desktop] WindowCast exited with code %CODE%.
exit /b %CODE%
