// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "flagsync.h"

#include "flagtable.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace coop::flagsync {
namespace {

using flagtable::kBlockBytes;
using flagtable::kFlagsPerBlock;

constexpr double kFresh = 10.0;         // a packet 43 made before a change came is no older than this
constexpr double kContestWindow = 2.0;  // Dark Souls III's: two games that undo each other's change of a flag
constexpr size_t kContestFlips = 8;
constexpr double kCalm = 1.0;           // a flag that kept changing in one game is calm
constexpr double kCallEvery = 0.25;     // one call to the same person; one script calls every other frame (4842)
constexpr double kSeen = 0.25;          // the scripts wait for a flag in every frame, or in every other
constexpr size_t kMaxChanges = 4096;
constexpr size_t kMaxBlocks = 4096;

// Changes: this head, then `count` times {the flag, 1 for "on" and twice the By, the rest of the Writer}. (No bit of the
// number is free: 2,250,460,308 is one.) All of one message are one player's: `author`, a Steam id.
//   guest -> host: its batch. host -> everyone: batch 0. host -> author: the batch it has now, and no changes.
// Copy: its head, then `count` times {block, 125 bytes}; a block that is not in it holds no flag that is on.
#pragma pack(push, 1)
struct ChangesHead {
    uint32_t world, batch;
    uint64_t author;
    uint16_t count;
};
struct OneChange {
    uint32_t flag;
    uint8_t what;
    uint32_t id, map, slot;  // of the Writer
};
struct CopyHead {
    uint32_t world;
    uint16_t count;
};
#pragma pack(pop)

template <typename T>
void put(std::vector<uint8_t>* out, const T& v) {
    const size_t at = out->size();
    out->resize(at + sizeof(T));
    std::memcpy(out->data() + at, &v, sizeof(T));
}

bool bit(const uint8_t* bytes, uint32_t flag) { return (bytes[flagtable::byte_of(flag)] & flagtable::bit_of(flag)) != 0; }

std::string text(const char* fmt, uint32_t a, uint32_t b = 0) {
    char s[240];
    std::snprintf(s, sizeof(s), fmt, a, b);
    return s;
}

}  // namespace

std::string text(const Writer& w) {
    char s[80];
    switch (w.by) {
        case By::Script:
            std::snprintf(s, sizeof(s), "event %u (m%02u_%02u_%02u_%02u, slot %u)", w.id, w.map >> 24, (w.map >> 16) & 0xFF,
                          (w.map >> 8) & 0xFF, w.map & 0xFF, w.slot);
            return s;
        case By::Talk:
            std::snprintf(s, sizeof(s), "talk t%09u", w.id);
            return s;
        case By::Object:
            return "an object";
        case By::Engine:
            return "the game itself";
        default:
            return "something unknown";
    }
}

// ---------------------------------------------------------------- the session
void Sync::begin(Role role, uint32_t world_number, uint64_t self, uint64_t host) {
    end();
    role_ = role;
    world_ = world_number;
    self_ = self;
    host_ = host;
}

void Sync::end() {
    World* const w = w_;
    if (!kept_.empty()) {
        w->log(text("the session ends while our own world's flags lie aside: %u batches of the others never came into it",
                    static_cast<uint32_t>(kept_.size())));
    }
    *this = Sync(w);
}

std::string Sync::state() const {
    static const char* const kRoles[] = {"no session", "host", "guest", "invader"};
    const bool visitor = role_ == Role::Guest || role_ == Role::Invader;
    char s[480];
    std::snprintf(s, sizeof(s),
                  "%s; changes sent %d, undone in the same frame %d, taken %d, there already %d, refused %d, contested %d, "
                  "restless %d, calls %d, of the moment %d, held back %d, put back %d, untold %d, broken messages %d, kept %d (%zu now); %zu of ours without a receipt%s",
                  kRoles[static_cast<int>(role_)], c_.sent, c_.undone, c_.taken, c_.same, c_.refused, c_.contested,
                  c_.restless, c_.calls, c_.moments, c_.held_back, c_.put_back, c_.untold, c_.bad, c_.kept, kept_.size(), open_.size(),
                  !visitor ? "" : have_copy_ ? "; the host's copy is here" : "; no copy of the host's yet");
    return s;
}

