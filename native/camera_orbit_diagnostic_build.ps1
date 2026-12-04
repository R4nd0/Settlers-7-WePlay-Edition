param([Parameter(Mandatory=$true)][string]$OutputDirectory)
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output=[IO.Path]::GetFullPath($OutputDirectory)
$work=[IO.Path]::GetFullPath((Join-Path $repository 'work'))+[IO.Path]::DirectorySeparatorChar
if(!$output.StartsWith($work,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a new directory below work/.'}
$names=@('camera_orbit_diagnostic.h','camera_orbit_diagnostic.cpp','camera_orbit_diagnostic_fixture.cpp','camera_orbit_diagnostic_build.ps1')
$hashes=@{};$leases=@()
foreach($name in $names){$hashes[$name]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
New-Item -ItemType Directory -Path $output | Out-Null
foreach($name in $names){Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination (Join-Path $output $name)}
try {
 foreach($name in $names){$leases += [IO.File]::Open((Join-Path $output $name),[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)}
 $finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
 $installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
 $setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat'
 $lines=& $env:ComSpec /d /c "call `"$setup`" x64_x86 >nul && set"
 if($LASTEXITCODE){throw 'Cannot initialize x86 compiler.'}
 foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
 Push-Location $output
 try {
  & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict /c camera_orbit_diagnostic.cpp /Fo:camera_orbit_diagnostic.production.obj
  if($LASTEXITCODE){throw 'Production-profile camera component compile failed.'}
  & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /fp:strict /DS7_CAMERA_ORBIT_FIXTURE camera_orbit_diagnostic.cpp camera_orbit_diagnostic_fixture.cpp /Fe:CameraOrbitDiagnosticFixture.exe /link bcrypt.lib
  if($LASTEXITCODE){throw 'Authored camera ABI/callsite fixture compile failed.'}
  & .\CameraOrbitDiagnosticFixture.exe | Tee-Object -FilePath 'fixture.private.json'
  if($LASTEXITCODE){throw 'Authored camera ABI/callsite fixture failed.'}
  foreach($name in $names){
   if((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $hashes[$name] -or
      (Get-FileHash -LiteralPath (Join-Path $output $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $hashes[$name]){throw 'Camera source checkpoint changed during build.'}
  }
  $binaries=@{}
  foreach($name in @('CameraOrbitDiagnosticFixture.exe','camera_orbit_diagnostic.production.obj')){$binaries[$name]=(Get-FileHash -LiteralPath $name -Algorithm SHA256).Hash.ToLowerInvariant()}
  @{format='s7-camera-orbit-cpu-build-v1';sources=$hashes;binaries=$binaries;gpu=$false;game=$false;actual_s7_setter_called=$false} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath 'build.private.json' -Encoding utf8
 } finally {Pop-Location}
} finally {foreach($lease in $leases){$lease.Dispose()}}
