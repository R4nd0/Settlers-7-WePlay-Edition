param([Parameter(Mandatory=$true)][string]$OutputDirectory)
# Builds and runs the x86 fixture of windows_system_file.h (docs/CROSSPLAY-USABILITY-PLAN.md, stage 3).
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output=[IO.Path]::GetFullPath($OutputDirectory)
if (!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)) {throw 'Use a fresh build directory below work/.'}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$installation) {throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat'
$lines=& $env:ComSpec /d /c "call `"$setup`" x64_x86 >nul && set"
if ($LASTEXITCODE) {throw 'Cannot initialize x86 compiler.'}
foreach ($line in $lines) {$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
New-Item -ItemType Directory -Path $output | Out-Null
foreach($name in @('windows_system_file.h','windows_system_file_tests.cpp')) {Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output}
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /DUNICODE /D_UNICODE windows_system_file_tests.cpp /Fe:windows_system_file_tests.exe /link /SUBSYSTEM:CONSOLE /DYNAMICBASE /NXCOMPAT /Brepro
    if ($LASTEXITCODE) {throw 'System file fixture compile failed.'}
    & .\windows_system_file_tests.exe
    if ($LASTEXITCODE) {throw 'System file fixture failed.'}
} finally {Pop-Location}
