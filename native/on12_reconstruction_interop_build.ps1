param([Parameter(Mandatory=$true)][string]$OutputDirectory,[Parameter(Mandatory=$true)][string]$SpatialBuild,[Parameter(Mandatory=$true)][string]$ResolveBuild)
$ErrorActionPreference='Stop';$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'));$output=[IO.Path]::GetFullPath($OutputDirectory);$spatial=[IO.Path]::GetFullPath($SpatialBuild);$resolve=[IO.Path]::GetFullPath($ResolveBuild)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh D3D9 SDK interop build below work/.'}
& python -c 'from tools.graphics_lab.on12_spatial import verify_build; import sys; verify_build(sys.argv[1])' $spatial
if($LASTEXITCODE){throw 'The source-bound D3D9 host dependency is stale.'}
& python -m tools.graphics_lab.on12_reconstruction_resolve --build $resolve
if($LASTEXITCODE){throw 'The source-bound SDK passes are stale.'}
$base=Get-Content -LiteralPath (Join-Path $spatial 'on12-spatial-build.json') -Raw | ConvertFrom-Json
$names=@($base.files.PSObject.Properties.Name | Where-Object {Test-Path -LiteralPath (Join-Path $PSScriptRoot $_)})
$names+=@('on12_reconstruction_transport_gpu.h','on12_reconstruction_depth_cases.h','on12_reconstruction_interop_gpu.cpp');$names=@($names | Sort-Object -Unique)
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe';$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat';$lines=& $env:ComSpec /d /c "call `"$setup`" x64_x86 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the x86 compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
New-Item -ItemType Directory -Path $output | Out-Null;$files=@{}
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
foreach($name in @('resolve-vs.bin','prepare-ps.bin','compose-ps.bin','spatial-vs.bin','spatial-ps.bin')){Copy-Item -LiteralPath (Join-Path $resolve $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $resolve $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict on12_frame_context.cpp on12_scene_targets.cpp on12_spatial_pass.cpp on12_temporal.cpp on12_temporal_camera.cpp on12_temporal_camera_pass.cpp on12_temporal_pass.cpp on12_temporal_graph.cpp on12_temporal_pipeline.cpp on12_reconstruction_session.cpp on12_reconstruction_resolve.cpp on12_rest_hold.cpp on12_reconstruction_interop_gpu.cpp /Fe:on12_reconstruction_interop_gpu.exe /link d3d12.lib dxgi.lib bcrypt.lib user32.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'D3D9 SDK interop fixture compilation failed.'}
    foreach($name in $names){if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]){throw 'D3D9 SDK interop source changed during build.'}}
    $files['on12_reconstruction_interop_gpu.exe']=(Get-FileHash -LiteralPath 'on12_reconstruction_interop_gpu.exe' -Algorithm SHA256).Hash.ToLowerInvariant()
    @{format='s7-on12-reconstruction-interop-build-v1';architecture='x86';cpu_only=$true;build_sha256=(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant();
        spatial_build=$spatial.Substring($repository.TrimEnd('\').Length+1).Replace('\','/');spatial_manifest_sha256=(Get-FileHash -LiteralPath (Join-Path $spatial 'on12-spatial-build.json') -Algorithm SHA256).Hash.ToLowerInvariant();
        resolve_build=$resolve.Substring($repository.TrimEnd('\').Length+1).Replace('\','/');resolve_manifest_sha256=(Get-FileHash -LiteralPath (Join-Path $resolve 'on12-reconstruction-resolve-build.json') -Algorithm SHA256).Hash.ToLowerInvariant();sources=$names;files=$files} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'on12-reconstruction-interop-build.json' -Encoding utf8
}finally{Pop-Location}