// ---------------------------------------------------------------- our own game's changes
Sync::Verdict Sync::judge(const Change& c, uint64_t whose, double now) {
    // The game itself tells everyone each change of these, however often, and its packet is left out for ours.
    if (flagtable::of(c.flag).game_sends) return Verdict::Pass;
    if (contested_.count(c.flag)) return Verdict::Never;
    std::deque<Flip>& t = flips_[c.flag];
    t.push_back({now, whose});
    while (now - t.front().at > kContestWindow) t.pop_front();
    if (t.size() < kContestFlips) return restless_.count(c.flag) ? Verdict::Wait : Verdict::Pass;
    const bool alone = std::all_of(t.begin(), t.end(), [whose](const Flip& f) { return f.whose == whose; });
    if (alone && whose != self_) return Verdict::Pass;  // a guest: it has slowed it down itself
    if (alone) {
        if (restless_once_.insert(c.flag).second) {
            w_->log(text("flag %u changed %u times in two seconds, in this game alone: the others get it once it is calm",
                         c.flag, static_cast<uint32_t>(kContestFlips)));
        }
        return Verdict::Wait;
    }
    contested_.insert(c.flag);
    restless_.erase(c.flag);
    flips_.erase(c.flag);
    w_->log(text("flag %u was changed %u times in two seconds, by more than one game: it is no longer passed on in this "
                 "session", c.flag, static_cast<uint32_t>(kContestFlips)));
    return Verdict::Never;
}

void Sync::changed_here(uint32_t flag, bool on, const Writer& by) {
    if (role_ == Role::Guest && on && have_copy_ && w_->store_ready() && flagtable::of(flag).group == flagtable::kPulse) {
        calls_[flag].waits = true;
        calls_[flag].writer = by;
        return;
    }
    if (flagtable::told_moment(flag)) {
        if (by.by != By::Talk && !flagtable::told_by_scripts(flag)) return;  // each game's own scripts do that
        if ((role_ != Role::Host && (role_ != Role::Guest || !have_copy_)) || !w_->store_ready()) return;
        moments_.erase(flag);
        outbox_.push_back({flag, on, by});
        outbox_.back().writer.who = self_;
        return;
    }
    if (role_ == Role::None || !flagtable::shared(flag)) return;
    if (role_ != Role::Host) {
        if (!w_->store_ready()) return;  // a change in the guest's own world
        if (have_copy_) {
            mirror_set(flag, on);
            fresh_[flag] = w_->now();
        }
        if (role_ == Role::Invader) return;
        if (!have_copy_) {
            ++c_.held_back;  // judged on a world that was not the host's yet
            return;
        }
    }
    outbox_.push_back({flag, on, by});
    outbox_.back().writer.who = self_;
}

// The changes since the last sending that are still there now, in the order of their last turn. A script may take a flag
// off and put it on again in one go (the NPCs' steps, at every load): that is no change for anybody else.
std::vector<Change> Sync::settled() {
    std::unordered_map<uint32_t, size_t> last;
    std::unordered_map<uint32_t, bool> first;
    for (size_t i = 0; i < outbox_.size(); ++i) {
        last[outbox_[i].flag] = i;
        first.emplace(outbox_[i].flag, outbox_[i].on);
    }
    std::vector<Change> out;
    for (size_t i = 0; i < outbox_.size(); ++i) {
        const Change c = outbox_[i];
        if (last[c.flag] != i) continue;
        if (first[c.flag] != c.on) {  // each turn is a change: an even number of them ends where it began
            ++c_.undone;
            continue;
        }
        writers_[c.flag] = c.writer;
        switch (judge(c, self_, w_->now())) {
            case Verdict::Pass:
                out.push_back(c);
                break;
            case Verdict::Wait:
                ++c_.restless;
                restless_[c.flag] = {w_->now(), c.writer};
                break;
            case Verdict::Never:
                ++c_.contested;
                break;
        }
    }
    outbox_.clear();
    return out;
}

