# KeySwap (Windows): 오른쪽 Alt → 한/영. 레지스트리 Scancode Map 을 쓰는 Windows 기본 기능이라
# 상주 프로그램이 없습니다(메모리 0). 관리자 권한이 필요하고, 바꾼 뒤 재부팅해야 적용됩니다.
# 사용법: .\keyswap.ps1 on | off | status
param([Parameter(Position = 0)][string]$Cmd = "status")
$ErrorActionPreference = "Stop"
$Key  = "HKLM:\SYSTEM\CurrentControlSet\Control\Keyboard Layout"
$Name = "Scancode Map"
# 머리 8바이트 0, 항목 수(끝 표시 포함) 2, [새 키 0x0072(한/영) ← 원래 키 0xE038(오른쪽 Alt)], 끝 표시 0
$Map = [byte[]](0,0,0,0, 0,0,0,0, 2,0,0,0, 0x72,0x00,0x38,0xE0, 0,0,0,0)

function Test-Admin { ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator) }
function Get-Map { (Get-ItemProperty -Path $Key -Name $Name -ErrorAction SilentlyContinue).$Name }

if ($Cmd -in "on", "off" -and -not (Test-Admin)) {
    Start-Process powershell -Verb RunAs -Wait -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" $Cmd"
    exit
}
switch ($Cmd) {
    "on" {
        $cur = Get-Map
        if ($cur -and -not (Compare-Object $cur $Map -SyncWindow 0)) { Write-Host "이미 켜져 있음" ; break }
        if ($cur) { Set-ItemProperty -Path $Key -Name "$Name.backup" -Value $cur -Type Binary; Write-Host "기존 Scancode Map 을 '$Name.backup' 에 보관했습니다." }
        Set-ItemProperty -Path $Key -Name $Name -Value $Map -Type Binary
        Write-Host "켜짐: 오른쪽 Alt → 한/영. 재부팅 후 적용됩니다."
    }
    "off" {
        Remove-ItemProperty -Path $Key -Name $Name -ErrorAction SilentlyContinue
        Write-Host "꺼짐. 재부팅 후 원래대로 돌아갑니다."
    }
    "status" {
        $cur = Get-Map
        if (-not $cur) { "꺼짐 (Scancode Map 없음)" }
        elseif (-not (Compare-Object $cur $Map -SyncWindow 0)) { "켜짐: 오른쪽 Alt → 한/영 (재부팅 후 적용)" }
        else { "다른 Scancode Map 이 있음: " + (($cur | ForEach-Object { $_.ToString("X2") }) -join " ") }
    }
    default { Write-Host "사용법: .\keyswap.ps1 on|off|status"; exit 2 }
}
