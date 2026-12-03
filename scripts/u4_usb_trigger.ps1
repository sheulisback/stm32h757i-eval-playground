# Tests U4 de la mise à jour par clé USB : déclenche une demande de mise à jour par la sonde
# (comme un appui sur WAKEUP dans l'application), enregistre la console et relève l'état.
#
#   1. autorise l'accès au domaine de sauvegarde (PWR_CR1.DBP, RCC_APB4ENR.RTCAPBEN)
#   2. écrit la demande « UPDT » dans RTC_BKP0R, puis reset matériel
#   3. enregistre COM3 pendant $Seconds secondes
#   4. relève : application qui tourne (LEDs), en-têtes des slots, zone de suivi, demande
#
# Usage (racine du dépôt, COM3 libre) :
#   powershell -ExecutionPolicy Bypass -File scripts\u4_usb_trigger.ps1 -Name t1_sans_cle

param(
    [string]$Name = "essai",
    [int]$Seconds = 25,
    [string]$Port = "COM3"
)

$ErrorActionPreference = "Continue"
$env:Path = "C:\ST\STM32CubeCLT_1.22.0\STM32CubeProgrammer\bin;" + $env:Path
$dir = "build\u4"
New-Item -ItemType Directory -Force $dir | Out-Null

function Invoke-StmCli { STM32_Programmer_CLI @args 2>&1 }

function Read-Words([string]$addr, [int]$bytes) {
    $out = Invoke-StmCli -c port=SWD mode=HOTPLUG -r32 $addr $bytes
    $words = @()
    foreach ($l in ($out | Select-String '^0x[0-9A-F]{8} :')) {
        $words += ($l.Line -split ':')[1].Trim() -split '\s+' | ForEach-Object { [Convert]::ToUInt32($_, 16) }
    }
    return $words
}

function Write-Word([string]$addr, [uint32]$value) {
    Invoke-StmCli -c port=SWD mode=HOTPLUG -w32 $addr ("0x{0:X8}" -f $value) -nv | Out-Null
}

function Observe-Leds([double]$seconds = 2.6) {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $values = @()
    while ($sw.Elapsed.TotalSeconds -lt $seconds) {
        $w = Read-Words 0x58022814 4
        if ($w.Count -gt 0) { $values += $w[0] -band 0x28 }
    }
    if ($values.Count -eq 0) { return "illisible" }
    $redMoves   = ($values | ForEach-Object { $_ -band 0x20 } | Sort-Object -Unique).Count -gt 1
    $greenMoves = ($values | ForEach-Object { $_ -band 0x08 } | Sort-Object -Unique).Count -gt 1
    if ($redMoves -and $greenMoves) { return "2 clignotent (aucune image)" }
    if ($redMoves) { return "App A (rouge)" }
    if ($greenMoves) { return "App B (verte)" }
    return ("fixe 0x{0:X2}" -f ($values[-1]))
}

function Slot-Info([string]$addr) {
    $w = Read-Words $addr 0x18
    if ($w.Count -lt 6) { return "illisible" }
    # [uint32] : sinon PowerShell lit 0x96F3B83D comme un entier signé (négatif)
    if ($w[0] -ne [uint32]2532554813) { return ("vide (0x{0:X8})" -f $w[0]) }   # 0x96F3B83D
    return ("v{0}, code {1} o" -f ($w[5] -band 0xFF), $w[3])
}

# 1-2. Demande de mise à jour, puis reset
$pwr = (Read-Words 0x58024800 4)[0]
Write-Word 0x58024800 ($pwr -bor 0x100)                 # PWR_CR1.DBP
$apb4 = (Read-Words 0x580244F4 4)[0]
Write-Word 0x580244F4 ($apb4 -bor 0x10000)              # RCC_APB4ENR.RTCAPBEN
Write-Word 0x58004050 0x55504454                        # RTC_BKP0R = "UPDT"
$bkp = (Read-Words 0x58004050 4)[0]
if ($bkp -ne 0x55504454) { throw ("demande non ecrite (BKP0R = 0x{0:X8})" -f $bkp) }

$job = Start-Job -ScriptBlock {
    param($port, $sec, $out)
    $sp = New-Object System.IO.Ports.SerialPort $port, 115200, ([System.IO.Ports.Parity]::None), 8, ([System.IO.Ports.StopBits]::One)
    $sp.Open()
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $lines = New-Object System.Collections.Generic.List[string]
    $cur = ""
    while ($sw.Elapsed.TotalSeconds -lt $sec) {
        if ($sp.BytesToRead -gt 0) {
            foreach ($ch in $sp.ReadExisting().ToCharArray()) {
                if ($ch -eq "`n") { if ($cur.Trim()) { $lines.Add(("{0,7} ms  {1}" -f [int]$sw.Elapsed.TotalMilliseconds, $cur.TrimEnd("`r"))) }; $cur = "" }
                else { $cur += $ch }
            }
        } else { Start-Sleep -Milliseconds 5 }
    }
    $sp.Close()
    [IO.File]::WriteAllLines($out, $lines)
} -ArgumentList $Port, $Seconds, (Join-Path (Resolve-Path $dir) ("journal_{0}.txt" -f $Name))
Start-Sleep -Seconds 2
Invoke-StmCli -c port=SWD mode=HOTPLUG -hardRst | Out-Null
Wait-Job $job -Timeout ($Seconds + 30) | Out-Null
Remove-Job $job -Force

# 3-4. Journal et état
$journal = Get-Content (Join-Path $dir ("journal_{0}.txt" -f $Name))
$journal | Where-Object { $_ -match '\[BOOT\]|\[USB\]|Device Connected|MSC Device ready' }
""
"Application         : " + (Observe-Leds)
"Slot primaire       : " + (Slot-Info 0x08020000)
"Slot secondaire     : " + (Slot-Info 0x08100000)
$t = Read-Words 0x080FFF80 0x60
"Zone de suivi prim. : swap_info=0x{0:X2} copy_done=0x{1:X2} image_ok=0x{2:X2}" -f ($t[0] -band 0xFF), ($t[8] -band 0xFF), ($t[16] -band 0xFF)
"Demande (BKP0R)     : 0x{0:X8}" -f (Read-Words 0x58004050 4)[0]
