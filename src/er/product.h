// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// The names that the FPS Unlock's files (fps-unlock-er/src/er) say in the log, in message boxes and for files, as Prepare to
// Co-op's. In the place of the FPS Unlock's own (fps-unlock-er/standalone/product.h), as refusal.h and addresses.inc here are.
#define PRODUCT_NAME "Prepare to Co-op"
#define PRODUCT_NAME_W L"Prepare to Co-op"
#define PRODUCT_THE "the co-op"
#define PRODUCT_THE_W L"the co-op"
#define PRODUCT_TO_PLAY "play the co-op"
#define PRODUCT_DOES_NOT_START "The co-op does not start"
#define PRODUCT_TAG "[coop] "

#define PRODUCT_EXE "PrepareToCoop-ER.exe"
#define PRODUCT_EXE_W L"PrepareToCoop-ER.exe"
#define PRODUCT_FOLDER "PrepareToCoop"
#define PRODUCT_FOLDER_W L"PrepareToCoop"
#define PRODUCT_DLL "er_prepare_to_coop.dll"
#define PRODUCT_DLL_PATH "PrepareToCoop\\er_prepare_to_coop.dll"
#define PRODUCT_DLL_PATH_W L"PrepareToCoop\\er_prepare_to_coop.dll"
#define PRODUCT_INI_W L"ER-Prepare-to-Coop.ini"
#define PRODUCT_LOG "ER-Prepare-to-Coop.log"
#define PRODUCT_LOG_W L"ER-Prepare-to-Coop.log"
#define PRODUCT_SECOND_LOG "ER-Prepare-to-Coop-second.log"
#define PRODUCT_SECOND_LOG_W L"ER-Prepare-to-Coop-second.log"
#define PRODUCT_DUMP_W L"ER-Prepare-to-Coop-crash.dmp"

#define PRODUCT_START_MUTEX_W L"Global\\PrepareToCoopERStart"
#define PRODUCT_LAUNCH_BLOCK_W L"Local\\PrepareToCoopER-%lu"
#define PRODUCT_REFUSED "refused-by-prepare-to-coop"

#define PRODUCT_SPEED_HINT_W \
    TR(L"How fast the game runs, in percent. Only while you play alone: in a session it is always the game's own.")

// INI keys whose values are text a player makes up: taken as they stand (settings.h).
constexpr const char* kProductTextKeys[] = {"password",   "cooppassword",       "lastpassword",  "uploadlogsto", "uploadlogsname",
                                            "dumpimage",  "testgraphicsconfig", "testclosegame", nullptr};
