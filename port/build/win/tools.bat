@echo off
rem SPDX-License-Identifier: MPL-2.0
rem This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
rem distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
rem tools.bat VCVARS PYTHON_FOLDER: the versions of the Windows tools a build uses, one "name=value" a line
rem (port/build/manifest.py reads it). The same environment as build-module.bat: vcvars, then Python and its Scripts
rem in front of PATH.
call "%~1" >nul
set PATH=%~2\Scripts;%~2;%PATH%
echo msvc=%VCToolsVersion%
echo windows_sdk=%WindowsSDKVersion%
for /f "tokens=3" %%v in ('cmake --version') do if not defined CMAKEV set CMAKEV=%%v
echo cmake=%CMAKEV%
for /f %%v in ('ninja --version') do echo ninja=%%v
for /f "tokens=*" %%v in ('python --version') do echo python_windows=%%v
