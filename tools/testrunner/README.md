# Test runner (developers only)

Drives the game from scripts, so races can be tested without touching the keyboard. Two copies can run on one PC (host + join).

1. Copy `StartTestRunner.bat`, `TestRunner.ps1` and `profiles/*.ini` into the game folder, next to `LEGO Racers 2.exe`.
2. Start `StartTestRunner.bat` (one admin prompt).
3. Copy a script from `scripts/` to `..\_work\runner\game-<name>.txt`, where `<name>` is the profile's `TestHarness=` value
   (`tpl-solo.txt` -> `game-solo.txt`). `_work` sits next to the game folder.
4. Write commands into `..\_work\runner\cmd.txt`: `LAUNCH solo`, `STATUS`, `KILL`.

Screenshots (`<name>-<label>.bmp`) and `runner.log` land in the same folder; the game's own log is `lr2online-<name>.log`.

**Before you use it**
- It runs elevated and starts the game elevated. Only run it on a PC you trust, and close the window when you are done.
- `KILL` closes every running copy of the game.
- It replaces the game's inbound firewall rules with one for this PC only. Start the normal launcher once to play online again.

Script commands (one per line): `KEY <scancode hex> <ticks>`, `WAIT <ticks>` (1/60 s), `PRESS <scancode> <menu id>` (repeat until that
menu), `UNTIL <menu id>`, `UNTILPLAYERS n`, `GOTO <menu id>`, `TYPE text|` (`|` = Enter), `BOTS n`, `SHOT <label>`, `STATE`, `RESTART`, `QUIT`.

To jump straight into a race, set in the profile's `[Debug]`: `QuickRace=world:0 track:1` (or `extras:N`), `Laps=1`, `Bots=3`,
`Autopilot=1`, `MaxRunSeconds=300`.
