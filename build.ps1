$ErrorActionPreference = "Stop"

Stop-Process -Name "IHC" -Force -ErrorAction SilentlyContinue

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

Write-Host "Compiling IHC with MSVC (/O2 /Ob3 /Oi /Ot /GL /Gy /Gw /GS- /arch:AVX2 /favor:INTEL64 /fp:fast /LTCG)..." -ForegroundColor Yellow

$compileCmd = @"
@echo off
call "$vcvars" x64
if errorlevel 1 exit /b %errorlevel%
cd /d "$buildDir"
cl.exe /nologo /std:c++20 /O2 /Ob3 /Oi /Ot /GL /Gy /Gw /GS- /fp:fast /favor:INTEL64 /MP /EHsc /MT /arch:AVX2 /DNDEBUG "$srcDir\board.cpp" "$srcDir\search.cpp" "$srcDir\main.cpp" /Fe:IHC.exe /link /LTCG /OPT:REF /OPT:ICF /STACK:8388608
"@

$tempBat = Join-Path $env:TEMP "build_ihc_msvc.bat"
Set-Content -Path $tempBat -Value $compileCmd -Encoding ASCII

cmd.exe /c "`"$tempBat`""
$exitCode = $LASTEXITCODE

Remove-Item -Path $tempBat -ErrorAction SilentlyContinue

if ($exitCode -eq 0) {
    Remove-Item (Join-Path $buildDir "*.obj") -ErrorAction SilentlyContinue
    Write-Host "`nSuccess! IHC compiled: $(Join-Path $buildDir 'IHC.exe')" -ForegroundColor Green
} else {
    Write-Host "`nBuild failed (exit code: $exitCode)." -ForegroundColor Red
    exit $exitCode
}
