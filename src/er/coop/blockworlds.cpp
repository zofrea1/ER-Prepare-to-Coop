// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "blockworlds.h"

#include "../addr.h"
#include "game.h"
#include "hook.h"
#include "log.h"
#include "rules.h"

namespace coop::blockworlds {
namespace {

Loaded g_loaded;
bool g_in = false;  // all of it or nothing: a block that one call knows by another number than the next would have no owner

// Its state is asked for in there, and its owner noted.
void __fastcall hk_loaded(uintptr_t man, const uint32_t* block) {
    if (g_in && coop::rules::together() && coop::game::persons_world()) {
        if (!g_loaded.add(*block)) LOG_ERROR("[coop] Sign: no room to keep %s apart", coop::game::map_name(*block).c_str());
        if (g_loaded.count() == 1) LOG_INFO("[coop] Sign: %s and the blocks after it have owners of their own", coop::game::map_name(*block).c_str());
    }
    coop::at<void __fastcall(uintptr_t, const uint32_t*)>(addr::kBlockLoaded)(man, block);
}
void __fastcall hk_note_loaded(uintptr_t owners, const uint32_t* block) {
    const uint32_t listed = g_loaded.listed(*block);
    coop::at<void __fastcall(uintptr_t, const uint32_t*)>(addr::kNoteLoaded)(owners, &listed);
}
void __fastcall hk_note_unloaded(uintptr_t owners, const uint32_t* block) {
    const uint32_t listed = g_loaded.listed(*block);
    coop::at<void __fastcall(uintptr_t, const uint32_t*)>(addr::kNoteUnloaded)(owners, &listed);
    g_loaded.take(*block);
}
uint64_t __fastcall hk_looks_if_mine(uintptr_t owners, const uint32_t* block) {
    const uint32_t listed = g_loaded.listed(*block);
    return coop::at<uint64_t __fastcall(uintptr_t, const uint32_t*)>(addr::kLooksIfMine)(owners, &listed);
}
uint64_t* __fastcall hk_looks_for_owner(uintptr_t owners, uint64_t* id, const uint32_t* block) {
    const uint32_t listed = g_loaded.listed(*block);
    return coop::at<uint64_t* __fastcall(uintptr_t, uint64_t*, const uint32_t*)>(addr::kLooksForOwner)(owners, id, &listed);
}
// (From the lists: the host's own word, or packet 36.)
void __fastcall hk_owner_changed(uintptr_t waits, const uint32_t* number, const uint64_t* id) {
    const uint32_t block = g_loaded.ours(*number);
    if (block != kNone) coop::at<void __fastcall(uintptr_t, const uint32_t*, const uint64_t*)>(addr::kOwnerChanged)(waits, &block, id);
}
// The host answers whoever has loaded a block, by the number in packet 35. The load waits for it under the map's own.
// Three ways to say it: nobody had the block before; it has an owner; and what is added when that owner is the host.
template <const addr::Site& Tell>
void __fastcall hk_tell_loader(void* self, const uint64_t* id, const uint32_t* number) {
    const uint32_t block = plain(*number);
    coop::at<void __fastcall(void*, const uint64_t*, const uint32_t*)>(Tell)(self, id, &block);
}

}  // namespace

int install() {
    using coop::rules::redirect;
    int failed = 0;
    failed += !redirect(addr::kTellLoaderCall, addr::kTellBlockState, reinterpret_cast<const void*>(&hk_tell_loader<addr::kTellBlockState>));
    failed += !redirect(addr::kTellOwnedCall, addr::kTellOwned, reinterpret_cast<const void*>(&hk_tell_loader<addr::kTellOwned>));
    failed += !redirect(addr::kTellHostsCall, addr::kTellHosts, reinterpret_cast<const void*>(&hk_tell_loader<addr::kTellHosts>));
    failed += !redirect(addr::kOwnerChangedCall, addr::kOwnerChanged, reinterpret_cast<const void*>(&hk_owner_changed));
    failed += !redirect(addr::kLooksIfMineCall, addr::kLooksIfMine, reinterpret_cast<const void*>(&hk_looks_if_mine));
    failed += !redirect(addr::kLooksForOwnerCall, addr::kLooksForOwner, reinterpret_cast<const void*>(&hk_looks_for_owner));
    failed += !redirect(addr::kNoteLoadedCall, addr::kNoteLoaded, reinterpret_cast<const void*>(&hk_note_loaded));
    failed += !redirect(addr::kNoteUnloadedCall, addr::kNoteUnloaded, reinterpret_cast<const void*>(&hk_note_unloaded));
    failed += !redirect(addr::kBlockLoadedCall, addr::kBlockLoaded, reinterpret_cast<const void*>(&hk_loaded));
    g_in = !failed;
    if (failed) LOG_ERROR("[coop] Sign: the blocks of a person's world have the same owners as the shared world's");
    return failed;
}

}  // namespace coop::blockworlds
