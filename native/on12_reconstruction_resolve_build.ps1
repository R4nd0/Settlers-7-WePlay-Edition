param([Parameter(Mandatory=$true)][string]$OutputDirectory,[Parameter(Mandatory=$true)][string]$DepthBuild)
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'));$output=[IO.Path]::GetFullPath($OutputDirectory);$depth=[IO.Path]::GetFullPath($DepthBuild)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh resolve build below work/.'}
& python -m tools.graphics_lab.on12_reconstruction_depth --build $depth
if($LASTEXITCODE){throw 'The source-bound depth reference is not verified.'}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat';$lines=& $env:ComSpec /d /c "call `"$setup`" amd64 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the x64 compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
$names=@('on12_reconstruction_depth.h','on12_reconstruction_depth_pass.h','on12_reconstruction_depth_pass.cpp','on12_reconstruction_depth_cases.h',
    'on12_reconstruction_protocol.h','on12_reconstruction_transport_gpu.h','on12_spatial_pass.h','on12_spatial_pass.cpp','on12_spatial_pass.hlsl',
    'on12_reconstruction_resolve.h','on12_reconstruction_resolve.cpp','on12_reconstruction_resolve.hlsl','on12_reconstruction_resolve_fixture.cpp','on12_reconstruction_resolve_gpu.cpp')
New-Item -ItemType Directory -Path $output | Out-Null;$files=@{}
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
foreach($name in @('depth-vs.bin','depth-ps.bin')){Copy-Item -LiteralPath (Join-Path $depth $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $depth $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
$dependency=(Get-FileHash -LiteralPath (Join-Path $depth 'on12-reconstruction-depth-build.json') -Algorithm SHA256).Hash.ToLowerInvariant()
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict on12_reconstruction_resolve.cpp on12_reconstruction_resolve_fixture.cpp /Fe:on12_reconstruction_resolve_fixture.exe /link d3d12.lib d3dcompiler.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Resolve CPU/shader fixture compilation failed.'}
    $result=& .\on12_reconstruction_resolve_fixture.exe
    if($LASTEXITCODE){throw 'Resolve CPU/shader preparation failed.'}
    $result | Set-Content -LiteralPath 'cpu-result.private.json' -Encoding utf8;$result
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict on12_reconstruction_resolve.cpp on12_reconstruction_depth_pass.cpp on12_spatial_pass.cpp on12_reconstruction_resolve_gpu.cpp /Fe:on12_reconstruction_resolve_gpu.exe /link d3d12.lib dxgi.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Resolve GPU fixture compilation failed.'}
    foreach($name in $names){if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]){throw 'Resolve source changed during build.'}}
    foreach($name in @('on12_reconstruction_resolve_fixture.exe','on12_reconstruction_resolve_gpu.exe','resolve-vs.bin','prepare-ps.bin','compose-ps.bin','spatial-vs.bin','spatial-ps.bin','cpu-result.private.json')){$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    @{format='s7-on12-reconstruction-resolve-build-v1';architecture='x64';cpu_only=$true;build_sha256=(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant();depth_build=$depth.Substring($repository.TrimEnd('\').Length+1).Replace('\','/');depth_manifest_sha256=$dependency;files=$files} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'on12-reconstruction-resolve-build.json' -Encoding utf8
}finally{Pop-Location}
