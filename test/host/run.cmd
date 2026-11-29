@echo off
rem SPDX-License-Identifier: MPL-2.0
rem Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
rem run.cmd - builds and runs the host tests with Visual C++ 6.0
rem (MSVC6_ROOT, default <repo>\tools\MSVC600): test_core.c, of msi4nt.h's
rem pure core, and test_samples.c, of the samples' decisions that need no
rem system (src\samples\common\msgrule.h). check-header.ps1 first holds the
rem header version and date lines true. With Python and the local release
rem tag, the runner checks a rebuilt ZIP and runs verifier tests. A ZIP
rem supplied as the first argument makes release verification mandatory.
setlocal
for %%I in ("%~dp0..\..") do set ROOT=%%~fI
if "%MSVC6_ROOT%"=="" set MSVC6_ROOT=%ROOT%\tools\MSVC600
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0check-header.ps1" || exit /b 1
if "%~1"=="" (
    python -c "import sys; sys.exit(sys.version_info < (3, 7))" >nul 2>&1 || (
        echo WARNING: Release checks skipped: Python 3.7 or later is unavailable.
        goto host_tests
    )
    if not exist "%ROOT%\.git" (
        echo WARNING: Release checks skipped: the source is outside a Git checkout.
        goto host_tests
    )
    git -C "%ROOT%" show-ref --verify --quiet refs/tags/v1.0.0 2>nul || (
        echo WARNING: Release checks skipped: Git or the local v1.0.0 tag is unavailable.
        goto host_tests
    )
    python "%ROOT%\test\release\verify-release.py" --rebuild || exit /b 1
) else (
    python "%ROOT%\test\release\verify-release.py" "%~1" || exit /b 1
)
python "%ROOT%\test\release\test_verify_release.py" || exit /b 1

:host_tests
set PATH=%MSVC6_ROOT%\VC98\Bin;%MSVC6_ROOT%\Common\MSDev98\Bin;%SystemRoot%\system32
set INCLUDE=%MSVC6_ROOT%\VC98\Include
set LIB=%MSVC6_ROOT%\VC98\Lib
set OUT=%ROOT%\out\host
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /W3 /WX /I"%ROOT%\src\include" "%~dp0test_core.c" /Fo"%OUT%\test_core.obj" /Fe"%OUT%\test_core.exe" || exit /b 1
"%OUT%\test_core.exe" || exit /b 1
cl /nologo /W3 /WX /I"%ROOT%\src\samples\common" "%~dp0test_samples.c" /Fo"%OUT%\test_samples.obj" /Fe"%OUT%\test_samples.exe" || exit /b 1
"%OUT%\test_samples.exe"
