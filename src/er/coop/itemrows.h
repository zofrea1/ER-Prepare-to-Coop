// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what our own items are (items.h): the bytes of their EquipParamGoods rows and their English texts. Nothing of
// the game is asked in here, so tests/er/items_test.cpp can check all of it.
//
// A row is B0h bytes in 2.7.2.0. The offsets are the paramdef's, compared with the game's own rows (er-port/items-design.md);
// where the co-op has nothing to say a field has the value it has in the row of the game's Finger Severer (103).

#include "items.h"

#include "lang.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace coop::itemrows {

constexpr size_t kRowSize = 0xB0;
constexpr size_t kShownAt = 0x60;  // castSfxId, fireSfxId, effectSfxId

// The animations the game has for goods (goodsUseAnim).
enum Anim : uint8_t {
    kAnimPray = 6,       // Memory of Grace
    kAnimWrite = 8,      // the Furled Finger: writes on the ground
    kAnimSever = 37,     // the Finger Severer
    kAnimRing = 40,      // the cipher rings
    kAnimBell = 51,      // the Wraith Calling Bell
    kAnimInvalid = 255,  // the gesture for "not now"
};

// What is seen of a use: three effects that the row names, each shown by events 114 of the use animation. Which of them it shows
// stands there (c0000's a00; the behaviour file has the state's animation): the bell (050460) and the ring (050340) `hand` and
// `burst`, the Furled Finger (050030) both too, Memory of Grace's (050230) `burst` and `body`, the Finger Severer's (050300) none:
// it brings its own, 305000 and 305001, which our Vesper Crystal has with it. The numbers are those of the game's items with
// the same animation: the Wraith Calling Bell, the White Cipher Ring, the Tarnished's Furled Finger; the Bloody Finger's for the
// Baleful Eye Orb.
// The Ominous Tome is held up in prayer, with the lights of Memory of Grace.
struct Shown {
    int32_t hand = -1, burst = -1, body = -1;  // cast-, fire-, effectSfxId
};

struct Def {
    int32_t id;
    int32_t sort;   // sortId: the place in the group, behind the flasks (0 to 300), before the Memory of Grace (500)
    uint16_t icon;  // a number no row, no picture and no file of the game's has (tools/item_icons/pack_er.py packs ours)
    uint8_t anim;
    Shown shown;
    int16_t most;  // how many one can carry
    bool given;    // handed out at a site of grace; the others have a row and a text for the day they are needed
    const wchar_t* name;
    const wchar_t* info;     // one line
    const wchar_t* caption;  // the game breaks the lines
};

