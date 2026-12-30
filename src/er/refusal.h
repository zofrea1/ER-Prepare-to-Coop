// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring (the twin of src/ds3/refusal.h): the words of the message box for a run in which Prepare to Co-op does not
// start although the player did not turn it off (extension.cpp). In every run that gets this far the game is cut off from
// FromSoftware's servers and uses the co-op's save: without the two the launcher does not let it start (launch.h), and
// says so itself (not_started_text). Plain text and nothing of Windows, so a test program can print every box. And the
// words for a second copy of the game (coop/secondcopy.h).

#include <string>

namespace refusal {

constexpr const char* kPlayNormally = "To play normally: close the game and start Elden Ring from Steam, as always.";
constexpr const char* kSeeLog = "See ER-Prepare-to-Coop.log in the PrepareToCoop folder.";

struct Box {
    std::string why;        // one sentence, without its full stop
    std::string fix;        // what the player does to play co-op, without the full stop; empty: nothing to say
    std::string save_ext = "ptc";
};

inline std::string text(const Box& b) {
    std::string t = "Prepare to Co-op is off for this run.\n\nWhy: " + b.why +
                    ".\n\nThe game stays cut off from FromSoftware's servers for this run, and it does not touch your normal "
                    "save (it uses the co-op's, ER0000." + b.save_ext + ").";
    if (!b.fix.empty()) t += "\n\nTo play co-op: " + b.fix + ".";
    return t + "\n\n" + kPlayNormally + "\n\n" + kSeeLog;
}

// The launcher's box when it ended the game before its first instruction. `why`: one sentence, without its full stop.
inline std::string not_started_text(const std::string& why) {
    return "Elden Ring was not started.\n\nWhy: " + why +
           ".\n\nWithout this the co-op cannot keep the game away from FromSoftware's servers and from your normal save, so "
           "it does not start it at all. No save was touched.\n\n" + kSeeLog;
}

// The launcher's box after the DLL has ended the running game (coop/cutoff.cpp, close_game: PrepareToCoop-ER.exe --say
// WORD). Empty: no such word.
inline std::string said_text(const std::string& word) {
    if (word == "went-online") {
        return "Elden Ring tried to go online while Prepare to Co-op was on.\n\nPrepare to Co-op has closed the game: "
               "FromSoftware's servers were not reached.\n\n" + std::string(kSeeLog);
    }
    if (word == "patch-gone") {
        return "Something undid Prepare to Co-op's block of the game's login, and it could not be put back.\n\nPrepare to "
               "Co-op has closed the game: FromSoftware's servers were not reached.\n\nStart the game again. If this comes "
               "back, take out any other mod.\n\n" + std::string(kSeeLog);
    }
    return "";
}

// The box of a second start whose first copy has no window that answers (coop/secondcopy.h). ASCII.
inline std::string second_copy_text() {
    return "Elden Ring is already running, and only one copy of it can run at a time. This one closes now. It has "
           "not touched any save.\n\n"
           "The other copy has no window, or one that does not answer. It may still be starting or closing: wait half a "
           "minute and start the co-op again.\n\n"
           "If this message comes back, the other copy hangs. Open the Task Manager (Ctrl+Shift+Esc), end "
           "eldenring.exe on the Details tab, and start the co-op again. On a Steam Deck or Linux, stop the game in "
           "Steam. A restart of the PC always helps. If somebody else is signed in on this PC too, the game may be "
           "running there.";
}

}  // namespace refusal
