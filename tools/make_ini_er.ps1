# SPDX-License-Identifier: GPL-3.0-or-later
# Writes the Elden Ring build's ER-Prepare-to-Coop.ini (build_er.bat). Run from the repository root.
# It holds every key the mod reads, and no other: tools\ini_keys_er.py compares the two (build_er.bat, and the tests), and
# names the few that are read and left out on purpose. A key of the other editions comes in here, with its text, when its
# feature is ported and src\er\config.cpp reads it.
# `release` leaves the [Diagnostics] section out.
param([string]$Out = "build\er\PrepareToCoop\ER-Prepare-to-Coop.ini", [string]$Kind = "")
$ErrorActionPreference = 'Stop'

$coop = [regex]::Match((Get-Content -Raw 'src\er\er_version.h'), '#define\s+PTC_ER_VERSION\s+"([^"]+)"').Groups[1].Value
if (-not $coop) { throw "could not read the version from src\er\er_version.h" }

$text = @"
# Prepare to Co-op  v$coop  (Elden Ring)
#
# Start the co-op with PrepareToCoop-ER.exe. It lies in the game's Game folder, beside
# eldenring.exe, with the PrepareToCoop folder this file is in.
#
# The launcher starts the game without Easy Anti-Cheat and, before the game runs, cuts it off
# from FromSoftware's servers and gives it a save file of its own (ER0000.ptc beside
# ER0000.sl2). Your normal characters stay as they are; the first start asks whether to copy them.
#
# To play normally: start Elden Ring from Steam, as always. Nothing of this mod is loaded
# then, and nothing has to be taken out of the folder.
#
# In this file, '#' starts a comment, and so does ';' after a value (but not in a Password).

[PrepareToCoop]
# true = Prepare to Co-op is on. false = the launcher's game runs without the co-op, still cut
# off from FromSoftware's servers and on the co-op's save.
PrepareToCoop = true

# Players with the same password find each other. Write it as it is, without quotes: quotes
# and ';' count as part of it. Only '#' cannot be in it (it starts a comment).
Password =

# true, with no Password = only your Steam friends and the players you invite can join your
# world. (Invaders are another matter: AllowInvaders.) A Password, when one is set, comes first.
FriendsOnly = false

# Free play: the one world without a password, for everybody. Its rules are fixed (invaders always
# welcome, the default scaling) and NOTHING you do there is saved: you leave through the title
# screen (the Vesper Crystal takes you there), and your character and world are then as they were
# when you went in. true, with no Password and FriendsOnly = false = the Hearth Bell and the
# Pilgrim's Lantern look for the free play world, and offer to open it when nobody has. It holds
# 64 players.
# false (the default) = with no Password they open and join the worlds of the other players
# without one, under the usual rules, and the game saves as usual (the open world).
FreePlay = false

# --- Your world's rules (as host, your settings decide for the session) ---

# How many players a session holds: the host, the guests and the invaders together, 2 to 64
# (6 is the game's own number). The game always starts with room for 64, so the settings page
# raises or lowers this in the running game. The host's number counts, the guests' own do not.
MaxPlayers = 64

# true = others can invade your session (they use the Baleful Eye Orb). This alone decides: neither
# a password nor FriendsOnly keeps them out. false = nobody invades you. (The free play world is
# always open to invaders.)
AllowInvaders = true

# How many invaders your world takes at once: as many as its co-op players (you and your
# guests) plus this many. 1 is the least. MaxPlayers still holds for everyone together.
ExtraInvaders = 1

# After an invasion of your world ends, no other invader can come in for this many minutes:
# 0 (no cooldown) to 10; fractions work (1.5 = 90 seconds).
InvasionCooldown = 7

# How strong an invader may be: their level may be at most 10% plus this many levels above the
# strongest co-op player in your world. 20 is the least; off = no limit. Weaker invaders are
# never limited.
InvaderLevelGap = 20

# Rune Arcs for the side that wins an invasion. An invader who defeats every co-op player gets
# one for each of them, once back home. When the invaders fall instead, the host and every
# guest get one for each invader who fell. Each player's own setting: false = none for you.
InvasionRewards = true

