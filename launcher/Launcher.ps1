# LR2 Reloaded - launcher window (started by Play.bat). Play-Console.bat runs the text version, Play.ps1.
# Unofficial fan project, not affiliated with the LEGO Group. MIT licence.
$ErrorActionPreference = 'Continue'
. (Join-Path $PSScriptRoot 'LR2Common.ps1')
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()
trap {
    try { Add-Content -Path (Join-Path $Here 'launcher.log') -Value ("[{0}] {1}`r`n{2}" -f (Get-Date -Format 'HH:mm:ss'), $_, $_.ScriptStackTrace) } catch {}
    [void][System.Windows.Forms.MessageBox]::Show("The launcher hit a problem:`n`n$_`n`n(details in launcher.log; Play-Console.bat still works)", 'LR2 Reloaded', 'OK', 'Error')
    continue
}

# status line (the core functions below report through Say)
$script:StatusLabel = $null
function Say($text, $color = 'White') {
    if ($script:StatusLabel) {
        $map = @{ White = 'Gainsboro'; Gray = 'Gray'; Green = 'LimeGreen'; Yellow = 'Gold'; Red = 'Tomato'; Cyan = 'Cyan' }
        $c = $map[[string]$color]; if (-not $c) { $c = 'Gainsboro' }
        $script:StatusLabel.ForeColor = [System.Drawing.Color]::FromName($c)
        $script:StatusLabel.Text = $text
        [System.Windows.Forms.Application]::DoEvents()
    }
}

$script:OnWait = { [System.Windows.Forms.Application]::DoEvents() }

# ================================================================ window
$C_Bg     = [System.Drawing.Color]::FromArgb(14, 14, 18)
$C_Panel  = [System.Drawing.Color]::FromArgb(30, 30, 38)
$C_Field  = [System.Drawing.Color]::FromArgb(8, 8, 10)
$C_Red    = [System.Drawing.Color]::FromArgb(206, 22, 22)
$C_Yellow = [System.Drawing.Color]::FromArgb(255, 205, 0)
$C_Cyan   = [System.Drawing.Color]::FromArgb(0, 210, 230)
$C_Text   = [System.Drawing.Color]::FromArgb(230, 230, 230)
$C_Dim    = [System.Drawing.Color]::FromArgb(140, 140, 150)
$F_Main   = New-Object System.Drawing.Font('Consolas', 10, [System.Drawing.FontStyle]::Bold)
$F_Small  = New-Object System.Drawing.Font('Consolas', 9)
$F_Head   = New-Object System.Drawing.Font('Consolas', 11, [System.Drawing.FontStyle]::Bold)
$F_Big    = New-Object System.Drawing.Font('Consolas', 20, [System.Drawing.FontStyle]::Bold)

$form = New-Object System.Windows.Forms.Form
$form.Text = 'LR2 Reloaded'
$form.ClientSize = New-Object System.Drawing.Size(580, 760)
$form.StartPosition = 'CenterScreen'
$form.FormBorderStyle = 'FixedSingle'
$form.MaximizeBox = $false
$form.BackColor = $C_Bg
$form.ForeColor = $C_Text
$form.Font = $F_Main
try { $form.Icon = [System.Drawing.Icon]::ExtractAssociatedIcon($Exe) } catch {}

# ---- pixel logo (same blocks as the console version)
$cw = 6; $ch = 7
$wmax = ($LogoRows | ForEach-Object { $_.Length } | Measure-Object -Maximum).Maximum
$bmp = New-Object System.Drawing.Bitmap ([int]($wmax * $cw)), ([int]($LogoRows.Count * $ch))
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.Clear($C_Bg)
$pal = @{ r = $C_Red; w = [System.Drawing.Color]::White; y = $C_Yellow; d = [System.Drawing.Color]::FromArgb(150, 100, 0); c = $C_Cyan }
for ($y = 0; $y -lt $LogoRows.Count; $y++) {
    $row = $LogoRows[$y]
    for ($x = 0; $x -lt $row.Length; $x++) {
        $k = [string]$row[$x]
        if ($k -ne ' ') { $b = New-Object System.Drawing.SolidBrush $pal[$k]; $g.FillRectangle($b, $x * $cw, $y * $ch, $cw - 1, $ch - 1); $b.Dispose() }
    }
}
$g.Dispose()
$logo = New-Object System.Windows.Forms.PictureBox
$logo.Image = $bmp; $logo.SizeMode = 'Zoom'
$logo.SetBounds(10, 10, 560, 190)
$form.Controls.Add($logo)

