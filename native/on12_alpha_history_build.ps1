param([Parameter(Mandatory=$true)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output=[IO.Path]::GetFullPath($OutputDirectory)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh alpha-history build below work/.'}
$names=@('native/on12_alpha_history_gpu.cpp','native/water_on12_identity.h','tools/graphics_lab/on12_alpha_history.py','tools/graphics_lab/on12_alpha_history_program.py','tools/graphics_lab/on12_motion_pixel.py','tools/graphics_lab/on12_motion_program.py','tools/graphics_lab/on12_previous_source.py')
$files=@{};foreach($name in $names){$files[$name]=(Get-FileHash -LiteralPath (Join-Path $repository $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
& python -m tools.graphics_lab.on12_alpha_history --prepare $output
if($LASTEXITCODE){throw 'Alpha-history shader preparation failed.'}
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $repository $name) -Destination $output}
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat'
$lines=& $env:ComSpec /d /c "call `"$setup`" x64_x86 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize x86 compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
Push-Location $output
try{
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict on12_alpha_history_gpu.cpp /Fe:on12_alpha_history_gpu.exe /link bcrypt.lib user32.lib dxguid.lib uuid.lib /DYNAMICBASE /NXCOMPAT /Brepro
    if($LASTEXITCODE){throw 'Alpha-history GPU fixture compilation failed.'}
    foreach($name in $names){if((Get-FileHash -LiteralPath (Join-Path $repository $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$name]){throw 'Alpha-history source changed during compilation.'}}
    $artifacts=@('on12_alpha_history_gpu.exe','current.vs.bin')
    foreach($kind in @('float','half')){foreach($name in @('original','guarded','reference')){$artifacts+="$name-$kind.ps.bin"};$artifacts+="layout-$kind.bin"}
    foreach($name in $artifacts){$files[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
    @{format='s7-on12-alpha-history-build-v1';files=$files;build_sha256=(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash.ToLowerInvariant();gpu_executed=$false} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'on12-alpha-history-build.json' -Encoding utf8
    Write-Output 'Alpha-history GPU counterexamples prepared on the CPU.'
}finally{Pop-Location}
