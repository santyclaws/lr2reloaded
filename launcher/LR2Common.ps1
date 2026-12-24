# LR2 Reloaded - everything Launcher.ps1 (window) and Play.ps1 (console) share. Not run on its own.
# The script that loads this defines Say($text, $color) and may set $script:OnWait (called while waiting, to keep a window alive).
# Pure ASCII on purpose: Windows PowerShell 5 misreads non-ASCII scripts.
$Here = $PSScriptRoot
$Exe  = Join-Path $Here 'LEGO Racers 2.exe'
$Ini  = Join-Path $Here 'lr2online.ini'
$Iso  = Join-Path $Here 'Disc\Lego_Racers_2.iso'
$script:OnWait = $null
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12   # older Windows builds leave it off

# ---------------------------------------------------------------- settings
Add-Type -Namespace LR2 -Name Ini -MemberDefinition @'
[DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern bool WritePrivateProfileString(string s, string k, string v, string f);
[DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern int GetPrivateProfileString(string s, string k, string d, System.Text.StringBuilder r, int n, string f);
'@
function Get-Ini($s, $k, $d) { $b = New-Object System.Text.StringBuilder 512; [void][LR2.Ini]::GetPrivateProfileString($s, $k, $d, $b, 512, $Ini); $b.ToString() }
function Set-Ini($s, $k, $v) { [void][LR2.Ini]::WritePrivateProfileString($s, $k, "$v", $Ini) }
function Get-RacerName { $n = Get-Ini 'Network' 'PlayerName' ''; if ($n) { $n } else { 'RACER' } }   # not the Windows account name: other players see it

# ---------------------------------------------------------------- input checks
# Addresses end up in an elevated firewall command and in the ini, so only plain dotted IPv4 gets through.
function Test-IPv4($ip) {
    if ([string]$ip -notmatch '^([0-9]{1,3})\.([0-9]{1,3})\.([0-9]{1,3})\.([0-9]{1,3})\z') { return $false }
    foreach ($k in 1..4) { if ([int]$matches[$k] -gt 255) { return $false } }
    return $true
}
function Test-Port($p) { return ([string]$p -match '^[0-9]{1,5}\z' -and [int]$p -ge 1 -and [int]$p -le 65535) }
function Split-IPList($text) { return @(([string]$text) -split '[,;\s]+' | Where-Object { Test-IPv4 $_ } | Select-Object -Unique) }
function Get-GamePort { $p = Get-Ini 'Network' 'Port' '2302'; if (Test-Port $p) { $p } else { '2302' } }
function Get-LanList { (Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue | Where-Object { $_.IPAddress -notmatch '^(127|169\.254)\.' } | Select-Object -ExpandProperty IPAddress) -join ', ' }

# ---------------------------------------------------------------- disc
function Find-Disc {
    foreach ($d in [IO.DriveInfo]::GetDrives()) {
        if ($d.DriveType -eq 'CDRom' -and $d.IsReady -and (Test-Path (Join-Path $d.RootDirectory 'language\export.Swe'))) { return $d.RootDirectory.FullName }
    }
    return $null
}
function Mount-GameDisc {
    $disc = Find-Disc
    if (-not $disc -and (Test-Path -LiteralPath $Iso)) {
        Say 'Mounting the game disc image...'
        try { Mount-DiskImage -ImagePath $Iso -ErrorAction Stop | Out-Null }
        catch { try { (New-Object -ComObject Shell.Application).Namespace((Split-Path $Iso)).ParseName((Split-Path $Iso -Leaf)).InvokeVerb('mount') } catch {} }
        for ($i = 0; $i -lt 20 -and -not $disc; $i++) { Start-Sleep -Milliseconds 500; if ($script:OnWait) { & $script:OnWait }; $disc = Find-Disc }
    }
    return $disc
}

# ---------------------------------------------------------------- DirectPlay (Windows feature the game's network code needs)
function Test-DirectPlay {
    $r = Test-Path 'Registry::HKEY_CLASSES_ROOT\WOW6432Node\CLSID\{286F484D-375E-4458-A272-B138E2F80A6A}'
    if (-not $r) { $r = Test-Path 'Registry::HKEY_CLASSES_ROOT\CLSID\{286F484D-375E-4458-A272-B138E2F80A6A}' }
    return $r
}
function Enable-DirectPlay { Start-Process -FilePath 'dism.exe' -ArgumentList '/online', '/enable-feature', '/featurename:DirectPlay', '/all', '/norestart' -Verb RunAs -Wait }

# ---------------------------------------------------------------- firewall
# One inbound rule for the game: only the listed IPs may reach it ('Any' = everyone). Replaces every other inbound rule for
# this EXE, incl. the broad ones Windows adds by itself. Runs elevated, so nothing unchecked may get into the command:
# addresses are validated above, the path is quoted, and the whole script is passed encoded. Returns $true when it worked.
function Set-ScopedFirewall($remote) {
    if ($remote -is [string] -and $remote -eq 'Any') { $list = "'Any'" }
    else {
        $ips = @($remote | Where-Object { Test-IPv4 $_ })
        if ($ips.Count -eq 0 -or $ips.Count -ne @($remote).Count) { return $false }
        $list = "'" + ($ips -join "','") + "'"
    }
    $path = $Exe -replace "['\u2018\u2019\u201A\u201B]", '$0$0'   # PowerShell treats typographic quotes as quotes too
    $cmd = @"
try {
    `$exe = '$path'
    Get-NetFirewallApplicationFilter -All -ErrorAction SilentlyContinue | Where-Object { `$_.Program -eq `$exe } | Get-NetFirewallRule -ErrorAction SilentlyContinue |
        Where-Object { `$_.Direction -eq 'Inbound' } | Remove-NetFirewallRule -ErrorAction SilentlyContinue
    New-NetFirewallRule -DisplayName 'LEGO Racers 2 Online' -Direction Inbound -Action Allow -Program `$exe -Protocol UDP -RemoteAddress $list -Profile Any -ErrorAction Stop | Out-Null
    exit 0
} catch { exit 1 }
"@
    $enc = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($cmd))
    try { $p = Start-Process -FilePath 'powershell.exe' -ArgumentList '-NoProfile', '-EncodedCommand', $enc -Verb RunAs -Wait -PassThru -ErrorAction Stop }
    catch { return $false }        # the admin prompt was declined
    return (-not $p.ExitCode)
}

# ---------------------------------------------------------------- UPnP (router port forwarding)
# Off unless lr2online.ini has [Network] UPnP=1. Finds the router with SSDP and asks it directly (SOAP AddPortMapping),
# like games and torrent clients do; falls back to Windows' own UPnP object. Steps are written to upnp.log.
# Only the default gateway is trusted: answers from any other device on the network are ignored.
$script:Upnp = $null
$UpnpLog = Join-Path $Here 'upnp.log'
$UpnpMark = Join-Path $Here 'upnp-open.txt'    # exists while a forward we made may still be open
$UpnpLease = 3600                              # seconds; renewed every 10 min while the game runs, so a crash closes it within the hour
function ULog($m) { try { Add-Content -LiteralPath $UpnpLog -Value ("[{0}] {1}" -f (Get-Date -Format 'HH:mm:ss'), $m) } catch {} }
function Get-LanIp {
    try {
        $r = Get-NetRoute -DestinationPrefix '0.0.0.0/0' -ErrorAction Stop | Sort-Object { $_.RouteMetric + $_.InterfaceMetric } | Select-Object -First 1
        (Get-NetIPAddress -InterfaceIndex $r.InterfaceIndex -AddressFamily IPv4 -ErrorAction Stop | Select-Object -First 1).IPAddress
    } catch { $null }
}
function Get-Gateway {
    try { (Get-NetRoute -DestinationPrefix '0.0.0.0/0' -ErrorAction Stop | Sort-Object { $_.RouteMetric + $_.InterfaceMetric } | Select-Object -First 1).NextHop } catch { $null }
}
function Test-RouterUrl($url, $router) {   # plain http(s) to exactly that address
    $u = $null
    return ($router -and [Uri]::TryCreate([string]$url, [UriKind]::Absolute, [ref]$u) -and $u.Scheme -match '^https?$' -and $u.Host -eq $router)
}
function Find-UpnpRouters($lan) {
    $found = @{}
    $gw = Get-Gateway
    if (-not (Test-IPv4 $gw)) { ULog 'no IPv4 default gateway'; return @() }
    try { ULog ("gateway $gw, network profile: " + ((Get-NetConnectionProfile -ErrorAction Stop | ForEach-Object { "$($_.NetworkCategory)" }) -join ', ')) } catch {}
    try { ULog ('SSDP Discovery service: ' + (Get-Service SSDPSRV -ErrorAction Stop).Status) } catch {}
    foreach ($st in @('urn:schemas-upnp-org:device:InternetGatewayDevice:1', 'urn:schemas-upnp-org:service:WANIPConnection:1', 'urn:schemas-upnp-org:device:InternetGatewayDevice:2', 'ssdp:all')) {
        $u = $null
        try {
            $u = New-Object System.Net.Sockets.UdpClient
            $u.Client.SetSocketOption([System.Net.Sockets.SocketOptionLevel]::Socket, [System.Net.Sockets.SocketOptionName]::ReuseAddress, $true)
            $u.Client.Bind((New-Object System.Net.IPEndPoint ([System.Net.IPAddress]::Parse($lan)), 0))
            $u.Client.ReceiveTimeout = 1500
            $q = "M-SEARCH * HTTP/1.1`r`nHOST: 239.255.255.250:1900`r`nMAN: `"ssdp:discover`"`r`nMX: 2`r`nST: $st`r`n`r`n"
            $b = [Text.Encoding]::ASCII.GetBytes($q)
            $ep = New-Object System.Net.IPEndPoint ([System.Net.IPAddress]::Parse('239.255.255.250')), 1900
            [void]$u.Send($b, $b.Length, $ep); [void]$u.Send($b, $b.Length, $ep)
            if ($gw) { try { $g = New-Object System.Net.IPEndPoint ([System.Net.IPAddress]::Parse($gw)), 1900; [void]$u.Send($b, $b.Length, $g) } catch {} }   # some routers only answer a direct ask
            $t0 = Get-Date
            while (((Get-Date) - $t0).TotalSeconds -lt 3) {
                try {
                    $from = New-Object System.Net.IPEndPoint ([System.Net.IPAddress]::Any), 0
                    $r = [Text.Encoding]::ASCII.GetString($u.Receive([ref]$from))
                    if ($r -match '(?im)^LOCATION:\s*(\S+)') {
                        $loc = $matches[1]
                        if (-not (Test-RouterUrl $loc $gw)) { ULog "ssdp: ignored an answer from $($from.Address) (not the default gateway)" }
                        elseif (-not $found.ContainsKey($loc)) { $found[$loc] = 1; ULog "ssdp: $($from.Address) -> $loc" }
                    }
                } catch { break }
            }
        } catch { ULog "ssdp error: $_" } finally { if ($u) { $u.Close() } }
        if ($found.Count -gt 0 -and $st -ne 'ssdp:all') { break }
    }
    if ($found.Count -eq 0) { ULog 'ssdp: no router answered (UPnP off on the router, or Windows calls this network Public)' }
    return @($found.Keys)
}
function Get-UpnpService($loc) {
    try {
        $wc = New-Object System.Net.WebClient
        $x = New-Object System.Xml.XmlDocument
        $x.XmlResolver = $null                       # never fetch anything the description refers to
        $x.LoadXml($wc.DownloadString($loc))
        $base = $loc -replace '^(https?://[^/]+).*$', '$1'
        if ($x.root.URLBase) { $base = ([string]$x.root.URLBase).TrimEnd('/') }
        foreach ($svc in $x.GetElementsByTagName('service')) {
            $type = [string]$svc.serviceType
            if ($type -match '^urn:schemas-upnp-org:service:WAN(IP|PPP)Connection:\d$') {
                $ctl = [string]$svc.controlURL
                if ($ctl -notmatch '^https?://') { if (-not $ctl.StartsWith('/')) { $ctl = '/' + $ctl }; $ctl = $base + $ctl }
                if (-not (Test-RouterUrl $ctl ([Uri]$loc).Host)) { ULog 'control address is not on the router - ignored'; continue }
                ULog "service $type at $ctl"
                return @{ Type = $type; Url = $ctl }
            }
        }
        ULog "no WANIP/WANPPP service in $loc"
    } catch { ULog "description $loc failed: $_" }
    return $null
}
function Invoke-Upnp($svc, $action, $inner) {
    $body = "<?xml version=`"1.0`"?><s:Envelope xmlns:s=`"http://schemas.xmlsoap.org/soap/envelope/`" s:encodingStyle=`"http://schemas.xmlsoap.org/soap/encoding/`"><s:Body><u:$action xmlns:u=`"$($svc.Type)`">$inner</u:$action></s:Body></s:Envelope>"
    $wc = New-Object System.Net.WebClient
    $wc.Headers.Add('Content-Type', 'text/xml; charset="utf-8"')
    $wc.Headers.Add('SOAPAction', "`"$($svc.Type)#$action`"")
    return $wc.UploadString($svc.Url, 'POST', $body)
}
function Add-UpnpMapping($svc, $p, $lan, $lease) {
    $a = "<NewRemoteHost></NewRemoteHost><NewExternalPort>$p</NewExternalPort><NewProtocol>UDP</NewProtocol><NewInternalPort>$p</NewInternalPort><NewInternalClient>$lan</NewInternalClient><NewEnabled>1</NewEnabled><NewPortMappingDescription>LEGO Racers 2 Online</NewPortMappingDescription>"
    try { [void](Invoke-Upnp $svc 'AddPortMapping' ($a + "<NewLeaseDuration>$lease</NewLeaseDuration>")); return $lease }
    catch {   # some routers only take permanent forwards (error 725): then we rely on closing it ourselves
        ULog "timed lease refused ($_) - trying a permanent one"
        [void](Invoke-Upnp $svc 'AddPortMapping' ($a + '<NewLeaseDuration>0</NewLeaseDuration>')); return 0
    }
}
function Renew-RouterPort {
    if (-not $script:Upnp -or $script:Upnp.Com -or -not $script:Upnp.Lease) { return }
    try { [void](Add-UpnpMapping $script:Upnp.Svc $script:Upnp.Port $script:Upnp.Lan $UpnpLease); ULog 'lease renewed' } catch { ULog "renew failed: $_" }
}
function Clear-StaleRouterPort {   # a previous run that was closed early left its forward open: remove it now
    if (-not (Test-Path -LiteralPath $UpnpMark)) { return }
    try {
        $f = (Get-Content -LiteralPath $UpnpMark -ErrorAction Stop | Select-Object -First 1) -split '\|'
        if ($f.Count -lt 3 -or -not (Test-Port $f[0])) { throw 'unreadable marker file' }
        if ($f[1] -eq 'com') { (New-Object -ComObject HNetCfg.NATUPnP).StaticPortMappingCollection.Remove([int]$f[0], 'UDP') }
        elseif (-not (Test-RouterUrl $f[2] (Get-Gateway))) { throw 'the router in the marker file is not this network''s router' }
        else { [void](Invoke-Upnp @{ Type = $f[1]; Url = $f[2] } 'DeletePortMapping' "<NewRemoteHost></NewRemoteHost><NewExternalPort>$($f[0])</NewExternalPort><NewProtocol>UDP</NewProtocol>") }
        ULog "stale forward on port $($f[0]) removed"
    } catch { ULog "stale forward cleanup: $_" }
    Remove-Item -LiteralPath $UpnpMark -ErrorAction SilentlyContinue
}
function Open-RouterPort($p) {
    if (-not (Test-Port $p)) { return $null }
    ULog '---- open port'
    $lan = Get-LanIp
    ULog "lan ip: $lan"
    if (-not $lan) { return $null }
    foreach ($loc in (Find-UpnpRouters $lan)) {
        $svc = Get-UpnpService $loc
        if (-not $svc) { continue }
        try { [void](Invoke-Upnp $svc 'DeletePortMapping' "<NewRemoteHost></NewRemoteHost><NewExternalPort>$p</NewExternalPort><NewProtocol>UDP</NewProtocol>") } catch {}
        try {
            $lease = Add-UpnpMapping $svc $p $lan $UpnpLease
            ULog "AddPortMapping ok ($lan : $p UDP, lease $lease s)"
            $script:Upnp = @{ Svc = $svc; Port = [int]$p; Lan = $lan; Lease = $lease }
            try { Set-Content -LiteralPath $UpnpMark -Value ("{0}|{1}|{2}" -f $p, $svc.Type, $svc.Url) } catch {}
            $ext = 'ok'
            try { $r = Invoke-Upnp $svc 'GetExternalIPAddress' ''; if ($r -match '<NewExternalIPAddress>([^<]+)<') { $ext = $matches[1] } } catch {}
            return $ext
        } catch {
            $msg = "$_"; try { $resp = $_.Exception.InnerException.Response; if ($resp) { $msg += ' ' + (New-Object IO.StreamReader($resp.GetResponseStream())).ReadToEnd() } } catch {}
            ULog "AddPortMapping failed: $msg"
        }
    }
    try {   # fallback: Windows' own UPnP NAT object (needs the SSDP Discovery service)
        $maps = (New-Object -ComObject HNetCfg.NATUPnP).StaticPortMappingCollection
        if ($maps) {
            try { $maps.Remove([int]$p, 'UDP') } catch {}
            [void]$maps.Add([int]$p, 'UDP', [int]$p, $lan, $true, 'LEGO Racers 2 Online')
            $script:Upnp = @{ Com = $true; Port = [int]$p }
            try { Set-Content -LiteralPath $UpnpMark -Value ("{0}|com|" -f $p) } catch {}
            ULog 'HNetCfg mapping ok (permanent - closed when the game exits)'
            return 'ok'
        }
        ULog 'HNetCfg: no mapping collection (no UPnP router found by Windows)'
    } catch { ULog "HNetCfg failed: $_" }
    return $null
}
function Close-RouterPort {
    if (-not $script:Upnp) { return }
    $p = $script:Upnp.Port
    try {
        if ($script:Upnp.Com) { (New-Object -ComObject HNetCfg.NATUPnP).StaticPortMappingCollection.Remove($p, 'UDP') }
        else { [void](Invoke-Upnp $script:Upnp.Svc 'DeletePortMapping' "<NewRemoteHost></NewRemoteHost><NewExternalPort>$p</NewExternalPort><NewProtocol>UDP</NewProtocol>") }
        ULog "port $p closed"
        Remove-Item -LiteralPath $UpnpMark -ErrorAction SilentlyContinue
    } catch { ULog "close failed: $_" }
    $script:Upnp = $null
}

