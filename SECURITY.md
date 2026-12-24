# Security

## Who can reach your PC
LR2 Reloaded uses the game's original 2001 network code on top of Microsoft DirectPlay 8, which Microsoft no longer develops. Neither
was written with hostile players in mind, and traffic is not encrypted. Treat an online race like letting someone onto your home
network: **play with people you trust.**

What the mod does about it:
- The launcher's firewall rule only lets the IP addresses you type in reach the game. It replaces the broad rules Windows adds by itself.
- `*` lets anyone in who knows your address. Avoid it.
- The rule stays in Windows after you quit, but nothing listens on the port while the game is closed. Start the launcher again to
  change it, or delete "LEGO Racers 2 Online" under Windows Defender Firewall > Inbound Rules.
- The mod checks the type, size and sender of every lobby and race-control message. Only the host can set up and start a race, and players
  can only reset their own car. It does not check everything: a player you let in could still send car or driving data that spoils the
  race or crashes the game.
- UPnP port forwarding is off unless you set `UPnP=1`. When on, the launcher only talks to your default gateway (or lets Windows' own UPnP
  service do it), asks for a one-hour lease where the router allows it, and closes the port when the game exits.

## Reporting a problem
Please use GitHub's private reporting (**Security > Report a vulnerability** on this repository) instead of a public issue, and say which
version you used. Only the latest release gets fixes.
