param([switch]$Entfernen)
# WePlay-Testlabor: richtet den Netzwerk-Helfer für Testläufe ohne Windows-Abfrage ein, oder entfernt ihn (-Entfernen).
# Legt genau zwei Programme in einen Ordner, den nur Administratoren ändern können, und eine Aufgabe ohne Zeitplan an.
$ErrorActionPreference='Stop'
$name='WePlay Testlabor Netzwerk';$target=Join-Path $env:ProgramFiles 'WePlayLab'
$files=[ordered]@{'weplay_lab_network.exe'='@GATE@';'weplay_network_policy.exe'='@HELPER@'}
$identity=[Security.Principal.WindowsIdentity]::GetCurrent()
if(!([Security.Principal.WindowsPrincipal]$identity).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){
    $arguments="-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`"";if($Entfernen){$arguments+=' -Entfernen'}
    $child=Start-Process -FilePath (Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe') -ArgumentList $arguments -Verb RunAs -Wait -PassThru
    if($child.ExitCode){Write-Host 'Nicht abgeschlossen.' -ForegroundColor Red}elseif($Entfernen){Write-Host 'Der Netzwerk-Helfer ist entfernt.'}else{Write-Host 'Der Netzwerk-Helfer ist eingerichtet.'}
    exit $child.ExitCode
}
try{
    if(Get-ScheduledTask -TaskName $name -TaskPath '\' -ErrorAction SilentlyContinue){Stop-ScheduledTask -TaskName $name -TaskPath '\';Unregister-ScheduledTask -TaskName $name -TaskPath '\' -Confirm:$false}
    if(Test-Path -LiteralPath $target){
        if((Get-Item -LiteralPath $target -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Der Zielordner ist eine Verknüpfung.'}
        foreach($file in $files.Keys){$path=Join-Path $target $file;if(Test-Path -LiteralPath $path){Remove-Item -LiteralPath $path -Force}}
    }
    if($Entfernen){if((Test-Path -LiteralPath $target) -and !(Get-ChildItem -LiteralPath $target -Force)){Remove-Item -LiteralPath $target};exit 0}
    New-Item -ItemType Directory -Path $target -Force | Out-Null
    foreach($file in $files.Keys){
        $path=Join-Path $target $file;Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination $path
        # Checked where nobody without rights can change it any more.
        if((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() -ne $files[$file]){Remove-Item -LiteralPath $path -Force;throw "Falsche Datei: $file"}
    }
    $action=New-ScheduledTaskAction -Execute ('"'+(Join-Path $target 'weplay_lab_network.exe')+'"') -Argument '$(Arg0) "$(Arg1)"' -WorkingDirectory $target
    $principal=New-ScheduledTaskPrincipal -UserId $identity.Name -LogonType Interactive -RunLevel Highest
    $settings=New-ScheduledTaskSettingsSet -MultipleInstances Parallel -ExecutionTimeLimit (New-TimeSpan -Hours 4) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
    Register-ScheduledTask -TaskName $name -TaskPath '\' -Action $action -Principal $principal -Settings $settings -Description 'Setzt die Netzwerkregel von WePlay für die S7-Testkopien. Läuft nur auf Anforderung eines Testlaufs.' | Out-Null
    exit 0
}catch{Write-Host $_.Exception.Message -ForegroundColor Red;Start-Sleep 8;exit 1}
