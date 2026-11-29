param([Parameter(Mandatory=$true)][string]$OutputDirectory,[Parameter(Mandatory=$true)][string]$SdkDirectory)
$ErrorActionPreference='Stop';$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'));$output=[IO.Path]::GetFullPath($OutputDirectory);$sdk=[IO.Path]::GetFullPath($SdkDirectory)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh DLSS build below work/.'}
& python -m tools.graphics_lab.reconstruction_sdk --verify-dlss $sdk
if($LASTEXITCODE){throw 'The official pinned NVIDIA SDK is not verified.'}
$package=Get-Content -LiteralPath (Join-Path $sdk 'reconstruction-dlss-sdk.private.json') -Raw | ConvertFrom-Json
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe';$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat';$lines=& $env:ComSpec /d /c "call `"$setup`" amd64 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the x64 compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
$names=@('on12_dlss_backend.h','on12_dlss_backend.cpp','on12_dlss_parameters.h','on12_dlss_fixture.cpp','on12_dlss_gpu.cpp','on12_reconstruction_backend.h','on12_reconstruction_depth.h','on12_reconstruction_depth_pass.h','on12_reconstruction_depth_cases.h','on12_reconstruction_protocol.h','on12_reconstruction_transport_gpu.h')
New-Item -ItemType Directory -Path $output | Out-Null;$files=@{}
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output;$files[$name]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
foreach($entry in $package.files.PSObject.Properties){$target=Join-Path $output ('sdk/'+$entry.Name);New-Item -ItemType Directory -Path (Split-Path $target) -Force | Out-Null;Copy-Item -LiteralPath (Join-Path $sdk $entry.Name) -Destination $target;$files['sdk/'+$entry.Name]=(Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant();if($files['sdk/'+$entry.Name] -ne $entry.Value.sha256){throw 'NVIDIA SDK changed while freezing.'}}
Copy-Item -LiteralPath (Join-Path $sdk 'reconstruction-dlss-sdk.private.json') -Destination $output;$files['reconstruction-dlss-sdk.private.json']=(Get-FileHash -LiteralPath (Join-Path $sdk 'reconstruction-dlss-sdk.private.json') -Algorithm SHA256).Hash.ToLowerInvariant()
$include='/I'+(Join-Path $output 'sdk/include');$library=Join-Path $output 'sdk/lib/Windows_x86_64/x64/nvsdk_ngx_s.lib'
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict $include on12_dlss_backend.cpp on12_dlss_fixture.cpp /Fe:on12_dlss_fixture.exe /link $library d3d12.lib dxgi.lib user32.lib advapi32.lib shell32.lib shlwapi.lib version.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'DLSS CPU fixture compilation failed.'}
    $result=& .\on12_dlss_fixture.exe
    if($LASTEXITCODE){throw 'DLSS input/SDK parameter validation failed.'}
    $result | Set-Content -LiteralPath 'cpu-result.private.json' -Encoding utf8;$result
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict $include on12_dlss_backend.cpp on12_dlss_gpu.cpp /Fe:on12_dlss_gpu.exe /link $library d3d12.lib dxgi.lib user32.lib advapi32.lib shell32.lib shlwapi.lib version.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'DLSS GPU fixture compilation failed.'}
    foreach($name in $names){if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]){throw 'DLSS source changed during compilation.'}}
    foreach($name in @('on12_dlss_fixture.exe','on12_dlss_gpu.exe','cpu-result.private.json')){$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    @{format='s7-on12-dlss-build-v1';architecture='x64';cpu_only=$true;sdk_commit=$package.commit;build_sha256=(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant();files=$files} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'on12-dlss-build.json' -Encoding utf8
}finally{Pop-Location}
