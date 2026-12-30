// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Who is playing, in the Co-op settings: the activity page's own numbers (zors.dev/ptc/er; counts only, no names), read once
// when the game starts and once a minute while the settings are open. The whole page opens in the Steam overlay's browser.
// And the other way round: the page knows of our world by our own word (src/shared/activityweb.h), while it is open.
// Once a minute it is also told that this game runs, for its "players in game" (a random number of this PC's, 30 days the same).
// ShowActivity = false: nothing is asked and nothing is sent.
namespace coop::activity {

// `report`: our world is told to the page (not a test machine's).
void start(bool on, bool report);
void tick();  // the co-op tick

// The Co-op page's live lines (SettingsMenuRow::live / live_help / action).
void row_now(wchar_t* out, int size);
void help_now(wchar_t* out, int size);
void row_open(wchar_t* out, int size);
void help_open(wchar_t* out, int size);
void row_free(wchar_t* out, int size);
void help_free(wchar_t* out, int size);
void row_page(wchar_t* out, int size);
void open_page();

// Diagnostics: `activity [ask|page|words]`. False when the line is not ours.
bool remote(const char* line, char* reply, size_t size);

}  // namespace coop::activity
