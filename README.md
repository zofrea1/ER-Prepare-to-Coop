# Prepare to Co-op for Elden Ring

[![Watch the trailer on YouTube: eight Tarnished before the ruins under the Erdtree, arms raised to a ring, under the ELDEN RING logo with "Prepare to Co-op Edition" beneath it](assets/README-trailer-er.jpg)](https://youtu.be/HhMfIRVP2Z4)

**[Watch the trailer](https://youtu.be/HhMfIRVP2Z4)** | **Download** from [NexusMods](https://www.nexusmods.com/eldenring/mods/12146) or from the Releases page here on GitHub

Play all of **Elden Ring** together with your friends, from Limgrave to the end of the Land of Shadow, without the limits of the game's own co-op. A session holds up to 64 players. Guests keep their own look, level, items and progress. A death brings you back at a site of grace in the same world, and the session goes on. A beaten boss or a new area sends nobody home. Everyone travels as they like and the others can follow, a rest resets the world for everyone, a player who falls in a boss fight watches the others until the fight is decided, and what you do in a friend's world counts in yours. You can ride Torrent and call spirit ashes. Enemies grow with the number of players, and other players can invade.

It is the Elden Ring edition of Prepare to Co-op, the co-op mod for [Dark Souls: Prepare to Die Edition](https://www.nexusmods.com/darksouls/mods/1980), [Dark Souls: Remastered](https://www.nexusmods.com/darksoulsremastered/mods/1607) and [Dark Souls III](https://www.nexusmods.com/darksouls3/mods/2533): much the same co-op items, rules and settings, written for Elden Ring's engine (what is missing here stands under [Known limits](#known-limits)). It does not play with the other editions. The mod is inspired by Yui's co-op mods. It is an independent work, and none of Yui's code is used.

**Questions, bug reports, or people to play with?** Join the [Discord server](https://discord.gg/qc2KFghCkw).

- [What has been tested](#what-has-been-tested)
- [Offline from FromSoftware's servers](#offline-from-fromsoftwares-servers)
- [Requirements](#requirements), [Install](#install), [Your save](#your-save), [Playing normally again](#playing-normally-again), [Uninstall](#uninstall)
- [How to play](#how-to-play), [Playing together](#playing-together), [What goes home with you](#what-goes-home-with-you), [Invasions](#invasions)
- [Frame rate and loading](#frame-rate-and-loading), [Settings](#settings), [Controller and keyboard](#controller-and-keyboard), [Languages](#languages)
- [Linux and Steam Deck](#linux-and-steam-deck), [Other mods](#other-mods), [Known limits](#known-limits)
- [Help, logs and bug reports](#help-logs-and-bug-reports), [Build](#build), [Credits](#credits), [License](#license)

## What has been tested

This edition is new. It has been played by two players on PCs with Windows 11: joining, travel, riding, treasure, boss fights won and lost, begun by the host or by the guest, deaths, rests, invasions, free play, and the way home with what was gained. Two co-op players far apart in the world have been tried for several hours. Three players have been together for shorter sessions, with travel, boss fights, free play and an invader, also far from one another, and a guest has played from a Steam Deck. Since the release, four and five players who met in an open world have played together for about half an hour at a time. Sessions of six and more real players, whole playthroughs, other mods and Linux on a PC have not been tested.

## Offline from FromSoftware's servers

**The game that Prepare to Co-op starts cannot reach FromSoftware's servers, and it runs without Easy Anti-Cheat.** The mod changes the game in memory while it runs, and FromSoftware bans accounts that go online with a changed game, so it keeps the two apart from the first moment to the last:

- You start the co-op with a program of its own, `PrepareToCoop-ER.exe`. It starts the game directly, as Elden Ring's own start under Easy Anti-Cheat does not take part in it, and holds it before its first instruction. Only when the servers are cut off and the co-op's save is in place does the game go on. Otherwise it is not started at all, and a message box says why.
- The names of FromSoftware's servers are refused before any of the game's own code runs, and so are the game's own network connections. The login is blocked in the game's code, and the title screen says *OFFLINE*.
- A watch checks all of this for as long as the game runs. If the game ever tried to go online, the mod would close it and say so.
- When you start Elden Ring from Steam as always, nothing of the mod is loaded. It puts no file into the game that a normal start would pick up, and it changes no file of the game or of Easy Anti-Cheat.

The other players are reached through Steam alone, with Steam's own lobbies and connections, under Elden Ring itself. You meet only players of Prepare to Co-op for Elden Ring, never players of the unmodded game.

**When in doubt, the game stays offline.** If the co-op cannot start (another version of the game, no settings file, a mistake in its `PrepareToCoop` line), it stays off, the game stays cut off for that run and on the co-op's save, and a message box says why and what to do.

**What the mod cannot do for you:**

- It protects only the game that its own program starts. Other mods that you load into the game in another way run in a normal start too: take them out before you play online.
- Never copy or rename `ER0000.ptc` to `ER0000.sl2`. Your co-op character would then go to FromSoftware's servers the next time you play online.
- There are no guarantees for your account, and you use the mod at your own risk.

So that its changes to the game stay in place, the mod also switches off Arxan, the protection in the game's program, with dearxan. If that fails, the co-op stays off for that run.

Besides Steam, the mod itself contacts two addresses. At each start it asks GitHub whether a newer version is out (`CheckForUpdates`, see [Settings](#settings)); nothing is downloaded. And it reads who is playing from the mod's activity page on zors.dev, and tells it that your game is running and about your world while it is open, without names (`ShowActivity`, see "Who is playing" below). No log is sent either, unless you turn that on yourself for the developer (`UploadLogs`).

## Requirements

- Elden Ring on Steam, version 2.7.2.0 of `eldenring.exe` (right-click the file, *Properties* > *Details*). With any other version the co-op does not start and says so.
- Steam running, signed in with an account that owns the game. The mod asks Steam, and closes the game when the answer is no. Everyone needs their own copy.
- Everyone in a session has the same version of the game's data, and versions of Prepare to Co-op that fit each other: best the newest for all. 1.0.0, 1.1.0 and 1.2.0 can play together. A join that does not fit is refused, and the message says who has to update.
- Shadow of the Erdtree is not required, but it has to be the same for everyone in a session: all have it, or nobody has it. If not, the join is refused, and who wanted to join is told why.
- No Furlcalling Finger Remedy, no Tarnished's Furled Finger and no other item of the game is needed to host, join or invade.

## Install

1. In Steam, right-click Elden Ring, then *Manage* > *Browse local files*, and open the `Game` folder. `eldenring.exe` is in it.
2. Copy `PrepareToCoop-ER.exe` and the folder `PrepareToCoop` from the download into that folder, next to `eldenring.exe`.
3. Open `PrepareToCoop\ER-Prepare-to-Coop.ini` with a text editor and set the same `Password` as your friends. Everything else can stay as it is. You can also set the password in the game, on the settings page.
4. Start the game with `PrepareToCoop-ER.exe`, with Steam running. A shortcut to it on the desktop is handy. The first start asks whether to bring your characters along (see [Your save](#your-save)).

**Check that it is on.** On the title screen, before you load a character: it says *OFFLINE*, and F1, or Y on a controller once the title menu is up, opens the page *Prepare to Co-op Settings* (Esc or B closes it). If F1 does nothing, the co-op is off in this run: see [Help](#help-logs-and-bug-reports).

**If Windows Defender removes a file.** Defender's machine learning can take a new, unsigned program that changes a game in memory for something harmful, and quarantine it. To get the file back, open Windows Security > *Virus & threat protection* > *Protection history*, choose the entry and *Actions* > *Restore*, then add the `Game` folder under *Manage settings* > *Exclusions*. Do this only for a file from the mod's own download page.

## Your save

Co-op characters live in a save file of their own: `ER0000.ptc`, in `%APPDATA%\EldenRing\<your number>`, beside the game's own `ER0000.sl2`. In every run that `PrepareToCoop-ER.exe` starts, the game opens only the `.ptc`, and your normal characters stay as they are.

- **The first start asks** whether to bring your characters along: those of the normal game (`ER0000.sl2`) or those of Seamless Co-op by Yui (`ER0000.co2`). Your choice is copied, with every character in it, and the save it comes from stays as it is. *Start fresh* copies nothing: make a new character on the title menu. A choice without a save is grey, and without either save nothing is asked. The question comes back only when there is no `ER0000.ptc` and no copy of one.
- **By hand**: close the game, make a copy of `ER0000.sl2` or `ER0000.co2`, and name the copy `ER0000.ptc`. Never do it the other way round (see [above](#offline-from-fromsoftwares-servers)).
- **Items of Seamless Co-op** that came along are of no use here. A rest at a site of grace takes them out of the inventory and the storage box.
- **Copies.** Do not count on Steam's cloud to keep `ER0000.ptc`. Each time the game starts, the mod copies it beside itself and keeps the last three copies that differ: `ER0000.ptc.copy1`, `.copy2` and `.copy3`. To go back to one, close the game, rename `ER0000.ptc`, and name the copy `ER0000.ptc`.
- **The co-op's items** are in the co-op's save only. A game that does not know them throws them away and leaves the rest of the save as it is; the next site of grace gives them again.
- The game's picture settings (`GraphicsConfig.xml`) and your Steam achievements are shared by both ways of playing.

## Playing normally again

Close the game and start Elden Ring from Steam, as always. The files of the mod can stay where they are: only `PrepareToCoop-ER.exe` uses them. The game then uses `ER0000.sl2` again, with your normal characters as you left them. Your co-op characters stay in `ER0000.ptc` for the next time.

## Uninstall

Delete `PrepareToCoop-ER.exe` and the folder `PrepareToCoop` from the `Game` folder. Your co-op characters stay in `ER0000.ptc`; delete that file and its copies (`ER0000.ptc.bak`, `.copy1` to `.copy3`) only if you do not want them any more.

## How to play

Rest at any site of grace: when you stand up, it gives you every co-op item you do not carry. They are used like any other item, from the bag, the quick bar or the pouch.

| Item | Use |
| --- | --- |
| Hearth Bell | Host a session. Your friends can join at any time, wherever you are. |
| Pilgrim's Lantern | Join a session. You arrive beside the host, in your own body. |
| Vesper Crystal | A guest or an invader returns home. The host closes the world, but not before an invader in it has been there for three minutes. *Quit Game* and *Return to Desktop* are grey while other players are in the session: leave or close it first. |
| Death Knell | In a session: ring it to see the other co-op players and the summon signs they left, choose one, and go there, for a price (see [below](#the-death-knell-and-the-vigil-soapstone)). |
| Vigil Soapstone | In a session: leave your summon sign where you stand, for the others' Death Knells. It is free; a new sign replaces the last. |
| Baleful Eye Orb | Invade another world. As an invader: be brought to another player there. As a host: lead your whole party into another world (see [Invasions](#invasions)). |
| Ominous Tome | The host changes the world's rules between co-op players with each use, and in free play it raises your hand for duels (see [World rules and duels](#world-rules-and-duels)). |

Four items of the game have their part in a session as well:

| Item | Use |
| --- | --- |
| Memory of Grace | The way out of anything, for the game's own price: all the runes you carry. It takes you, and nobody else, to your last site of grace in the host's world. It works wherever the game allows it alone, also in a boss fight, during a fall and with an invader near. Every invader in the world is sent home by it, and nobody has won (in free play they stay, and only a rest sends them home). Invaders cannot use it. |
| Pureblood Knight's Medal | Works in a session too, for the host and the guests. It takes you, and nobody else, to Mohgwyn Palace, whenever you could travel by the map: not in a fight, and not while an invader is near. Invaders cannot use it. |
| Taunter's Tongue | The host taunts invaders into joining, and stops with another use (see [Invasions](#invasions)). It works wherever you own one, and it cannot be used while `AllowInvaders` is off. |
| Finger Severer | A guest goes home. The host closes the world, after the game has asked. While a character of the game is summoned, the host gets the game's own menu for that character. |

**Keys do the same** (`CoopHotkeys`): Ctrl+F1 host, Ctrl+F2 join, Ctrl+F3 leave, Ctrl+F4 invade. So does the page *Co-op* of the settings (F1), which also shows who is in the session.

The game's own summoning and invading of other players is off while the mod is on, and the items for it say so in their description. The co-op items take their place.

## Playing together

**Who can join** is one choice on the settings page:

- **Friends / Password**: your Steam friends, the players you invite, and anyone who has the same `Password`. Strangers need the password. It is never sent: the host's game checks a proof that the other game has it. Without a password (`FriendsOnly = true`), only your Steam friends and invited players can join.
- **Open world**: no password, and everything is saved as usual. Any player of the mod without a password can join. The Hearth Bell asks before it opens such a world, and the question says how many open worlds there are and how many players are in them: with one up, the Pilgrim's Lantern takes you there instead. The Pilgrim's Lantern takes you to the open world with the most players that has room for you and suits your level. For ten minutes after you leave an open world it takes you to another one first, so you can go through them one by one; when you have been to all of them, it goes round again from the one you left longest ago. This is how the settings file comes: set a password before you host if you want to play with your friends only.
- **Free play** (`FreePlay = true`): no password. One world open to everyone, where nothing is saved (see [Free play](#free-play)).

When you enter the game, a line or two on the screen say how many open worlds there are and whether anyone is in the free play world, or which of your Steam friends are playing. When a join finds no world, or only full ones, the next lines tell you what is open under the other choices: a Steam friend's world you can join, open worlds, the free play world, and worlds with a password.

**Steam friends.** The settings page lists your Steam friends who are playing Prepare to Co-op for Elden Ring now, and says what A or Enter does: join a friend's world without its password (`FriendsJoin`), or invite a friend to yours. The Steam friends of every co-op player in a world come in too, whoever hosts it: they choose their friend in the list, and that player's game tells the host whose friend is coming. A world with `FriendsOnly = true` stays the host's own friends' alone. An invitation stands for ten minutes. For this, your game leaves a few words with Steam for your own Steam friends: that it runs the mod, whether your world is open, how many are in it, and your last site of grace (`FriendsSeeWhere`). `ShowFriends = false` turns all of it off. Steam's own friends window does not show it, and Steam's own invitations are not used.

**Who is playing.** The settings page shows how many are playing now, in which kinds of worlds and where, and "Activity page" opens the whole picture in Steam's overlay: [zors.dev/ptc/er](https://zors.dev/ptc/er/). The numbers come from the players' games. Once a minute your game says that it is running: a random number and nothing else. The mod makes that number up on your PC and renews it every 30 days, so that the page can tell how many different players a day saw. While your world is open to others, it tells the page about that too. It sends the number of players, their levels and roles, the area, the journey, invasions and boss fights, whether the world takes invaders, whether it is locked by a password or for friends only, and the mod's version. It sends no names, no Steam account and never the password itself. Of a world nobody can join from outside, and of a player on their own, the page learns only that a game is running. `ShowActivity = false` turns all of it off.

Apart from that page, an open world has an entry with Steam, by which other players' games find it. The entry is public and holds the number of players, the levels of the co-op players, whether and when the world takes invaders, whether it is for friends only, the mod's version, and a scrambled form of the password. It holds no names, but a game that enters it sees the Steam accounts in it, as with every Steam lobby.

**How many.** A session holds up to 64 players, the host, the guests and the invaders together; the game's own number is six. `MaxPlayers` lowers it, also in the running game, and the host's number counts. Each player's game sends to all the others, so a large session wants a good upload (`NetworkTickRate` 30 or 15 helps). More than three have not been tried with real players yet.

**Guests and the host's world.** The host's world is the session's. Guests look like themselves, with their own level, items, Great Rune and Rune Arc, and with all of their flasks. They pick up every treasure and open every chest for themselves, light and use sites of grace, and level up there. The game's fog walls of multiplayer are gone, and players roam the world freely, as far apart as they like. A player can join while the others are far into the world. If the host is in a boss fight, the join waits and comes in by itself when the fight is over.

**Talking.** Everybody talks to the people of the host's world, buys from its merchants and uses every service, from the smith to Rennala. They stand there as solid as in your own world, not as the pale ghosts that the game shows a summoned player, and whoever strikes them, host or guest, may turn them against everybody. What one player is told or answers counts for the whole session, so nobody is told it twice. What somebody gives one player, every co-op player gets as well, wherever they are, unless they have had it before. Two players can stand at the same merchant, each with a menu of their own. When one of them settles something with a character, the other's talk with that character ends. Who stands within 30 m of a teammate who is spoken to hears the lines too, and reads them in the language of their own game. A talk of your own always goes first: while you are in one, you hear only yours.

**Handing something over.** Your own key items are with you in a friend's world: your keys open its doors, and what you find there is yours for good. Bell bearings, scrolls and prayerbooks open their wares in the host's world and in your own. What a character's questline asks for is taken from a guest only if that questline is at the same point in the guest's own world, for then it goes on there too. If it is not, the host's world goes on just the same, and the thing stays in your bag for your own. A Celestial Dew always stays with a guest. Three things are the host's alone: Melina's offer to take them to the Roundtable Hold, the burning of the Erdtree, and the endings.

**Rewards.** Everyone gets a boss's runes in full and its items, wherever they are in the world: in the fight, far away, or fallen. The same goes for what the world gives only once, such as an Evergaol's reward, a scarab's, or what somebody leaves who dies and never comes back. If it lies on the ground for you, you pick it up; if not, it goes into your bag. Nobody is paid for what the host had done before they came: it is still there for them at home.

**Giving items.** An item you drop lies on the ground in every player's game, and the first to pick it up has it. What the game never lets you drop stays yours. At most eight dropped items lie in the world at a time; a ninth takes the place of the oldest.

**Travel.** Everyone travels alone, by the map or at a site of grace, and the others can follow:

- When a co-op player travels, the others read where to. For 20 seconds your map opens on the site of grace they went to: select it and travel. Who is followed reads that too.
- At any other time, the list *Sites of grace* on the map has a group *Players* at its top, with the last site of grace of every co-op player and their name. You can travel there also when that grace is not lit for you. On the map itself those graces carry a portrait and the name.
- Nobody can travel while in combat, in a boss fight or in the fight with an invader, nor from the places where the game itself forbids it. What the other player is doing does not matter.

**A site of grace that one co-op player lights is lit for everyone in the session**, wherever they are, and you read who has lit which one. You can travel there from your map from then on, in your own world too (see [What goes home with you](#what-goes-home-with-you)). What was lit before you came is not lit for you by joining. The other way round, a site of grace of your own in the room of a boss who still lives in the host's world is missing from your map until that boss falls: nobody travels into a boss's room from behind.

**The beacons on the map are shared.** A beacon that one co-op player sets is there for all of them: on the map with the same number, as a light in the world and on the compass. There are five in all, as in the game; anyone can set one or take one away, and a sixth takes the place of the oldest. A beacon you have reached goes away for you, as in the game, and stays for those who are still on the way. A guest's own beacons are put aside for the visit and are back at home. Invaders do not see them.

When a sending gate, a trapped chest or a scene takes a player far away, the others read which site of grace they are near now.

To a player directly, or to a sign they left, only the Death Knell leads. The player it leads to reads who is coming. When somebody is away in a fight that is theirs alone, such as the one against Ensha in the Roundtable Hold, the others read that too, and when they are back.

After a travel, a respawn or the way home you stand at once and can move, without a motion. The others see a golden light where you appear, with the sound of a summoning, and a short one where you left (`WarpEffects`, each player's own choice). The motion of a summoning itself plays when a player joins a world, and with the Death Knell.

**Two gestures.** The mod gives every player the gesture The Ring, and with the add-on Ring of Miquella too. The game itself gives them only for a pre-order, or for a boss beaten beside somebody who has them.

**Torrent.** The host and the guests can ride wherever the game allows it, and see each other ride. Invaders cannot ride.

**Evergaols.** When one player uses the stone, the co-op players who stand within 3 m of it are asked too, and each goes in or stays outside. Everybody else can follow later by the same stone, and sees the boss at once.

**Spirit ashes.** Every co-op player can summon their own spirit ashes at a rebirth monument, and the others see them (`SpiritAshes`, the host's setting).

**Sites of grace.** When anyone rests, the world resets for everyone at the same moment, enemies included, wherever the others are. They stay where they are. Nobody can rest while a teammate fights a boss. Passing time there changes the hour for everyone, whoever does it. Nobody can do it while a teammate fights a boss (a message says who), and a guest not while an invader is near.

<a name="deaths"></a>**Deaths.** You come back at your last site of grace in the host's world, or at a Stake of Marika if you choose it, and the session goes on, the host's death included. The enemies the team has killed stay dead until someone rests. Your runes lie where you fell, as in the game.

Each of your deaths in a session also puts a **Crimson Blossom** into your bag, up to five, and each takes a tenth of your maximum HP. A death costs none if your team beats a boss while you are down, nor in a fight in another person's world (see below). They all wither, and the health they took comes back, when anyone in the session rests at a site of grace, when the whole team falls, and when the session ends. Each player decides for themselves with `DeathDebuffs`.

**Helpers of the story.** Anyone can call them by their gold summon signs, such as Sorcerer Rogier before Margit: two at a time, as in the game, and however many friends are there. The helper comes into the host's world and fights for everybody. They stay when somebody rests, and go when the host loads or everyone has fallen. For a guest's call the host must be near enough for the helper to be in their world too; if not, a line says so.

**Boss fights are fought as one team.** Anyone can begin one, the host or a guest. The others read who fights which boss, wherever they are. Fall while another co-op player still stands in the fight, and you watch them until it is decided (D-pad left/right or the arrow keys choose whom you watch, and you can lock on to the boss and other enemies from there):

- *The team wins*: the boss stays dead, and you come back at your site of grace. You get its runes and items like everyone else; the runes lie with your own where you fell.
- *Everyone in the fight falls*: the screen says YOUR TEAM DIED, their games reload together, and the boss is whole again.
- *The others get away from a boss of the open world*: once all of them have left him, or he has turned to nobody for about ten seconds, the fight is lost. You come back at your site of grace, the boss is whole again, and the others stay where they are.
- *It takes longer than ten minutes*: you come back at your site of grace while the others fight on.

Who stands outside the fog door is not in the fight: they can go in at any time, or do something else. They get the reward too.

<a name="the-death-knell-and-the-vigil-soapstone"></a>**The Death Knell and the Vigil Soapstone.** Ring the Death Knell in a session: the camera goes to another co-op player or to a summon sign. D-pad left/right or the arrow keys choose, A or Enter goes there, B or Esc stops. You arrive beside them, shaken for a moment, and the bell takes its price: a [Crimson Blossom](#deaths), unless you have five, and half of the runes that lie where you last fell, if there are any. The runes you carry stay with you. Your character stays in the ring of the bell while you look, and can be hit: a hit ends the view. When the other game says yes, the bell throws you up and you are gone. On Torrent you are neither held nor thrown. The bell cannot be used in a boss fight or in the fight with an invader, and it does not lead to a player who is in a boss fight, loading or fallen.

A summon sign shows on the ground as in the game, with its owner's name when you are near it. Each player has one. None can be left in the air, on a lift, in a boss fight or in another person's world (see the next paragraph), and a sign goes when its owner leaves the session. Invaders cannot leave signs, but they see those of the co-op players and can go to one with the Death Knell, without a price, except where the game knows no invasions.

**Fights in the world of one of the story's people.** Some fights begin at a sign on the ground and take place in the world of the person you meet there: Leda and her companions, Millicent, the targets of the Volcano Manor, Varré and others. Any of you can say yes at the sign, and the others come along who are not in combat and are close enough: on the same map in a dungeon, within 250 m in the open. The host has to be one of them, and Leda's sign is the host's alone.

- **Friendly fire is on in there**, whatever the Ominous Tome says, from the arrival until the fight is decided: your weapons and spells hit your friends.
- **Whoever falls watches**, the host too, whatever killed them. If one of you wins, everybody has won, with the reward. If all fall, everybody is back beside the sign and nobody loses any runes; you can try again.
- No invader comes along. The host's meeting with Ensha is the host's alone.

**The story's own invaders** come for any of you, also for a guest who walks alone, once for all of you. The host must not be too far away for it: the place has to be loaded in the host's game. Everybody gets the reward once. When anyone rests, the invader goes, and comes again when one of you walks into that place.

**Enemies.** Each enemy gets more health and is harder to stagger for every extra co-op player near it, by the host's settings. By default an ordinary enemy has 80% more health for each extra player, and a boss 140% more; damage stays as it is. The story's own invaders, such as Recusant Henricus, the opponents of the fights at a sign, and Leda and her companions stand half way between the two: 110% more health. The game's own scaling for co-op is left out. A player counts for the enemies within 100 m of them, and for a boss or one of those people within 120 m or when they are in the fight (`VicinityScaling`), so players who split up each fight enemies made for those who are there. The game cannot count a boss's health above 524,000: a boss that would have more is held there and takes less damage instead.

**Endings and the next journey** are each player's own. When the host ends the game, the session closes first, the guests go home, and the host sees the ending alone. The same goes for the beginning of the next journey.

## What goes home with you

What you gain in a friend's world is yours: runes, levels, items, spirit ashes, map fragments, and the sites of grace that you touched or that a teammate lit while you were there, except those in the room of a boss who still lives at home or in a part of the world that your own story has not opened. For the world itself the rule is simple: **what you see happen in a session, happens in your own world too.**

- **Bosses** that fall while you are in the world are beaten at home as well, wherever you were. So are the burning of the Erdtree and the sealing tree in the Land of Shadow.
- **Doors and levers** that you worked yourself, where your own world stands at the same point. Lifts stay as they are at home.
- **The stories of the people you meet** go on at home too when your own world stands at the same point of the story. If it does not, that story stays with the host, and you go on at home from where you left it.
- **A death always goes home**, whatever the point of the story: whoever dies in the session is dead in your world too, and whatever they leave is there. That includes Leda and those who fall in the fight against her; the way behind that fight then opens at home as well. The exceptions are people without whom a part of your own world would stay shut for good. Jerren lives on until you have beaten Radahn at home, and Seluvis, Iji and Blaidd until your own business with Ranni is finished.
- **Gifts** of the story's people reach every co-op player. Of two rewards that exclude each other in one journey, you get one, as if you played alone.

**What stays with the host:**

- What the host had done before you came.
- The Frenzied Flame: whether you visit the Three Fingers is for you to decide at home.
- Endings and the next journey, as above.

An invader takes nothing of the world home: no progress and no treasure.

These rules write into your co-op save. The mod keeps copies of it (see [Your save](#your-save)).

## Invasions

With `AllowInvaders` on, other players can invade your world while you host. They need no password, even when your world has one, and they can come into a world that only your Steam friends can join (`FriendsOnly`) too. With `AllowInvaders = false` nobody invades you.

- An invader arrives at one of the game's own invasion points within 150 m of a co-op player, or else beside a co-op player picked at random.
- The invader and every co-op player who has been within 250 m of an invader in the last ten seconds are in the fight. The invader wins when all of these co-op players have fallen, and gets a Rune Arc for each of them. When the invader falls, the host and every guest get a Rune Arc (`InvasionRewards`). With several invaders in the world, one who falls watches the others until all of them have fallen or won.
- An invader has half of their flasks while they invade, as in the game's own invasions.
- Who falls in the fight watches the others until it is decided, as in a boss fight.
- **A fallen invader loses nothing.** They are back where they stood when the invasion began, with their runes, an active Rune Arc, health and flasks as they were. Arrows and other things they used stay used.
- Whoever is in the fight cannot travel by the map, and cannot rest in the first three minutes of the invasion. Players far away can do both.
- After three minutes, any co-op player can rest at a site of grace once they are out of combat, also one who was in the fight. That ends the invasion with nobody winning. A message says so a minute before, and again when it is possible. The Memory of Grace ends it at any time, except in free play.
- The host cannot close the world in the first three minutes of an invasion.
- Who fights a boss is safe from invaders. When everybody in the world is in a boss fight, the invader is sent home, and nobody can invade a world whose host fights a boss.
- For as long as your world is open to invaders, you and your guests find more items: +50 item discovery (`InvasionDiscoveryBonus`).
- An invader who uses the Baleful Eye Orb again is brought to another co-op player, up to three times in an invasion.
- An invader cannot ride, takes no treasure of the world and does no harm to its enemies and people.
- An invader's level may be at most 10% plus 20 levels above the strongest co-op player's (`InvaderLevelGap`). Weaker invaders are not limited. The search prefers worlds with a player near the invader's level.
- A world takes as many invaders at once as it has co-op players, plus one (`ExtraInvaders`), within `MaxPlayers`. After an invasion it takes no other for seven minutes (`InvasionCooldown`).

- **Taunting invaders**: a host who uses the Taunter's Tongue is found more often by those who look for a world, and may be invaded again at once after an invasion, until the host uses it again or closes the world.
- **Invading as a group**: a host who uses the Baleful Eye Orb leads the whole party, up to eight players, into another world as invaders. Your world stays open while one with room for all of you is looked for; an invasion of your own world comes first and calls the search off, and so does a second use of the orb. Then your world closes, everybody goes home and invades from there. Invaders can harm each other, also those of one group, so mind your swings. When it is over, your world opens again and the others come back into it by themselves, without the password.

Invading alone begins from your own world, with no session open. When no world can be invaded, a message says why: invaded recently, in a boss fight, full, or too low in level for you.

## World rules and duels

Co-op players cannot harm each other. In a session of your own, the host changes that with the **Ominous Tome**. Each use goes on to the next rule, and everybody reads which one holds:

1. Allies cannot harm each other. A world opens with this rule. The one you choose stays until you close the world, and an invasion with your whole group does not change it.
2. Allies can harm each other. Everything else stays as among friends.
3. The host stands against the guests.
4. Everyone stands against everyone.

Under the last two, those who stand against each other can also lock on to each other.

In **free play** there is no host's rule. There the Tome raises your own hand for a duel, and lowers it with the next use. Two players whose hands are raised can harm each other and nobody else can harm them, invaders aside.

## Free play

One world that anyone can drop into, with no password and nothing to lose: **nothing done there is saved**. When you are back on the title screen, your character and your world are as they were when you went in. That goes for the player who opened the world too.

- **Going in**: with *Who can join* on Free play, both the Hearth Bell and the Pilgrim's Lantern look for the free play world and join it. When none is open, use it once more within a minute and answer yes, and yours becomes the free play world: it starts as your own world is. The game saves once before it begins.
- **The rules are fixed**, whatever your settings say: always open to invaders, with no pause between invasions and no level limit; the default enemy scaling; +300 item discovery for everyone; spirit ashes; no achievements.
- **How many**: 64, whatever your `MaxPlayers` says. While the free play world is full, others can open a second one. Its players move over as soon as the older one has room for all of them.
- **Everyone travels alone**, also while an invader is near. With more than eight other players, not every travel is told. A rest still resets the world for everyone.
- **When the host leaves**, the world goes on: everyone is in their own world for a moment, then together again in the world of one of them. Until then nothing is saved either.
- **Going out**: the Vesper Crystal takes you to the title screen, at any time. *Quit Game* does it too while you are alone in the world. Load your character again to play on as usual.
- Invaders are visitors: their own games are saved as after any invasion.
- A crash, a power cut or closing the game in free play loses nothing: the save file itself is not written from the first moment to the last.

Settings changed in free play wait until you are back at the title screen. You cannot join a friend's world or invade out of free play, and nobody can be invited into it.

## Frame rate and loading

The game holds 60 frames a second and switches every display to 60 Hz in fullscreen. The page *Frame rate* of the settings, and `[FPSUnlock]` in the settings file, change that:

- **A higher frame rate**, or a lower one for a handheld such as the Steam Deck (`MaxFPS`): the settings page has steps of one or two frames from 30 to 90, and the INI takes any whole number from 30 to 1000. In fullscreen the game uses your display's fastest refresh rate (`FullscreenRefreshRate`). Vertical sync can be turned off (`VSync`). With it on, the frame rate cannot go above the display's refresh rate.
- **HDR in a window**: the game has HDR in fullscreen only, and sets it to off when you open its options in a window. Now it works in a borderless and an ordinary window too, as long as HDR is on in Windows for that display. The game's own *HDR* option turns it on and off.
- **Speed is not tied to the frame rate**: the game measures its steps itself. What it counts in frames instead is put right, by the frame rate that your PC really holds:
  - Above 60 frames a second, the barrels thrown by the Warhawks of Stormveil leave their claws again (they stayed there above about 70), and enemies that can parry do so no more often than at 60. Enemies far away or out of sight, which the game moves only now and then, take steps as long as at 60.
  - Above and below 60, for example at 40 on a handheld: a quick turn of the stick stops your run as it does at 60, no more and no less often; enemies stand aside for each other for as long, and turn as quickly; a body goes limp in the same time; and the longer waits in the game's scripts, most of them in the Land of Shadow, take the same time.
- **Players in a session can have different frame rates.**
- **Faster loads** (`FasterLoads`): behind a loading screen the game loads at full speed. By itself it does so by one step a frame and at the lowest priority, so that a busy PC or a low frame rate makes loads longer.
- **A rare crash of the game's own at the start is mended**: at every start the game reads on past the end of one of its files in memory. Now and then it also wrote there, and could crash. It stops at the end now.
- **A crash at a high frame rate is mended**: from about 115 frames a second, a fight with an opponent who fights like a player, such as an invader, could end the game without a message, because the memory of the enemies' scripts ran full.
- **A crash of the game's own as it closes is mended**: with the Shadow of the Erdtree DLC the game could end with an error after everything was saved.
- **No logos at the start** (`SkipIntro`): the game goes straight to its title screen, at the start and when you return to it.
- **Field of view** and **game speed**, in percent. Game speed counts only while you play alone.
- **Rune Arcs from golden-eyed enemies** (`GoldenEyesRuneArc`): some enemies' eyes glow gold, and they give five times the runes. With the mod such an enemy may also drop a Rune Arc, beside what it drops anyway. The chance is 50% at 100 item discovery, 60% at 150, 67% at 200 and 80% at 400. In a session every co-op player near the enemy has a chance of their own, by their own item discovery and setting; an invader has none. Golden eyes are rare: about half of all enemies can have them, most of those with a chance of 1 in 200 and some with 1 in 100, thrown anew each time the enemies come back. This has not been tried in the game yet.

## Settings

The settings are in `PrepareToCoop\ER-Prepare-to-Coop.ini`, and most of them also on the settings page in the game. The page writes what you change into the file. As host, your settings decide for the session.

**The settings page**: F1, or Y on a controller in the pause menu and on the title menu. What applies at once and what waits for the end of the session is said below each setting.

A value the mod cannot use (a number out of range, a slip of the pen, nothing at all) does not stop it: it takes the nearest one that works, or the default, and says so in the log. `PrepareToCoop` alone is stricter.

**`[PrepareToCoop]`**

| Key | Default | What it does |
| --- | --- | --- |
| `PrepareToCoop` | `true` | The co-op on or off. `false`: the game that `PrepareToCoop-ER.exe` starts runs without the co-op, still cut off from FromSoftware's servers and on the co-op's save. Anything else counts as a mistake: the co-op stays off and a box says so. |
| `Password` | empty | Players with the same password find each other. Write it as it is, without quotes; only `#` cannot be in it. Empty: see `FriendsOnly` and `FreePlay`. |
| `FriendsOnly` | `false` | With no password. `true`: only your Steam friends and the players you invite can join your world. Invaders are another matter: `AllowInvaders`. `false`: see `FreePlay`. |
| `FreePlay` | `false` | With no password and `FriendsOnly = false`. `false`: an open world of your own, for any player without a password, where everything is saved. `true`: free play, the one world for everyone where nothing is saved (see [Free play](#free-play)). |
| `MaxPlayers` | `64` | How many players a session holds, the host, the guests and the invaders together: 2 to 64. The host's number counts, and the settings page changes it in the running game. |
| `AllowInvaders` | `true` | Others may invade your session. This alone decides: neither a password nor `FriendsOnly` keeps them out. `false`: nobody invades you. The free play world is always open to invaders. |
| `ExtraInvaders` | `1` | How many invaders your world takes at once: as many as its co-op players plus this many. 1 is the least. |
| `InvasionCooldown` | `7` | Minutes after an invasion before another invader can come in: 0 to 10, fractions allowed (`1.5` is 90 seconds). |
| `InvaderLevelGap` | `20` | How strong an invader may be: at most 10% plus this many levels above the strongest co-op player in your world. 20 is the least; `off`: no limit. |
| `InvasionRewards` | `true` | Rune Arcs for the side that wins an invasion: to an invader one for each co-op player defeated, to the host and every guest one for each invader who falls. Each player's own choice. |
| `InvasionDiscoveryBonus` | `true` | As host: +50 item discovery for you and your guests while your world is open to invaders. `false`: no bonus. The free play world always has +300. |
| `FriendsJoin` | `true` | As host: your Steam friends, and the Steam friends of the players in your world, join without its password. `false`: friends need it too. Players you invite come in either way. |
| `SpiritAshes` | `true` | As host: you and your guests can summon spirit ashes at a rebirth monument. `false`: nobody can in your world. |
| `DeathDebuffs` | `true` | Each of your deaths in a session gives you a Crimson Blossom, which takes a tenth of your maximum HP, up to five of them, until someone rests at a site of grace. `false`: none for your deaths. The Death Knell's price is one whatever this says. |
| `WarpEffects` | `true` | A golden light and the sound of a summoning where another player appears after a travel, and a short one where they left. `false`: neither. For your screen only. |
| `SmoothPlayers` | `true` | The other players are animated in every frame. `false`: when your game is slow, or a crowd is near, they are animated less often and seem to slide, as in the game itself. That saves a little performance. For your screen only. |
| `OverheadPlayerDisplay` | `4` | What stands beside another player's name, over their head and in the list at the left: `0` nothing more, `1` ping, `2` level, `3` deaths, `4` level and ping, `5` level, ping and "lerp" (how far behind its newest update your game draws their character, in milliseconds). The ping is your own round trip to that player. |
| `NetworkTickRate` | `60` | How many times a second the games of a session tell each other where the players and the enemies are: 15 (the game's own rate) to 60. The host's setting holds for everyone. 30 for someone with a slow upload. |
| `NetworkSmoothing` | `33` | Above the game's own rate: how many milliseconds the others' characters, and the enemies that their games move, stay behind their updates, 0 to 200. A margin for updates that come late. With `DynamicSmoothing` only where each starts. |
| `DynamicSmoothing` | `true` | That margin follows each player's connection by itself, from 25 to 200 ms. `false`: `NetworkSmoothing` for everyone. |
| `EnemyHealthScaling`, `EnemyDamageScaling`, `EnemyPostureScaling` | `80`, `0`, `40` | Ordinary enemies: health, damage and stance for each extra co-op player, in percent, 0 to 1000. |
| `BossHealthScaling`, `BossDamageScaling`, `BossPostureScaling` | `140`, `0`, `40` | The same for bosses. |
| `VicinityScaling` | `true` | Each enemy is scaled for the co-op players near it. An enemy keeps its share of health when its scaling changes. `false`: every enemy is scaled for the whole session. |

**`[PrepareToCoopDetails]`**

| Key | Default | What it does |
| --- | --- | --- |
| `CoopHotkeys` | `true` | Ctrl+F1 to Ctrl+F4 for host, join, leave and invade. |
| `ShowActivity` | `true` | The settings page shows how many are playing now. Your game says that it is running, and while your world is open to others it tells the [activity page](https://zors.dev/ptc/er/) about it, without names (see "Who is playing" above). `false`: nothing is asked and nothing is sent. |
| `ShowFriends` | `true` | The settings page lists your Steam friends who are playing, and your game tells your Steam friends that you play. `false`: nothing is told, read or listed. |
| `FriendsSeeWhere` | `true` | Your Steam friends also see your last site of grace and how many players are in your world. |
| `SaveFileExtension` | `ptc` | The co-op's save file is `ER0000` with this ending. The endings of the normal game's save and of Yui's mod are not taken; `ptc` is used then. |
| `CheckForUpdates` | `true` | At each start the mod asks GitHub's page of its releases whether a newer version is out, and says so on the title screen. Nothing is downloaded. `false`: nobody is asked. |
| `UploadLogs`, `UploadLogsTo`, `UploadLogsName` | `false`, empty, empty | Send the game's log to the mod's developer, only when the developer asks you to and gives you an address (see [Help, logs and bug reports](#help-logs-and-bug-reports)). |

**`[FPSUnlock]`**

| Key | Default | What it does |
| --- | --- | --- |
| `MaxFPS` | `120` | The highest frame rate the game runs at, 30 to 1000. Keep it a little below what your PC holds in busy places, and below your display's refresh rate. |
| `FullscreenRefreshRate` | `0` | In fullscreen. `0`: your display's fastest rate at the game's resolution. A number: that many Hz. `-1`: the game's own 60 Hz. |
| `VSync` | `true` | Each frame waits for the display, so that no picture is torn. `false`: no wait. |
| `FasterLoads` | `true` | Loading screens end sooner. `MaxFPS` and `VSync` do not count while one is up. |
| `SkipIntro` | `true` | The game starts straight at its title screen, without the logos before it. |
| `FieldOfView` | `100` | How wide the camera sees, in percent of the game's own, 50 to 200. |
| `GameSpeed` | `100` | How fast the game runs, in percent, 10 to 500. Only while you play alone. |
| `DistantAnimations` | `game` | Distant characters, and some near ones in a crowd, are not animated in every frame: in every 2nd, 5th or 30th. `game`: as it is. `more`: three times as many are animated in every frame, and twice as far away. `all`: everyone is. Both cost some performance. |
| `GoldenEyesRuneArc` | `true` | An enemy whose eyes glow gold may also drop a Rune Arc. Each player's own choice. |

**`[Settings]`**

| Key | Default | What it does |
| --- | --- | --- |
| `SettingsMenu` | `true` | The settings page in the game. |
| `SettingsMenuKey` | `F1` | The key that opens it: `F1` to `F12`, or `none`. |
| `Language` | `auto` | The language of the settings page: `auto`, or a language's name in English (see [Languages](#languages)). |

## Controller and keyboard

- **Y on the title menu opens the settings page**: a line at the bottom of the screen says so.
- **Y in the pause menu opens it too** while the cursor is on the list of commands (Equipment, Inventory and so on). A line at the bottom of the screen says so, and names F1 instead when you last used the keyboard. In the pouch and the gestures, where the game uses Y itself, and in every other menu, Y stays the game's.
- **On the page**: D-pad up/down chooses, left/right changes, A presses a line, LB/RB changes the page, B closes. On the keyboard: the arrow keys, Enter, Page Up/Page Down, Esc. The game gets none of these presses.
- **PlayStation and other controllers** work through Steam Input. The line on the screen still says Y: on a PlayStation controller that is the triangle. A controller that is not an Xbox-type one and that the game sees without Steam Input does not open the page. F1 does.

## Languages

The mod's own texts (its messages, items and settings page) follow the game's language: French, German, Italian, Spanish (Spain and Latin America), Brazilian Portuguese, Polish, Russian, Japanese, Korean, Traditional and Simplified Chinese, and English for anything else, Arabic and Thai included. Names from the game use its official words in each language. `Language` names another language for the settings page. What the game itself draws, its message line and item texts, stays in the game's language, because its font has no letters for most others. The settings file, the log and the message boxes at the start are in English.

To correct a translation, put a text file `Translations\<language>.txt` into the `PrepareToCoop` folder, named `fr`, `de`, `it`, `es`, `es-419`, `pt-BR`, `pl`, `ru`, `ja`, `ko`, `zh-TW` or `zh-CN`. It holds pairs of lines, saved as UTF-8: `> ` and the English text, then `= ` and the translation.

## Linux and Steam Deck

1. Unpack the download into the game's `Game` folder, as on Windows. `launch_elden_ring.sh` goes there too, beside `eldenring.exe`. (In Steam: right-click Elden Ring, *Manage*, *Browse local files*.)
2. In Steam, open Elden Ring's *Properties*, *General*, and put this line into *Launch Options*:

   `/bin/bash ./launch_elden_ring.sh %command%`

3. Press *Play*. A small window asks what to start:

| Button | What starts |
| --- | --- |
| **A** | Prepare to Co-op |
| **X** | Another co-op mod, if it is installed (`ersc_launcher.exe`). With the Elden Ring FPS Unlock, if that is installed |
| **Y** | The normal game without Easy Anti-Cheat, offline. With the Elden Ring FPS Unlock, if it is installed |
| **B** | The normal game with Easy Anti-Cheat, online |

It works in Game Mode and on the desktop, with the controller, the touchscreen, a mouse or a keyboard. This is needed once: the line stays through updates of the game and of the mod. As long as Prepare to Co-op has no characters of its own, the window also offers to start with a copy of those you have. Without the script the line has to be replaced or taken out again, or the game does not start.

A guest has played sessions from a Steam Deck, at about 40 frames a second; more has not been tested. The title screen of Prepare to Co-op says *OFFLINE*, and the settings page opens with **Y** in the pause menu and on the title menu.

## Other mods

- Not together with another co-op mod for Elden Ring. Use one at a time.
- Mods that change the game's data (new areas, enemies, weapons, items) and mod loaders have not been tested with it. Every player in a session needs the same data: the mod compares it at the join and refuses a game that differs. Another mod's DLL in the game's folder (such as `dinput8.dll` with a `mods` folder) is loaded into this start too; the log names each one. Take out those that change the frame rate, the field of view, pausing or the loss of runes: they change what this mod changes.
- **The [Elden Ring FPS Unlock](https://www.nexusmods.com/eldenring/mods/12145) can be installed at the same time**, which differs from Dark Souls and Dark Souls III. Each of the two has its own start program and its own folder, and only the one you start is loaded. You do not need it for the co-op, which has all of it built in. It is for your normal characters: `ER-FPS-Unlock.exe` starts them offline with a higher frame rate, and `PrepareToCoop-ER.exe` starts the co-op with its own save.
- Do not use another frame rate unlocker beside this mod: both would change the same places in the game. Set it here instead, or leave these keys as the game has them (`MaxFPS = 60`, `FullscreenRefreshRate = -1`).

## Known limits

- **Six names.** The game's interface has six name tags with health bars. With more in a session the six nearest players have them. With six players a character of the game who is summoned from a sign has none.
- **Miquella's Needle** cannot be used in a session, because it changes your own journey: play alone to use it. Its description says so too.
- **Messages, bloodstains and phantoms of other players** are not shown, and there are no summoning pools and no colosseums. They come from FromSoftware's servers, which the game does not reach here.
- **The Bloody Mary**, with which each death makes the enemies hardier in the other editions, does not exist in this one.

## Help, logs and bug reports

- **The co-op cannot be started, or a box says that it is off**: the box says why. Most often the game has been updated, and the mod needs a new version too.
- **No session is found**: the password has to be the same in both games, letter for letter, and the two versions of the mod have to fit each other: best the newest for both. The message on the screen says what does not fit, where the mod knows it.
- **"Steam emulator detected"**: the game's own `steam_api64.dll` has been replaced. Other players cannot be reached then.
- **"Elden Ring is already running"**: an earlier copy of the game hangs. End `eldenring.exe` in the Task Manager and start again.

The mod writes `PrepareToCoop\ER-Prepare-to-Coop.log`; the log of the run before is `ER-Prepare-to-Coop.log.prev`. Its first lines say whether the cut-off from FromSoftware's servers is in place, and a line with `Prepare to Co-op is OFF` says why the co-op did not start. A crash leaves `ER-Prepare-to-Coop-crash.dmp`. A second start while the game still runs has its own log, `ER-Prepare-to-Coop-second.log`.

Send the logs of every player in the session with a report, the time it happened, and the `.dmp` file when there is one. The log shows a player by a short number instead of the Steam name, but it holds the names of your characters and of those you met, the game folder's path and your PC's name: think of that before you post one in public. Nothing is sent by itself: only if the developer asks you to and gives you an address do you set `UploadLogs = true` and that address as `UploadLogsTo` in the INI. The log then goes there each time the game closes, filed under `UploadLogsName` (empty: your PC's name). What was written before you turned it on is never sent.

## Build

Windows, with Visual Studio 2022 (MSVC) and git, in the source's folder:

```
git submodule update --init
build_er.bat release
```

This makes `build\er\PrepareToCoop-ER.exe` and the folder `build\er\PrepareToCoop` with `er_prepare_to_coop.dll` and `ER-Prepare-to-Coop.ini`. The first line fetches the FPS Unlock's source, whose shared files this mod uses. The build fetches dearxan's release library once, pinned and checked against its SHA-256; everything else is in the source. `build_er.bat` without `release` makes a test build, with a remote control for tests: it is not meant for play.

## Credits

- Yui, for the co-op mods this one is inspired by.
- [dearxan](https://github.com/tremwil/dearxan) by William Tremblay (tremwil) (MIT or Apache 2.0), which switches off the game's Arxan. Its release library is built into `er_prepare_to_coop.dll`, with the Rust crates and the Rust standard library compiled into it.
- [SafetyHook](https://github.com/cursey/safetyhook) by cursey (Boost Software License), and [Zydis](https://github.com/zyantific/zydis) by Florian Bernd, Joel Höner and contributors (MIT), built into `er_prepare_to_coop.dll`.
- uberhalit, whose *Elden Ring FPS Unlocker and More* (MIT) showed where the game keeps its frame time, its fullscreen refresh rate, its field of view and its speed. The code here is our own.
- The FPS Unlock for Dark Souls 1 (MIT), whose settings page, log and translation code this mod shares.

## License

Prepare to Co-op is free software under the GNU General Public License, version 3 or later (`LICENSE.txt`), with an additional permission that allows it to be combined with the game and its libraries (`NOTICE.md`). Anyone who distributes it, or a mod that includes it, must make the complete source of what they distribute available under the same license. The source of each release is published where the mod is downloaded.

The parts by others keep their own licenses: see `NOTICE.md` and the license files in the download.

Elden Ring is a trademark of Bandai Namco Entertainment Inc. This mod is not affiliated with or endorsed by Bandai Namco Entertainment or FromSoftware.