void Sync::note_block(uint32_t flag) {
    size_t n = 0;
    const uint32_t* blocks = flagtable::world_blocks(&n);
    const uint32_t block = flag / kFlagsPerBlock;
    if (!std::binary_search(blocks, blocks + n, block)) more_blocks_.insert(block);
}

void Sync::add_calm(std::vector<Change>* out, bool leaving) {
    for (auto it = restless_.begin(); it != restless_.end();) {
        const uint32_t flag = it->first;
        uint8_t bytes[kBlockBytes];
        if ((!leaving && w_->now() - it->second.at < kCalm) || !w_->get_block(flag / kFlagsPerBlock, bytes)) {
            ++it;
            continue;
        }
        out->push_back({flag, bit(bytes, flag), it->second.writer});  // as it is now
        flips_.erase(flag);
        it = restless_.erase(it);
    }
}

void Sync::add_calls(std::vector<Change>* out, bool leaving) {
    for (auto& [flag, call] : calls_) {
        if (!call.waits || (!leaving && w_->now() - call.sent < kCallEvery)) continue;
        call.waits = false;
        call.sent = w_->now();
        out->push_back({flag, true, call.writer});
        ++c_.calls;
        if (w_->store_ready() && !w_->write(flag, false)) ++c_.refused;
    }
}

void Sync::drop_calls() {
    size_t n = 0;
    const uint32_t* const all = flagtable::pulses(&n);
    for (size_t i = 0; i < n; ++i) {
        const auto it = calls_.find(all[i]);
        uint8_t bytes[kBlockBytes];
        if (it != calls_.end() && it->second.waits) continue;  // ours
        if (w_->get_block(all[i] / kFlagsPerBlock, bytes) && bit(bytes, all[i]) && !w_->write(all[i], false)) ++c_.refused;
    }
}

// Another player's talk, or a script of their game, has set or cleared it. Only what a world has loaded can hear it.
void Sync::hear(const Change& c) {
    uint8_t bytes[kBlockBytes];
    if (role_ == Role::Invader || !w_->store_ready() || !w_->reaches(c.flag) || !w_->get_block(c.flag / kFlagsPerBlock, bytes)) return;
    const auto it = moments_.find(c.flag);
    if (c.on) {
        moments_[c.flag] = {w_->now(), false, role_ == Role::Guest && w_->clears_soon()};
        if (!bit(bytes, c.flag)) ++(w_->write(c.flag, true) ? c_.moments : c_.refused);
    } else if (it != moments_.end()) {
        it->second.goes = true;
    } else if (bit(bytes, c.flag) && !w_->write(c.flag, false)) {
        ++c_.refused;
    }
}

void Sync::end_moments() {
    for (auto it = moments_.begin(); it != moments_.end();) {
        if (w_->now() - it->second.at < kSeen || (it->second.ahead && w_->clears_soon())) {
            ++it;
            continue;
        }
        if (it->second.goes && w_->store_ready() && !w_->write(it->first, false)) ++c_.refused;
        it = moments_.erase(it);
    }
}

void Sync::flags_cleared() {
    for (auto it = moments_.begin(); it != moments_.end();) {
        Moment& m = it->second;
        if (m.ahead && !m.goes && w_->store_ready() && w_->write(it->first, true)) {
            m = {w_->now(), false, false};
            ++it;
        } else {
            it = moments_.erase(it);
        }
    }
}

