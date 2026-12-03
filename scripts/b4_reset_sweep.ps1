# Tests de panne MCUboot (étape B4) : reset matériel (broche NRST) pendant l'échange.
#
# Pour chaque délai D :
#   1. état de départ : flash effacée, MCUboot, App A 1.0.0 (primaire), App B 2.0.0 en test (secondaire)
#   2. reset matériel -> MCUboot commence l'échange A -> B
#   3. après D secondes, nouveau reset matériel (l'échange est interrompu)
#   4. on laisse MCUboot reprendre, puis on relève : application qui tourne (LEDs),
#      versions dans les slots, compte rendu du bootloader (durée, erreurs ECC)
#
# Usage (depuis la racine du dépôt, après compilation) :
#   powershell -File scripts\b4_reset_sweep.ps1 -Delays 0.5,1,1.5 -Csv build\b4\resets.csv

param(
    [double[]]$Delays = @(0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5, 4.0, 4.5, 5.0, 5.5, 6.0, 6.5),
    [string]$Csv = "build\b4\resets.csv",
    [int]$SettleSeconds = 14
)

# "Continue" : avec "Stop", PowerShell 5.1 s'arrêterait sur le moindre message de l'outil ST sur stderr
$ErrorActionPreference = "Continue"
$env:Path = "C:\ST\STM32CubeCLT_1.22.0\STM32CubeProgrammer\bin;" + $env:Path

function Invoke-StmCli { STM32_Programmer_CLI @args 2>&1 }

function Read-Words([string]$addr, [int]$bytes) {
    $out = Invoke-StmCli -c port=SWD mode=HOTPLUG -r32 $addr $bytes
    $words = @()
    foreach ($l in ($out | Select-String '^0x[0-9A-F]{8} :')) {
        $words += ($l.Line -split ':')[1].Trim() -split '\s+' | ForEach-Object { [Convert]::ToUInt32($_, 16) }
    }
    return $words
}

function Prepare-State {
    $log = Invoke-StmCli -c port=SWD mode=UR -e all
    if (-not ($log -match 'Mass erase successfully')) { throw "effacement échoué" }
    foreach ($file in @(
        @('build\mcuboot\mcuboot_bl.bin', '0x08000000'),
        @('build\apps\app_a_mcuboot_signed.bin', '0x08020000'),
        @('build\apps\app_b_mcuboot_secondary_test.hex'))) {
        $log = Invoke-StmCli -c port=SWD -d @file -v
        if (-not ($log -match 'Download verified successfully')) { throw "programmation échouée : $file" }
    }
}

# Quelle application tourne ? (bit 5 = rouge/App A, bit 3 = verte/App B ; 0 = allumée)
function Observe-Leds([double]$seconds = 2.6) {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $values = @()
    while ($sw.Elapsed.TotalSeconds -lt $seconds) {
        $w = Read-Words 0x58022814 4
        if ($w.Count -gt 0) { $values += $w[0] -band 0x28 }
    }
    $distinct = $values | Sort-Object -Unique
    if ($values.Count -eq 0) { return "illisible" }
    if ($distinct.Count -eq 1) {
        switch ($distinct[0]) { 0x28 { return "eteintes" } 0x00 { return "2 fixes (erreur)" } default { return ("fixe 0x{0:X2}" -f $distinct[0]) } }
    }
    $redMoves   = ($values | ForEach-Object { $_ -band 0x20 } | Sort-Object -Unique).Count -gt 1
    $greenMoves = ($values | ForEach-Object { $_ -band 0x08 } | Sort-Object -Unique).Count -gt 1
    if ($redMoves -and $greenMoves) { return "2 clignotent (aucune image)" }
    if ($redMoves) { return "App A (rouge)" }
    if ($greenMoves) { return "App B (verte)" }
    return "indetermine"
}

New-Item -ItemType Directory -Force (Split-Path $Csv) | Out-Null
"delai_s;interruption_ms;application;version_primaire;version_secondaire;duree_reprise_ms;erreurs_ecc;resultat_bl" | Set-Content $Csv -Encoding utf8

foreach ($d in $Delays) {
    Prepare-State

    # Début de l'échange, puis interruption après $d secondes
    Invoke-StmCli -c port=SWD mode=HOTPLUG -hardRst | Out-Null
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ($sw.Elapsed.TotalSeconds -lt $d) { Start-Sleep -Milliseconds 20 }
    Invoke-StmCli -c port=SWD mode=HOTPLUG -hardRst | Out-Null
    $cutMs = [int]$sw.Elapsed.TotalMilliseconds

    Start-Sleep -Seconds $SettleSeconds

    $app = Observe-Leds
    $vp = (Read-Words 0x08020014 4)[0]
    $vs = (Read-Words 0x08100014 4)[0]
    $rep = Read-Words 0x20010000 16
    if ($rep.Count -eq 4 -and $rep[0] -eq 0x4D435254) {
        $dur = $rep[1]; $ecc = $rep[2]; $res = $rep[3]
    } else {
        $dur = "?"; $ecc = "?"; $res = "?"
    }

    $line = "{0};{1};{2};{3};{4};{5};{6};{7}" -f $d, $cutMs, $app, ("0x{0:X8}" -f $vp), ("0x{0:X8}" -f $vs), $dur, $ecc, $res
    $line | Add-Content $Csv -Encoding utf8
    Write-Output $line
}
