# Test d'endurance MCUboot : N mises à jour à la suite, en alternant App A et App B.
# Les deux images sont signées avec la MÊME version (4.0.0) : l'anti-retour accepte une
# version égale, il refuserait une alternance v1 / v2.
#
# Pour chaque cycle :
#   1. programme l'image suivante dans le slot secondaire (ST-LINK), marquée « à tester »
#   2. reset matériel, attend le message « lancement de l'image » sur COM3
#   3. relève : image dans chaque slot (taille du code), compte rendu MCUboot (durée,
#      erreurs ECC, résultat, cause du reset), application vivante (compteur de temps)
#   4. une ligne dans build\endurance\endurance.csv
#
# Préparation des images (une fois) : build\endurance\app_{a,b}_mcuboot_v4_secondary.hex
# Usage (racine du dépôt, COM3 libre) :
#   powershell -ExecutionPolicy Bypass -File scripts\endurance_mcuboot.ps1 -Cycles 100

param(
    [int]$Cycles = 100,
    [int]$TimeoutSeconds = 40,
    [string]$Port = "COM3"
)

$ErrorActionPreference = "Continue"
$env:Path = "C:\ST\STM32CubeCLT_1.22.0\STM32CubeProgrammer\bin;" + $env:Path
$dir = "build\endurance"
$csv = "$dir\endurance.csv"

$images = @(
    @{ Name = "A"; Hex = "$dir\app_a_mcuboot_v4_secondary.hex"; Code = (Get-Item build\apps\app_a_mcuboot.bin).Length },
    @{ Name = "B"; Hex = "$dir\app_b_mcuboot_v4_secondary.hex"; Code = (Get-Item build\apps\app_b_mcuboot.bin).Length }
)

function Invoke-StmCli { STM32_Programmer_CLI @args 2>&1 }

function Read-Words([string]$addr, [int]$bytes) {
    $out = Invoke-StmCli -c port=SWD mode=HOTPLUG -r32 $addr $bytes
    $words = @()
    foreach ($l in ($out | Select-String '^0x[0-9A-F]{8} :')) {
        $words += ($l.Line -split ':')[1].Trim() -split '\s+' | ForEach-Object { [Convert]::ToUInt32($_, 16) }
    }
    return $words
}

# Nom de l'image d'un slot d'après la taille du code dans l'en-tête MCUboot
function Slot-Name([string]$addr) {
    $w = Read-Words $addr 0x10
    if ($w.Count -lt 4) { return "illisible" }
    if ($w[0] -ne [uint32]2532554813) { return "vide" }   # 0x96F3B83D
    foreach ($img in $images) { if ($w[3] -eq $img.Code) { return $img.Name } }
    return ("? ({0} o)" -f $w[3])
}

"cycle,attendu,programmation,temps_lancement_ms,primaire,secondaire,duree_mcuboot_ms,erreurs_ecc,resultat,cause_reset,appli_vivante,verdict" |
    Set-Content -Encoding utf8 $csv

$sp = New-Object System.IO.Ports.SerialPort $Port, 115200, ([System.IO.Ports.Parity]::None), 8, ([System.IO.Ports.StopBits]::One)
$sp.Open()
$ok = 0
$start = Get-Date

for ($i = 1; $i -le $Cycles; $i++) {
    $img  = $images[($i - 1) % 2]
    $prev = $images[$i % 2]

    $prog = Invoke-StmCli -c port=SWD -d $img.Hex -v
    $progOk = [bool]($prog | Select-String "Download verified successfully")

    [void]$sp.ReadExisting()
    $sw = [Diagnostics.Stopwatch]::StartNew()
    Invoke-StmCli -c port=SWD mode=HOTPLUG -hardRst | Out-Null
    $log = ""; $launchMs = -1
    while ($sw.Elapsed.TotalSeconds -lt $TimeoutSeconds) {
        $log += $sp.ReadExisting()
        if ($log -match "lancement de l'image \((\d+) ms\)") { $launchMs = [int]$sw.Elapsed.TotalMilliseconds; break }
        Start-Sleep -Milliseconds 100
    }
    Start-Sleep -Milliseconds 1500

    $primary   = Slot-Name 0x08020000
    $secondary = Slot-Name 0x08100000
    $rep = Read-Words 0x20010000 0x14
    $t1 = (Read-Words 0x20000034 4)[0]; Start-Sleep -Milliseconds 1000; $t2 = (Read-Words 0x20000034 4)[0]
    $alive = ($t2 -gt $t1)

    $expectedSecondary = if ($i -eq 1) { $secondary } else { $prev.Name }
    $good = $progOk -and ($launchMs -ge 0) -and ($primary -eq $img.Name) -and ($secondary -eq $expectedSecondary) `
            -and ($rep.Count -ge 5) -and ($rep[0] -eq 0x4D435254) -and ($rep[2] -eq 0) -and ($rep[3] -eq 0) -and $alive
    if ($good) { $ok++ }

    $line = "{0},{1},{2},{3},{4},{5},{6},{7},{8},0x{9:X8},{10},{11}" -f $i, $img.Name, $progOk, $launchMs, $primary, $secondary,
            $rep[1], $rep[2], $rep[3], $rep[4], $alive, $(if ($good) { "OK" } else { "ECHEC" })
    Add-Content -Encoding utf8 $csv $line
    Write-Host ("[{0:hh\:mm\:ss}] {1}" -f ((Get-Date) - $start), $line)
}

$sp.Close()
Write-Host ("Termine : {0}/{1} OK en {2:hh\:mm\:ss}" -f $ok, $Cycles, ((Get-Date) - $start))