void Sync::flush(bool leaving) {
    if (role_ == Role::None) return;
    end_moments();
    if (role_ == Role::Host) take_kept();  // these came before anything that our game changed since
    std::vector<Change> all = settled();
    add_calm(&all, leaving);
    add_calls(&all, leaving);
    for (size_t at = 0; at < all.size(); at += kMaxChanges) {
        const std::vector<Change> part(all.begin() + at, all.begin() + std::min(all.size(), at + kMaxChanges));
        c_.sent += static_cast<int>(part.size());
        if (role_ == Role::Host) {
            for (const Change& c : part) {
                if (!flagtable::told_moment(c.flag)) note_block(c.flag);
            }
            send_changes(0, 0, self_, part);
        } else {
            ++batch_;
            for (const Change& c : part) open_[c.flag] = batch_;
            send_changes(host_, batch_, self_, part);
        }
    }
}

bool Sync::may_leave() const {
    const auto waits = [](const auto& c) { return c.second.waits; };
    return role_ != Role::Guest || (open_.empty() && outbox_.empty() && restless_.empty() &&
                                    std::none_of(calls_.begin(), calls_.end(), waits));
}

// ---------------------------------------------------------------- the messages
void Sync::send_changes(uint64_t to, uint32_t batch, uint64_t author, const std::vector<Change>& changes) {
    std::vector<uint8_t> out;
    out.reserve(sizeof(ChangesHead) + changes.size() * sizeof(OneChange));
    put(&out, ChangesHead{world_, batch, author, static_cast<uint16_t>(changes.size())});
    for (const Change& c : changes) {
        const Writer& w = c.writer;
        put(&out, OneChange{c.flag, static_cast<uint8_t>((c.on ? 1 : 0) | static_cast<int>(w.by) << 1), w.id, w.map, w.slot});
    }
    w_->send(to, Kind::Changes, out);
}

void Sync::joined(uint64_t member) {
    if (role_ != Role::Host || member == self_) return;
    flush();  // what waits is older than the copy
    if (keeps()) return keep(member, 0, {}, true);
    took_.erase(member);
    send_copy(member);
}

void Sync::left(uint64_t member) {
    // What they changed stays; a copy they do not need any more.
    kept_.erase(std::remove_if(kept_.begin(), kept_.end(), [member](const Kept& k) { return k.joins && k.from == member; }),
                kept_.end());
    took_.erase(member);
}

// ---------------------------------------------------------------- the host in one of the people's own worlds
void Sync::keep(uint64_t from, uint32_t batch, std::vector<Change> changes, bool joins) {
    if (kept_.empty()) w_->log("our own world's flags lie aside: what the others change is kept until they are back");
    kept_.push_back({from, batch, std::move(changes), joins, w_->now()});
    if (!joins) ++c_.kept;
}

void Sync::take_kept() {
    if (kept_.empty() || !w_->store_ready()) return;
    uint32_t batches = 0, changes = 0;
    while (!kept_.empty()) {
        const Kept k = std::move(kept_.front());
        kept_.pop_front();
        if (k.joins) {
            took_.erase(k.from);
            send_copy(k.from);
            continue;
        }
        ++batches;
        changes += static_cast<uint32_t>(k.changes.size());
        take_batch(k.from, k.batch, k.changes, k.at);
    }
    w_->log(text("our own world's flags are back: %u batches with %u changes of the others are in now", batches, changes));
}

void Sync::send_copy(uint64_t to) {
    size_t n = 0;
    const uint32_t* blocks = flagtable::world_blocks(&n);
    std::vector<uint8_t> out;
    put(&out, CopyHead{world_, 0});
    uint16_t count = 0;
    int unread = 0;
    std::string which;
    const auto add = [&](uint32_t block) {
        uint8_t bytes[kBlockBytes];
        if (!w_->get_block(block, bytes)) {  // a gap that the guest never hears of: there should be none
            if (++unread <= 20) which += " " + std::to_string(block);
            return;
        }
        bool any = false;
        for (uint32_t f = 0; f < kFlagsPerBlock; ++f) {
            const uint32_t flag = block * kFlagsPerBlock + f;
            if (!bit(bytes, flag)) continue;
            if (flagtable::shared(flag)) {
                any = true;
            } else {
                bytes[flagtable::byte_of(flag)] &= static_cast<uint8_t>(~flagtable::bit_of(flag));  // not the world's
            }
        }
        if (!any) return;
        put(&out, block);
        out.insert(out.end(), bytes, bytes + kBlockBytes);
        ++count;
    };
    for (size_t i = 0; i < n; ++i) add(blocks[i]);
    for (uint32_t block : more_blocks_) add(block);
    std::memcpy(out.data() + offsetof(CopyHead, count), &count, sizeof(count));
    w_->log(text("the copy of our world's lasting flags goes out: %u blocks with a flag that is on", count));
    if (unread) w_->log("... " + std::to_string(unread) + " blocks could NOT be read and are missing in it:" + which);
    w_->send(to, Kind::Copy, out);
}

