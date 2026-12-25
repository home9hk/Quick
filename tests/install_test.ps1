# 在真正的 Windows 上安裝、檢查登記結果、再解除安裝。會改動系統，只適合在測試機執行。
param([Parameter(Mandatory)][string]$Setup, [Parameter(Mandatory)][string]$Lister)
$ErrorActionPreference = 'Stop'
$clsid = '{68229EE9-0F3B-4C2B-B294-7BED234D228D}'
$dir = "${env:ProgramFiles(x86)}\QuickIME"
$script:failed = 0
function Check($name, $ok) {
    Write-Host ("{0}  {1}" -f $(if ($ok) { 'ok  ' } else { $script:failed++; 'FAIL' }), $name)
}
function Tips { @(Get-WinUserLanguageList | ForEach-Object { $_.InputMethodTips }) }

function Enabled { @(& $Lister | Select-String "enabled .*$clsid").Count }
function Layouts { (@(Get-WinUserLanguageList | ForEach-Object { "$($_.LanguageTag)=$($_.InputMethodTips -join '+')" }) -join ' ') }

# 第一組是最常見的情況：已有香港中文及 Microsoft 速成；第二組完全沒有中文
foreach ($languages in ('en-GB', 'zh-Hant-HK'), @('en-US')) {
    $list = New-WinUserLanguageList $languages[0]
    $languages | Select-Object -Skip 1 | ForEach-Object { $list.Add($_) }
    Set-WinUserLanguageList $list -Force 3>$null
    Start-Sleep 2
    $before = Layouts
    Write-Host "--- $before"

    $p = Start-Process $Setup '/S' -Wait -PassThru
    Start-Sleep 2
    Check 'installer exit code 0' ($p.ExitCode -eq 0)
    foreach ($f in 'QuickTip32.dll', 'QuickTip64.dll', 'handwriting.dat', 'LICENSE.txt', 'Uninstall.exe') { Check "installed $f" (Test-Path "$dir\$f") }
    Check 'COM class, 64-bit' (Test-Path "Registry::HKLM\SOFTWARE\Classes\CLSID\$clsid\InprocServer32")
    Check 'COM class, 32-bit' (Test-Path "Registry::HKLM\SOFTWARE\Classes\WOW6432Node\CLSID\$clsid\InprocServer32")
    foreach ($l in '0x00000c04', '0x00000404') { Check "language profile $l" (Test-Path "Registry::HKLM\SOFTWARE\Microsoft\CTF\TIP\$clsid\LanguageProfile\$l") }
    Write-Host "      $(Layouts)"
    Check 'exactly one in the language settings' (@((Tips) -match $clsid).Count -eq 1)
    Check 'exactly one enabled (Win+Space)' ((Enabled) -eq 1)

    Start-Process "$dir\Uninstall.exe" '/S' -Wait
    for ($i = 0; $i -lt 40 -and (Test-Path "$dir\Uninstall.exe"); $i++) { Start-Sleep -Milliseconds 500 }
    Start-Sleep 2
    Check 'uninstalled: COM class removed' (-not (Test-Path "Registry::HKLM\SOFTWARE\Classes\CLSID\$clsid"))
    Check 'uninstalled: keyboard list back to what it was' ((Layouts) -eq $before -and (Enabled) -eq 0)
    Check 'uninstalled: folder removed' (-not (Test-Path $dir))
}
if ($script:failed) { throw "$script:failed check(s) failed" }
