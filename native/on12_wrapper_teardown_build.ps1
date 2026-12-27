param([Parameter(Mandatory=$true)][string]$OutputDirectory,[Parameter(Mandatory=$true)][string]$Payload)
# Closes a device with the dxwrapper of one On12 payload (read only): writes after free without and with the correction.
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'));$output=[IO.Path]::GetFullPath($OutputDirectory);$payloadRoot=[IO.Path]::GetFullPath($Payload)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh directory below work/.'}
$pins=(Get-Content -LiteralPath (Join-Path $payloadRoot 'on12-payload.json') -Raw | ConvertFrom-Json).files
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat';$lines=& $env:ComSpec /d /c "call `"$setup`" x64_x86 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the x86 compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
New-Item -ItemType Directory -Path $output | Out-Null
foreach($entry in @(@('dxwrapper-d3d9.dll','d3d9.dll'),@('dxwrapper.dll','dxwrapper.dll'),@('d3d9on12.dll','d3d9on12.dll'))){
    $target=Join-Path $output $entry[1];Copy-Item -LiteralPath (Join-Path $payloadRoot $entry[0]) -Destination $target
    if((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash.ToLowerInvariant() -ne $pins.($entry[0])){throw 'Payload file does not match its manifest.'}
}
[IO.File]::WriteAllText((Join-Path $output 'dxwrapper.ini'),"[General]`nRealDllPath=AUTO`nWrapperMode=d3d9`nIncludeProcess=on12_wrapper_teardown_fixture.exe`nDisableLogging=1`n[Plugins]`nLoadPlugins=0`n[Compatibility]`nEnableD3d9Wrapper=1`nD3d9to9Ex=0`nD3d9on12=1`n[d3d9]`nAnisotropicFiltering=0`nAntiAliasing=0`nLimitPerFrameFPS=0`nForceVsyncMode=2`n")
$sources=@(Join-Path $PSScriptRoot 'on12_wrapper_teardown_fixture.cpp')
Push-Location $output
try{
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict @sources /Fe:on12_wrapper_teardown_fixture.exe /link d3d12.lib d3dcompiler.lib user32.lib gdi32.lib bcrypt.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Wrapper teardown fixture compile failed.'}
    # The unchanged file must show the fault, or this fixture proves nothing.
    & .\on12_wrapper_teardown_fixture.exe plain
    if($LASTEXITCODE -ne 10){throw "The fault did not appear ($LASTEXITCODE)."}
    & .\on12_wrapper_teardown_fixture.exe repair
    if($LASTEXITCODE){throw "Writes after free with the correction ($LASTEXITCODE)."}
}finally{Pop-Location}