# ---------------------------------------------------------------- graphics (ReShade)
# ReShade (add-on build) runs as a Vulkan layer for this game only. It needs DXVK: d3d8.dll + d3d9.dll here. Looks:
#   atmosphere = ambient shadows (MXAO), distance haze, bloom, colour, vignette, anti-aliasing, sharpening
#   clean      = anti-aliasing + sharpening only        off = the original picture
# Nothing here is ours, so nothing of it ships with the mod: ReShade comes from reshade.me and every shader from its author's
# GitHub, the first time a look is used. Versions are fixed and checked with SHA-256. Credits and licences: THIRD-PARTY.md.
$rsDir = Join-Path $Here 'reshade'
$RsSetup = @{
    Url = 'https://reshade.me/downloads/ReShade_Setup_6.8.0_Addon.exe'       # a small installer with a zip at its end; it is only read, never run
    Sha = 'AFE4C8F13048306307983B8B3D41D5BF00A86820440B0E57DEA10950E1176445'
    Files = @{ 'ReShade32.dll' = 'DA430E0A9C6EECEFA0D1B27D05E16C426FB5D04E808B194D914EAAC4B31BC0F8'; 'ReShade32.json' = 'DBFDBADB8C64B398B2F8BF30469841AB8C35E10C9DA40BA69B966559D5FA15F6' }
}
$DlFiles = @(
    @{ Look = 'any'; Dir = 'Shaders'; Sha = '6DABFBBAF968C3871905D2EA17F96572FF7B1CEC01310B5D0E5252B66B30174F'; Path = 'crosire/reshade-shaders/fd0022170615ce0d8162d219bff07232fa6dd84f/Shaders/ReShade.fxh' }
    @{ Look = 'any'; Dir = 'Shaders'; Sha = '78ADF672DF47460297EB9FE6DD238D2AAFA24510B52B84FEB1A745DFF70EB901'; Path = 'crosire/reshade-shaders/fd0022170615ce0d8162d219bff07232fa6dd84f/Shaders/ReShadeUI.fxh' }
    @{ Look = 'any'; Dir = 'Shaders'; Sha = 'FD6591EEB70FF584AC4D774ED3C79AF5EFAC34F5DE1A36F8F873E959259C0007'; Path = 'CeeJayDK/SweetFX/93ddf39b357f5da534ed6d34ba4ec8cc7dcfa361/Shaders/SweetFX/SMAA.fx' }
    @{ Look = 'any'; Dir = 'Shaders'; Sha = 'EE18B0F376585338CDB477A0900757CEBAC86D3C476EF99955348B55818C8310'; Path = 'CeeJayDK/SweetFX/93ddf39b357f5da534ed6d34ba4ec8cc7dcfa361/Shaders/SweetFX/SMAA.fxh' }
    @{ Look = 'any'; Dir = 'Shaders'; Sha = '5CBF1468B75D0D221067BDC7BCA658F531816C3B24E0EEF8654D9D2A7D1A1C46'; Path = 'CeeJayDK/SweetFX/93ddf39b357f5da534ed6d34ba4ec8cc7dcfa361/Shaders/SweetFX/CAS.fx' }
    @{ Look = 'any'; Dir = 'Shaders'; Sha = 'B9189A28CA4A645A0E188F8396C81889D217E3C706E8900DFE6594D43E7C33EB'; Path = 'CeeJayDK/SweetFX/93ddf39b357f5da534ed6d34ba4ec8cc7dcfa361/Shaders/SweetFX/Vibrance.fx' }
    @{ Look = 'any'; Dir = 'Textures'; Sha = '0044E6B420A8D98A9DC6A60BEDBD43F75CD15AC6052FDEDFB2F2F55D3077BEED'; Path = 'CeeJayDK/SweetFX/93ddf39b357f5da534ed6d34ba4ec8cc7dcfa361/Textures/SweetFX/AreaTex.png' }
    @{ Look = 'any'; Dir = 'Textures'; Sha = '55A97853AB64174245701ACCF315AB63D41776C9CB2AA14C675E653684FD96F3'; Path = 'CeeJayDK/SweetFX/93ddf39b357f5da534ed6d34ba4ec8cc7dcfa361/Textures/SweetFX/SearchTex.png' }
    @{ Look = 'atmosphere'; Dir = 'Shaders'; Sha = 'A7358B592830FA74A0A50A842682C99DB751E35666E49C229567DAF9EA59AFA2'; Path = 'CeeJayDK/SweetFX/93ddf39b357f5da534ed6d34ba4ec8cc7dcfa361/Shaders/SweetFX/Vignette.fx' }
    @{ Look = 'atmosphere'; Dir = 'Shaders'; Sha = '8368029D2254856505ABF7DD789342024465403DA49434DD776C6D1AF4079A98'; Path = 'CeeJayDK/SweetFX/93ddf39b357f5da534ed6d34ba4ec8cc7dcfa361/Shaders/SweetFX/Curves.fx' }
    @{ Look = 'atmosphere'; Dir = 'Shaders'; Sha = '5A6B6C85D0E09ED4C507F3B5F1B3B2F4F0F1268E24BB0EC81EDBD431E28566DF'; Path = 'CeeJayDK/SweetFX/93ddf39b357f5da534ed6d34ba4ec8cc7dcfa361/Shaders/SweetFX/LiftGammaGain.fx' }
    @{ Look = 'atmosphere'; Dir = 'Shaders'; Sha = '8959CA995090BC89762CC0BF4BA3BB1FFCFFDF143E9E0DDAF84F0E004B53DD29'; Path = 'crosire/reshade-shaders/5e5987498478e98897e06517410afd1e0594deef/Shaders/Deband.fx' }
    @{ Look = 'atmosphere'; Dir = 'Shaders'; Sha = '00DB2D3822B7C1A03E4BF2BB6499CD5BC1636C63CF072EDBB84C445715E8AB8D'; Path = 'crosire/reshade-shaders/bcb5ba54199f4455026dd8ba66dc1b74461d3152/Shaders/MagicBloom.fx' }
    @{ Look = 'atmosphere'; Dir = 'Shaders'; Sha = '17EA5B3164D0A4B2C1F2997D69CC348C4D207E8BAA4B7776E387D6812E8EBF3E'; Path = 'FransBouma/OtisFX/193aa0bf07ee82fbd5f142b5b813b19c5d169745/Shaders/DepthHaze.fx' }
    @{ Look = 'atmosphere'; Dir = 'Shaders'; Sha = '30CF03A1869E33E9B92F09F79AC9217C001472D014AB91EF3E87E0D41E3F55EC'; Path = 'martymcmodding/qUINT/98fed77b26669202027f575a6d8f590426c21ebd/Shaders/qUINT_common.fxh' }
    @{ Look = 'atmosphere'; Dir = 'Shaders'; Sha = 'FDD84443706A92753AC255D9912CEB5F8E03A4BBA88DDFB06A85B5654A9590E1'; Path = 'martymcmodding/qUINT/98fed77b26669202027f575a6d8f590426c21ebd/Shaders/qUINT_mxao.fx' }
    @{ Look = 'atmosphere'; Dir = 'Shaders'; Sha = '41ACCC9496ACD27D5A2AB9C040F7EF8E98EA546FDF097D9AEBCEFC5B15A3C877'; Path = 'martymcmodding/qUINT/98fed77b26669202027f575a6d8f590426c21ebd/Shaders/qUINT_ssr.fx' }
    @{ Look = 'atmosphere'; Dir = 'Shaders'; Sha = '99A0D6FFADCA4AB8AF74415580A1810DC9D28031DDAC942936137EA2C114C53C'; Path = 'martymcmodding/qUINT/98fed77b26669202027f575a6d8f590426c21ebd/Shaders/qUINT_lightroom.fx' }
)
function Test-Sha($path, $sha) { return ((Test-Path -LiteralPath $path) -and (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -eq $sha) }
# downloads to a temporary name and only keeps the file if it is exactly the expected one
function Save-Checked($url, $sha, $dest) {
    $ProgressPreference = 'SilentlyContinue'                                # the progress bar makes PowerShell 5 downloads crawl
    $tmp = "$dest.part"
    try {
        Invoke-WebRequest -UseBasicParsing -TimeoutSec 60 -Uri $url -OutFile $tmp -ErrorAction Stop
        if (-not (Test-Sha $tmp $sha)) { throw 'the file is not the expected version' }
        Move-Item -Force -LiteralPath $tmp -Destination $dest -ErrorAction Stop
    } finally { Remove-Item -LiteralPath $tmp -Force -ErrorAction SilentlyContinue }
}
function Get-ReShade {
    $need = @($RsSetup.Files.Keys | Where-Object { -not (Test-Sha (Join-Path $rsDir $_) $RsSetup.Files[$_]) })
    if ($need.Count -eq 0) { return $true }
    Say 'Downloading ReShade from reshade.me (4 MB, first time only)...'
    $exe = Join-Path $rsDir 'setup.tmp'
    try {
        New-Item -ItemType Directory -Force -Path $rsDir | Out-Null
        Save-Checked $RsSetup.Url $RsSetup.Sha $exe
        # the zip's own offsets start at the zip, not at the .exe: cut it out using its end record (size and place of the file list)
        $b = [IO.File]::ReadAllBytes($exe); $e = $b.Length - 22
        while ($e -ge 0 -and [BitConverter]::ToUInt32($b, $e) -ne 0x06054b50) { $e-- }
        if ($e -lt 0) { throw 'no archive inside the setup file' }
        $start = $e - [BitConverter]::ToUInt32($b, $e + 12) - [BitConverter]::ToUInt32($b, $e + 16)
        Add-Type -AssemblyName System.IO.Compression
        $ms = New-Object IO.MemoryStream -ArgumentList $b, ([int]$start), ([int]($b.Length - $start))
        $zip = New-Object IO.Compression.ZipArchive -ArgumentList $ms
        try {
            foreach ($n in $need) {
                $in = $zip.GetEntry($n).Open(); $out = [IO.File]::Create((Join-Path $rsDir $n))
                try { $in.CopyTo($out) } finally { $out.Dispose(); $in.Dispose() }
                if (-not (Test-Sha (Join-Path $rsDir $n) $RsSetup.Files[$n])) { Remove-Item -LiteralPath (Join-Path $rsDir $n) -Force; throw "$n is not the expected version" }
            }
        } finally { $zip.Dispose(); $ms.Dispose() }
        return $true
    } catch { Say "Could not get ReShade ($_)." Yellow; return $false }
    finally { Remove-Item -LiteralPath $exe -Force -ErrorAction SilentlyContinue }
}
# returns $false when something every look needs is missing: then the game starts without effects
function Get-LookFiles($look) {
    if (-not (Get-ReShade)) { Say 'Starting without effects this time (no internet?).' Yellow; return $false }
    $coreOk = $true; $lost = 0; $said = $false
    foreach ($f in $DlFiles) {
        if ($f.Look -ne 'any' -and $f.Look -ne $look) { continue }
        $name = Split-Path $f.Path -Leaf
        $base = Join-Path (Join-Path $Here 'reshade-shaders') $f.Dir
        $dir = Join-Path $base 'downloaded'; $dest = Join-Path $dir $name
        Remove-Item -LiteralPath (Join-Path $base $name) -Force -ErrorAction SilentlyContinue     # older versions of the mod kept it here: never load it twice
        if (Test-Sha $dest $f.Sha) { continue }
        Remove-Item -LiteralPath $dest -Force -ErrorAction SilentlyContinue                       # not the expected file: ReShade must not load it
        if (-not $said) { Say 'Downloading the shaders from their authors'' GitHub (first time only)...'; $said = $true }
        if ($script:OnWait) { & $script:OnWait }
        try {
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            Save-Checked ('https://raw.githubusercontent.com/' + $f.Path) $f.Sha $dest
        } catch { if ($f.Look -eq 'any') { $coreOk = $false } else { $lost++ } }
    }
    if (-not $coreOk) { Say 'Could not get the shaders - starting without effects this time (no internet?).' Yellow }
    elseif ($lost) { Say "$lost shader(s) could not be downloaded - the look will miss a few effects this time." Yellow }
    return $coreOk
}

function Test-Dxvk { return ((Test-Path -LiteralPath (Join-Path $Here 'd3d8.dll')) -and (Test-Path -LiteralPath (Join-Path $Here 'd3d9.dll'))) }

# Points the game's Vulkan (DXVK) at ReShade with the chosen look, or at nothing. The variables only reach the game we start.
function Enable-Look($look) {
    foreach ($v in 'VK_ADD_LAYER_PATH', 'VK_LAYER_PATH', 'VK_INSTANCE_LAYERS') { Remove-Item "Env:$v" -ErrorAction SilentlyContinue }
    if ($look -eq 'off' -or -not (Get-LookFiles $look)) { return $false }
    $preset = if ($look -eq 'atmosphere') { '.\reshade-presets\Atmosphere.ini' } else { '.\reshade-presets\Clean.ini' }
    [void][LR2.Ini]::WritePrivateProfileString('GENERAL', 'PresetPath', $preset, (Join-Path $Here 'ReShade.ini'))
    $env:VK_ADD_LAYER_PATH = $rsDir; $env:VK_LAYER_PATH = $rsDir; $env:VK_INSTANCE_LAYERS = 'VK_LAYER_reshade'
    return $true
}

# ---------------------------------------------------------------- start the game
function Start-Game {
    $i = New-Object System.Diagnostics.ProcessStartInfo $Exe, (Get-Ini 'Game' 'CommandLine' '')
    $i.WorkingDirectory = $Here; $i.UseShellExecute = $true
    return [System.Diagnostics.Process]::Start($i)
}

# ---------------------------------------------------------------- title lettering (one letter = one coloured block)
$LogoRows = @(
    '    yyyyyyyy      yyyyyy      yyyyyyyy  yyyyyyyyyy  yyyyyyyy      yyyyyyyy          yyyyyy'
    '    yyddddddyy  yy  ddddyy  yy  ddddddddyyddddddddddyyddddddyy  yy  dddddddd      yy  ddddyy'
    '    yydd    yyddyydd    yyddyydd        yydd        yydd    yyddyydd                dd    yydd'
    '    yyyyyyyy  ddyyyyyyyyyyddyydd        yyyyyyyy    yyyyyyyy  dd  yyyyyy                yy  dd'
    '    yyddddyydd  yyddddddyyddyydd        yydddddddd  yyddddyydd      ddddyy            yy  dd'
    '    yydd    yy  yydd    yyddyydd        yydd        yydd    yy          yydd        yy  dd'
    '    yydd    yyddyydd    yydd  yyyyyyyy  yyyyyyyyyy  yydd    yyddyyyyyyyy  dd      yyyyyyyyyy'
    '      dd      dd  dd      dd    dddddddd  dddddddddd  dd      dd  dddddddd          dddddddddd'
    ''
    '                         cccc  ccccc c      ccc   ccc  cccc  ccccc cccc'
    '                         c   c c     c     c   c c   c c   c c     c   c'
    '                         c   c c     c     c   c c   c c   c c     c   c'
    '                         cccc  cccc  c     c   c ccccc c   c cccc  c   c'
    '                         c  c  c     c     c   c c   c c   c c     c   c'
    '                         c   c c     c     c   c c   c c   c c     c   c'
    '                         c   c ccccc ccccc  ccc  c   c cccc  ccccc cccc'
)
