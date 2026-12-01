param([Parameter(Mandatory=$true)][string]$OutputDirectory,[Parameter(Mandatory=$true)][string]$DepthBuild,[ValidateSet('x86','x64')][string]$Architecture='x64')
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output=[IO.Path]::GetFullPath($OutputDirectory)
$depth=[IO.Path]::GetFullPath($DepthBuild)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh transport build below work/.'}
& python -m tools.graphics_lab.on12_reconstruction_depth --build $depth
if($LASTEXITCODE){throw 'The source-bound depth dependency is not verified.'}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat'
$target=if($Architecture -eq 'x64'){'amd64'}else{'x64_x86'}
$lines=& $env:ComSpec /d /c "call `"$setup`" $target >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
$names=@('on12_reconstruction_protocol.h','on12_reconstruction_protocol_fixture.cpp','on12_reconstruction_transport_gpu.h','on12_reconstruction_transport_gpu.cpp',
    'on12_reconstruction_depth.h','on12_reconstruction_depth_pass.h','on12_reconstruction_depth_pass.cpp','on12_reconstruction_depth_cases.h')
New-Item -ItemType Directory -Path $output | Out-Null
$files=@{}
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
foreach($name in @('depth-vs.bin','depth-ps.bin')){Copy-Item -LiteralPath (Join-Path $depth $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $depth $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
$dependencyHash=(Get-FileHash -LiteralPath (Join-Path $depth 'on12-reconstruction-depth-build.json') -Algorithm SHA256).Hash.ToLowerInvariant()
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_reconstruction_protocol_fixture.cpp /Fe:on12_reconstruction_protocol_fixture.exe /link /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Reconstruction protocol fixture compilation failed.'}
    $result=& .\on12_reconstruction_protocol_fixture.exe
    if($LASTEXITCODE){throw 'Reconstruction wire ABI/timeline fixture failed.'}
    $result | Set-Content -LiteralPath 'cpu-result.private.json' -Encoding utf8
    $result
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict on12_reconstruction_depth_pass.cpp on12_reconstruction_transport_gpu.cpp /Fe:on12_reconstruction_transport_gpu.exe /link d3d12.lib dxgi.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Reconstruction transport GPU preparation failed.'}
    foreach($name in $names){if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]){throw 'Transport source changed during build.'}}
    foreach($name in @('on12_reconstruction_protocol_fixture.exe','on12_reconstruction_transport_gpu.exe','cpu-result.private.json')){$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    @{format='s7-on12-reconstruction-transport-build-v1';architecture=$Architecture;cpu_only=$true;wire_bytes=@(40,160,144,64);build_sha256=(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant();
        depth_build=$depth.Substring($repository.TrimEnd('\').Length+1).Replace('\','/');depth_manifest_sha256=$dependencyHash;files=$files} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'on12-reconstruction-transport-build.json' -Encoding utf8
}finally{Pop-Location}
