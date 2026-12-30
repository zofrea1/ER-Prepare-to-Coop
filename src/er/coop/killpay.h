// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: every kill pays every co-op player once, also one that was in a load when the enemy fell.
//
// The game has two ways to pay our player for a teammate's kill. The enemy dies in our game too, by its health, and pays as any
// enemy does. Or its block is not loaded here, and the packet about the death (45: which enemy, how many runes) pays by itself.
// Between the two there is a hole. Whoever loads gets the state of each block from its owner (packet 43), and that makes the
// dead lie there: without runes, and in a load with their drop taken as well. The packet about the death is read when the load
// is over. The block is loaded by then, so the game leaves the packet to a death that does not come any more (seen on
// 2026-12-24). A packet that a rest has overtaken is dropped (rests.cpp), one about a dungeon that is not kept here is ignored.
//
// So each packet 45 is written down here, and paid by us when neither of the game's ways has done it. Its runes also say
// whether the death is a new one. A script that lays down an old corpse again, at each load, kills it without pay, and the
// packet says 0. A new death of an enemy that has no runes to give says 1 in our session (kNoRunes; the game would say 0).
//
// An enemy with a death of its own to play pays in the middle of it (3EDA70, by the animation). When the block's owner begins
// to load just then, it pays nobody and tells nobody: we do both as our load begins.
//
// What the enemy leaves goes the same way. Where its body lies here, the game rolls it for our player there, as for any other
// death. After a rest it stands again, and the giver (handout.h) draws its lot for us.
//
// Not for an invader, not in the world of a fight at a sign (its end pays: signfight.h), and not for who lies dead in the
// moment the packet is read: an ordinary kill pays nobody who lies there and watches, as in the game. The bosses' runes are no
// kill's: drops.h.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace coop::killpay {

// ---------------------------------------------------------------- the rules (tests\er_killpay_test.h plays them)
struct Enemy {
    uint32_t block, number;  // its block, and its number in there
    bool operator<(const Enemy& o) const { return block != o.block ? block < o.block : number < o.number; }
    bool operator==(const Enemy& o) const { return block == o.block && number == o.number; }
};
constexpr bool valid(const Enemy& e) { return e.block != 0xFFFFFFFF && e.number >> 28 == 1; }  // as the game asks (CA8B70)

// The enemy's body in our game.
enum class Body : uint8_t {
    None,   // not loaded
    Lives,
    Dies,   // no health any more, and it has not paid yet
    Paid,   // our game is through with it, whether it has paid or not
};

// The runes in a packet 45 about a new death that has none to give. (No enemy of the game is worth so little.)
constexpr uint32_t kNoRunes = 1;

struct Pay {
    Enemy enemy;
    uint32_t runes;  // may be 0
    bool drop;       // what it leaves is to be laid down for us now, where it lies
    bool draw;       // it stands here (again): what it left is to be drawn into our hands
};

class Ledger {
public:
    // Two packets about one enemy within this time are one death: its block has changed hands while it died, and both owners
    // have told of it. The time of our own load does not count: one may be read before it, and the other after it.
    static constexpr double kOneDeath = 5;  // seconds
    // Paid by the packet, and for so long after it the enemy may still die here of that same death, when its block comes with
    // the dying in it. Later it is another death: a block that nobody has had in the meantime comes back with everybody in it
    // standing, without a rest (review 16: the host's kills there paid nobody).
    static constexpr double kStillDying = 10;

    // A session begins. What is still owed from the last one stays.
    void begin() {
        for (Owed& o : owed_) o.due = o.gone = true;
        own_.clear();
        before_.clear();
        came_.clear();
        lots_.clear();
        told_at_.clear();
        old_at_.clear();
        last_ = over_ = false;
    }
    // It is over, and nobody tells us anything any more. The bodies still lie where they are.
    void end() {
        own_.clear();
        before_.clear();
        lots_.clear();
        last_ = false;
        over_ = true;
    }
    void forget() { owed_.clear(), last_ = false; }  // another character

