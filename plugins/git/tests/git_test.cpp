// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
// The plugin against throwaway repositories in a temporary folder: no network, nothing of the user's is touched.
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>

#include "Pages.hpp"
#include "Parse.hpp"

using namespace gitp;
using lr::mcdu::Key;
using lr::mcdu::Screen;

static int failed = 0;
#define CHECK(x) do { if (!(x)) { ++failed; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); } } while (0)

static std::string row(const Screen& s, int r) {
    std::string t;
    for (int c = 0; c < lr::mcdu::kCols; ++c) t += lr::mcdu::glyphBytes(s.at(r, c).ch);
    return t;
}
static bool has(const Screen& s, const std::string& what) {
    for (int r = 0; r < lr::mcdu::kRows; ++r)
        if (row(s, r).find(what) != std::string::npos) return true;
    return false;
}
static void print(const Screen& s) {
    for (int r = 0; r < lr::mcdu::kRows; ++r) std::printf("|%s|\n", row(s, r).c_str());
    std::printf("\n");
}
static void sh(const std::string& cmd) {
    if (std::system(("set -e; " + cmd).c_str()) != 0) ++failed, std::printf("FAIL command: %s\n", cmd.c_str());
}

static void testParsers() {
    Repo r;
    std::vector<FileChange> f;
    const std::string st = std::string("# branch.oid abc\0# branch.head main\0# branch.upstream origin/main\0# branch.ab +2 -3\0# stash 1\0", 95) +
                           std::string("1 M. N... 100644 100644 100644 aaa bbb a dir/file one.txt\0", 58) + std::string("2 R. N... 100644 100644 100644 aaa bbb R100 new.txt\0old.txt\0", 60) +
                           std::string("1 .M N... 100644 100644 100644 aaa bbb b.txt\0", 45) + std::string("? c.txt\0", 8) + std::string("u UU N... 1 1 1 1 a b c d.txt\0", 30);
    parseStatus(st, r, &f);
    CHECK(r.branch == "main" && r.upstream == "origin/main" && r.toPush == 2 && r.toPull == 3 && r.stashes == 1);
    CHECK(f.size() == 5 && r.changes == 5 && r.staged == 2 && r.conflicts == 1);
    CHECK(f.size() == 5 && f[0].path == "a dir/file one.txt" && f[0].staged && !f[0].unstaged && f[1].path == "new.txt" && f[1].from == "old.txt" && f[3].isNew && f[4].path == "d.txt");

    const auto n = parseNumstat(std::string("3\t1\ta b.txt\0-\t-\tpic.png\0", 25) + std::string("1\t0\t\0old\0new\0", 13));
    CHECK(n.size() == 3 && n[0].path == "a b.txt" && n[0].added == 3 && n[1].added == -1 && n[2].path == "new" && n[2].from == "old");

    CHECK(githubSlug("https://github.com/Me/repo.git") == "Me/repo" && githubSlug("git@github.com:Me/my.repo.git") == "Me/my.repo");
    CHECK(githubSlug("https://github.com/Me/repo/") == "Me/repo" && githubSlug("ssh://git@github.com:22/Me/repo") == "Me/repo");
    CHECK(githubSlug("https://gitlab.com/Me/repo").empty() && githubSlug("https://notgithub.com/Me/repo").empty() && githubSlug("/srv/repo.git").empty());

    Job j;
    j.kind = JobKind::Push;
    j.steps = stepsOf(j.kind);
    startStep(j, 0);
    CHECK(readProgress("Counting objects:  50% (1/2)", j) && j.at == 1 && j.steps[1].percent == 50 && j.steps[0].state == Step::State::Ok);
    CHECK(readProgress("Writing objects:  34% (103/302), 5.73 MiB | 58.14 MiB/s", j) && j.at == 3 && j.steps[3].percent == 34);
    CHECK(j.count == "103/302" && j.size == "5.73 MiB" && j.speed == "58.14 MiB/s");
    CHECK(readProgress("remote: Resolving deltas: 100% (1/1), done.", j) && j.at == 4 && j.size.empty());
    CHECK(!readProgress("To https://github.com/Me/repo.git", j));
    j.kind = JobKind::Pull;
    j.steps = stepsOf(j.kind);
    j.at = 0;
    CHECK(readProgress("remote: Compressing objects: 100% (4/4), done.", j) && j.at == 1 && j.steps[1].percent == 100);
    CHECK(readProgress("Unpacking objects: 100% (3/3), 300 bytes | 300.00 KiB/s, done.", j) && j.at == 2 && j.speed == "300.00 KiB/s");

    const auto runs = parseRuns(R"({"workflow_runs":[{"id":3,"name":"Build","status":"in_progress","conclusion":null,"html_url":"https://x","updated_at":"2027-01-02T12:00:00Z"},
        {"id":2,"name":"Tests","status":"completed","conclusion":"failure","updated_at":"x"},{"id":1,"name":"Build","status":"completed","conclusion":"success"},{"id":"bad"}]})");
    CHECK(runs.size() == 3 && runs[0].state == Run::State::Running && runs[0].time > 1700000000 && runs[1].state == Run::State::Failed && newestOfEach(runs).size() == 2);
    CHECK(parseRuns("not json").empty() && parseRuns("[]").empty());

    CHECK(reason("fatal: unable to access 'https://github.com/': Could not resolve host: github.com") == "NO NETWORK");
    CHECK(reason("fatal: something else entirely went wrong here").size() <= 24);
    CHECK(mcduText("\xc3\x89t\xc3\xa9 \xe2\x86\x92 ok") == "ETE ? OK");
    CHECK(age(100, 100) == "NOW" && age(0, 100).empty() && age(1, 90001) == "25H" && age(1, 86400 * 8) == "7D");
}

