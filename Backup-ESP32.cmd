@echo off
setlocal
cd /d "%~dp0"
if not defined LOCALAPPDATA goto fail
set "VENV=%LOCALAPPDATA%\Sunrail\readback-5.7.0"
set "PYEXE=%VENV%\Scripts\python.exe"
if exist "%PYEXE%" goto deps
echo Setting up a private Python environment for the backup tool...
where py >nul 2>&1
if errorlevel 1 goto plain
py -3 -m venv "%VENV%"
if errorlevel 1 goto fail
goto deps
:plain
python -m venv "%VENV%"
if errorlevel 1 goto fail
:deps
"%PYEXE%" -I -c "import esptool.cmds, importlib.metadata as m; assert m.version('esptool')=='5.7.0'" >nul 2>&1
if not errorlevel 1 goto ready
"%PYEXE%" -I -m pip install --disable-pip-version-check "esptool==5.7.0"
if errorlevel 1 goto fail
:ready
if /i "%~1"=="slow" goto slow
"%PYEXE%" -I "%~dp0backup\esp32backup.py"
goto finish
:slow
"%PYEXE%" -I "%~dp0backup\esp32backup.py" --baud 115200
:finish
set "RC=%ERRORLEVEL%"
pause
exit /b %RC%
:fail
echo Setup failed. Install Python 3.12 with pip and the Windows launcher. Check Internet access.
pause
exit /b 1