    // The game reads a packet 45 now. `dead`: our player lies dead.
    void told(const Enemy& e, uint32_t runes, bool dead, double now) {
        last_ = false;
        const bool again = same_death(told_at_, e, now);
        if (const auto own = own_.find(e); own != own_.end()) {  // it has died here already, and that has paid
            if (!--own->second) own_.erase(own);
            return;
        }
        if (again) return;
        owed_.push_back({e, dead ? 0 : runes, dead, false, false});
        last_ = true;
    }
    // The block of the enemy told of last is not loaded here, and the game is about to pay by the packet. False: no.
    bool far_away(double now) {
        if (!last_) return false;
        last_ = false;
        const Owed o = owed_.back();
        owed_.pop_back();
        note_lot(o.enemy, o.runes, now);
        return true;
    }
    // A packet about the world before our last reset has been dropped.
    void told_of_before(const Enemy& e, uint32_t runes, bool dead, double now) {
        const bool again = same_death(old_at_, e, now);
        if (const auto own = before_.find(e); own != before_.end()) {
            if (!--own->second) before_.erase(own);
            return;
        }
        if (again || dead || !runes) return;
        last_ = false;
        owed_.push_back({e, runes, false, true, true});
    }
    // This death has been paid for already, when its body was not here.
    bool paid(const Enemy& e, double now) const {
        const auto lot = lots_.find(e);
        return lot != lots_.end() && now - lot->second.at < kStillDying;
    }
    // An enemy has died in our game, and the game has paid our player, or refused it: that is its answer. `mine`: the block is
    // ours; then our game tells the others now, and the block's next owner may tell us of the same death.
    void settled(const Enemy& e, bool mine, double now) {
        came_.erase(e);
        if (mine) told_at_[e] = now;
        const bool the_same = paid(e, now);
        lots_.erase(e);
        if (the_same) return;
        for (size_t i = 0; i < owed_.size(); ++i) {
            if (owed_[i].enemy == e && !owed_[i].gone) return drop(i);
        }
        if (!mine) ++own_[e];
    }
    // Our load begins while an enemy of a block of ours is dying: it will not pay us any more, and the others are told now.
    void dying(const Enemy& e, uint32_t runes, bool dead, double now) {
        const auto told = [&](const Owed& o) { return o.enemy == e && !o.gone; };
        if (std::any_of(owed_.begin(), owed_.end(), told) || paid(e, now)) return;
        lots_.erase(e);
        told_at_[e] = now;
        if (!dead) owed_.push_back({e, runes, false, true, false});
        last_ = false;
    }
    // This enemy lies dead here without a death that pays: by its block's state, or by a script. `taken`: without its drop as
    // well. True: the drop is to be laid down after all, we have been told of this death as a new one.
    bool lies_dead(const Enemy& e, bool taken) {
        const auto lot = lots_.find(e);
        const bool lay = lot != lots_.end() && taken && lot->second.runes;
        if (lot != lots_.end()) lots_.erase(lot);
        came_[e] = taken && !lay;
        return lay;
    }
    // A load of ours begins: every body goes, and none that we wait for dies any more. (After the end it leads home.)
    void load(double now) {
        for (Owed& o : owed_) o.due = true, o.gone |= over_;
        for (auto* at : {&told_at_, &old_at_}) {
            for (auto& [enemy, when] : *at) when = now - when < kOneDeath ? kHeld : when;
        }
        came_.clear();
        last_ = false;
    }
    void load_ended(double now) {
        for (auto* at : {&told_at_, &old_at_}) {
            for (auto& [enemy, when] : *at) when = when == kHeld ? now : when;
        }
    }
    // Our world is put back: every enemy stands again.
    void reset() {
        for (Owed& o : owed_) o.due = o.gone = true;
        before_.swap(own_);
        own_.clear();
        old_at_.swap(told_at_);
        told_at_.clear();
        came_.clear();
        lots_.clear();
        last_ = false;
    }

