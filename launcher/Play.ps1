# LR2 Reloaded - launcher, text version (started by Play-Console.bat). Play.bat opens the window version, Launcher.ps1.
# Unofficial fan project, not affiliated with the LEGO Group. MIT licence.
$ErrorActionPreference = 'Continue'
. (Join-Path $PSScriptRoot 'LR2Common.ps1')
$Host.UI.RawUI.WindowTitle = 'LR2 Reloaded'
try { $Host.UI.RawUI.BackgroundColor = 'Black'; $Host.UI.RawUI.ForegroundColor = 'White'; Clear-Host } catch {}

# ---------------------------------------------------------------- look
$LogoColor = @{ r = 'Red'; w = 'White'; y = 'Yellow'; d = 'DarkYellow'; c = 'Cyan' }
function Write-Logo {
    foreach ($row in $LogoRows) {
        $i = 0
        while ($i -lt $row.Length) {
            $ch = $row[$i]; $j = $i
            while ($j -lt $row.Length -and $row[$j] -eq $ch) { $j++ }
            $seg = ' ' * ($j - $i)
            if ($ch -eq ' ') { Write-Host $seg -NoNewline } else { Write-Host $seg -BackgroundColor $LogoColor[[string]$ch] -NoNewline }
            $i = $j
        }
        Write-Host ''
    }
}
function Say($text, $color = 'White') { Write-Host "  $text" -ForegroundColor $color }
function Ask($text) { return (Read-Host "  $text") }

# ---------------------------------------------------------------- title
Write-Host ''
Write-Logo
Write-Host ''
Write-Host ('  ' + ('-' * 94)) -ForegroundColor DarkGray
Write-Host ''

# ---------------------------------------------------------------- DirectPlay
if (-not (Test-DirectPlay)) {
    Say 'Online play needs the Windows "DirectPlay" component (built into Windows,' Cyan
    Say 'just switched off by default). Windows will ask for admin permission.' Cyan
    $a = Ask 'Turn on DirectPlay now? [Y/n]'
    if ($a -notmatch '^[nN]') {
        Enable-DirectPlay
        if (Test-DirectPlay) { Say 'Done.' Green } else { Say 'DirectPlay is still off - online play will not work.' Yellow }
    }
}

# ---------------------------------------------------------------- disc
$disc = Mount-GameDisc
if ($disc) { Say "Disc found at $disc" Green }
else { Say 'Could not find the game disc - insert it (or mount your disc image), then continue.' Red }


Clear-StaleRouterPort

# ---------------------------------------------------------------- menu
$port = Get-GamePort
$netOn = (Get-Ini 'Network' 'Enabled' '0') -eq '1'
if (-not $netOn) { $choice = '3' } else {
$name = Get-RacerName
Write-Host ''
$n = Ask "Racer name [$name]"
if ($n) { $name = $n }
if ($name.Length -gt 11) { $name = $name.Substring(0, 11) }
Set-Ini 'Network' 'PlayerName' $name

Write-Host ''
Write-Host '  1) ' -ForegroundColor Yellow -NoNewline; Write-Host 'Host an online game   (your friend joins you)'
Write-Host '  2) ' -ForegroundColor Yellow -NoNewline; Write-Host 'Join an online game   (type your friend''s IP address)'
Write-Host '  3) ' -ForegroundColor Yellow -NoNewline; Write-Host 'Play offline          (single player / 2-player split screen)'
Write-Host ''
$choice = Ask 'Choose 1, 2 or 3'
}

$openPort = $false     # host with UPnP=1: open the router port just before the game starts
$fwNo = 'The Windows Firewall rule was not set (admin prompt declined?) - online play may not work.'
switch ($choice) {
    '1' {
        Set-Ini 'Network' 'JoinIP' ''
        Write-Host ''
        Say "Hosting on UDP port $port." Cyan
        try {
            $pub = (Invoke-RestMethod -Uri 'https://api.ipify.org' -TimeoutSec 4)
            Write-Host '  Tell your friend to join:  ' -NoNewline; Write-Host $pub -ForegroundColor Green
        } catch { Say '(Could not look up your public IP - search "what is my ip" in a browser.)' Gray }
        $lan = Get-LanList
        if ($lan) { Say "(On the same home network, use: $lan)" Gray }
        $last = Get-Ini 'Network' 'AllowIPs' ''
        Say 'Who may join? Type their IP addresses separated by commas, or * to let anyone in.' White
        $friends = Ask "IP addresses [$last]"
        if (-not $friends) { $friends = $last }
        $friends = $friends.Trim()
        if ($friends -eq '*') {
            Set-Ini 'Network' 'AllowIPs' '*'
            Say 'Letting ANYONE who knows your IP join (admin prompt)...' Yellow
            $openPort = Set-ScopedFirewall 'Any'; if (-not $openPort) { Say $fwNo Red }
        } elseif ($friends) {
            $ips = @(Split-IPList $friends)
            if ($ips.Count -gt 0) {
                Set-Ini 'Network' 'AllowIPs' ($ips -join ',')
                Say ('Only letting in: ' + ($ips -join ', ') + ' (admin prompt)...') White
                $openPort = Set-ScopedFirewall $ips; if (-not $openPort) { Say $fwNo Red }
            } else { Say 'No valid IP addresses typed - firewall left as it was.' Red }
        }
        if ((Get-Ini 'Network' 'UPnP' '0') -ne '1') { $openPort = $false; Say "Your router must forward UDP port $port to this PC (see HOW TO PLAY ONLINE.txt)." Yellow }
        Write-Host ''
        Say 'In the game: 2 Player > Network > Host, pick the race, then wait in the lobby.' Cyan
    }
    '2' {
        $last = (@((Get-Ini 'Network' 'JoinIP' ''), (Get-Ini 'Network' 'OtherIPs' '')) | Where-Object { $_ }) -join ','
        Say '(3 or more players: type the other players'' addresses after the host''s, separated by commas.)' Gray
        do {
            $ip = Ask "Host's IP address [$last]"
            if (-not $ip) { $ip = $last }
            $ips = @(Split-IPList $ip)
            if ($ips.Count -eq 0) { Say 'That is not an IP address (it looks like 203.0.113.7).' Red }
        } until ($ips.Count -gt 0)
        Set-Ini 'Network' 'JoinIP' $ips[0]
        Set-Ini 'Network' 'OtherIPs' (($ips | Select-Object -Skip 1) -join ',')
        Say ('Only letting in: ' + ($ips -join ', ') + ' (admin prompt)...') White
        if (-not (Set-ScopedFirewall $ips)) { Say $fwNo Red }
        Write-Host ''
        Say 'In the game: 2 Player > Network > Join. Your friend''s game appears in the list.' Cyan
    }
    default { Set-Ini 'Network' 'JoinIP' '' }
}

