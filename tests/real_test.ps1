param([Parameter(Mandatory)][string]$Setup, [Parameter(Mandatory)][string]$Tests)
$dir = "${env:ProgramFiles(x86)}\QuickIME"
$failed = 0
Start-Process $Setup '/S' -Wait
Start-Sleep 2
foreach ($exe in 'real64.exe', 'real32.exe') {
    foreach ($control in 'edit', 'rich') {
        & "$Tests\$exe" $control
        if ($LASTEXITCODE) { $failed++ }
    }
}
Start-Process "$dir\Uninstall.exe" '/S' -Wait
Start-Sleep 6
if ($failed) { throw "$failed run(s) failed" }