    std::vector<Enemy> owed() const {
        std::vector<Enemy> out;
        for (const Owed& o : owed_) out.push_back(o.enemy);
        return out;
    }
    // What is ours to pay now, one at a time. `can`: our player could take something. body(enemy): its body here.
    // mine(block): the block is ours.
    template <class BodyOf, class Mine>
    bool next(bool can, BodyOf body, Mine mine, double now, Pay* pay) {
        for (size_t i = 0; i < owed_.size();) {
            Owed& o = owed_[i];
            const Body here = body(o.enemy), b = o.gone ? Body::None : here;
            const auto came = b == Body::Paid ? came_.find(o.enemy) : came_.end();
            if (!o.due) {
                if (b == Body::Dies || (b == Body::Lives && !mine(o.enemy.block))) {  // its own death is on the way
                    ++i;
                    continue;
                }
                if (b == Body::Paid && came == came_.end()) {  // our game's own answer
                    drop(i);
                    continue;
                }
                o.due = true;
            }
            if (o.nothing) {
                drop(i);
                continue;
            }
            if (!can) {
                ++i;
                continue;
            }
            const bool stands = o.gone ? here != Body::None : b == Body::Lives;
            *pay = {o.enemy, o.runes > kNoRunes ? o.runes : 0, false, stands && o.runes};
            if (came != came_.end() && came->second && o.runes) {
                pay->drop = true;
                came->second = false;
            } else if (b == Body::None && !o.gone) {
                note_lot(o.enemy, o.runes, now);  // when its block comes
            }
            drop(i);
            if (pay->runes || pay->drop || pay->draw) return true;
        }
        return false;
    }

private:
    struct Owed {
        Enemy enemy;
        uint32_t runes;  // as told: kNoRunes, 0
        bool nothing;    // our player lay dead: it only waits for our game's own answer
        bool due;        // our game does not pay it any more
        bool gone;       // it was in the world before a reset, or in another's: whatever stands there now is another
    };
    struct Lot {
        uint32_t runes;
        double at;  // when it was paid
    };
    void note_lot(const Enemy& e, uint32_t runes, double now) {
        if (runes) lots_[e] = {runes, now};
        else lots_.erase(e);  // (an old corpse, or our player lay dead: nothing to come)
    }
    void drop(size_t i) {
        if (i + 1 == owed_.size()) last_ = false;
        owed_.erase(owed_.begin() + static_cast<std::ptrdiff_t>(i));
    }
    static constexpr double kHeld = 1e18;  // told of shortly before a load that still runs
    static bool same_death(std::map<Enemy, double>& at, const Enemy& e, double now) {
        const auto [last, first] = at.emplace(e, now);
        const bool same = !first && now - last->second < kOneDeath;
        last->second = now;
        return same;
    }
    std::vector<Owed> owed_;
    std::map<Enemy, int> own_, before_;         // died here, and nobody has told us of it yet; before the last reset
    std::map<Enemy, bool> came_;                // lie dead without having paid; true: without their drop
    std::map<Enemy, Lot> lots_;                 // paid far away: their drop is still to come
    std::map<Enemy, double> told_at_, old_at_;  // when we were last told of it
    bool over_ = false;                         // the session
    bool last_ = false;                         // the last of owed_ is the packet that the game reads right now
};

// When our world goes. A load that is asked for is not that yet: a player who has died near a stake chooses first where to rise,
// and the world goes on for the others (leaving.h). What dies in that time dies as ever; what is dying as the choice is made
// is settled then, and only then.
class Going {
public:
    enum class Now { Nothing, Goes, Back };
    Now frame(bool loading, bool world_gone) {
        const bool was = gone_;
        gone_ = loading && (gone_ || world_gone);  // (gone is gone until the load is over)
        return gone_ == was ? Now::Nothing : gone_ ? Now::Goes : Now::Back;
    }
    bool gone() const { return gone_; }

private:
    bool gone_ = false;
};

// ---------------------------------------------------------------- in the game
// After dearxan, and after rests.cpp's (it reads the packets). False: a hook is not in, and nothing of this is done.
bool install();
void tick();  // the co-op's tick, after the session's

}  // namespace coop::killpay