struct Unit {
    Service svc{[](const std::string&) {}};
    Pages pages{svc};
    Screen s;
    bool until(const std::string& what, int seconds = 8) {
        for (int i = 0; i < seconds * 20; ++i) {
            pages.render(s);
            if (has(s, what)) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        std::printf("never shown: %s\n", what.c_str());
        print(s);
        std::printf("stopped there\n");  // what follows needs it
        std::fflush(stdout);
        std::_Exit(1);
    }
    void key(Key k) {
        pages.render(s);
        pages.onKey(k);
        pages.render(s);
    }
    void type(const std::string& t) {
        for (char c : t) key(c == ' ' ? Key::Space : c == ':' ? Key::Ovfy : c >= '1' && c <= '9' ? static_cast<Key>(static_cast<int>(Key::D1) + c - '1') : static_cast<Key>(static_cast<int>(Key::A) + c - 'A'));
    }
};

int main() {
    testParsers();
    char dir[] = "/tmp/git-plugin-test-XXXXXX";
    if (!mkdtemp(dir)) return 1;
    const std::string top = dir;
    setenv("HOME", dir, 1);  // no settings of the user's: no signing, no hooks, no logins
    setenv("GIT_CONFIG_NOSYSTEM", "1", 1);
    sh("cd " + top + "; git config --global user.name T; git config --global user.email t@example.com; git config --global init.defaultBranch main; git config --global protocol.file.allow always;"
       "git init -q --bare srv.git; mkdir -p repos/deep; git init -q repos/deep/alpha; cd repos/deep/alpha; echo one > one.txt; echo two > two.txt; git add .; git commit -qm 'First: caf\xc3\xa9';"
       "git remote add origin " + top + "/srv.git; git push -q -u origin main; cd " + top + "; git clone -q srv.git other; git init -q repos/lonely; mkdir -p repos/node_modules/x; git init -q repos/node_modules/x/y;"
       "git init -q repos/deep/alpha/sub; echo sub/ > repos/deep/alpha/.git/info/exclude");
    {
        Unit u;
        u.pages.shown(true);
        Settings s;
        s.fetchMinutes = 0;
        u.svc.start(s);
        CHECK(u.until("NO REPO"));
        s.folders = {"~/repos"};
        u.svc.configure(s);
        CHECK(u.until("<ALPHA") && u.until("LONELY"));
        CHECK(u.svc.snapshot().repos.size() == 2);  // not the submodule, nor what is in node_modules

        // one change staged and committed, with a file that stays
        sh("cd " + top + "/repos/deep/alpha; echo more >> one.txt; echo new > 'a file.txt'");
        u.svc.setShown(true);
        u.key(Key::L1);
        for (int i = 0; i < 3 && !has(u.s, "ALPHA"); ++i) u.key(Key::RightArrow);
        CHECK(u.until("2 FILES>"));
        print(u.s);
        u.key(Key::R1);
        CHECK(u.until("ONE.TXT") && has(u.s, "A FILE.TXT") && has(u.s, "+1 -0") && has(u.s, "NEW") && has(u.s, "0/2 STAGED"));
        u.key(Key::L1);
        CHECK(u.until("1/2 STAGED"));
        print(u.s);
        u.key(Key::L1);
        CHECK(u.until("0/2 STAGED"));
        u.key(Key::L5);
        CHECK(u.until("2/2 STAGED"));
        u.key(Key::L5);
        CHECK(u.until("0/2 STAGED"));
        u.key(Key::L1);
        CHECK(u.until("1/2 STAGED"));
        u.key(Key::R6);
        u.key(Key::R6);
        CHECK(has(u.s, "NO MESSAGE"));
        u.type("FIX: ADD A LINE");
        u.key(Key::L1);
        CHECK(has(u.s, "Fix: add a line"));
        print(u.s);
        u.key(Key::R6);
        CHECK(u.until("COMMITTED") && u.until("\xe2\x86\x91" "1") && u.until("1 FILE>"));

        // pushed through the preview
        u.key(Key::R5);
        CHECK(has(u.s, "TMPY") && has(u.s, "PUSH*") && u.until("FIX: ADD A LINE"));
        print(u.s);
        u.key(Key::L6);
        CHECK(!has(u.s, "TMPY"));
        u.key(Key::R5);
        u.key(Key::R6);
        CHECK(u.until("PUSHED 1") && has(u.s, "REMOTE CHECK"));
        print(u.s);
        u.key(Key::L6);
        sh("test \"$(git -C " + top + "/srv.git log -1 --format=%s main)\" = 'Fix: add a line'");

        // something to pull, found by FETCH
        sh("cd " + top + "/other; git pull -q; echo x > three.txt; echo y >> two.txt; git add .; git commit -qm 'From elsewhere'; git push -q");
        CHECK(u.until("<FETCH"));
        u.key(Key::L5);
        CHECK(u.until("1 TO PULL"));
        u.key(Key::L6);
        CHECK(u.until("PULL>"));
        u.key(Key::R5);
        CHECK(u.until("FROM ELSEWHERE"));
        u.key(Key::R6);
        CHECK(u.until("PULLED 1") && has(u.s, "THREE.TXT") && has(u.s, "2 FILES UPDATED"));
        print(u.s);
        u.key(Key::L6);

        // stash takes the new file too
        CHECK(u.until("1 FILE>"));
        u.key(Key::L4);
        CHECK(u.until("A FILE.TXT"));
        u.key(Key::R6);
        CHECK(u.until("STASHED") && u.until("1 STASHED") && u.until("NONE"));

        // a commit refused by a hook gives the message back
        sh("cd " + top + "/repos/deep/alpha; echo z > z.txt; git add z.txt; printf '#!/bin/sh\\nexit 1\\n' > .git/hooks/pre-commit; chmod +x .git/hooks/pre-commit");
        CHECK(u.until("1 FILE>"));
        u.key(Key::Sec);
        CHECK(u.until("1 FILE"));
        u.type("KEEP ME");
        u.key(Key::L1);
        u.key(Key::R6);
        CHECK(u.until("FAILED") && has(u.s, "KEEP ME"));
        sh("rm " + top + "/repos/deep/alpha/.git/hooks/pre-commit");
        u.key(Key::R3);  // then push
        u.key(Key::R6);
        CHECK(u.until("COMMITTED, PUSHED 1"));

        // both sides moved: no pull, no push
        sh("cd " + top + "/other; git pull -q; echo q > q.txt; git add .; git commit -qm Q; git push -q; cd ../repos/deep/alpha; echo w > w.txt; git add .; git commit -qm W; git fetch -q");
        u.key(Key::L6);
        CHECK(u.until("PULL>") && u.until("\xe2\x86\x93" "1"));
        u.key(Key::R5);
        CHECK(has(u.s, "DIVERGED"));

        u.key(Key::Fpln);
        CHECK(u.until("FIRST: CAFE"));
        print(u.s);
        u.key(Key::L5);
        CHECK(u.until("LINES") && u.until("+2 -0"));
        u.key(Key::Atc);
        CHECK(has(u.s, "NOT ON GITHUB"));

        u.key(Key::Data);
        sh("mv " + top + "/srv.git " + top + "/gone.git");
        u.key(Key::R6);
        CHECK(u.until("1 FAILED") && has(u.s, "NO REMOTE") && has(u.s, "RETRY*"));
        print(u.s);
        u.key(Key::L6);
        CHECK(has(u.s, "FETCH ALL*"));
        print(u.s);

        // every key on every page, in any order: nothing thrown, nothing drawn outside
        std::srand(7);
        for (int i = 0; i < 3000; ++i) {
            const Key k = static_cast<Key>(std::rand() % lr::mcdu::kKeyCount);
            if (k == Key::R6 || k == Key::L4 || k == Key::L5 || k == Key::R5 || k == Key::Menu) continue;
            u.pages.onKey(k);
            u.pages.render(u.s);
        }
        u.svc.stop();
    }
    {  // cancelling reaches the command
        RunOptions o;
        int asked = 0;
        o.cancel = [&] { return ++asked > 3; };
        const auto t = std::chrono::steady_clock::now();
        const Result r = run({"sleep", "20"}, o);
        CHECK(r.cancelled && !r.ok() && std::chrono::steady_clock::now() - t < std::chrono::seconds(5));
        CHECK(run({"no-such-command-here"}).exit == 127);
    }
    std::filesystem::remove_all(top);
    std::printf(failed ? "%d check(s) failed\n" : "all checks passed\n", failed);
    return failed ? 1 : 0;
}
