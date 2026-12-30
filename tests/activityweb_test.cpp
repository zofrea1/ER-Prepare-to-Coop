// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// The activity page's part in the games of Elden Ring and Dark Souls III (src/shared/activityweb.h): the page's file read, and
// when a world is told to it. With an argument the page's real file is read over the network as well ("er" or "ds3").
#include "../src/shared/activityweb.h"

#include <cstdio>
#include <string>

using namespace coop::activityweb;

namespace {
int g_wrong = 0;
void is(const char* what, bool ok) {
    if (!ok) ++g_wrong;
    std::printf("%s %s\n", ok ? "ok   " : "WRONG", what);
}
const char kFile[] =
    R"({"t":"2026-12-26T16:03:00Z","worlds":5,"players_in_worlds":14,"coop_players":11,"invaders":3,"boss_fights":1,"areas":[{"code":"61000","area":"Limgrave","worlds":1,"players":3}],)"
    R"("world_list":[{"area":"Miquella\u0027s Haligtree","players":7,"free_play":true,"password":null,"player_covenants":[{"role":"host","level":120},{"role":"co-op","level":null}]},)"
    R"({"area":"Limgrave","players":3,"password":false,"free_play":false,"player_covenants":null},{"area":"Caelid","players":1,"password":false,"free_play":false},)"
    R"({"area":"Limgrave","players":2,"password":true,"free_play":false,"version":"1.0.0 }]"},{"area":"","players":1,"password":true,"free_play":false}],"week":{"worlds":99}})";
}  // namespace

int main(int argc, char** argv) {
    Numbers n;
    is("a file of the page is read", parse(kFile, &n));
    is("the head's numbers", n.worlds == 5 && n.players == 14 && n.invaders == 3 && n.bosses == 1);
    is("the free play world, an apostrophe in its area", n.free.worlds == 1 && n.free.players == 7 && n.free.areas == "Miquella's Haligtree 7");
    is("the open worlds, most players first", n.open.worlds == 2 && n.open.players == 4 && n.open.areas == "Limgrave 3, Caelid 1");
    is("the worlds with a password, one with no area", n.pass.worlds == 2 && n.pass.players == 3 && n.pass.areas == "Limgrave 2");
    is("nobody plays", parse(R"({"worlds":0,"players_in_worlds":0,"world_list":[]})", &n) && n.worlds == 0 && n.open.worlds == 0);
    is("the players in game, when the page says it", n.in_game == 0 && parse(R"({"worlds":0,"players_in_worlds":0,"players_in_game":7,"world_list":[]})", &n) && n.in_game == 7);
    is("something else is not the page's", !parse("<html>404</html>", &n) && !parse("", &n));
    is("a file cut short does no harm", parse(std::string(kFile).substr(0, 400), &n));

    Reporter r;
    const std::string alone = r.due(0, false, "");
    is("no world: the game says at once that it runs, one number", alone.size() == 22 && alone.compare(0, 5, "game=") == 0 && alone.back() == '\n');
    is("... and again after a minute, the same", r.due(59, false, "").empty() && r.due(60, false, "") == alone && r.due(61, false, "").empty());
    const std::string first = r.due(70, true, "a=1\n");
    is("a world is told at once, with the game's number", first.size() == 46 && first.compare(0, 3, "id=") == 0 && first.substr(20) == alone + "a=1\n");
    is("the same again only after a minute", r.due(129, true, "a=1\n").empty() && r.due(130, true, "a=1\n") == first);
    is("a change after ten seconds", r.due(139, true, "a=2\n").empty() && r.due(140, true, "a=2\n") == first.substr(0, 42) + "a=2\n");
    is("its end is told once", r.due(141, false, "") == first.substr(0, 42) + "bye=1\n" && r.due(142, false, "").empty());
    is("... and then the game alone again", r.due(200, false, "").empty() && r.due(201, false, "") == alone);
    const std::string next = r.due(202, true, "a=1\n");
    is("another world, another number, the same game", next.size() == 46 && next.substr(0, 20) != first.substr(0, 20) && next.substr(20) == first.substr(20));
    Reporter other;
    is("without a kept number, one for this run", other.due(0, false, "") != alone);
    other.set_game(0x1234);
    is("the kept number is the one that is said", other.due(100, false, "") == "game=0000000000001234\n");

    wchar_t temp[MAX_PATH] = L"";
    GetTempPathW(MAX_PATH, temp);
    const std::wstring folder = std::wstring(temp) + L"ptc_activityweb_test_" + std::to_wstring(GetCurrentProcessId()), file = L"activity-er.txt";
    const int64_t day = 24 * 3600, t = 1'800'000'000;
    const uint64_t number = own_number(folder, file, t);
    is("the PC's number is made once and kept", number && own_number(folder, file, t + 5) == number && own_number(folder, file, t + 29 * day) == number);
    is("another game, another number", own_number(folder, L"activity-ds3.txt", t) != number);
    const uint64_t later = own_number(folder, file, t + 30 * day);
    is("after 30 days a new one, kept as well", later != number && own_number(folder, file, t + 31 * day) == later);
    is("a clock set back: a new one", own_number(folder, file, t) != later);
    FILE* f = nullptr;
    if (!_wfopen_s(&f, (folder + L"\\" + file).c_str(), L"w") && f) std::fputs("rubbish", f), fclose(f);
    const uint64_t after = own_number(folder, file, t);
    is("a broken file: a new one, kept", after && own_number(folder, file, t) == after);
    is("no folder: a number for this run", own_number(L"", file, t) && own_number(L"Q:\\no such place\\at all", file, t));
    DeleteFileW((folder + L"\\" + file).c_str());
    DeleteFileW((folder + L"\\activity-ds3.txt").c_str());
    RemoveDirectoryW(folder.c_str());

    if (argc > 1) {
        const std::string game = argv[1];
        const std::wstring path = L"/ptc/" + std::wstring(game.begin(), game.end()) + L"/data/latest.json";
        std::string body, why;
        is("the real page's file is read", request(L"Prepare-to-Coop/test", L"GET", path.c_str(), "", &body, &why) && parse(body, &n));
        std::printf("      %d player(s) in %d world(s) %s\n", n.players, n.worlds, why.c_str());
    }
    std::printf(g_wrong ? "activityweb: %d WRONG\n" : "activityweb: all passed\n", g_wrong);
    return g_wrong != 0;
}
