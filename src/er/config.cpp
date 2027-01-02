// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "config.h"

#include "fpsu_buildcfg.h"  // FPSU_DIAGNOSTICS: the hidden test keys, and those that would take a guard out
#include "settings.h"       // the host's INI reader (src/er/settings.h)

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

// The mod's switch (settings.h, IniSwitch) as the config has it, with the box's words for what is wrong with it.
void take_switch(const IniSwitch& s, CoopConfig* c) {
    const std::string ini = "ER-Prepare-to-Coop.ini";
    const std::string put_back = "put the " + ini + " of the mod's download into the PrepareToCoop folder, set your "
                                 "Password in it and start the co-op again";
    c->enabled = s.on;
    if (s.state == IniState::missing) {
        c->ini_problem = ini + " is not in the PrepareToCoop folder, so the mod has no settings to start with";
        c->ini_fix = put_back;
    } else if (s.state == IniState::unreadable) {
        c->ini_problem = "Windows could not read " + ini + " (error " + std::to_string(s.error) + ")";
        c->ini_fix = "close any program that has " + ini + " open and start the co-op again. If that does not help, " +
                     put_back;
    } else if (s.state == IniState::empty) {
        c->ini_problem = ini + " holds no settings (it is empty or damaged)";
        c->ini_fix = put_back;
    } else if (!s.understood && s.said.empty()) {
        c->ini_problem = ini + " says PrepareToCoop more than once, with true and with false";
        c->ini_fix = "leave one line of them in " + ini + ", PrepareToCoop = true, save it and start the co-op again";
    } else if (!s.understood) {
        std::string said = s.said;
        if (said.size() > 60) {
            size_t n = 60;
            while (n && (static_cast<unsigned char>(said[n]) & 0xC0) == 0x80) --n;  // whole UTF-8 characters
            said = said.substr(0, n) + "...";
        }
        for (char& ch : said) {
            if (static_cast<unsigned char>(ch) < 0x20) ch = ' ';
        }
        c->ini_problem = ini + " says \"" + said + "\", which is neither PrepareToCoop = true nor PrepareToCoop = false";
        c->ini_fix = "write PrepareToCoop = true in " + ini + ", save it and start the co-op again";
    }
}

}  // namespace

