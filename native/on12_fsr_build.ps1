param([Parameter(Mandatory=$true)][string]$OutputDirectory,[Parameter(Mandatory=$true)][string]$SdkDirectory)
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output=[IO.Path]::GetFullPath($OutputDirectory)
$sdk=[IO.Path]::GetFullPath($SdkDirectory)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh FSR build below work/.'}
& python -m tools.graphics_lab.reconstruction_sdk --verify-amd $sdk
if($LASTEXITCODE){throw 'The pinned official AMD SDK is not verified.'}
$package=Get-Content -LiteralPath (Join-Path $sdk 'reconstruction-amd-sdk.private.json') -Raw | ConvertFrom-Json
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat'
$lines=& $env:ComSpec /d /c "call `"$setup`" amd64 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the x64 compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
$names=@('on12_reconstruction_depth.h','on12_reconstruction_depth_pass.h','on12_reconstruction_depth_cases.h','on12_reconstruction_protocol.h','on12_reconstruction_transport_gpu.h',
    'on12_reconstruction_backend.h','on12_fsr_parameters.h','on12_fsr_selection.h','on12_fsr_rest.h','on12_fsr_rest.hlsl','on12_fsr_still.h','on12_fsr_still.hlsl','on12_fsr_backend.h','on12_fsr_backend.cpp','on12_fsr_fixture.cpp','on12_fsr_gpu.cpp')
New-Item -ItemType Directory -Path $output | Out-Null
$files=@{}
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
foreach($entry in $package.files.PSObject.Properties){$target=Join-Path $output ('sdk/'+$entry.Name);New-Item -ItemType Directory -Path (Split-Path $target) -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $sdk $entry.Name) -Destination $target;$files['sdk/'+$entry.Name]=(Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant()
    if($files['sdk/'+$entry.Name] -ne $entry.Value.sha256){throw 'SDK payload changed while freezing.'}}
Copy-Item -LiteralPath (Join-Path $sdk 'reconstruction-amd-sdk.private.json') -Destination $output
$files['reconstruction-amd-sdk.private.json']=(Get-FileHash -LiteralPath (Join-Path $sdk 'reconstruction-amd-sdk.private.json') -Algorithm SHA256).Hash.ToLowerInvariant()
$include='/I'+(Join-Path $output 'sdk/Kits/FidelityFX')
Push-Location $output
try {
    & fxc.exe /nologo /T cs_5_0 /O3 /WX /E Rest /Vn g_Rest /Fh on12_fsr_rest.shader.h on12_fsr_rest.hlsl | Out-Null
    if($LASTEXITCODE){throw 'FSR rest shader compilation failed.'}
    foreach($pass in @(@('Change','on12_fsr_still_change.shader.h'),@('Still','on12_fsr_still.shader.h'))){& fxc.exe /nologo /T cs_5_0 /O3 /WX /E $pass[0] /Vn ('g_'+$pass[0]) /Fh $pass[1] on12_fsr_still.hlsl | Out-Null
        if($LASTEXITCODE){throw 'FSR still view shader compilation failed.'}}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict $include on12_fsr_backend.cpp on12_fsr_fixture.cpp /Fe:on12_fsr_fixture.exe /link d3d12.lib dxgi.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'FSR backend CPU fixture compilation failed.'}
    $result=& .\on12_fsr_fixture.exe
    if($LASTEXITCODE){throw 'FSR backend CPU input checks failed.'}
    $result | Set-Content -LiteralPath 'cpu-result.private.json' -Encoding utf8
    $result
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict $include on12_fsr_backend.cpp on12_fsr_gpu.cpp /Fe:on12_fsr_gpu.exe /link d3d12.lib dxgi.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'FSR GPU fixture preparation failed.'}
    foreach($name in $names){if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]){throw 'FSR backend source changed during build.'}}
    foreach($name in @('on12_fsr_fixture.exe','on12_fsr_gpu.exe','on12_fsr_rest.shader.h','cpu-result.private.json')){$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    @{format='s7-on12-fsr-build-v1';architecture='x64';cpu_only=$true;sdk_commit=$package.commit;build_sha256=(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant();files=$files} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'on12-fsr-build.json' -Encoding utf8
}finally{Pop-Location}