# ---------------------------------------------------------------- graphics (ReShade)
$look = 'off'
if (Test-Dxvk) {
    $saved = (Get-Ini 'Display' 'ReShade' 'atmosphere').ToLower()
    if ($saved -eq '1') { $saved = 'atmosphere' } elseif ($saved -eq '0') { $saved = 'off' }
    if (@('atmosphere', 'clean', 'off') -notcontains $saved) { $saved = 'atmosphere' }
    $def = @{ atmosphere = '1'; clean = '2'; off = '3' }[$saved]
    Write-Host ''
    Write-Host '  Graphics:' -ForegroundColor Cyan
    Write-Host '  1) ' -ForegroundColor Yellow -NoNewline; Write-Host 'Atmosphere  (ambient shadows, haze, bloom, richer colour, smooth edges)'
    Write-Host '  2) ' -ForegroundColor Yellow -NoNewline; Write-Host 'Clean       (smooth edges + sharper textures only)'
    Write-Host '  3) ' -ForegroundColor Yellow -NoNewline; Write-Host 'Original    (no effects)'
    $g = Ask "Choose 1, 2 or 3 [$def]"
    if (-not $g) { $g = $def }
    $look = @{ '1' = 'atmosphere'; '2' = 'clean'; '3' = 'off' }[$g.Trim()]
    if (-not $look) { $look = $saved }
    Set-Ini 'Display' 'ReShade' $look
}
if (Enable-Look $look) {
    Say 'Effects on. In game: Shift+F2 = ReShade menu, Scroll Lock = effects on/off.' Gray
}

# ---------------------------------------------------------------- camera (field of view)
$fx = Get-Ini 'Display' 'FOVExtra' '0'; $sf = Get-Ini 'Display' 'SpeedFOV' '25'
$defW = @{ '0' = '1'; '10' = '2'; '20' = '3' }[$fx]; if (-not $defW) { $defW = '1' }
$defS = @{ '0' = '1'; '25' = '2'; '40' = '3' }[$sf]; if (-not $defS) { $defS = '2' }
Write-Host ''
Write-Host '  View width:' -ForegroundColor Cyan
Write-Host '  1) ' -ForegroundColor Yellow -NoNewline; Write-Host 'Normal'
Write-Host '  2) ' -ForegroundColor Yellow -NoNewline; Write-Host 'Wide        (+10 degrees)'
Write-Host '  3) ' -ForegroundColor Yellow -NoNewline; Write-Host 'Extra wide  (+20 degrees)'
$w = Ask "Choose 1, 2 or 3 [$defW]"; if (-not $w) { $w = $defW }
$v = @{ '1' = '0'; '2' = '10'; '3' = '20' }[$w.Trim()]; if ($v) { Set-Ini 'Display' 'FOVExtra' $v }
Write-Host ''
Write-Host '  Speed effect (the view widens the faster you go):' -ForegroundColor Cyan
Write-Host '  1) ' -ForegroundColor Yellow -NoNewline; Write-Host 'Off'
Write-Host '  2) ' -ForegroundColor Yellow -NoNewline; Write-Host 'Normal      (up to +25 degrees at top speed)'
Write-Host '  3) ' -ForegroundColor Yellow -NoNewline; Write-Host 'Strong      (up to +40 degrees at top speed)'
$w = Ask "Choose 1, 2 or 3 [$defS]"; if (-not $w) { $w = $defS }
$v = @{ '1' = '0'; '2' = '25'; '3' = '40' }[$w.Trim()]; if ($v) { Set-Ini 'Display' 'SpeedFOV' $v }

# whatever happens from here on (Ctrl+C too), the router port is closed again
try {
    Write-Host ''
    if ($openPort) {
        Say 'Asking your router to open the port (UPnP)...' White
        if (Open-RouterPort $port) { Say "Router port $port opened - it closes again when you quit the game." Green }
        else { Say "Your router did not answer. Forward UDP port $port to this PC by hand (see HOW TO PLAY ONLINE.txt)." Yellow }
    }
    Say 'Starting LEGO Racers 2...' Yellow
    $proc = Start-Game
    if ($script:Upnp) {
        $script:LeaseAt = Get-Date
        Say 'Keep this window open while you play - it closes the router port when the game exits.' Gray
        while (-not $proc.WaitForExit(1000)) {
            if (((Get-Date) - $script:LeaseAt).TotalMinutes -ge 10) { Renew-RouterPort; $script:LeaseAt = Get-Date }
        }
    }
} finally { if ($script:Upnp) { Close-RouterPort; Say 'Router port closed.' Gray } }
Start-Sleep -Seconds 2
