param([switch] $Tests, [switch] $TestsOnly, [switch] $Graphics, [switch] $Optics, [switch] $Preview)
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    [void](New-Item -ItemType Directory -Force -Path build)
    $common = @('-std=c++17','-DUNICODE','-D_UNICODE','-finput-charset=UTF-8','-Wall','-Wextra',
        '-Os','-fno-rtti','-fno-exceptions','-ffunction-sections','-fdata-sections','-static','-s',
        '-Wl,--gc-sections','-Wl,--nxcompat','-Wl,--dynamicbase','-Wl,--high-entropy-va')
    $libs = @('-lgdiplus','-lgdi32','-ldwmapi','-ldcomp','-lcomctl32','-lole32','-lshell32','-luser32','-ladvapi32','-luuid','-lwinhttp','-ld3d11','-ldxgi')
    & g++ -std=c++17 -Os -static tools/shaders.cpp -o build/shaders.exe -ld3dcompiler_47
    if ($LASTEXITCODE) {throw 'Shader tool compile failed'}
    & .\build\shaders.exe
    if ($LASTEXITCODE) {throw 'Glass shader compilation failed'}
    if (-not $TestsOnly -or -not (Test-Path -LiteralPath build/app.o)) {
        & g++ @common tools/icon.cpp -o build/icon.exe -lgdiplus -lgdi32 -lole32
        if ($LASTEXITCODE) {throw 'Icon builder compile failed'}
        & .\build\icon.exe
        if ($LASTEXITCODE) {throw 'Icon generation failed'}
        & windres -I . -i src/app.rc -o build/app.o
        if ($LASTEXITCODE) {throw 'Resource compile failed'}
    }
    if (-not $TestsOnly) {
        & g++ @common -mwindows -municode src/main.cpp build/app.o -o build/StageLite.exe @libs
        if ($LASTEXITCODE) {throw 'Compile failed'}
        Get-Item -LiteralPath build/StageLite.exe | Select-Object FullName,Length
    }
    if ($Tests -or $TestsOnly) {
        & g++ @common -municode tests/check.cpp build/app.o -o build/check.exe @libs -lpsapi
        if ($LASTEXITCODE) {throw 'QA compile failed'}
    }
    if ($Optics) {
        & g++ @common -municode tests/optics.cpp build/app.o -o build/optics.exe @libs
        if ($LASTEXITCODE) {throw 'Optical QA compile failed'}
    }
    if ($Graphics) {
        & g++ @common -municode tests/graphics.cpp build/app.o -o build/graphics.exe @libs -ld3d11 -ldxgi -lruntimeobject
        if ($LASTEXITCODE) {throw 'Graphics QA compile failed'}
    }
    if ($Preview) {
        & g++ @common tools/preview.cpp -o build/preview.exe @libs
        if ($LASTEXITCODE) {throw 'Preview compile failed'}
        & .\build\preview.exe
        if ($LASTEXITCODE) {throw 'Preview rendering failed'}
    }
} finally {
    Pop-Location
}