function New-Label($text, $x, $y, $w, $h, $font, $color) {
    $l = New-Object System.Windows.Forms.Label
    $l.Text = $text; $l.SetBounds($x, $y, $w, $h); $l.Font = $font; $l.ForeColor = $color; $l.BackColor = [System.Drawing.Color]::Transparent
    return $l
}
function New-Box($x, $y, $w, $text) {
    $t = New-Object System.Windows.Forms.TextBox
    $t.SetBounds($x, $y, $w, 24); $t.Text = $text; $t.BackColor = $C_Field; $t.ForeColor = $C_Yellow; $t.BorderStyle = 'FixedSingle'; $t.Font = $F_Main
    return $t
}
function New-Choice($items, $sel, $x, $y, $w) {
    $c = New-Object System.Windows.Forms.ComboBox
    $c.DropDownStyle = 'DropDownList'; $c.FlatStyle = 'Flat'; $c.BackColor = $C_Field; $c.ForeColor = $C_Yellow; $c.Font = $F_Main
    $c.SetBounds($x, $y, $w, 24); [void]$c.Items.AddRange([object[]]$items); $c.SelectedIndex = $sel
    return $c
}
function New-Panel($y, $h, $title) {
    $p = New-Object System.Windows.Forms.Panel
    $p.SetBounds(14, $y, 552, $h); $p.BackColor = $C_Panel
    $bar = New-Object System.Windows.Forms.Panel; $bar.SetBounds(0, 0, 6, $h); $bar.BackColor = $C_Red; $p.Controls.Add($bar)
    $p.Controls.Add((New-Label $title 16 8 520 20 $F_Head $C_Cyan))
    $form.Controls.Add($p)
    return $p
}

# ---- racer + mode
$pMode = New-Panel 208 200 'RACE'
$pMode.Controls.Add((New-Label 'Racer name' 16 38 120 20 $F_Main $C_Text))
$tName = New-Box 150 35 180 (Get-RacerName); $tName.MaxLength = 11; $pMode.Controls.Add($tName)

$modes = @('Host an online game', 'Join an online game', 'Play offline (1 player / split screen)')
$rb = @()
for ($i = 0; $i -lt 3; $i++) {
    $r = New-Object System.Windows.Forms.RadioButton
    $r.Text = $modes[$i]; $r.SetBounds(16, 68 + $i * 26, 400, 24); $r.ForeColor = $C_Yellow; $r.Font = $F_Main; $r.FlatStyle = 'Flat'
    $pMode.Controls.Add($r); $rb += $r
}
$lIp = New-Label '' 16 150 130 20 $F_Main $C_Text
$tIp = New-Box 150 147 380 ''
$lIpHint = New-Label '' 16 176 520 20 $F_Small $C_Dim
$pMode.Controls.Add($lIp); $pMode.Controls.Add($tIp); $pMode.Controls.Add($lIpHint)

# ---- graphics + camera
$pGfx = New-Panel 416 150 'GRAPHICS & CAMERA'
$hasDxvk = Test-Dxvk     # the looks need it
$pGfx.Controls.Add((New-Label 'Look' 16 38 130 20 $F_Main $C_Text))
$saved = (Get-Ini 'Display' 'ReShade' 'atmosphere').ToLower(); if ($saved -eq '1') { $saved = 'atmosphere' } elseif ($saved -eq '0') { $saved = 'off' }
$lookIdx = @{ atmosphere = 0; clean = 1; off = 2 }[$saved]; if ($lookIdx -eq $null) { $lookIdx = 0 }
$cLook = New-Choice @('Atmosphere - shadows, haze, bloom, colour', 'Clean - smooth edges + sharpening', 'Original - no effects') $lookIdx 150 35 380
if (-not $hasDxvk) { $cLook.SelectedIndex = 2; $cLook.Enabled = $false }
$pGfx.Controls.Add($cLook)
$pGfx.Controls.Add((New-Label 'View width' 16 72 130 20 $F_Main $C_Text))
$wIdx = @{ '0' = 0; '10' = 1; '20' = 2 }[(Get-Ini 'Display' 'FOVExtra' '0')]; if ($wIdx -eq $null) { $wIdx = 0 }
$cWidth = New-Choice @('Normal', 'Wide (+10 degrees)', 'Extra wide (+20 degrees)') $wIdx 150 69 380
$pGfx.Controls.Add($cWidth)
$pGfx.Controls.Add((New-Label 'Speed effect' 16 106 130 20 $F_Main $C_Text))
$sIdx = @{ '0' = 0; '25' = 1; '40' = 2 }[(Get-Ini 'Display' 'SpeedFOV' '25')]; if ($sIdx -eq $null) { $sIdx = 1 }
$cSpeed = New-Choice @('Off', 'Normal - view widens up to +25 at speed', 'Strong - view widens up to +40 at speed') $sIdx 150 103 380
$pGfx.Controls.Add($cSpeed)