bool Sync::message(uint64_t from, Kind kind, const uint8_t* body, size_t size) {
    const auto bad = [this] {
        ++c_.bad;
        return false;
    };
    if (role_ == Role::None) return false;
    const bool host = role_ == Role::Host;
    if (!host && from != host_) return bad();
    uint32_t world = 0;
    if (size < sizeof(world)) return bad();
    std::memcpy(&world, body, sizeof(world));
    if (world != world_) return bad();  // of another session
    // What our own scripts did before it comes first, also in the order of the messages: from now on these flags are open.
    flush();
    if (kind == Kind::Changes) {
        ChangesHead h;
        if (size < sizeof(h)) return bad();
        std::memcpy(&h, body, sizeof(h));
        if (h.count > kMaxChanges || size < sizeof(h) + h.count * sizeof(OneChange)) return bad();
        std::vector<Change> changes(h.count);
        for (size_t i = 0; i < h.count; ++i) {
            OneChange v;
            std::memcpy(&v, body + sizeof(h) + i * sizeof(v), sizeof(v));
            const By by = static_cast<By>(v.what >> 1);
            changes[i] = {v.flag, (v.what & 1) != 0,
                          {by < By::kCount ? by : By::Unknown, v.id, v.map, v.slot, host ? from : h.author}};
        }
        if (host) {
            if (keeps()) keep(from, h.batch, std::move(changes), false); else take_batch(from, h.batch, changes, w_->now());
            return true;
        }
        take_changes(changes);
        if (h.batch) {  // the receipt
            for (auto it = open_.begin(); it != open_.end();) {
                if (it->second > h.batch) {
                    ++it;
                    continue;
                }
                fresh_[it->first] = w_->now();  // the host may have kept it for minutes: its world has it from now on
                it = open_.erase(it);
            }
        }
        return true;
    }
    if (kind == Kind::Copy) {
        CopyHead h;
        if (host || size < sizeof(h)) return bad();
        std::memcpy(&h, body, sizeof(h));
        if (h.count > kMaxBlocks || size < sizeof(h) + h.count * size_t{4 + kBlockBytes}) return bad();
        take_copy(body + sizeof(h), h.count);
        return true;
    }
    return bad();
}

// Host: a guest's changes, whole, in our world; then everyone hears them, and the guest that they are here.
void Sync::take_batch(uint64_t from, uint32_t batch, const std::vector<Change>& changes, double at) {
    uint32_t& last = took_[from];
    if (batch > last) {  // else it came twice: the receipt alone
        last = batch;
        std::vector<Change> passed;
        for (const Change& c : changes) {
            const bool call = flagtable::of(c.flag).group == flagtable::kPulse && c.on;
            if ((!call && !flagtable::shared(c.flag) && !flagtable::told_moment(c.flag)) || flagtable::of(c.flag).group == flagtable::kWorldHosts) {
                ++c_.refused;
                continue;
            }
            if (flagtable::told_moment(c.flag)) {
                if (judge(c, from, at) == Verdict::Never) {
                    ++c_.contested;
                    continue;
                }
                writers_[c.flag] = c.writer;
                hear(c);
                passed.push_back(c);  // also where it is on already: here it may be so from long ago
                continue;
            }
            uint8_t bytes[kBlockBytes];
            if (w_->get_block(c.flag / kFlagsPerBlock, bytes) && bit(bytes, c.flag) == c.on) {
                ++c_.same;  // both games ran the same script; what set it here has told everyone
                continue;
            }
            if (call) {  // the person's script here answers it
                ++(w_->write(c.flag, true) ? c_.calls : c_.refused);
                continue;
            }
            if (judge(c, from, at) == Verdict::Never) {
                ++c_.contested;
                continue;
            }
            w_->others_changed(c.flag, c.on, c.writer);
            if (!w_->write(c.flag, c.on)) {
                ++c_.refused;
                continue;
            }
            writers_[c.flag] = c.writer;
            ++c_.taken;
            note_block(c.flag);
            passed.push_back(c);
        }
        if (!passed.empty()) send_changes(0, 0, from, passed);
    }
    send_changes(from, last, from, {});
}

