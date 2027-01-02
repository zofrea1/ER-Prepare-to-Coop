// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: the twin of src/ds3/config.h. The settings live in ER-Prepare-to-Coop.ini beside the DLL (the PrepareToCoop
// folder); this reads them through the host's INI reader (settings_read_keys, src/er/settings.h). Section headers carry no
// meaning.
// Only the keys that do something here are read. Keys of the other editions whose feature Elden Ring does not have, or not
// yet (covenants, bonfires, death debuffs, the network rate ...), are not: whoever ports one adds its key here and to
// tools/make_ini_er.ps1. tools/ini_keys_er.py compares the two at every build and in the tests.

#include "inivalue.h"

#include <string>

struct CoopConfig {
    // PrepareToCoop. Elden Ring (as Dark Souls III): on unless the INI says 0, false, no or off in so many words (coop_config_load).
    // An INI that is missing or cannot be understood leaves it on with ini_problem set (one sentence for the box, no
    // full stop; ini_fix: what the player does): the guards go in and the co-op does not start (extension.cpp, D42).
    bool enabled = false;
    std::string ini_problem;
    std::string ini_fix;
    // The INI values that could not be taken as they stand, one line for the log each (inivalue.h).
    inivalue::Notes ini_notes;
    // Players with the same password find each other.
    char password[64] = {};
    // Steam app id the game runs as: 0, the game's own (1245620). Its DLC ownership is asked of Steam under that app and is
    // never answered by the co-op. The key SteamAppId is read in diagnostics builds only (the ownership check would ask
    // about the other app).
    int app_id = 0;
    // Hidden key SocketGuard (diagnostics builds only; coop/cutoff.h, 1c): the game's own connections and datagrams are
    // refused whatever their address. false: they are only watched (each a CUT-OFF LEAK line).
    bool socket_guard = true;
    // Others may invade our world.
    bool allow_invaders = true;
    // Rune Arcs for the side that wins an invasion (an invader: one for each co-op player defeated; else each co-op player
    // one for each invader who fell). Each player's own setting, for what they get themselves.
    bool invasion_rewards = true;
    // Host: +50 item discovery for itself and its co-op guests while its world is open to invaders (InvasionDiscoveryBonus).
    bool invasion_bonus = true;
    // Host: after an invasion of the world ends, no other invader comes in for this long (InvasionCooldown, in minutes
    // in the INI: 0 to 10).
    int invasion_cooldown_s = 420;
    // Host: the level limit (InvaderLevelGap; src/shared/levelcap.h): an invader's level may be at most 10% plus this many
    // levels above the world's strongest co-op player (20 at the least; -1, off: no limit).
    int invader_level_gap = 20;
    // Host: the world takes at most its co-op players (the host and the guests) plus this many invaders at once
    // (ExtraInvaders; 1 at the least, so never fewer than N + 1), as far as MaxPlayers leaves room.
    int extra_invaders = 1;
    // Players in a session, the host and every guest and invader together: 2 to 64. Above six, the game's own number, room is made when
    // the game starts (coop/players.h). Summoned characters and spirit ashes do not count.
    int max_players = 64;
    // Free play (docs/FREE-PLAY.md): with no Password, the ways into a world lead to the free play world, one for all, where
    // nothing is saved. Without its vault (coop/freeplay.h) no world is opened or joined then: one that should save nothing
    // must not become one that saves.
    bool free_play = false;
    // The settings page's "Who can join": the password put by when the row leaves "Password" (LastPassword; written by the
    // page, not in the shipped INI), for when it comes back.
    char last_password[64] = {};
    // Steam friends (coop/friends.h). ShowFriends: the Co-op settings list the Steam friends who are playing, and our own
    // friends see that we play and whether our world is open. FriendsSeeWhere: they also see our last grace and how many
    // are in our world (both on by default: the user's decision, 2026-12-23). FriendsJoin: as host, our Steam friends come
    // in without the password (needs ShowFriends).
    bool show_friends = true;
    bool friends_see_where = true;
    bool friends_join = true;
    // FriendsOnly: with no Password, the player's worlds are for their Steam friends and the players they invite
    // only ("Who can join": Friends only; coop.cpp), and the Pilgrim's Lantern joins a friend's world.
    bool friends_only = false;
    // Host: spirit ashes may be summoned in a co-op session (SpiritAshes; the user, 2026-12-23: on by default). The game
    // itself refuses them in any session (coop/spirits.h).
    bool spirit_ashes = true;
    // The light and the sound where another player comes from a travel, or has left for one (WarpEffects, coop/arrivals.h).
    bool warp_effects = true;
    // The other players are moved in every frame, however slow the game is (SmoothPlayers, coop/netrate.h, every_frame).
    bool smooth_players = true;
    // Two co-op players who make The Ring or Ring of Miquella together get the warmth of Blessing's Boon (JollyCooperation, coop/jolly.h).
    bool jolly_cooperation = true;
    // Each death in a session costs a Crimson Blossom, a tenth of the most health until a rest (DeathDebuffs, coop/blossoms.h).
    // Each player's own.
    bool death_debuffs = true;
    // What stands beside another player's name (OverheadPlayerDisplay, 0 to 5; coop/nameplate.h). Each player's own.
    int overhead_display = 4;
    // How often a second the session's games tell where everybody is (NetworkTickRate, 15, the game's own, to 60; the host's
    // holds for all, coop/sendrate.h), and how the others' characters are drawn between two updates (NetworkSmoothing, ms,
    // 0 to 200; DynamicSmoothing; each player's own, coop/netrate.h).
    int net_rate = 60;
    int net_smoothing_ms = 33;
    bool dynamic_smoothing = true;
    // Host: each enemy is scaled for the co-op players near it (coop/vicinity.h), not for everyone in the session.
    bool vicinity_scaling = true;
    // Host: enemy and boss scaling for each co-op player besides one, in percent, 0 to 1000 (coop/scaling.h).
    int enemy_health = 80;
    int enemy_damage = 0;
    int enemy_posture = 40;
    int boss_health = 140;
    int boss_damage = 0;
    int boss_posture = 40;
    // Co-op characters live in their own save file, ER0000.<extension>, so the normal ones stay apart (coop/savefile.h).
    // ER0000.co2 is the save of Yui's co-op mod.
    char save_extension[16] = "ptc";
    // Keyboard shortcuts as well as the co-op items (Ctrl+F1 host, Ctrl+F2 join, Ctrl+F3 leave, Ctrl+F4 invade).
    bool hotkeys = true;
    // Who is playing, in the Co-op settings, from the activity page zors.dev/ptc/er; and while our world is open to others, the
    // page is told of it (coop/activity.h: no name, no Steam id). false: nothing is asked and nothing is sent.
    bool show_activity = true;
    // Hidden key TestActivity (diagnostics builds only): a test machine's world is told to the page too.
    bool test_activity = false;
    // At each start, ask GitHub for the newest releases and say on the title screen when there is a newer one for Elden Ring
    // (coop/updates.h). Not in a diagnostics build.
    bool check_updates = true;
    // When the game closes, send its log to UploadLogsTo (https://user:password@host/folder/), into a folder named
    // UploadLogsName or after the PC (coop/logupload.h). Off by default, and nothing is sent without an address.
    bool upload_logs = false;
    char upload_logs_to[256] = {};
    char upload_logs_name[48] = {};
    // Hidden test keys (diagnostics builds only): TestProtocol / TestVersion make this game speak another co-op
    // protocol and report another version. TestProtocol shows the version mismatch notices between two copies of
    // one build; versions alone are not compared for now (session.cpp, kRequireSameVersion).
    int test_protocol = 0;
    char test_version[16] = {};
    // Hidden test key FreePlayRealm (diagnostics builds only): the games with the same word have a free play of their own, and
    // invade each other's worlds alone. A game with RemoteControl on opens and joins no free play world without one: a test
    // must never meet real players.
    char free_realm[32] = {};
    bool remote_control = false;
    // Hidden test key TestRefusal (diagnostics builds only, src/er/extension.cpp): the refusals that cannot be brought about
    // otherwise. "late": the co-op's install fails after its early hooks; "entry": dearxan's callback counts as not at the
    // game's entry point; "notowned" (coop/ownership.h); "version": the executable counts as another version
    // (coop/cutoff.h); "noini" and "badvalue": the INI counts as missing, or as saying PrepareToCoop = maybe. All of them
    // run as they would for a player, the box included.
    char test_refusal[16] = {};
    // Hidden key TestImport (diagnostics builds only, coop/firststart.h): the answer to the first start's question without its box
    // ("normal", "seamless", "fresh"), or "box": the box also in a run with RemoteControl, which else gets none.
    char test_import[16] = {};
    // Hidden test key TestStage (diagnostics builds only, src/er/extension.cpp): the first boots' ladder.
    // 1: the cut-off's layer 1 and the save guard (dearxan not started, nothing patched): not past the title, the login is
    // not blocked in the game's code; 2: and dearxan: the same; 3: every guard, both layers of the cut-off, dearxan and
    // the ownership check, but no hook of the co-op's; 0 (the default): everything.
    int test_stage = 0;
    // Hidden key TestLoginAttempt (diagnostics builds only, coop/cutoff.h): the game's own offline
    // switch is left out for the run, so the game tries to log in and the refusals under it are exercised.
    bool test_login_attempt = false;
    // Hidden key DumpImage (diagnostics builds only): a full path; the game's image is written there
    // from dearxan's callback (coop/imagedump.h), for the port's reverse engineering.
    char dump_image[260] = {};
    // Hidden keys TestLayer1 and TestPutBack (diagnostics builds only, coop/cutoff.h): the login server's
    // name is asked for against layer 1 (self_test), and one of layer 2's patches is undone once for the watch to put back.
    bool test_layer1 = false;
    bool test_put_back = false;
    // Hidden key TestFailPatch (diagnostics builds only, coop/players.h), with MaxPlayers above 6: the N-th change of the game's code
    // for more players fails, which must leave a game of six; -1: each fails once in turn, the game's code compared after each, and
    // then the room is made.
    int test_fail_patch = 0;
    // Hidden keys TestDrawRoom and TestDrawTargets (diagnostics builds only, coop/drawroom.h): how many MB the renderer keeps for what
    // it draws, and how many views of targets it can have; 160 and 1280: the game's own.
    int test_draw_room = 0, test_draw_targets = 0;
    // Hidden key TestCloseGame (diagnostics builds only, coop/cutoff.h): the cut-off's alarm is staged, "went-online" or
    // "patch-gone": the game is ended and the launcher says why.
    char test_close_game[16] = {};
    // Hidden key TestScalingPlayers (diagnostics builds only, coop/world.h): the enemy scaling acts as in
    // a session of that many co-op players (2..6), with no session: one game's test of the scaling rows. 0: off.
    int test_scaling_players = 0;
    // Hidden key TestSpiritsSeen (diagnostics builds only, coop/spirits.h): 0 turns off alone that the others see a
    // player's spirit ashes. Every player may still call its own.
    bool test_spirits_seen = true;
    // Hidden key TestLanguage (diagnostics builds only, gamelang_er.h): the run's text language by the
    // game's own number (4 German, 0 Japanese, 11 Russian ...), whatever Steam says. -1: the game's choice.
    int test_language = -1;
    // Hidden key TestGraphicsConfig (diagnostics builds only, coop/savefile.h): a full path; the game reads and writes that
    // file for its GraphicsConfig.xml in this run (the harness's windowed runs leave the player's settings alone).
    char test_graphics_config[260] = {};
    // Hidden key TestFullDump (diagnostics builds only, coop/fulldump.h): a folder; a crash writes the whole memory there.
    char test_full_dump[260] = {};
    // Hidden key TestExitDlc (diagnostics builds only, coop/exitdlc.h): false = the game closes as it does without us, which
    // may crash it.
    bool test_exit_dlc = true;
    // Hidden key TestKeepOffCpus (diagnostics builds only): a mask (hex) of logical processors the game is kept off from
    // its start on, for a test on a PC with a core that is known to be faulty. 0: Windows' own choice.
    unsigned long long test_keep_off_cpus = 0;
    // Hidden key TestNoAchievements (diagnostics builds only, coop/achievements.h): every achievement and
    // stat write of the run is logged and dropped before it reaches Steam, so a test never unlocks one on the account it
    // runs under. On in every run of a diagnostics build unless the INI says false; a release build has none of it.
    bool test_no_achievements = true;
    // Hidden key TestNoHomeWrites (every build, coop/takehome.h): nothing of a visit goes into a guest's own world; the
    // log says what would. For a test with a character that must stay as it is, and for a player whose save is in doubt.
    bool test_no_home_writes = false;
};

// Reads the keys from ER-Prepare-to-Coop.ini next to the DLL (any letter case; missing keys keep their defaults).
CoopConfig coop_config_load(const wchar_t* dll_path);
