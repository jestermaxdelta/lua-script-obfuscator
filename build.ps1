param([switch]$Test)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
if ($Test -and -not (Test-Path -LiteralPath 'tests/check.py')) {
    throw 'Use a full git clone for -Test or omit -Test to build the source archive.'
}
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$cmake = (Get-Command cmake.exe -ErrorAction SilentlyContinue).Source
if (-not $cmake -and (Test-Path $vswhere)) {
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($vs) { $cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' }
}
if (-not $cmake) { throw 'Install Visual Studio 2022 C++ Build Tools with CMake.' }
& $cmake -S . -B out -G 'Visual Studio 17 2022' -A x64
if ($LASTEXITCODE) { exit $LASTEXITCODE }
$targets = @('veil')
if ($Test) { $targets += @('Luau.Repl.CLI', 'Luau.Compile.CLI') }
& $cmake --build out --config Release --parallel 4 --target $targets
if ($LASTEXITCODE) { exit $LASTEXITCODE }
if ($Test) {
    python tests/check.py out/Release/obfuscator.exe out/_deps/luau-build/Release/luau.exe
    exit $LASTEXITCODE
}
