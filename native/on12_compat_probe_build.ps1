param([Parameter(Mandatory=$true)][string]$OutputDirectory)
# Builds the x86 On12 compatibility probe (docs/ON12-PRODUCT-INTEGRATION.md, P5.3).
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
$files=@{};$names=@('on12_compat_probe.cpp','water_on12_identity.h','on12_dxbc_checksum.h','on12_dxbc_checksum_fixture.cpp')
foreach($name in $names) {Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /DUNICODE /D_UNICODE on12_compat_probe.cpp /Fe:on12_compat_probe.exe /link bcrypt.lib user32.lib d3d9.lib /SUBSYSTEM:CONSOLE /DYNAMICBASE /NXCOMPAT /Brepro
    if ($LASTEXITCODE) {throw 'On12 compatibility probe compile failed.'}
    # The product runtime's DXBC checksum must match the HLSL compiler's signatures.
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_dxbc_checksum_fixture.cpp /Fe:on12_dxbc_checksum_fixture.exe /link d3dcompiler.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if ($LASTEXITCODE) {throw 'DXBC checksum fixture compile failed.'}
    & .\on12_dxbc_checksum_fixture.exe
    if ($LASTEXITCODE) {throw 'DXBC checksum fixture failed.'}
    foreach($name in $names) {if ((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]) {throw 'Source changed during build.'}}
    foreach($name in @('on12_compat_probe.exe','on12_dxbc_checksum_fixture.exe')) {$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    $manifest=@{format='s7-on12-compat-probe-build-v1';build_sha256=(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant();files=$files}
    $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'on12-compat-probe-build.json' -Encoding utf8
    $manifest | ConvertTo-Json -Depth 4 -Compress
} finally {Pop-Location}
