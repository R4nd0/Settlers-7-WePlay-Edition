param([Parameter(Mandatory=$true)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
& python -m tools.graphics_lab.on12_colour_gpu --prepare $OutputDirectory
if($LASTEXITCODE){throw 'Colour-motion CPU preparation failed'}
$output=[IO.Path]::GetFullPath($OutputDirectory)
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$setup=Join-Path $vs 'VC/Auxiliary/Build/vcvarsall.bat';$lines=& $env:ComSpec /d /c "call `"$setup`" x64_x86 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize x86 compiler'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
Push-Location $output
try {
 & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict on12_colour_motion_gpu.cpp /Fe:on12_colour_motion_gpu.exe /link d3d12.lib dxguid.lib bcrypt.lib user32.lib /DYNAMICBASE /NXCOMPAT /Brepro
 if($LASTEXITCODE){throw 'Colour-motion GPU fixture compilation failed'}
 $result=& ./on12_colour_motion_gpu.exe --cpu
 if($LASTEXITCODE){throw 'Colour-motion CPU asset admission failed'}
 $result | Set-Content -LiteralPath 'cpu-result.private.json' -Encoding utf8;$result
}finally{Pop-Location}
& python -m tools.graphics_lab.on12_colour_gpu --seal $OutputDirectory
if($LASTEXITCODE){throw 'Colour-motion source seal failed'}
