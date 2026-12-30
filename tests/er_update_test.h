// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#pragma once

// Part of er_team_test: what GitHub's list of releases means (src/er/coop/updatelogic.h).
#include "../src/er/coop/updatelogic.h"

#include <cstdio>
#include <initializer_list>

namespace update_test {

using namespace coop::updates;

// A release as GitHub writes one: its own name and its author's before the files, the notes after them.
inline std::string release(const char* tag, std::initializer_list<const char*> files, const char* state = R"("draft":false,"prerelease":false)") {
    std::string s = std::string(R"({"url":"https://api.example.invalid/1","author":{"login":"someone","site_admin":false},"tag_name": ")") + tag +
                    R"(","name":"Prepare to Co-op )" + tag + R"(",)" + state + R"(,"assets":[)";
    const char* comma = "";
    for (const char* file : files) {
        s += std::string(comma) + R"({"name":")" + file + R"(","uploader":{"login":"someone"},"size":1,"browser_download_url":"https://example.invalid/)" + tag +
             "/" + file + R"("})";
        comma = ",";
    }
    return s + R"(],"body":"The 15\" notes, } {{ and Prepare-to-Coop-v99.0.0-ER.zip soon, by its \"browser_download_url\": \\"})";
}

inline int run() {
    int failed = 0;
    const auto check = [&failed](bool ok, const char* what) {
        if (ok) return;
        ++failed;
        std::printf("FAILED: %s\n", what);
    };
    const auto read = [](const std::string& body, const char* ours) { return read_answer(body, ours, "Prepare-to-Coop-v", "-ER.zip"); };

    // As the page is today: the Dark Souls editions' releases alone, all with higher numbers than ours.
    const std::string older = release("v3.7.0", {"Prepare-to-Coop-v3.7.0-PTDE.zip", "Prepare-to-Coop-v3.7.0-REMASTERED.zip"});
    const std::string today = "[" + release("v3.8.0", {"Prepare-to-Coop-v3.8.0-PTDE.zip", "Prepare-to-Coop-v3.8.0-REMASTERED.zip"}) + "," + older + "]";
    check(read(today, "0.1.0").releases == 2 && read(today, "0.1.0").version.empty() && !read(today, "0.1.0").newer,
          "releases without a file for Elden Ring: nothing to announce");

    // One release for all editions.
    const std::string all = "[" + release("v3.10.0", {"Prepare-to-Coop-v3.10.0-PTDE.zip", "Prepare-to-Coop-v3.10.0-ER.zip"}) + ",\n " + older + "]";
    check(read(all, "3.9.3").newer && read(all, "3.9.3").version == "3.10.0", "3.10 is newer than 3.9.3");
    check(!read(all, "3.10.0").newer && !read(all, "3.10").newer, "the same one is not");
    check(!read(all, "3.10.1").newer && !read(all, "4").newer, "nor an older one");

    // A release of its own, with its own number, behind a later one of the others.
    const std::string own = "[" + release("v3.9.0", {"Prepare-to-Coop-v3.9.0-PTDE.zip"}) + "," + release("er-1.0.0", {"Prepare-to-Coop-v1.0.0-ER.zip"}) + "," +
                            release("er-0.9.0", {"prepare-to-coop-v0.9.0-er.zip"}) + "]";
    check(read(own, "0.1.0").newer && read(own, "0.1.0").version == "1.0.0", "a later release of the others hides nothing");
    check(!read(own, "1.0.0").newer, "and the number of theirs is not ours");
    const std::string lower_case = "[" + release("a", {"prepare-to-coop-v0.9.0-er.zip"}) + "," + release("b", {"Prepare-to-Coop-v0.9.1-ER.zip"}) + "," + older + "]";
    check(read(lower_case, "0.1.0").version == "0.9.1", "the newest of them, wherever it stands");
    check(read("[" + release("a", {"prepare-to-coop-v0.9.0-er.zip"}) + "]", "0.1.0").version == "0.9.0", "a file name in small letters");

    const std::string soon = "[" + release("v4.0.0", {"Prepare-to-Coop-v4.0.0-ER.zip"}, R"("draft":false,"prerelease": true)") + "," +
                             release("v4.1.0", {"Prepare-to-Coop-v4.1.0-ER.zip"}, R"("draft":true,"prerelease":false)") + "]";
    check(read(soon, "0.1.0").releases == 2 && read(soon, "0.1.0").version.empty(), "a draft and a pre-release do not count");
    check(read("[" + release("v5.0.0", {"Prepare-to-Coop-v5.0.0-beta-ER.zip", "Prepare-to-Coop-v-ER.zip", "-ER.zip", "x"}) + "]", "1").version.empty(),
          "files with other names");

    check(!read("", "1").releases && !read("[]", "1").releases && !read("{}", "1").releases, "nothing in the answer");
    check(!read(R"({"message":"API rate limit exceeded","documentation_url":"x"})", "1").releases, "an error in the place of a list");
    check(!read(R"([{"tag_name":null,"x":"tag_name"}])", "1").releases, "a tag that is no text");
    for (const std::string& whole : {today, all, own}) {  // cut off anywhere: never a false word
        const Answer at_most = read(whole, "0.1.0");
        for (size_t n = 0; n < whole.size(); ++n) {
            const Answer a = read(whole.substr(0, n), "0.1.0");
            check(a.version.empty() || (a.version == at_most.version && at_most.newer), "an answer that was cut off");
        }
    }
    check(parse_version("99999999999999999999.1").size() == 2, "a number beyond all reason");
    return failed;
}

}  // namespace update_test
