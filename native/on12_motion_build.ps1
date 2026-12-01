param([Parameter(Mandatory=$true)][string]$OutputDirectory,[switch]$Packed,[switch]$NativeDriver,[switch]$Indexed,[switch]$DepthTarget)
$ErrorActionPreference='Stop'
if($Indexed -and !$NativeDriver){throw 'Indexed driver conformance requires NativeDriver.'}
if($DepthTarget -and !$NativeDriver){throw 'Depth-target conformance requires NativeDriver.'}
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output=[IO.Path]::GetFullPath($OutputDirectory)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh motion build below work/.'}
$names=@('native/on12_motion_gpu.cpp','native/on12_pose_history.h','native/on12_motion_assets.h','native/on12_motion_assets_fixture.cpp','native/water_on12_identity.h','tools/graphics_lab/on12_previous_source.py','tools/graphics_lab/on12_motion_program.py','tools/graphics_lab/on12_motion.py','tools/graphics_lab/on12_motion_pixel.py','tools/graphics_lab/on12_motion_assets.py')
$names+=@('native/on12_motion_binding.h','native/on12_motion_binding.cpp','native/on12_motion_binding_fixture.cpp')
$names+=@('native/on12_native_motion_client.h','native/on12_native_motion_packet.h','native/on12_native_mailbox.h','native/on12_native_mailbox_link.h')
$names+='native/on12_pose_bindings.h'
$names+='tools/graphics_lab/on12_alpha_history_program.py'
$names+='native/on12_alpha_history_policy.h'
$names+=@('native/on12_alpha_dependencies.h','native/on12_colour_motion_policy.h','native/on12_native_colour_packet.h')
$names+='tools/graphics_lab/on12_pose_constants.py'
$files=@{}
foreach($name in $names){$files[$name]=(Get-FileHash -LiteralPath (Join-Path $repository $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
$arguments=@('--prepare',$output);if($Packed){$arguments+='--packed'}
& python -m tools.graphics_lab.on12_motion @arguments
if($LASTEXITCODE){throw 'Authored motion shader preparation failed.'}
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $repository $name) -Destination $output}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat'
$lines=& $env:ComSpec /d /c "call `"$setup`" x64_x86 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the x86 compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
Push-Location $output
try {
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 on12_motion_assets_fixture.cpp /Fe:on12_motion_assets_fixture.exe /link bcrypt.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Motion shader asset fixture compile failed.'}
    $result=& .\on12_motion_assets_fixture.exe motion-assets.bin current.vs.bin color.ps.bin
    if($LASTEXITCODE){throw 'Motion shader asset CPU fixture failed.'}
    $result | Set-Content -LiteralPath 'motion-assets-cpu.private.json' -Encoding utf8
    $nativeResult=& .\on12_motion_assets_fixture.exe motion-native-assets.bin current.vs.bin color.ps.bin 1 native
    if($LASTEXITCODE){throw 'Native executable shader-key fixture failed.'}
    $nativeResult | Set-Content -LiteralPath 'motion-native-assets-cpu.private.json' -Encoding utf8
    & .\on12_motion_assets_fixture.exe alpha-native-assets.bin current.vs.bin alpha-color.ps.bin 1 native
    if($LASTEXITCODE){throw 'Alpha-history policy CPU fixture failed.'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict on12_motion_binding.cpp on12_motion_binding_fixture.cpp /Fe:on12_motion_binding_fixture.exe /link bcrypt.lib dxguid.lib uuid.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Motion shader binding fixture compile failed.'}
    $binding=& .\on12_motion_binding_fixture.exe motion-assets.bin current.vs.bin color.ps.bin
    if($LASTEXITCODE){throw 'Motion shader binding CPU fixture failed.'}
    $binding | Set-Content -LiteralPath 'motion-binding-cpu.private.json' -Encoding utf8
    $defines=@();if($NativeDriver){$defines+='/DS7_NATIVE_DRIVER_MOTION_GPU'}
    if($Indexed){$defines+='/DS7_NATIVE_DRIVER_MOTION_INDEXED'}
    if($DepthTarget){$defines+='/DS7_NATIVE_DRIVER_MOTION_DEPTH_TARGET'}
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict @defines on12_motion_gpu.cpp on12_motion_binding.cpp /Fe:on12_motion_gpu.exe /link bcrypt.lib user32.lib dxguid.lib uuid.lib d3d12.lib d3dcompiler.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Motion GPU fixture preparation failed.'}
    foreach($name in $names){if((Get-FileHash -LiteralPath (Join-Path $repository $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]){throw 'Motion source changed during compilation.'}}
    foreach($name in @('current.vs.bin','combined.vs.bin','reference.vs.bin','color.ps.bin','previous.ps.bin','combined.ps.bin','motion-reference.ps.bin','motion-layout.bin','motion-assets.bin','motion-native-assets.bin','on12_motion_assets_fixture.exe','on12_motion_gpu.exe')){$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    $files['on12_motion_binding_fixture.exe']=(Get-FileHash -LiteralPath 'on12_motion_binding_fixture.exe' -Algorithm SHA256).Hash.ToLowerInvariant()
    foreach($name in @('instancing.vs.bin','instancing-reference.vs.bin','instancing-color.ps.bin','instancing-motion-reference.ps.bin','instancing-native-assets.bin')){$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    foreach($name in @('sampled-color.ps.bin','sampled-native-assets.bin')){$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    foreach($name in @('alpha-color.ps.bin','alpha-native-assets.bin','alpha-motion-reference.ps.bin','alpha-restore.ps.bin')){$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    $manifest=@{format='s7-on12-motion-build-v1';build_sha256=(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant();files=$files;gpu_executed=$false;packed=[bool]$Packed;native_driver=[bool]$NativeDriver;indexed=[bool]$Indexed;depth_target=[bool]$DepthTarget}
    $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'on12-motion-build.json' -Encoding utf8
    Write-Output 'Authored motion GPU fixture prepared without creating a GPU device.'
}finally{Pop-Location}