# ---- play + status
$bPlay = New-Object System.Windows.Forms.Button
$bPlay.Text = 'PLAY'; $bPlay.Font = $F_Big; $bPlay.SetBounds(14, 580, 552, 64)
$bPlay.FlatStyle = 'Flat'; $bPlay.BackColor = $C_Red; $bPlay.ForeColor = $C_Yellow
$bPlay.FlatAppearance.BorderColor = $C_Yellow; $bPlay.FlatAppearance.BorderSize = 3
$bPlay.FlatAppearance.MouseOverBackColor = [System.Drawing.Color]::FromArgb(235, 40, 40)
$form.Controls.Add($bPlay)
$form.AcceptButton = $bPlay
$status = New-Label 'Ready.' 14 656 552 60 $F_Main $C_Text
$form.Controls.Add($status)
$script:StatusLabel = $status
$form.Controls.Add((New-Label 'Shift+F2 in game = ReShade menu   |   Home = reset to checkpoint   |   Esc = pause' 14 728 552 20 $F_Small $C_Dim))

# ---- public IP lookup in the background (host)
$script:PubIp = $null; $script:PubPs = $null; $script:PubAr = $null; $script:HostHint = $null
function Start-PubIpLookup {
    if ($script:PubPs) { return }
    $script:PubPs = [powershell]::Create()
    [void]$script:PubPs.AddScript({ try { (New-Object System.Net.WebClient).DownloadString('https://api.ipify.org') } catch { '' } })
    $script:PubAr = $script:PubPs.BeginInvoke()
}

function Update-Mode {
    if ($rb[0].Checked) {
        $lIp.Text = 'Who may join'; $tIp.Text = (Get-Ini 'Network' 'AllowIPs' ''); $tIp.Visible = $true
        $lIpHint.Text = 'Friends'' IPs, comma separated (* = anyone). Looking up your IP...'
        Start-PubIpLookup
    } elseif ($rb[1].Checked) {
        $lIp.Text = 'Host''s IP'; $tIp.Text = ((@((Get-Ini 'Network' 'JoinIP' ''), (Get-Ini 'Network' 'OtherIPs' '')) | Where-Object { $_ }) -join ','); $tIp.Visible = $true
        $lIpHint.Text = 'The host''s IP address. 3 or more players: add the others'' after it, comma separated.'
    } else {
        $lIp.Text = ''; $tIp.Visible = $false; $lIpHint.Text = ''
    }
}
$timer = New-Object System.Windows.Forms.Timer
$timer.Interval = 300
$timer.Add_Tick({
    if ($script:PubAr -and $script:PubAr.IsCompleted -and -not $script:PubIp) {
        try { $script:PubIp = ([string]($script:PubPs.EndInvoke($script:PubAr) | Select-Object -First 1)).Trim() } catch { $script:PubIp = '' }
        if (-not $script:PubIp) { $script:PubIp = '?' }
    }
    if ($script:PubIp -and -not $script:HostHint) {   # once: looking up the network cards is slow
        $lan = Get-LanList
        $script:HostHint = 'Friends'' IPs, comma separated (* = anyone).  You: ' + $(if ($script:PubIp -ne '?') { $script:PubIp } else { 'see "what is my ip"' }) + $(if ($lan) { "  (home network: $lan)" } else { '' })
    }
    if ($rb[0].Checked -and $script:HostHint -and $lIpHint.Text -ne $script:HostHint) { $lIpHint.Text = $script:HostHint }
})
$timer.Start()
foreach ($r in $rb) { $r.Add_CheckedChanged({ Update-Mode }) }
$netOn = (Get-Ini 'Network' 'Enabled' '0') -eq '1'
$lastMode = Get-Ini 'Network' 'LastMode' ''
if (-not $netOn) { $rb[2].Checked = $true } elseif ($lastMode -eq 'join') { $rb[1].Checked = $true } elseif ($lastMode -eq 'offline') { $rb[2].Checked = $true } else { $rb[0].Checked = $true }
Update-Mode
Clear-StaleRouterPort