// ---------------------------------------------------------------- a guest's copy of the host's world
void Sync::mirror_set(uint32_t flag, bool on) {
    Bytes& b = mirror_[flag / kFlagsPerBlock];
    if (b.empty()) b.assign(kBlockBytes, 0);
    uint8_t& byte = b[flagtable::byte_of(flag)];
    byte = static_cast<uint8_t>(on ? byte | flagtable::bit_of(flag) : byte & ~flagtable::bit_of(flag));
}

bool Sync::mirrored(uint32_t flag, bool* on) const {
    *on = false;
    if (!have_copy_ || !flagtable::shared(flag)) return false;
    const auto it = mirror_.find(flag / kFlagsPerBlock);  // a block with nothing on is not in the copy
    *on = it != mirror_.end() && bit(it->second.data(), flag);
    return true;
}

bool Sync::on_at_first(uint32_t flag) const {
    const auto it = first_.find(flag / kFlagsPerBlock);
    return it != first_.end() && bit(it->second.data(), flag);
}

Writer Sync::writer(uint32_t flag) const {
    const auto it = writers_.find(flag);
    return it == writers_.end() ? Writer{} : it->second;
}

bool Sync::fresh(uint32_t flag) {
    if (open_.count(flag) || w_->now() - copied_ <= kFresh) return true;
    const auto it = fresh_.find(flag);
    if (it == fresh_.end()) return false;
    if (w_->now() - it->second <= kFresh) return true;
    fresh_.erase(it);
    return false;
}

int Sync::put_mirror(uint32_t block) {
    uint8_t now[kBlockBytes];
    if (!w_->get_block(block, now)) return 0;
    const auto it = mirror_.find(block);
    int changed = 0;
    for (uint32_t f = 0; f < kFlagsPerBlock; ++f) {
        const uint8_t wanted = it != mirror_.end() ? it->second[f >> 3] : 0;
        if ((f & 7) == 0 && now[f >> 3] == wanted) {
            f += 7;  // eight that are alike
            continue;
        }
        const uint32_t flag = block * kFlagsPerBlock + f;
        const bool want = it != mirror_.end() && bit(it->second.data(), flag);
        if (bit(now, flag) == want || !flagtable::shared(flag)) continue;
        if (w_->write(flag, want)) {
            ++changed;
        } else {
            ++c_.refused;
        }
    }
    return changed;
}

void Sync::take_changes(const std::vector<Change>& changes) {
    for (const Change& c : changes) {
        if (flagtable::told_moment(c.flag)) {
            if (have_copy_ && !open_.count(c.flag)) hear(c);
            continue;
        }
        if (!flagtable::shared(c.flag)) {
            ++c_.refused;
            continue;
        }
        if (open_.count(c.flag)) continue;  // the host put this before ours
        if (have_copy_) {  // else it is in the copy that comes next: done before us
            w_->others_changed(c.flag, c.on, c.writer);
            writers_[c.flag] = c.writer;
        }
        mirror_set(c.flag, c.on);
        fresh_[c.flag] = w_->now();
        if (!w_->store_ready()) continue;
        uint8_t bytes[kBlockBytes];
        if (w_->get_block(c.flag / kFlagsPerBlock, bytes) && bit(bytes, c.flag) == c.on) {
            ++c_.same;
        } else if (w_->write(c.flag, c.on)) {
            ++c_.taken;
        } else {
            ++c_.refused;
        }
    }
}