inline constexpr Def kDefs[] = {
    {items::kHost, 400, 9900, kAnimBell, {302170, 302171}, 1, true, TR(L"Hearth Bell"), TR(L"Create a co-operative session"),
     TR(L"A bronze bell that never quite grows cold. It once hung beside a site of grace, that the lost might find its "
        L"warmth. The ember in it still burns.\n\nRing it to create a co-operative session. Players who share your "
        L"password may then join your world at any time, wherever you are.")},
    {items::kJoin, 401, 9901, kAnimRing, {305300, 305301}, 1, true, TR(L"Pilgrim's Lantern"), TR(L"Join a co-operative session"),
     TR(L"An iron lantern carried by pilgrims who walk alone. The pale flame within leans toward the sound of a Hearth "
        L"Bell, however far away.\n\nRaise it to join the world of a player who shares your password. You travel in your "
        L"own body and keep all that you gain.")},
    {items::kLeave, 402, 9903, kAnimSever, {}, 1, true, TR(L"Vesper Crystal"), TR(L"Leave or disband a co-operative session"),
     TR(L"A dark crystal wrapped in mourning cloth. The last light of day is caught within it.\n\nA guest or an "
        L"invader uses it to return home. A host uses it to disband the session, but not before an invader has been in the "
        L"world for three minutes.")},
    {items::kKnell, 403, 9909, kAnimBell, {302170, 302171}, 1, true, TR(L"Death Knell"), TR(L"Summon yourself to a co-operator"),
     TR(L"The Death Knell tolls for those whom grace has left. The faint ringing of this bell brings comfort and closeness "
        L"to those we most yearn for. The bell longs to answer your wish, but not without a price.\n\nYet its toll carries "
        L"far, and not every ear that hears it belongs to a friend.\n\nUse in a co-operative session to summon yourself to "
        L"one's position, or to the summon sign they left.\nBut did it have to be this way?")},
    {items::kVigil, 404, 9911, kAnimWrite, {305110, 305111}, 1, true, TR(L"Vigil Soapstone"), TR(L"Leave a sign for the Death Knell"),
     TR(L"Pale soapstone bound in the Death Knell's cord and hung with feathers of the bell's tail.\n\nUse in a "
        L"co-operative session to leave a sign where you stand. An ally who rings the Death Knell may come to it in place "
        L"of your side. One sign is kept; a new one replaces the last.\n\nThose who keep vigil are found by the bell, but a "
        L"sign cannot choose who answers it.")},
    {items::kInvade, 405, 9902, kAnimPray, {-1, 305011, 305010}, 1, true, TR(L"Baleful Eye Orb"), TR(L"Invade a co-operative session"),
     TR(L"This eye has never closed. It weeps blood for every world it has looked upon.\n\nUse to invade a co-operative "
        L"session that welcomes invaders.\n\nA host who uses it leads the whole party into another world, and returns with "
        L"them after.")},
    {items::kTome, 406, 9904, kAnimPray, {-1, 302061, 302060}, 1, true, TR(L"Ominous Tome"), TR(L"Change the world rules"),
     TR(L"A book bound in pale hide, warm to the touch. No two readers have found the same words in it.\n\nThe host of a "
        L"co-operative session turns its pages to change what holds between allies: they cannot harm each other, they can, "
        L"the host stands against the guests, or everyone against everyone.\n\nIn free play it raises your hand for a duel, "
        L"and lowers it again. Two whose hands are raised can harm each other.")},
    // Not given at a grace: a death gives the first (blossoms.h), and nothing here the second.
    // (Its picture is Dark Souls 1's Crimson Blossom, the bloom on the burning ring: the user's choice, 2026-12-26 evening.)
    {items::kBlossom, 407, 9910, kAnimInvalid, {}, 5, false, TR(L"Crimson Blossom"), TR(L"Accrues curse"),
     TR(L"A blood-red flower that takes root in its bearer and feeds on them.\n\nOne blooms with each death and saps the "
        L"bearer's maximum HP. They wither when anyone rests at a site of grace, or when the whole party has fallen.")},
    {items::kBloody, 408, 9910, kAnimInvalid, {}, 5, false, TR(L"Bloody Mary"), TR(L"Strengthens the world's enemies"),
     TR(L"A blood-red flower that drinks from every death in the world it grows in.\n\nOne blooms for everyone in the "
        L"session with each death, and the world's enemies grow hardier. They wither when anyone rests at a site of grace, "
        L"or when the whole party has fallen.")},
};
constexpr int kCount = static_cast<int>(sizeof(kDefs) / sizeof(kDefs[0]));

constexpr int index_of(int32_t id) {
    for (int i = 0; i < kCount; ++i) {
        if (kDefs[i].id == id) return i;
    }
    return -1;
}

// The row of an item. `usable`: the co-op answers for its use (items.cpp); without that no kind of character may use it.
inline void build(const Def& d, bool usable, uint8_t (&r)[kRowSize]) {
    const auto put32 = [&r](size_t at, int32_t v) { std::memcpy(r + at, &v, 4); };
    const auto put16 = [&r](size_t at, int16_t v) { std::memcpy(r + at, &v, 2); };
    std::memset(r, 0, kRowSize);
    put32(0x04, -1);  // refId_default: no effect of the game's
    put32(0x08, -1);  // sfxVariationId
    put32(0x14, -1);  // sellValue: cannot be sold
    put32(0x1C, -1);  // replaceItemId
    put32(0x20, d.sort);
    put32(0x24, -1);  // appearanceReplaceItemId
    put32(0x28, -1);  // yesNoDialogMessageId: no question
    r[0x2E] = 0xFF;   // potGroupId
    put16(0x30, static_cast<int16_t>(d.icon));
    put16(0x34, -1);  // shopLv
    put16(0x36, -1);  // compTrophySedId
    put16(0x38, -1);  // trophySeqId
    put16(0x3A, d.most);
    r[0x3D] = 50;  // overDexterity
    r[0x3E] = 0;   // goodsType: a tool. Not a key item: a guest would not have it in the host's world
    r[0x3F] = 2;   // refCategory: an effect. The game carries it out where items.cpp takes it over (kGoodsEffectCall)
    r[0x41] = 7;   // not named by anyone; 7 in every item for playing online
    r[0x42] = d.anim;
    r[0x43] = 0;                                   // opmeMenuType: no menu
    r[0x48] = (usable ? 0x1F : 0) | 0x40;          // enable_live, gray, white, black, multi; isEquip. Not disable_offline
    if (d.most > 1) r[0x48] |= 0x80;               // isConsume: the tile shows how many there are (nobody can use them up)
    r[0x49] = d.most == 1 ? 0x04 : 0;              // isOnlyOne. Not isDiscard, not isDeposit
    r[0x4A] = 0x18;                                // disableMultiDropShare, disableUseAtColiseum
    for (size_t at = 0x4C; at <= 0x68; at += 4) put32(at, -1);  // refId_1, refVirtualWepId, vagrant.. (3), cast/fire/effectSfxId
    put32(kShownAt, d.shown.hand);
    put32(kShownAt + 4, d.shown.burst);
    put32(kShownAt + 8, d.shown.body);
    r[0x6C] = 0x01 | 0x08;                         // enable_ActiveBigRune, isUseMultiPlayPreparation
    r[0x6F] = 0x02 | 0x10 | 0x40;                  // showLogCondType 1, showDialogCondType 2, enableRiding. Not isDrop
    r[0x72] = 10;                                  // sortGroupId: the flasks, the whistle: the top of the tools
    r[0x73] = 0x01;                                // isUseNoAttackRegion: the Roundtable Hold too
    r[0x78] = 3;                                   // rarity: legendary, as the flasks
    put32(0x7C, -1);                               // aiUseJudgeId
    put16(0x82, -1);                               // consumeHP
    put32(0x84, -1);                               // reinforceGoodsId
    put32(0x88, -1);                               // reinforceMaterialId
    put32(0xA4, 0);                                // itemGetTutorialFlagId: an event flag set by getting the item. None
}

