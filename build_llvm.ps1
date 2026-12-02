$ErrorActionPreference = "Stop"

Stop-Process -Name "IHC" -Force -ErrorAction SilentlyContinue

$llvmCmd = Get-Command clang-cl.exe -ErrorAction SilentlyContinue
$llvmBin = if ($env:LLVM_BIN) { $env:LLVM_BIN } elseif ($llvmCmd) { Split-Path -Parent $llvmCmd.Source } else { "C:\Program Files\LLVM\bin" }
$clangCl = Join-Path $llvmBin "clang-cl.exe"
$lldLink = Join-Path $llvmBin "lld-link.exe"
$useLld  = Test-Path $lldLink

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvarsall.bat"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $scriptDir) { $scriptDir = Get-Location }
$srcDir   = Join-Path $scriptDir "src"
$buildDir = Join-Path $scriptDir "build"
if (-not (Test-Path $buildDir)) {
    New-Item -ItemType Directory -Path $buildDir -Force | Out-Null
}

$ltoFlag = if ($useLld) { "-flto=full -fuse-ld=lld" } else { "" }

Write-Host "Compiling IHC with LLVM 23 clang-cl (/O2 /clang:-O3 /clang:-march=native $ltoFlag)..." -ForegroundColor Yellow

$compileCmd = @"
@echo off
call "$vcvars" x64
if errorlevel 1 exit /b %errorlevel%
set "PATH=$llvmBin;%PATH%"
cd /d "$buildDir"
"$clangCl" /nologo /std:c++20 /O2 /Oi /Ot /GS- /GR- /EHs-c- /D_HAS_EXCEPTIONS=0 /fp:fast /MT /DNDEBUG /clang:-O3 /clang:-march=native /clang:-mtune=native /clang:-fstrict-aliasing /clang:-fomit-frame-pointer $ltoFlag "$srcDir\board.cpp" "$srcDir\search.cpp" "$srcDir\main.cpp" /Fe:IHC.exe /link /OPT:REF /OPT:ICF /opt:lldlto=3 /STACK:8388608
"@

$tempBat = Join-Path $env:TEMP "build_ihc_llvm.bat"
Set-Content -Path $tempBat -Value $compileCmd -Encoding ASCII

cmd.exe /c "`"$tempBat`""
$exitCode = $LASTEXITCODE
Remove-Item -Path $tempBat -ErrorAction SilentlyContinue

if ($exitCode -eq 0) {
    Remove-Item (Join-Path $buildDir "*.obj") -ErrorAction SilentlyContinue
    Write-Host "`nSuccess! IHC LLVM 23 binary: $(Join-Path $buildDir 'IHC.exe')" -ForegroundColor Green
} else {
    Write-Host "`nLLVM build failed (exit code: $exitCode)." -ForegroundColor Red
    exit $exitCode
}
