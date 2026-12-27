param([Parameter(Mandatory=$true)][string]$OutputDirectory,[Parameter(Mandatory=$true)][string]$Helper,[Parameter(Mandatory=$true)][string[]]$Roots)
# Lab only: the gate in front of the pinned WFP helper, for the test copies below the given folders, with its setup script.
$ErrorActionPreference='Stop'
$repository=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'));$output=[IO.Path]::GetFullPath($OutputDirectory)
if(!$output.StartsWith((Join-Path $repository 'work')+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase) -or (Test-Path -LiteralPath $output)){throw 'Use a fresh directory below work/.'}
$pin=(Get-FileHash -LiteralPath $Helper -Algorithm SHA256).Hash.ToLowerInvariant()
if($pin -ne '964801bad3d46d03c07ad3f7012fdbf7fa365b5ac29bf55e765fe377debf5979'){throw 'Not the released WFP helper.'}
$folders=@($Roots | ForEach-Object {$full=[IO.Path]::GetFullPath($_).TrimEnd('\');if($full.Length -lt 12 -or $full -notmatch '^[A-Za-z]:\\[\w\\. -]+\\i$' -or !(Test-Path -LiteralPath $full -PathType Container)){throw "Not a lab folder of copies: $full"};$full})
$finder=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation=& $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if(!$installation){throw 'Visual Studio C++ Build Tools are required.'}
$setup=Join-Path $installation 'VC/Auxiliary/Build/vcvarsall.bat';$lines=& $env:ComSpec /d /c "call `"$setup`" x64 >nul && set"
if($LASTEXITCODE){throw 'Cannot initialize the compiler.'}
foreach($line in $lines){$at=$line.IndexOf('=');if($at -gt 0){[Environment]::SetEnvironmentVariable($line.Substring(0,$at),$line.Substring($at+1),'Process')}}
New-Item -ItemType Directory -Path $output | Out-Null
$list=($folders | ForEach-Object {'L"'+$_.Replace('\','\\')+'"'}) -join ','
[IO.File]::WriteAllText((Join-Path $output 'lab_network_pins.generated.h'),"constexpr const wchar_t* Roots[]{$list};`nconstexpr char HelperPin[]=`"$pin`";`n")
Copy-Item -LiteralPath $Helper -Destination (Join-Path $output 'weplay_network_policy.exe')
Push-Location $output
try{
    & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /O2 /I$PSScriptRoot /I$output (Join-Path $PSScriptRoot 'lab_network_gate.cpp') (Join-Path $PSScriptRoot 'standalone_image.cpp') /Fe:weplay_lab_network.exe /link /SUBSYSTEM:WINDOWS advapi32.lib bcrypt.lib kernel32.lib /DYNAMICBASE /NXCOMPAT /DEPENDENTLOADFLAG:0x800 /Brepro
    if($LASTEXITCODE){throw 'Gate compile failed.'}
    $gate=(Get-FileHash -LiteralPath 'weplay_lab_network.exe' -Algorithm SHA256).Hash.ToLowerInvariant()
    $text=[IO.File]::ReadAllText((Join-Path $repository 'tools/graphics_lab/lab_network/setup.ps1')).Replace('@GATE@',$gate).Replace('@HELPER@',$pin)
    [IO.File]::WriteAllText((Join-Path $output 'setup.ps1'),$text,[Text.UTF8Encoding]::new($true))
    @{gate=$gate;helper=$pin;roots=$folders} | ConvertTo-Json -Compress
}finally{Pop-Location}
