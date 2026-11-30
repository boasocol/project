@echo off
setlocal EnableExtensions DisableDelayedExpansion
chcp 65001 >nul
set "PYTHONUTF8=1"

rem 先按调用者的工作目录解析参数，再切到脚本目录。
set "UI_PACK_SOURCE=%~f1"
pushd "%~dp0"
if not errorlevel 1 goto :locate_toolkit
echo 无法打开脚本目录 "%~dp0"，请检查共享盘访问权限。
if /i not "%~2"=="--no-pause" pause
exit /b 1

:locate_toolkit
set "UI_PACK_STATUS=1"
set "UI_PACK_ROOT=%CD%"
set "UI_PACK_DEFAULT_ROOT=%UI_PACK_ROOT%"
set "UI_PACK_FALLBACK_ROOT="

rem pushd 会为共享目录临时映射盘符。工具从映射目录运行，产物路径保留原共享路径。
set "UI_PACK_TOOLKIT=%UI_PACK_ROOT%\."
set "UI_PACK_OUTPUT=%~dp0out"
if exist "%UI_PACK_TOOLKIT%\scripts\pack_style.py" goto :select_source
set "UI_PACK_TOOLKIT=%UI_PACK_ROOT%\复打工具"
set "UI_PACK_OUTPUT=%~dp0复打输出"
if exist "%UI_PACK_TOOLKIT%\scripts\pack_style.py" goto :select_source
set "UI_PACK_TOOLKIT=%UI_PACK_ROOT%\UI换肤交付包"
set "UI_PACK_FALLBACK_ROOT=%UI_PACK_TOOLKIT%"
set "UI_PACK_OUTPUT=%~dp0UI换肤交付包\out"
if exist "%UI_PACK_TOOLKIT%\scripts\pack_style.py" goto :select_source
set "UI_PACK_FALLBACK_ROOT="
set "UI_PACK_TOOLKIT=%UI_PACK_ROOT%\.."
set "UI_PACK_OUTPUT=%~dp0..\out"
if exist "%UI_PACK_TOOLKIT%\scripts\pack_style.py" goto :select_source
echo 找不到打包工具。请确认脚本旁有完整的 UI换肤交付包，或将脚本放回交付包根目录。
goto :finish

:select_source
if defined UI_PACK_SOURCE goto :check_source

:find_default
set "UI_PACK_DEFAULT="
set "UI_PACK_COUNT=0"
set "UI_PACK_MANIFEST=_清单.txt"
for /d %%D in ("%UI_PACK_DEFAULT_ROOT%\*") do (
  if exist "%%~fD\%UI_PACK_MANIFEST%" if exist "%%~fD\ui_layout.json" (
    set "UI_PACK_DEFAULT=%%~fD"
    set /a UI_PACK_COUNT+=1 >nul
  )
)
if not "%UI_PACK_COUNT%"=="0" goto :show_source
if not defined UI_PACK_FALLBACK_ROOT goto :show_source
set "UI_PACK_DEFAULT_ROOT=%UI_PACK_FALLBACK_ROOT%"
set "UI_PACK_FALLBACK_ROOT="
goto :find_default

:show_source
if not "%UI_PACK_COUNT%"=="1" set "UI_PACK_DEFAULT="
echo 把素材目录拖入窗口或粘贴路径，再按回车。
if not defined UI_PACK_DEFAULT goto :ask_source
echo 直接回车使用默认素材 "%UI_PACK_DEFAULT%"

:ask_source
set /p "UI_PACK_SOURCE=素材目录："
if not defined UI_PACK_SOURCE set "UI_PACK_SOURCE=%UI_PACK_DEFAULT%"
if not defined UI_PACK_SOURCE goto :finish
set "UI_PACK_SOURCE=%UI_PACK_SOURCE:"=%"
for %%D in ("%UI_PACK_SOURCE%") do set "UI_PACK_SOURCE=%%~fD"

:check_source
if exist "%UI_PACK_SOURCE%\." goto :find_python
echo 找不到素材目录 "%UI_PACK_SOURCE%"
goto :finish

:find_python
set "UI_PACK_PYTHON="
set "UI_PACK_PYTHON_ARGS="
set "UI_PACK_PYTHON_CONFIG=%UI_PACK_ROOT%\python.local.txt"
if exist "%UI_PACK_PYTHON_CONFIG%" goto :configured_python
set "UI_PACK_PYTHON_CONFIG=%UI_PACK_TOOLKIT%\python.local.txt"
if not exist "%UI_PACK_PYTHON_CONFIG%" goto :try_python

:configured_python
set /p "UI_PACK_PYTHON="<"%UI_PACK_PYTHON_CONFIG%"
if not defined UI_PACK_PYTHON goto :try_python
set "UI_PACK_PYTHON=%UI_PACK_PYTHON:"=%"
if not exist "%UI_PACK_PYTHON%" goto :try_python
"%UI_PACK_PYTHON%" -c "import PIL, numpy" >nul 2>&1
if "%ERRORLEVEL%"=="0" goto :run

:try_python
set "UI_PACK_PYTHON=python"
python -c "import PIL, numpy" >nul 2>&1
if "%ERRORLEVEL%"=="0" goto :run
set "UI_PACK_PYTHON=py"
set "UI_PACK_PYTHON_ARGS=-3"
py -3 -c "import PIL, numpy" >nul 2>&1
if "%ERRORLEVEL%"=="0" goto :run
echo Python 3 with Pillow and NumPy was not found.
echo Put the full path to python.exe in python.local.txt next to this launcher.
echo Install missing packages with that Python using: -m pip install Pillow NumPy
goto :finish

:run
echo Using Python "%UI_PACK_PYTHON%" %UI_PACK_PYTHON_ARGS%
if exist "%UI_PACK_SOURCE%\scripts\pack_circus.py" goto :run_circus
"%UI_PACK_PYTHON%" %UI_PACK_PYTHON_ARGS% "%UI_PACK_TOOLKIT%\scripts\pack_style.py" "%UI_PACK_SOURCE%\." "%UI_PACK_OUTPUT%"
goto :result

:run_circus
"%UI_PACK_PYTHON%" %UI_PACK_PYTHON_ARGS% "%UI_PACK_SOURCE%\scripts\pack_circus.py" "%UI_PACK_TOOLKIT%" "%UI_PACK_SOURCE%\." "%UI_PACK_OUTPUT%"

:result
set "UI_PACK_STATUS=%ERRORLEVEL%"
if not "%UI_PACK_STATUS%"=="0" echo 打包失败，请查看上方报错。

:finish
popd
if /i not "%~2"=="--no-pause" pause
exit /b %UI_PACK_STATUS%