// The game's yes/no box before an item is used: a memory of grace's own (opmeMenuType 1, with the number of its words).
constexpr size_t kQuestionId = 0x28, kMenuType = 0x43;
constexpr uint32_t kAskHost = 77000001, kAskJoin = 77000002;  // (text.h: our own numbers)

// The Taunter's Tongue (108; 178 while it is in effect, which the game never comes to here) is the taunt, as the Dried Finger is in
// Dark Souls III. The game refuses it offline, asks a question of its own and gives it an effect that nothing here reads. So the game
// gets a copy of its row without those: a use then comes to us, as one of ours (items.cpp).
constexpr bool is_tongue(int32_t id) { return id == 108 || id == 178; }
inline void tongue(const uint8_t* games, uint8_t (&r)[kRowSize]) {
    std::memcpy(r, games, kRowSize);
    const int32_t none = -1;
    std::memcpy(r + 0x04, &none, 4);  // refId_default
    r[0x43] = 0;                      // opmeMenuType
    r[0x48] = static_cast<uint8_t>((r[0x48] | 0x1F) & ~0x20);  // enable_..., not disable_offline
}

// The game's own items for playing online do nothing in our session (the game is offline): their descriptions begin with this
// sentence. And two that the game shuts while others are there: what holds for them now (multiuse.h). Null: no such item.
constexpr const wchar_t* note_for(uint32_t id) {
    switch (id) {
        case 100: case 170:  // Tarnished's Furled Finger
        case 109: case 179:  // Small Golden Effigy
        case 150: case 182:  // Furlcalling Finger Remedy
            return TR(L"Not used in Prepare to Co-op: the Hearth Bell and the Pilgrim's Lantern take its place.");
        case 101: case 171:            // Duelist's Furled Finger
        case 102: case 172:            // Bloody Finger
        case 104: case 174:            // White Cipher Ring
        case 105: case 175:            // Blue Cipher Ring
        case 106:                      // Tarnished's Wizened Finger
        case 107: case 113: case 114:  // Phantom Bloody Finger (2), Phantom Recusant Finger
        case 110: case 180:            // Small Red Effigy
        case 111: case 183:            // Festering Bloody Finger
        case 112: case 184:            // Recusant Finger
        case 135:                      // Phantom Great Rune
            return TR(L"Not used in Prepare to Co-op.");
        case 108: case 178:  // Taunter's Tongue
            return TR(L"In Prepare to Co-op the host of a session uses it to taunt invaders into joining, and again to stop. They "
                      L"find the world more often, and may come again at once after an invasion.");
        case 2160:  // Pureblood Knight's Medal
            return TR(L"In a session it takes only you, and only when you could travel by the map: not in a fight.");
        case 2190:  // Miquella's Needle
            return TR(L"Cannot be used in a session. Play alone to use it.");
        default: return nullptr;  // 103, the Finger Severer, works (severer.h)
    }
}

}  // namespace coop::itemrows