# true = while your world is open to invaders, you and your co-op players have +50 item discovery
# (100 becomes 150). It is the thanks for leaving AllowInvaders on. The host's setting decides for
# its world. false = no bonus. Free play always has +300.
InvasionDiscoveryBonus = true

# true = your Steam friends join from their Co-op settings without the password. false = they
# need it too. Players you invite come in either way.
FriendsJoin = true

# true = spirit ashes can be summoned in a co-op session.
SpiritAshes = true

# true = where another player appears after a travel, you see the golden light of a summoning
# and hear its sound, and a short one where they left. false = neither. Your own travels never
# have it.
WarpEffects = true

# true = the other players are animated in every frame. false = when your game is slow, or a crowd is
# near, they are animated less often and seem to slide, as in the game itself. That saves a little
# performance. Each player's own setting.
SmoothPlayers = true

# true = each of your deaths in a session gives you a Crimson Blossom, up to five, and each takes
# a tenth of your maximum HP. None for a death while your team beats a boss. They wither, and the
# health comes back, when anyone in the session rests at a site of grace, when the whole team
# falls, and when the session ends. Each player's own setting: false = none for your deaths. The
# Death Knell's price is a Crimson Blossom whatever this says.
DeathDebuffs = true

# What stands beside another player's name, over their head and in the list at the left (each
# player's own setting): 0 = nothing more, 1 = ping, 2 = level, 3 = deaths, 4 = level and ping,
# 5 = level, ping and "lerp" (how far behind its newest update your game draws their
# character, in milliseconds; the ping comes on top).
OverheadPlayerDisplay = 4

# How many times a second the games of your session tell each other where the players and the
# enemies are: 15 (the game's own rate) to 60. More draws the others closer to where they
# really are, for more upload. Use 30 when someone in the session has a slow upload. The
# host's setting holds for everyone in the session.
NetworkTickRate = 60

# Above the game's own rate: how many milliseconds the other players' characters, and the
# enemies that their games move, stay behind their updates, as a margin for updates that come
# a little late (each player's own setting, 0 to 200). Lower is snappier and can stutter on an
# uneven connection. With DynamicSmoothing it is only where each character starts.
NetworkSmoothing = 33

# true = that margin follows each player's connection by itself, 25 ms on a steady one, up to
# 200 ms on a poor one. false = NetworkSmoothing for everyone.
DynamicSmoothing = true

# How much stronger the enemies of your world get with each co-op player besides you, in
# percent (0 to 1000): their health, the damage they do, and how much it takes to break their
# stance (posture). Ordinary enemies first, then bosses. With 140, a boss has 2.4 times its
# health for two players and 3.8 times for three.
EnemyHealthScaling = 80
EnemyDamageScaling = 0
EnemyPostureScaling = 40
BossHealthScaling = 140
BossDamageScaling = 0
BossPostureScaling = 40

# true = an enemy counts only the co-op players near it: within 100 m, for a boss within 120 m
# or in its fight. It keeps its share of health when the number changes. false = every enemy
# counts every co-op player in your world.
VicinityScaling = true

[PrepareToCoopDetails]
# true = the keyboard shortcuts work: Ctrl+F1 host, Ctrl+F2 join, Ctrl+F3 leave or close,
# Ctrl+F4 invade. The co-op items and the settings page work either way.
CoopHotkeys = true

# true = the Co-op settings page shows how many are playing now, from the mod's activity page
# (zors.dev/ptc/er), and opens that page. Your game tells
# the page once a minute that it is running (a random number, renewed every 30 days), and while
# your world is open to others also: how many players, their levels and roles, the area, the
# journey, invasions and boss fights, whether it takes invaders, whether it is locked by a
# password or for friends only, and the mod's version. No name, no Steam account, not the
# password. false = nothing is asked there and nothing is sent.
ShowActivity = true

# true = the Co-op settings page lists your Steam friends who are playing Prepare to Co-op for
# Elden Ring now, to join them or invite them. For this your game leaves a few words for your
# Steam friends, through Steam and for them only: that it runs Prepare to Co-op, and whether
# your world is open. false = nothing is left, read or listed.
ShowFriends = true

