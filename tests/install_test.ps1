# 在真正的 Windows 上安裝、檢查登記結果、再解除安裝。會改動系統，只適合在測試機執行。
param([Parameter(Mandatory)][string]$Setup)
$ErrorActionPreference = 'Stop'
$clsid = '{68229EE9-0F3B-4C2B-B294-7BED234D228D}'
$dir = "${env:ProgramFiles(x86)}\QuickIME"
$script:failed = 0
function Check($name, $ok) {
    Write-Host ("{0}  {1}" -f $(if ($ok) { 'ok  ' } else { $script:failed++; 'FAIL' }), $name)
}
function Tips { @(Get-WinUserLanguageList | ForEach-Object { $_.InputMethodTips }) }

$p = Start-Process $Setup '/S' -Wait -PassThru
Check 'installer exit code 0' ($p.ExitCode -eq 0)
foreach ($f in 'QuickTip32.dll', 'QuickTip64.dll', 'LICENSE.txt', 'Uninstall.exe') { Check "installed $f" (Test-Path "$dir\$f") }
Check 'COM class, 64-bit' (Test-Path "Registry::HKLM\SOFTWARE\Classes\CLSID\$clsid\InprocServer32")
Check 'COM class, 32-bit' (Test-Path "Registry::HKLM\SOFTWARE\Classes\WOW6432Node\CLSID\$clsid\InprocServer32")
foreach ($l in '0x00000c04', '0x00000404') { Check "language profile $l" (Test-Path "Registry::HKLM\SOFTWARE\Microsoft\CTF\TIP\$clsid\LanguageProfile\$l") }
Get-WinUserLanguageList | ForEach-Object { Write-Host "      $($_.LanguageTag): $($_.InputMethodTips -join ', ')" }
Check 'in the keyboard list (Win+Space)' ([bool]((Tips) -match $clsid))

Start-Process "$dir\Uninstall.exe" '/S' -Wait
for ($i = 0; $i -lt 40 -and (Test-Path "$dir\Uninstall.exe"); $i++) { Start-Sleep -Milliseconds 500 }
Start-Sleep 1
Check 'uninstalled: COM class removed' (-not (Test-Path "Registry::HKLM\SOFTWARE\Classes\CLSID\$clsid"))
Check 'uninstalled: removed from keyboard list' (-not ((Tips) -match $clsid))
Check 'uninstalled: folder removed' (-not (Test-Path $dir))
if ($script:failed) { throw "$script:failed check(s) failed" }
