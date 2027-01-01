@echo off
setlocal
cd /d "%~dp0"
where msbuild >nul 2>nul
if errorlevel 1 (
  echo Open a Visual Studio 2022 x86 Native Tools Command Prompt first.
  exit /b 1
)
where cl >nul 2>nul
if errorlevel 1 exit /b 1
if not exist "%DXSDK_DIR%Include\d3dx9.h" (
  echo Set DXSDK_DIR to the installed June 2010 DirectX SDK root with trailing backslash.
  exit /b 1
)
if not exist "%DXSDK_DIR%Lib\x86\d3dx9.lib" exit /b 1
rem Use relative SolutionDir from the command after changing to the source root.
rem A terminal backslash directly before a closing quote would escape that quote.
msbuild "t6\t6.vcxproj" /t:Build /p:Configuration=Release /p:Platform=Win32 "/p:SolutionDir=%CD%\\"
exit /b %ERRORLEVEL%