# true = your friends also see your last site of grace and how many players are in your world.
FriendsSeeWhere = true

# The co-op's save file: ER0000 with this extension, in %APPDATA%\EldenRing\<your number>. It
# has to be one of its own: your normal game's and that of Yui's co-op mod are not taken (ptc
# is used then).
# Each time the game starts, the mod copies it beside it, and keeps the last three copies that
# differ: ER0000.ptc.copy1, .copy2 and .copy3. To go back to one, close the game, rename
# ER0000.ptc, and name the copy ER0000.ptc.
SaveFileExtension = ptc

# true = at each start, ask GitHub's release page whether a newer Prepare to Co-op for Elden Ring
# is out, and say so on the title screen until a character is loaded. One small request to
# api.github.com; nothing is downloaded. false = nobody is asked.
CheckForUpdates = true

# Sends the game's log (ER-Prepare-to-Coop.log) to the mod's developer, to help fix it. Turn it
# on only when the developer asks you to and gives you an address. The log goes up when the game
# closes; a log that a crash left behind goes at the next start. Nothing is sent unless
# UploadLogs is true and UploadLogsTo is set, and only the logs of games started that way. The
# log holds the names of your characters and of those you met, the game folder's path, this PC's
# name, and what the mod did. Players and Steam friends stand in it by a short number.
# UploadLogsTo: the address the developer gave you, https://user:password@host/folder/. The user
# and password in it are the developer's upload account, not yours: it can only add logs to that
# one folder, and cannot see, read or delete anything there.
# UploadLogsName: the name your logs are filed under (letters, digits, - and _; anything else
# becomes _), with -ER added. Empty = this PC's name.
UploadLogs = false
UploadLogsTo =
UploadLogsName =

[FPSUnlock]
# The highest frame rate the game runs at (30 to 1000; the game's own is 60). Keep it a little
# below what your PC holds in busy places, and below your display's refresh rate.
MaxFPS = 120

# In fullscreen the game by itself always switches the display to 60 Hz. 0 = your display's
# fastest rate at the game's resolution. A number = that many Hz. -1 = the game's 60 Hz.
FullscreenRefreshRate = 0

# true = each frame waits for the display, so that no picture is torn. false = no wait, and more
# frames than the display shows.
VSync = true

# true = loading screens end sooner: the game loads at full speed behind them, also when your PC is
# busy. The two settings above do not count while a loading screen is up.
FasterLoads = true

# true = the game starts straight at its title screen, without the logos before it.
SkipIntro = true

# How wide the camera sees, in percent of the game's own (50 to 200).
FieldOfView = 100

# How fast the game runs, in percent (10 to 500). Only while you play alone: in a session it is
# always the game's own.
GameSpeed = 100

# Distant characters, and some near ones in a crowd, are not animated in every frame. game = as it
# is. more = three times as many are, and twice as far away. all = everyone is. Both cost some
# performance.
DistantAnimations = game

# true = an enemy whose eyes glow gold may also drop a Rune Arc, besides the five times as many
# runes it gives anyway. The chance is 50% at 100 item discovery, 60% at 150 and 67% at 200.
# In a session each player gets their own, by their own item discovery and setting.
GoldenEyesRuneArc = true

[Settings]
# The settings page in the game: this key, or Y on a controller in the pause menu and on
# the title menu.
# SettingsMenu = false turns the page off. SettingsMenuKey: F1 to F12, or none.
SettingsMenu = true
SettingsMenuKey = F1

# The language of the settings page: auto (the game's), or a language's name in English.
Language = auto

"@
if ($Kind -ne 'release') {
    $text += @"

[Diagnostics]
# Diagnostics builds only. RemoteControl: commands from fpsu-cmd.txt in this folder, answers in
# fpsu-remote.txt, for the test harness. Leave it off for play.
RemoteControl = false

"@
}
$text = $text.Replace("`r`n", "`n")
$dir = Split-Path -Parent $Out
if ($dir -and -not (Test-Path $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
[IO.File]::WriteAllText((Join-Path (Get-Location) $Out), $text, (New-Object Text.UTF8Encoding $false))
