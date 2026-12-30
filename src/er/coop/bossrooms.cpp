// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring: which bosses we are really fighting (bossrooms.h).
#include "bossrooms.h"

#include <algorithm>

namespace coop::bossrooms {

using teamlogic::Boss;
using teamlogic::Fight;

namespace {

// Read in the event files and the maps of 2.7.2.0. Every bar of a dungeon has a row, for the bar alone says nothing about the
// place of our player: the script that raises it waits until one player of the session stands in the room, and that wait's
// end goes to everybody who has the map loaded. The regions are the script's own. The first of a row mostly lies right
// behind the fog door (it begins 0.3 to 0.8 metres behind it, and is what the door's own script asks for whoever has come
// through), the second is where the first meeting begins. In the open world (m60, m61) the bosses with a fog door have a row
// too, and for the others kFieldNear holds. A name that is used in two maps has a row for each; one with more than two
// regions has two rows.
//
// The distances, in metres (the third column, and kFieldNear and kLeaves in bossrooms.h). In force from the first number,
// out again beyond the second.
//   the game's own    70 / 120   the one field boss whose script asks for a distance (event 2052400202)
//                     220 / -    Radahn (his event)
//   ours              70 / 120   the other bosses of the open world without a fog door, and those of the fields below the
//                                ground: the game's pair, used where the game itself asks for none
//                     120 / 170  Fortissax: his script names no place at all, and the dream's ground is one wide field
//                     - / 270    leaving Radahn: the same 50 metres farther out
constexpr Room kRooms[] = {
    // Stormveil
    {904750000, {10002800, 0}, 0},                 // Godrick the Grafted
    {902130000, {10002850, 0}, 0},                 // Margit, the Fell Omen
    {904690000, {10012800, 10012801}, 0},          // Grafted Scion
    // Leyndell
    {902130002, {11002800, 0}, 0},                 // Morgott, the Omen King
    {902130003, {11002800, 0}, 0},                 // ... his second part
    {904720002, {11002850, 0}, 0},                 // Godfrey's golden shade
    {904720000, {11052800, 11052801}, 0},          // Godfrey, First Elden Lord
    {904720001, {11052800, 0}, 0},                 // ... Hoarah Loux, his second part
    {132400, {11052850, 11052855}, 0},             // Sir Gideon Ofnir
    // below the ground
    {904650000, {12012800, 12012801}, 0},          // Dragonkin Soldier of Nokstella
    {904770000, {12022800, 12022801}, 0},          // the Valiant Gargoyles
    {904770001, {12022800, 12022801}, 0},          // ... the second of them
    {903320000, {12022850, 12022851}, 0},          // Mimic Tear
    {136100, {12032801, 0}, 0},                    // Fia's champions, one after the other
    {132500, {12032801, 0}, 0},
    {132900, {12032801, 0}, 0},
    {137000, {12032801, 0}, 0},
    {137100, {12032801, 0}, 0},
    {904510000, {0, 0}, 120},                      // Lichdragon Fortissax, in the dream: the script names no region
    {904620001, {12042800, 0}, 0},                 // Astel, Naturalborn of the Void
    {904800000, {12052800, 12052801}, 0},          // Mohg, Lord of Blood
    {904670000, {12082800, 0}, 0},                 // Ancestor Spirit
    {904670001, {12092800, 0}, 0},                 // Regal Ancestor Spirit
    // Farum Azula
    {902110000, {13002800, 0}, 0},                 // Beast Clergyman
    {902110001, {13002800, 13002815}, 0},          // ... Maliketh, the Black Blade
    {904520000, {13002831, 0}, 0},                 // Dragonlord Placidusax
    {903575000, {13002850, 13002851}, 0},          // Godskin Duo
    {903575000, {13002852, 13002853}, 0},
    // Raya Lucaria
    {902030000, {14002800, 14002801}, 0},          // Rennala
    {902030001, {14002800, 14002801}, 0},          // ... her second part
    {903181000, {14002850, 0}, 0},                 // Red Wolf of Radagon
    // the Haligtree
    {902120000, {15002800, 0}, 0},                 // Malenia
    {902120001, {15002800, 0}, 0},                 // ... her second part
    {903252000, {15002850, 15002851}, 0},          // Loretta, Knight of the Haligtree
    // Volcano Manor
    {904710000, {16002801, 0}, 0},                 // God-Devouring Serpent
    {904710001, {16002801, 0}, 0},                 // ... Rykard
    {903570000, {16002850, 0}, 0},                 // Godskin Noble
    {904470000, {16002860, 0}, 0},                 // the Abductor Virgins
    {904470001, {16002860, 0}, 0},                 // ... the second of them
    // the Hero's Grave of the start
    {904640000, {18002800, 0}, 0},                 // Ulcerated Tree Spirit
    {904311000, {18002850, 0}, 0},                 // Soldier of Godrick
    // the Erdtree
    {902190000, {19002130, 0}, 0},                 // Radagon: the whole ground of the fight, for the script's own region lies where nobody stands
    {902200000, {19002130, 19002815}, 0},          // ... the Elden Beast
    // Belurat, Enir-Ilim
    {905210000, {20002800, 20002801}, 0},          // Divine Beast Dancing Lion
    {905220000, {20012800, 0}, 0},                 // the last boss of the Land of Shadow
    {905220001, {20012800, 0}, 0},                 // ... its second part
    {141700, {20012850, 20012851}, 0},             // the allies of Needle Knight Leda
    {141800, {20012850, 20012851}, 0},
    {142500, {20012850, 20012851}, 0},
    // the Shadow Keep
    {905010000, {21002850, 21002851}, 0},          // Golden Hippopotamus
    {905130000, {21012800, 0}, 0},                 // Messmer
    {905130001, {21012800, 0}, 0},                 // ... his second part
    // the Stone Coffin
    {905020000, {22002802, 22002804}, 0},          // Putrescent Knight
    // Metyr's ruins
    {905200000, {25002800, 0}, 0},                 // Metyr, Mother of Fingers
    // Midra's Manse
    {905051000, {28002800, 0}, 0},                 // Midra, Lord of Frenzied Flame
    // catacombs
    {903664300, {30002800, 0}, 0},                 // Cemetery Shade
    {904260301, {30012800, 0}, 0},                 // Erdtree Burial Watchdog
    {904260301, {30022800, 0}, 0},                 // Erdtree Burial Watchdog
    {904140300, {30032800, 0}, 0},                 // Spiritcaller Snail
    {903400300, {30042800, 0}, 0},                 // Grave Warden Duelist
    {903664301, {30052800, 0}, 0},                 // Cemetery Shade
    {902100301, {30052855, 0}, 0},                 // Black Knife Assassin
    {904260302, {30062800, 0}, 0},                 // Erdtree Burial Watchdog
    {904260303, {30072800, 0}, 0},                 // Erdtree Burial Watchdog
    {907100300, {30082800, 0}, 0},                 // Ancient Hero of Zamor
    {903181300, {30092800, 0}, 0},                 // Red Wolf of the Champion
    {902500300, {30102800, 0}, 0},                 // Crucible Knight Ordovis
    {902500301, {30102800, 0}, 0},
    {902100300, {30112800, 0}, 0},                 // Black Knife Assassin
    {903460300, {30122800, 0}, 0},                 // Misbegotten Warrior
    {903700300, {30122800, 0}, 0},
    {903400301, {30132800, 0}, 0},                 // Grave Warden Duelist
    {904260304, {30142800, 0}, 0},                 // the Erdtree Burial Watchdogs
    {904260305, {30142800, 0}, 0},
    {903664301, {30152800, 0}, 0},                 // Cemetery Shade
    {904640300, {30162800, 0}, 0},                 // Putrid Tree Spirit
    {907100301, {30172800, 0}, 0},                 // Ancient Hero of Zamor
    {904640301, {30182800, 0}, 0},                 // Ulcerated Tree Spirit
    {903400302, {30192800, 0}, 0},                 // Putrid Grave Warden Duelist
    {903320300, {30202800, 0}, 0},                 // Stray Mimic Tear
    // caves
    {130900, {31002800, 0}, 0},                    // Patches
    {904630310, {31012800, 31012801}, 0},          // Runebear
    {904480311, {31022800, 0}, 0},                 // Miranda Blossom
    {903970310, {31032800, 0}, 0},                 // Beastman of Farum Azula
    {903800310, {31042800, 0}, 0},                 // Cleanrot Knight
    {904290310, {31052800, 31052801}, 0},          // Bloodhound Knight
    {903350310, {31062800, 0}, 0},                 // the Crystalians
    {903350311, {31062800, 0}, 0},
    {903810310, {31072800, 0}, 0},                 // the Kindred of Rot
    {903810311, {31072800, 0}, 0},
    {904130310, {31092800, 0}, 0},                 // Demi-Human Queen Margot
    {903970311, {31102805, 0}, 0},                 // the Beastmen of Farum Azula
    {903970312, {31102805, 0}, 0},
    {903350312, {31112800, 0}, 0},                 // the three Putrid Crystalians
    {903350313, {31112800, 0}, 0},
    {903350314, {31112800, 0}, 0},
    {903460310, {31122800, 0}, 0},                 // Misbegotten Crusader
    {904120310, {31152800, 31152804}, 0},          // the Demi-Human Chiefs
    {904120311, {31152800, 31152804}, 0},
    {904660310, {31172800, 0}, 0},                 // Guardian Golem
    {904480310, {31182800, 0}, 0},                 // Miranda the Blighted Bloom
    {904820310, {31182800, 0}, 0},
    {902100310, {31192800, 0}, 0},                 // Black Knife Assassin
    {137600, {31192850, 0}, 0},                    // Necromancer Garris
    {903800311, {31202800, 0}, 0},                 // the Cleanrot Knights
    {903800312, {31202800, 0}, 0},                 // ... the second of them
    {903400310, {31212801, 31212805}, 0},          // Frenzied Duelist
    {903560310, {31222800, 0}, 0},                 // three forms
    {903570310, {31222800, 0}, 0},
    {904140310, {31222800, 0}, 0},
    // tunnels
    {903451320, {32002800, 32002801}, 0},          // Scaly Misbegotten
    {904600320, {32012800, 32012801}, 0},          // Stonedigger Troll
    {903350320, {32022800, 0}, 0},                 // Crystalian
    {904600321, {32042800, 0}, 0},                 // Stonedigger Troll
    {903350321, {32052800, 32052801}, 0},          // the Crystalians
    {903350322, {32052800, 32052801}, 0},
    {904910320, {32072800, 32072801}, 0},          // Magma Wyrm
    {904680320, {32082800, 0}, 0},                 // Fallingstar Beast
    {904620320, {32112800, 32112801}, 0},          // Astel, Stars of Darkness
    // divine towers
    {903600320, {34122800, 34122801}, 0},          // Onyx Lord
    {903560000, {34132800, 0}, 0},                 // Godskin Apostle
    {902140000, {34142855, 34142856}, 0},          // the Fell Twins
    {902140001, {34142855, 34142856}, 0},
    // below Leyndell
    {904800002, {35002800, 35002802}, 0},          // Mohg, the Omen
    {138600, {35002850, 0}, 0},                    // Esgar, Priest of Blood
    // the Ruin-Strewn Precipice
    {904910000, {39202800, 39202801}, 0},          // Magma Wyrm Makar
    // catacombs of the Land of Shadow
    {905070400, {40002800, 0}, 0},                 // Death Knight
    {905070401, {40012800, 0}, 0},                 // Death Knight
    // gaols
    {905810410, {41002800, 0}, 0},                 // Demi-Human Swordmaster Onze
    {905040400, {41012800, 0}, 0},                 // Curseblade Labirith
    {142700, {41022800, 0}, 0},                    // Lamenter
    // caves
    {905081430, {43002800, 0}, 0},                 // Chief Bloodfiend
    {140700, {43012800, 0}, 0},                    // Ancient Dragon-Man
    // field bosses below the ground
    {904650600, {0, 0}, 70},
    {904650601, {0, 0}, 70},
    {902500600, {0, 0}, 70},
    // the open world: bosses with a fog door
    {904020540, {1034482800, 0}, 0},               // Royal Revenant
    {903253500, {1035502800, 1035502801}, 0},      // Royal Knight Loretta
    {903253500, {1035502802, 0}, 0},
    {904130540, {1038512800, 0}, 0},               // Demi-Human Queen Gilika
    {903100500, {1039542800, 0}, 0},               // Elemer of the Briar
    {903550540, {1040532800, 0}, 0},               // Sanguine Noble
    {903460500, {1043302850, 0}, 0},               // Leonine Misbegotten
    {904340540, {1044362800, 0}, 0},               // Mad Pumpkin Head
    {904340541, {1048402800, 0}, 0},               // the two Mad Pumpkin Heads
    {904340542, {1048402800, 0}, 0},
    {903300560, {1049392800, 0}, 0},               // Nox Swordstress and Nox Monk
    {903300561, {1049392800, 0}, 0},
    {902500500, {1051362800, 0}, 0},               // Crucible Knight and Misbegotten Warrior
    {903460501, {1051362800, 0}, 0},
    {903050500, {1051572800, 1051572801}, 0},      // Commander Niall
    {904760000, {1052532800, 1052532801}, 0},      // the Fire Giant: two doors
    {905030000, {2044452800, 0}, 0},               // Romina, Saint of the Bud
    {900000561, {2046382800, 0}, 0},               // Dancer of Ranah
    {900000563, {2046412800, 0}, 0},               // Knight of the Solitary Gaol
    {900000560, {2046452800, 0}, 0},               // Red Bear
    {905300000, {2048442800, 0}, 0},               // Rellana, Twin Moon Knight
    {905000000, {2049482800, 2049482801}, 0},      // Commander Gaius
    {905230000, {2050482800, 2050482801}, 0},      // three forms
    {905230001, {2050482800, 2050482801}, 0},
    {905230002, {2050482800, 2050482801}, 0},
    {900000562, {2051442800, 0}, 0},               // Rakshasa
    {905320000, {2052432800, 0}, 0},               // Jori, Elder Inquisitor
    {905120000, {2054392800, 2054392817}, 0},      // Bayle the Dread
    // ... and Radahn, whose script asks for a distance
    {904730000, {0, 0}, 220},
};

bool in_the_field(uint32_t map) {
    const uint32_t area = map >> 24;
    return area == 60 || area == 61;
}
// A region's number begins with its map's: 11052800 is in m11_05, 1052532800 in m60_52_53, 2050482800 in m61_50_48. In the
// open world the ground of a boss may go on in the next tile.
bool may_stand_there(uint32_t region, uint32_t map) {
    if (region >= 1000000000u) {
        const auto near = [](uint32_t a, uint32_t b) { return a <= b + 1 && b <= a + 1; };
        return (map >> 24) == (region >= 2000000000u ? 61u : 60u) && near((map >> 16) & 0xFF, region / 1000000 % 100) &&
               near((map >> 8) & 0xFF, region / 10000 % 100);
    }
    return (map >> 24) == region / 1000000 && ((map >> 16) & 0xFF) == region / 10000 % 100;
}

// The flag of a fight begins with its room's number (31032805 and 31032800), but for these.
constexpr struct {
    uint32_t fight, region;
} kFights[] = {
    {12090805, 12092800}, {19002805, 19002130}, {31002855, 31002800}, {1043302805, 1043302850},
    {1252522805, 1052532800}, {1252522805, 1052532801},
};
bool same_room(uint32_t fight, uint32_t region) {
    bool listed = false;
    for (const auto& f : kFights) {
        if (f.fight != fight) continue;
        if (f.region == region) return true;
        listed = true;
    }
    return !listed && region / 10 == fight / 10;
}

}  // namespace

const Room* rooms(size_t* count) {
    *count = sizeof(kRooms) / sizeof(kRooms[0]);
    return kRooms;
}

uint32_t ground_at(uint32_t play_region, uint32_t map, const float pos[3]) {
    constexpr uint32_t kGiants = 6502010, kDoor = 1052532800;
    // His two walls of mist, in metres of the whole open world (a tile's number times 256, and the place from its middle), and
    // the way in through each.
    constexpr struct {
        float x, z, in_x, in_z;
    } kWalls[] = {{13331.1f, 13551.9f, 0.738f, -0.674f}, {13292.6f, 13476.1f, 0.996f, -0.087f}};
    if (play_region != kGiants || (map >> 24) != 60 || (map & 0xF) != 0) return 0;
    const float x = (map >> 16 & 0xFF) * 256.0f + pos[0], z = (map >> 8 & 0xFF) * 256.0f + pos[2];
    for (const auto& w : kWalls) {
        if ((x - w.x) * w.in_x + (z - w.z) * w.in_z <= 0) return 0;
    }
    return kDoor;
}

bool by_script(const Boss& boss) {
    bool known = false;
    for (const Room& r : kRooms) {
        if (r.name != boss.name) continue;
        if (r.region[0] || r.metres > kFieldNear) return true;
        known = true;
    }
    return !known && !in_the_field(boss.block);  // (a mod's boss, in a dungeon)
}

bool in_a_hall(const Fight& fight) {
    return std::any_of(std::begin(fight.boss), std::end(fight.boss), [](const Boss& b) { return b.name != -1 && by_script(b); });
}

bool beside(const Fight& fight, Eyes& eyes) {
    return std::any_of(std::begin(fight.boss), std::end(fight.boss), [&eyes](const Boss& b) {
        if (b.name == -1 || by_script(b)) return false;
        const float metres = eyes.metres_to(b);
        return metres >= 0 && metres <= kFieldNear + kLeaves;
    });
}

bool Rooms::gone(Seen* s, double now) {
    if (!s->carried) return false;
    if (eyes_.metres_to(s->boss) >= 0) return s->carried = false;
    if (s->since < 0) s->since = now;
    return now - s->since >= kGone;
}

bool Rooms::inside(const Boss& boss) {
    float reach = -1;
    for (const Room& r : kRooms) {
        if (r.name != boss.name) continue;
        for (const uint32_t region : r.region) {
            if (region && stood_.count(region)) return true;
        }
        reach = std::max(reach, r.metres);
    }
    if (reach < 0 && !in_the_field(boss.block)) {
        // The game has no such boss: a mod's. It is fought where the map's own bosses are.
        return std::any_of(stood_.begin(), stood_.end(), [&](uint32_t region) { return may_stand_there(region, boss.block); });
    }
    if (reach < 0) reach = kFieldNear;
    if (reach == 0) return false;
    const auto s = std::find_if(seen_.begin(), seen_.end(), [&](const Seen& x) { return x.boss.same(boss); });
    const bool was = s != seen_.end() && s->in;
    const float metres = eyes_.metres_to(boss);
    if (metres < 0) return was;
    return metres <= (was ? reach + kLeaves : reach);
}

// Kept with the regions we have stood in, not asked anew: the teammate may fall, and we still stand in there. So it also holds
// for a second form, the other one of a pair and the music.
void Rooms::come_in_beside(const Fight& bars, double now) {
    if (landing_ == Landing::None) return;
    const uint32_t region = eyes_.region();
    if (landing_ == Landing::Settles) {
        if (landed_at_ < 0 || region != landed_) {
            landed_ = region;
            landed_at_ = now;
            return;
        }
        if (now - landed_at_ < kSettles) return;
        landing_ = landed_ && eyes_.is_hall(landed_) ? Landing::InHall : Landing::None;
        if (const uint32_t room = eyes_.ground()) {
            stood_.insert(room);
            eyes_.set_down_in(room);
        }
    }
    if (region && region != landed_) landing_ = Landing::None;
    if (landing_ != Landing::InHall) return;
    for (const Boss& b : bars.boss) {
        for (const Room& r : kRooms) {
            if (b.name == -1 || r.name != b.name || r.metres > 0) continue;
            for (const uint32_t one : r.region) {
                if (!one || stood_.count(one) || !may_stand_there(one, b.block) || !eyes_.fought_beside(b, landed_)) continue;
                stood_.insert(one);
                eyes_.set_down_in(one);
                eyes_.log("we have been set down beside a teammate who fights it", b);
            }
        }
    }
}

Fight Rooms::ours(const Fight& bars, uint32_t map, double now) {
    // Also while no bar is up: a second form's comes long after the door.
    if (map != map_) {
        map_ = map;
        here_.clear();
        for (const Room& r : kRooms) {
            for (const uint32_t region : r.region) {
                if (region && may_stand_there(region, map)) here_.insert(region);
            }
        }
    }
    for (const uint32_t region : here_) {
        if (!stood_.count(region) && eyes_.stands_in(region)) stood_.insert(region);
    }
    come_in_beside(bars, now);
    Fight f;
    std::vector<Seen> seen;
    for (int i = 0; i < Fight::kBars; ++i) {
        const Boss& b = bars.boss[i];
        if (b.name == -1) continue;
        const auto was = std::find_if(seen_.begin(), seen_.end(), [&](const Seen& x) { return x.boss.same(b); });
        Seen s;
        if (was != seen_.end()) s = *was;
        s.boss = b;
        const bool lost = gone(&s, now), in = !lost && inside(b);
        if (lost && s.in) eyes_.log("its bar is from before the load, and it is not here", b);
        if (in && !s.in && s.told) eyes_.log("we are in its fight now", b);
        if (!in && s.in) eyes_.log("we have left its fight", b);
        if (!in && !s.in && !s.told) eyes_.log("its bar is up here, but we are not where it is fought: we are not in the fight", b);
        s.told = s.told || !in;
        s.in = in;
        seen.push_back(s);
        if (in) f.boss[i] = b;
    }
    seen_ = seen;
    return f;
}

bool Rooms::came_in(uint32_t fight) const {
    bool known = false;
    for (const Room& r : kRooms) {
        for (const uint32_t region : r.region) {
            if (!region || !same_room(fight, region)) continue;
            if (stood_.count(region)) return true;
            known = true;
        }
    }
    return !known;
}

void Rooms::load_begins(bool fighting) {
    if (fighting) {  // a scene that goes on elsewhere, or the Scion's
        for (Seen& s : seen_) {
            s.carried = true;
            s.since = -1;
        }
        return;
    }
    stood_.clear();
    seen_.clear();
    set_down();
}
void Rooms::set_down() {
    landing_ = Landing::Settles;
    landed_at_ = -1;
}
void Rooms::in_room(const Boss& boss) {
    for (const Room& r : kRooms) {
        if (r.name == boss.name && r.region[0]) stood_.insert(r.region[0]);
    }
}

}  // namespace coop::bossrooms