# ================================================================ PLAY
$script:Proc = $null
$bPlay.Add_Click({
    $bPlay.Enabled = $false
    try {
        $n = $tName.Text.Trim(); if (-not $n) { $n = 'RACER' }; if ($n.Length -gt 11) { $n = $n.Substring(0, 11) }
        Set-Ini 'Network' 'PlayerName' $n
        $port = Get-GamePort
        $mode = if ($rb[0].Checked) { 'host' } elseif ($rb[1].Checked) { 'join' } else { 'offline' }
        Set-Ini 'Network' 'LastMode' $mode

        # the disc first: nothing below may stay open or changed if the game cannot start
        if (-not (Mount-GameDisc)) { Say 'Could not find the game disc - insert it (or mount your disc image), then press PLAY again.' Red; return }

        if ($mode -ne 'offline') {
            Set-Ini 'Network' 'Enabled' '1'
            if (-not (Test-DirectPlay)) {
                $a = [System.Windows.Forms.MessageBox]::Show("Online play needs the Windows 'DirectPlay' component (built into Windows, just switched off by default).`n`nTurn it on now? Windows will ask for admin permission.", 'DirectPlay', 'YesNo', 'Question')
                if ($a -eq 'Yes') { Say 'Turning on DirectPlay...'; Enable-DirectPlay }
            }
        }
        # sets the firewall rule; when that fails the player decides (a PC without admin rights, or another firewall, can still play)
        $setFw = {
            param($who)
            $script:FwOk = Set-ScopedFirewall $who
            if ($script:FwOk) { return $true }
            $a = [System.Windows.Forms.MessageBox]::Show("The Windows Firewall rule could not be set (admin prompt declined?).`n`nFriends may not be able to connect, and an older rule may let in other people. Start the game anyway?", 'Firewall', 'YesNo', 'Warning')
            if ($a -eq 'Yes') { return $true }
            Say 'Not started. Press PLAY to try again.' Red
            return $false
        }
        if ($mode -eq 'host') {
            Set-Ini 'Network' 'JoinIP' ''
            $friends = $tIp.Text.Trim()
            if ($friends -eq '*') {
                Set-Ini 'Network' 'AllowIPs' '*'; Say 'Letting anyone in (admin prompt)...' Yellow
                if (-not (& $setFw 'Any')) { return }
            } else {
                $ips = @(Split-IPList $friends)
                if ($ips.Count -eq 0) { Say 'Type your friends'' IP addresses (or * for anyone) in "Who may join".' Red; return }
                Set-Ini 'Network' 'AllowIPs' ($ips -join ',')
                Say ('Only letting in ' + ($ips -join ', ') + ' (admin prompt)...')
                if (-not (& $setFw $ips)) { return }
            }
            if ($script:FwOk -and (Get-Ini 'Network' 'UPnP' '0') -eq '1') {
                Say 'Asking your router to open the port (UPnP)...'
                if (Open-RouterPort $port) { Say "Router port $port opened - it closes when the game exits." Green } else { Say "Router did not answer - forward UDP $port by hand." Yellow }
            }
        } elseif ($mode -eq 'join') {
            $ips = @(Split-IPList $tIp.Text)     # the host first, then any other players: with 3 or more, every PC talks to every other
            if ($ips.Count -eq 0) { Say 'Type the host''s IP address first.' Red; return }
            Set-Ini 'Network' 'JoinIP' $ips[0]
            Set-Ini 'Network' 'OtherIPs' (($ips | Select-Object -Skip 1) -join ',')
            Say ('Only letting in ' + ($ips -join ', ') + ' (admin prompt)...')
            if (-not (& $setFw $ips)) { return }
        } else { Set-Ini 'Network' 'JoinIP' '' }

        Set-Ini 'Display' 'FOVExtra' @('0', '10', '20')[$cWidth.SelectedIndex]
        Set-Ini 'Display' 'SpeedFOV' @('0', '25', '40')[$cSpeed.SelectedIndex]
        $look = @('atmosphere', 'clean', 'off')[$cLook.SelectedIndex]
        if ($hasDxvk) { Set-Ini 'Display' 'ReShade' $look }
        [void](Enable-Look $(if ($hasDxvk) { $look } else { 'off' }))

        Say 'Starting LEGO Racers 2...' Yellow
        $script:Proc = Start-Game
        if ($script:Upnp) {
            Say 'Game running. Keep this window open - it closes the router port when the game exits.' Gray
            $form.WindowState = 'Minimized'
            $script:LastRenew = Get-Date
            $watch = New-Object System.Windows.Forms.Timer; $watch.Interval = 2000
            $watch.Add_Tick({
                if ($script:Proc.HasExited) { $this.Stop(); Close-RouterPort; $form.Close() }
                elseif (((Get-Date) - $script:LastRenew).TotalMinutes -ge 10) { Renew-RouterPort; $script:LastRenew = Get-Date }
            })
            $watch.Start()
        } else { $form.Close() }
    } catch { Say "Something went wrong: $_" Red }
    finally { if ($form.Visible -and -not $script:Proc) { $bPlay.Enabled = $true } }
})
$form.Add_FormClosing({ if ($script:Upnp) { Close-RouterPort } })   # whatever happened, never leave the router port open
[void]$form.ShowDialog()
