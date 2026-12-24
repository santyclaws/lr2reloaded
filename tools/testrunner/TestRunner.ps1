# LR2 test runner - launches and closes the game on command, for scripted tests. DEVELOPERS ONLY, see README.md.
# Runs as administrator and replaces the game's inbound firewall rules with "this PC only": start the launcher once
# afterwards to play online again. Copy this file and StartTestRunner.bat into the game folder.
# Only understands these commands (one per line in _work\runner\cmd.txt):
#   LAUNCH <profile>   start the game using <game folder>\test-<profile>.ini   (profile: letters/digits only)
#   KILL               close all running copies of the game
#   STATUS             write running game processes to the log
# Close this window to stop it.
$ErrorActionPreference = 'Continue'
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path          # ...\LEGO Racers 2
$Game = Join-Path $Root 'LEGO Racers 2.exe'
$Dir  = Join-Path (Split-Path -Parent $Root) '_work\runner'
New-Item -ItemType Directory -Force -Path $Dir | Out-Null
$Cmd  = Join-Path $Dir 'cmd.txt'
$Log  = Join-Path $Dir 'runner.log'
function Log($m) { $line = "[{0}] {1}" -f (Get-Date -Format 'HH:mm:ss'), $m; Add-Content -Path $Log -Value $line; Write-Host $line }
$Host.UI.RawUI.WindowTitle = 'LR2 test runner (close to stop)'

Log "runner started (admin: $(([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)))"

# One-time setup
$dp = Get-WindowsOptionalFeature -Online -FeatureName DirectPlay -ErrorAction SilentlyContinue
if ($dp -and $dp.State -ne 'Enabled') {
    Log 'enabling Windows feature DirectPlay...'
    Enable-WindowsOptionalFeature -Online -FeatureName DirectPlay -All -NoRestart | Out-Null
}
Log ("DirectPlay: " + (Get-WindowsOptionalFeature -Online -FeatureName DirectPlay).State)
Get-NetFirewallApplicationFilter -Program $Game -ErrorAction SilentlyContinue | Get-NetFirewallRule -ErrorAction SilentlyContinue |
    Where-Object { $_.Direction -eq 'Inbound' } | Remove-NetFirewallRule -ErrorAction SilentlyContinue
New-NetFirewallRule -DisplayName 'LEGO Racers 2 (local test only)' -Direction Inbound -Action Allow -Program $Game -RemoteAddress 127.0.0.1 -Profile Any | Out-Null
Log 'firewall: game allowed from 127.0.0.1 only'

$disc = $null
foreach ($d in [IO.DriveInfo]::GetDrives()) { if ($d.DriveType -eq 'CDRom' -and $d.IsReady -and (Test-Path (Join-Path $d.RootDirectory 'language\export.Swe'))) { $disc = $d.Name } }
if (-not $disc) { try { Mount-DiskImage -ImagePath (Join-Path $Root 'Disc\Lego_Racers_2.iso') | Out-Null; Log 'disc mounted' } catch { Log "mount failed: $_" } }

while ($true) {
    if (Test-Path $Cmd) {
        $lines = Get-Content $Cmd; Remove-Item $Cmd -Force
        foreach ($l in $lines) {
            $l = $l.Trim()
            if ($l -match '^LAUNCH ([A-Za-z0-9]+)$') {
                $ini = Join-Path $Root ("test-" + $Matches[1] + ".ini")
                if (Test-Path $ini) {
                    $psi = New-Object Diagnostics.ProcessStartInfo $Game
                    $psi.WorkingDirectory = $Root; $psi.UseShellExecute = $false
                    $psi.EnvironmentVariables['LR2ONLINE_INI'] = $ini
                    $p = [Diagnostics.Process]::Start($psi)
                    Log "launched profile $($Matches[1]) pid $($p.Id)"
                } else { Log "no such profile: $ini" }
            } elseif ($l -eq 'KILL') {
                Get-Process -Name 'LEGO Racers 2' -ErrorAction SilentlyContinue | Stop-Process -Force
                Log 'killed all game processes'
            } elseif ($l -eq 'STATUS') {
                $ps = Get-Process -Name 'LEGO Racers 2' -ErrorAction SilentlyContinue
                Log ("running: " + (($ps | ForEach-Object { $_.Id }) -join ', '))
            } elseif ($l) { Log "ignored unknown command: $l" }
        }
    }
    Start-Sleep -Milliseconds 500
}