void Sync::take_copy(const uint8_t* p, size_t count) {
    // Changes of ours that the host has not seen yet stay as they are here.
    std::vector<Change> ours;
    for (const auto& [flag, batch] : open_) {
        const auto it = mirror_.find(flag / kFlagsPerBlock);
        ours.push_back({flag, it != mirror_.end() && bit(it->second.data(), flag)});
    }
    mirror_.clear();
    for (size_t i = 0; i < count; ++i, p += 4 + kBlockBytes) {
        uint32_t block = 0;
        std::memcpy(&block, p, 4);
        mirror_[block].assign(p + 4, p + 4 + kBlockBytes);
    }
    if (!have_copy_) first_ = mirror_;
    for (const Change& c : ours) mirror_set(c.flag, c.on);
    have_copy_ = true;
    copied_ = w_->now();
    w_->log(text("the host's lasting flags are here: %u blocks with a flag that is on", static_cast<uint32_t>(count)));
    store_opened();
}

int Sync::put_all() {
    size_t n = 0;
    const uint32_t* blocks = flagtable::world_blocks(&n);
    int changed = 0;
    for (size_t i = 0; i < n; ++i) changed += put_mirror(blocks[i]);
    for (const auto& [block, bytes] : mirror_) {  // those the data names no flag of
        if (!std::binary_search(blocks, blocks + n, block)) changed += put_mirror(block);
    }
    c_.put_back += changed;
    return changed;
}

void Sync::store_opened() {
    if (role_ != Role::Guest && role_ != Role::Invader) return;
    if (!have_copy_ || !w_->store_ready()) return;
    if (role_ == Role::Guest) drop_calls();
    w_->log(text("the host's lasting flags are in our copy of its world: %u of them were different there",
                 static_cast<uint32_t>(put_all())));
}

void Sync::store_overwritten(const std::vector<uint32_t>& blocks, bool emptied) {
    if (role_ != Role::Guest && role_ != Role::Invader) return;
    if (!have_copy_ || !w_->store_ready()) return;
    int changed = 0;
    for (uint32_t block : blocks) {
        uint8_t now[kBlockBytes];
        if (!w_->get_block(block, now)) continue;
        for (uint32_t f = 0; f < kFlagsPerBlock; ++f) {
            const uint32_t flag = block * kFlagsPerBlock + f;
            const auto it = mirror_.find(block);
            const bool mine = it != mirror_.end() && bit(it->second.data(), flag), game = bit(now, flag);
            if (mine == game || !flagtable::shared(flag)) continue;
            // What came our way is right: it has every change of the host's world, in its order. A change that the hook on
            // the host's game does not see would show here.
            if (!fresh(flag) && c_.untold++ < 20) {
                w_->log(text("flag %u is %u in the game's own copy of the host's flags, and no message said so: ours stays",
                             flag, game));
            }
            if (w_->write(flag, mine)) {
                ++changed;
            } else {
                ++c_.refused;
            }
        }
    }
    c_.put_back += changed;
    if (changed) {
        w_->log(text("the game's own copy of the host's flags brought %u older value(s) of flags that changed a moment "
                     "ago: put back", static_cast<uint32_t>(changed)));
    }
    if (emptied) {
        store_opened();
    } else if (role_ == Role::Guest) {
        drop_calls();
    }
}

void Sync::load_ended() {
    if ((role_ != Role::Guest && role_ != Role::Invader) || !have_copy_ || !w_->store_ready()) return;
    if (role_ == Role::Guest) drop_calls();
    if (const int changed = put_all()) {
        w_->log(text("after the load %u of the host's lasting flags were put right", static_cast<uint32_t>(changed)));
    }
}

}  // namespace coop::flagsync