CoopConfig coop_config_load(const wchar_t* dll_path) {
    CoopConfig c;
    // The shipped INI's keys through inivalue.h: what cannot stand is put right and noted, never a refusal. A key given
    // twice: the last line counts, and one that says nothing usable leaves what the first said.
    settings_read_keys(dll_path, [&c](const std::string& key, const std::string& val) {
        const auto flag = [&](const char* name, bool now) { return inivalue::yes_no(name, val, now, &c.ini_notes); };
        const auto whole = [&](const char* name, const inivalue::Range& r, int now) {
            return inivalue::whole(name, val, r, now, &c.ini_notes);
        };
        if (key == "password" || key == "cooppassword") {
            inivalue::text("Password", val, c.password, sizeof(c.password), &c.ini_notes);
        } else if (key == "steamappid") {
            // Diagnostics builds only: under another app the ownership check (coop/ownership.h) asks about that one.
            if (FPSU_DIAGNOSTICS) c.app_id = std::atoi(val.c_str());
        } else if (key == "allowinvaders") {
            c.allow_invaders = flag("AllowInvaders", c.allow_invaders);
        } else if (key == "invasionrewards") {
            c.invasion_rewards = flag("InvasionRewards", c.invasion_rewards);
        } else if (key == "invasiondiscoverybonus") {
            c.invasion_bonus = flag("InvasionDiscoveryBonus", c.invasion_bonus);
        } else if (key == "invasioncooldown") {
            // Minutes, fractions allowed (1.5 = 90 s), 0 to 10.
            c.invasion_cooldown_s = inivalue::cooldown_s("InvasionCooldown", val, c.invasion_cooldown_s, &c.ini_notes);
        } else if (key == "invaderlevelgap") {
            // 10% plus this many levels above the world's strongest co-op player; 20 at the least, off: none.
            c.invader_level_gap = inivalue::level_gap("InvaderLevelGap", val, &c.ini_notes);
        } else if (key == "extrainvaders") {
            c.extra_invaders = whole("ExtraInvaders", inivalue::kExtraInvaders, c.extra_invaders);
        } else if (key == "maxplayers") {
            c.max_players = whole("MaxPlayers", inivalue::kPlayers, c.max_players);
        } else if (key == "freeplay") {
            c.free_play = flag("FreePlay", false);  // in doubt a world that saves
        } else if (key == "lastpassword") {
            std::strncpy(c.last_password, val.c_str(), sizeof(c.last_password) - 1);
        } else if (key == "showactivity") {
            c.show_activity = flag("ShowActivity", c.show_activity);
        } else if (key == "testactivity") {
            if (FPSU_DIAGNOSTICS) c.test_activity = settings_parse_bool(val);
        } else if (key == "showfriends") {
            c.show_friends = flag("ShowFriends", c.show_friends);
        } else if (key == "friendsseewhere") {
            c.friends_see_where = flag("FriendsSeeWhere", c.friends_see_where);
        } else if (key == "friendsjoin") {
            c.friends_join = flag("FriendsJoin", c.friends_join);
        } else if (key == "friendsonly") {
            c.friends_only = flag("FriendsOnly", true);  // in doubt the closed world, not the open one
        } else if (key == "spiritashes") {
            c.spirit_ashes = flag("SpiritAshes", c.spirit_ashes);
        } else if (key == "warpeffects") {
            c.warp_effects = flag("WarpEffects", c.warp_effects);
        } else if (key == "smoothplayers") {
            c.smooth_players = flag("SmoothPlayers", c.smooth_players);
        } else if (key == "jollycooperation") {
            c.jolly_cooperation = flag("JollyCooperation", c.jolly_cooperation);
        } else if (key == "deathdebuffs") {
            c.death_debuffs = flag("DeathDebuffs", c.death_debuffs);
        } else if (key == "overheadplayerdisplay") {
            c.overhead_display = whole("OverheadPlayerDisplay", inivalue::kOverhead, c.overhead_display);
        } else if (key == "networktickrate") {
            c.net_rate = whole("NetworkTickRate", inivalue::kTickRate, c.net_rate);
        } else if (key == "networksmoothing") {
            c.net_smoothing_ms = whole("NetworkSmoothing", inivalue::kSmoothing, c.net_smoothing_ms);
        } else if (key == "dynamicsmoothing") {
            c.dynamic_smoothing = flag("DynamicSmoothing", c.dynamic_smoothing);
        } else if (key == "vicinityscaling") {
            c.vicinity_scaling = flag("VicinityScaling", c.vicinity_scaling);
        } else if (key == "enemyhealthscaling") {
            c.enemy_health = whole("EnemyHealthScaling", inivalue::kScaling, c.enemy_health);
        } else if (key == "enemydamagescaling") {
            c.enemy_damage = whole("EnemyDamageScaling", inivalue::kScaling, c.enemy_damage);
        } else if (key == "enemyposturescaling") {
            c.enemy_posture = whole("EnemyPostureScaling", inivalue::kScaling, c.enemy_posture);
        } else if (key == "bosshealthscaling") {
            c.boss_health = whole("BossHealthScaling", inivalue::kScaling, c.boss_health);
        } else if (key == "bossdamagescaling") {
            c.boss_damage = whole("BossDamageScaling", inivalue::kScaling, c.boss_damage);
        } else if (key == "bossposturescaling") {
            c.boss_posture = whole("BossPostureScaling", inivalue::kScaling, c.boss_posture);
        } else if (key == "savefileextension") {
            const std::string ext = inivalue::extension("SaveFileExtension", val, c.save_extension, &c.ini_notes);
            std::memset(c.save_extension, 0, sizeof(c.save_extension));
            std::strncpy(c.save_extension, ext.c_str(), sizeof(c.save_extension) - 1);
        } else if (key == "coophotkeys") {
            c.hotkeys = flag("CoopHotkeys", c.hotkeys);
        } else if (key == "checkforupdates") {
            c.check_updates = flag("CheckForUpdates", c.check_updates);
        } else if (key == "uploadlogs") {
            // In doubt nothing is sent, and the note does not show what stood there: it may be the address with its password.
            inivalue::Notes slip;
            c.upload_logs = inivalue::yes_no("UploadLogs", val, false, &slip);
            if (!slip.empty()) c.ini_notes.push_back(std::string("UploadLogs is neither true nor false: ") + (c.upload_logs ? "true" : "false") + " is used");
        } else if (key == "uploadlogsto") {
            strncpy_s(c.upload_logs_to, val.c_str(), _TRUNCATE);
        } else if (key == "uploadlogsname") {
            strncpy_s(c.upload_logs_name, val.c_str(), _TRUNCATE);
        } else if (key == "testprotocol") {
            if (FPSU_DIAGNOSTICS) c.test_protocol = std::atoi(val.c_str());
        } else if (key == "testversion") {
            if (FPSU_DIAGNOSTICS) std::strncpy(c.test_version, val.c_str(), sizeof(c.test_version) - 1);
        } else if (key == "freeplayrealm") {
            if (FPSU_DIAGNOSTICS) strncpy_s(c.free_realm, val.c_str(), _TRUNCATE);
        } else if (key == "remotecontrol") {
            if (FPSU_DIAGNOSTICS) c.remote_control = settings_parse_bool(val);  // (the shell's: settings.cpp)
        } else if (key == "socketguard") {
            if (FPSU_DIAGNOSTICS) c.socket_guard = settings_parse_bool(val);
        } else if (key == "teststage") {
            c.test_stage = std::atoi(val.c_str());
        } else if (key == "testloginattempt") {
            c.test_login_attempt = settings_parse_bool(val);
        } else if (key == "testfailpatch") {
            if (FPSU_DIAGNOSTICS) c.test_fail_patch = std::atoi(val.c_str());
        } else if (key == "testdrawroom") {
            if (FPSU_DIAGNOSTICS) c.test_draw_room = std::atoi(val.c_str());
        } else if (key == "testdrawtargets") {
            if (FPSU_DIAGNOSTICS) c.test_draw_targets = std::atoi(val.c_str());
        } else if (key == "testlayer1") {
            c.test_layer1 = settings_parse_bool(val);
        } else if (key == "testputback") {
            c.test_put_back = settings_parse_bool(val);
        } else if (key == "testscalingplayers") {
            c.test_scaling_players = std::atoi(val.c_str());
        } else if (key == "testspiritsseen") {
            c.test_spirits_seen = settings_parse_bool(val);
        } else if (key == "testlanguage") {
            c.test_language = std::atoi(val.c_str());
        } else if (key == "testnoachievements") {
            c.test_no_achievements = settings_parse_bool(val);
        } else if (key == "testnohomewrites") {
            c.test_no_home_writes = settings_parse_bool(val);
        } else if (key == "testimport") {
            strncpy_s(c.test_import, val.c_str(), _TRUNCATE);
        } else if (key == "testclosegame") {
            strncpy_s(c.test_close_game, val.c_str(), _TRUNCATE);
        } else if (key == "testgraphicsconfig") {
            strncpy_s(c.test_graphics_config, val.c_str(), _TRUNCATE);
        } else if (key == "testfulldump") {
            strncpy_s(c.test_full_dump, val.c_str(), _TRUNCATE);
        } else if (key == "testexitdlc") {
            c.test_exit_dlc = settings_parse_bool(val);
        } else if (key == "testkeepoffcpus") {
            c.test_keep_off_cpus = std::strtoull(val.c_str(), nullptr, 16);
        } else if (key == "dumpimage") {
            strncpy_s(c.dump_image, val.c_str(), _TRUNCATE);
        } else if (key == "testrefusal") {
            for (size_t i = 0; i < val.size() && i + 1 < sizeof(c.test_refusal); ++i) {
                c.test_refusal[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(val[i])));
            }
        }
    });
    IniSwitch mod = settings_read_switch(dll_path, "preparetocoop", "seamlesscoop");
    if (FPSU_DIAGNOSTICS && std::strcmp(c.test_refusal, "noini") == 0) mod.state = IniState::missing;
    if (FPSU_DIAGNOSTICS && std::strcmp(c.test_refusal, "badvalue") == 0) {
        mod.understood = false;
        mod.said = "PrepareToCoop = maybe";
    }
    take_switch(mod, &c);
    return c;
}
