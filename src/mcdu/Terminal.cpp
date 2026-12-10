// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "mcdu/Terminal.hpp"

#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <utility>
#include <vector>

extern char** environ;

namespace lr::mcdu {

namespace {
constexpr size_t kMaxReadPerCall = 64u << 10;  // a flood of output is read over several turns of the MCDU's loop
constexpr size_t kMaxReplies = 256;

// xterm's eight colours as the unit's: blue is hard to read on it, so cyan; yellow as amber, as the aircraft's
Color basicColor(int n) {
    static constexpr Color kMap[8] = {Color::Grey, Color::Red, Color::Green, Color::Amber, Color::Cyan, Color::Magenta, Color::Cyan, Color::White};
    return kMap[n & 7];
}

Color rgbColor(int r, int g, int b) {
    const int hi = std::max({r, g, b}), lo = std::min({r, g, b});
    if (hi - lo < 48) return hi > 150 ? Color::White : Color::Grey;
    const bool R = r > hi * 2 / 3, G = g > hi * 2 / 3, B = b > hi * 2 / 3;
    if (R && G && !B) return Color::Amber;
    if (R && B && !G) return Color::Magenta;
    if (G && B) return Color::Cyan;
    if (R) return Color::Red;
    if (G) return Color::Green;
    return Color::Cyan;
}

Color paletteColor(int i) {
    if (i < 16) return basicColor(i % 8);
    if (i < 232) {
        const int c = i - 16;
        auto level = [](int v) { return v ? 55 + v * 40 : 0; };
        return rgbColor(level(c / 36), level(c / 6 % 6), level(c % 6));
    }
    return i > 243 ? Color::White : Color::Grey;
}

// Lines and blocks the unit cannot draw, as ASCII; marks that add to the letter before them: nothing
char32_t plainGlyph(char32_t ch) {
    if (ch >= 0x2500 && ch <= 0x257f) {
        switch (ch) {
            case 0x2500: case 0x2501: case 0x2504: case 0x2505: case 0x2508: case 0x2509: case 0x254c: case 0x254d: case 0x2550: return U'-';
            case 0x2502: case 0x2503: case 0x2506: case 0x2507: case 0x250a: case 0x250b: case 0x254e: case 0x254f: case 0x2551: return U'|';
            default: return U'+';
        }
    }
    if (ch >= 0x2580 && ch <= 0x259f) return U'#';
    if (ch == 0x2026) return U'.';
    return ch;
}
bool zeroWidth(char32_t ch) { return (ch >= 0x300 && ch <= 0x36f) || (ch >= 0x200b && ch <= 0x200f) || ch == 0xfe0f || ch == 0xfe0e; }
}  // namespace

// ---------------------------------------------------------------- the emulator

void TermEmulator::reset() {
    v_.cells.fill(TermCell{});
    v_.row = v_.col = 0;
    v_.cursorShown = true;
    v_.appCursor = false;
    state_ = State::Ground;
    wrapPending_ = false;
    color_ = Color::White;
    top_ = 0, bottom_ = kTermRows - 1;
    savedRow_ = savedCol_ = 0;
    savedColor_ = Color::White;
    alt_ = false;
    utf8Left_ = 0;
}

std::string TermEmulator::takeReplies() { return std::exchange(replies_, {}); }

int TermEmulator::param(size_t i, int fallback) const { return i < paramCount_ && params_[i] > 0 ? params_[i] : fallback; }

void TermEmulator::clearCells(int r, int from, int to) {
    for (int c = std::max(from, 0); c < std::min(to, kTermCols); ++c) cell(r, c) = TermCell{U' ', color_};
}

void TermEmulator::scrollUp(int top, int bottom, int n) {
    n = std::min(n, bottom - top + 1);
    if (n <= 0) return;
    for (int r = top; r <= bottom - n; ++r)
        for (int c = 0; c < kTermCols; ++c) cell(r, c) = cell(r + n, c);
    for (int r = bottom - n + 1; r <= bottom; ++r) clearCells(r, 0, kTermCols);
}

void TermEmulator::scrollDown(int top, int bottom, int n) {
    n = std::min(n, bottom - top + 1);
    if (n <= 0) return;
    for (int r = bottom; r >= top + n; --r)
        for (int c = 0; c < kTermCols; ++c) cell(r, c) = cell(r - n, c);
    for (int r = top; r < top + n; ++r) clearCells(r, 0, kTermCols);
}

void TermEmulator::lineFeed() {
    if (v_.row == bottom_) scrollUp(top_, bottom_, 1);
    else if (v_.row < kTermRows - 1) ++v_.row;
}

void TermEmulator::reverseIndex() {
    if (v_.row == top_) scrollDown(top_, bottom_, 1);
    else if (v_.row > 0) --v_.row;
}

void TermEmulator::print(char32_t ch) {
    if (zeroWidth(ch)) return;
    ch = plainGlyph(ch);
    if (wrapPending_) {
        v_.col = 0;
        lineFeed();
        wrapPending_ = false;
    }
    cell(v_.row, v_.col) = TermCell{ch, color_};
    if (v_.col == kTermCols - 1) wrapPending_ = true;
    else ++v_.col;
}

void TermEmulator::altScreen(bool on) {
    if (on == alt_) return;
    if (on) {
        mainCells_ = v_.cells;
        mainRow_ = v_.row, mainCol_ = v_.col;
        v_.cells.fill(TermCell{});
    } else {
        v_.cells = mainCells_;
        v_.row = mainRow_, v_.col = mainCol_;
    }
    alt_ = on;
    wrapPending_ = false;
}

void TermEmulator::sgr() {
    if (paramCount_ == 0) {
        color_ = Color::White;
        return;
    }
    for (size_t i = 0; i < paramCount_; ++i) {
        const int p = params_[i];
        if (p == 0 || p == 39) color_ = Color::White;
        else if (p >= 30 && p <= 37) color_ = basicColor(p - 30);
        else if (p >= 90 && p <= 97) color_ = basicColor(p - 90);
        else if (p == 38 || p == 48) {  // 256 colours or RGB; a background is read past, not shown
            if (i + 2 < paramCount_ && params_[i + 1] == 5) {
                if (p == 38) color_ = paletteColor(params_[i + 2]);
                i += 2;
            } else if (i + 4 < paramCount_ && params_[i + 1] == 2) {
                if (p == 38) color_ = rgbColor(params_[i + 2], params_[i + 3], params_[i + 4]);
                i += 4;
            }
        }
    }
}

void TermEmulator::csi(char final) {
    const int n = param(0, 1);
    auto clampCursor = [this] {
        v_.row = std::clamp(v_.row, 0, kTermRows - 1);
        v_.col = std::clamp(v_.col, 0, kTermCols - 1);
        wrapPending_ = false;
    };
    if (private_ == '?') {
        if (final != 'h' && final != 'l') return;
        const bool on = final == 'h';
        for (size_t i = 0; i < std::max<size_t>(paramCount_, 1); ++i) {
            const int mode = params_[i];
            if (mode == 1) v_.appCursor = on;
            else if (mode == 25) v_.cursorShown = on;
            else if (mode == 47 || mode == 1047) altScreen(on);
            else if (mode == 1049) {  // the cursor is saved with it
                if (on) savedRow_ = v_.row, savedCol_ = v_.col;
                altScreen(on);
                if (!on) v_.row = savedRow_, v_.col = savedCol_;
            }
        }
        return;
    }
    if (private_ != 0) {
        if (private_ == '>' && final == 'c') replies_ += "\x1b[>0;0;0c";
        return;
    }
    switch (final) {
        case 'A': v_.row -= n; clampCursor(); break;
        case 'B': case 'e': v_.row += n; clampCursor(); break;
        case 'C': case 'a': v_.col += n; clampCursor(); break;
        case 'D': v_.col -= n; clampCursor(); break;
        case 'E': v_.row += n, v_.col = 0; clampCursor(); break;
        case 'F': v_.row -= n, v_.col = 0; clampCursor(); break;
        case 'G': case '`': v_.col = n - 1; clampCursor(); break;
        case 'd': v_.row = n - 1; clampCursor(); break;
        case 'H': case 'f': v_.row = param(0, 1) - 1, v_.col = param(1, 1) - 1; clampCursor(); break;
        case 'J': {
            const int mode = paramCount_ ? params_[0] : 0;
            if (mode == 0) {
                clearCells(v_.row, v_.col, kTermCols);
                for (int r = v_.row + 1; r < kTermRows; ++r) clearCells(r, 0, kTermCols);
            } else if (mode == 1) {
                for (int r = 0; r < v_.row; ++r) clearCells(r, 0, kTermCols);
                clearCells(v_.row, 0, v_.col + 1);
            } else {
                for (int r = 0; r < kTermRows; ++r) clearCells(r, 0, kTermCols);
            }
            break;
        }
        case 'K': {
            const int mode = paramCount_ ? params_[0] : 0;
            if (mode == 0) clearCells(v_.row, v_.col, kTermCols);
            else if (mode == 1) clearCells(v_.row, 0, v_.col + 1);
            else clearCells(v_.row, 0, kTermCols);
            break;
        }
        case '@': {
            const int k = std::min(n, kTermCols - v_.col);
            for (int c = kTermCols - 1; c >= v_.col + k; --c) cell(v_.row, c) = cell(v_.row, c - k);
            clearCells(v_.row, v_.col, v_.col + k);
            break;
        }
        case 'P': {
            const int k = std::min(n, kTermCols - v_.col);
            for (int c = v_.col; c < kTermCols - k; ++c) cell(v_.row, c) = cell(v_.row, c + k);
            clearCells(v_.row, kTermCols - k, kTermCols);
            break;
        }
        case 'X': clearCells(v_.row, v_.col, v_.col + n); break;
        case 'L': if (v_.row >= top_ && v_.row <= bottom_) scrollDown(v_.row, bottom_, n); break;
        case 'M': if (v_.row >= top_ && v_.row <= bottom_) scrollUp(v_.row, bottom_, n); break;
        case 'S': scrollUp(top_, bottom_, n); break;
        case 'T': scrollDown(top_, bottom_, n); break;
        case 'm': sgr(); break;
        case 'r': {
            const int t = param(0, 1) - 1, b = param(1, kTermRows) - 1;
            if (t >= 0 && b < kTermRows && t < b) top_ = t, bottom_ = b;
            else top_ = 0, bottom_ = kTermRows - 1;
            v_.row = v_.col = 0;
            wrapPending_ = false;
            break;
        }
        case 's': savedRow_ = v_.row, savedCol_ = v_.col, savedColor_ = color_; break;
        case 'u': v_.row = savedRow_, v_.col = savedCol_, color_ = savedColor_; clampCursor(); break;
        case 'n':
            if (n == 5) replies_ += "\x1b[0n";
            else if (n == 6) replies_ += "\x1b[" + std::to_string(v_.row + 1) + ";" + std::to_string(v_.col + 1) + "R";
            break;
        case 'c': replies_ += "\x1b[?1;2c"; break;
        default: break;  // modes, window operations ...: nothing to show
    }
    if (replies_.size() > kMaxReplies) replies_.clear();
}

void TermEmulator::escape(char c) {
    switch (c) {
        case '7': savedRow_ = v_.row, savedCol_ = v_.col, savedColor_ = color_; break;
        case '8': v_.row = savedRow_, v_.col = savedCol_, color_ = savedColor_, wrapPending_ = false; break;
        case 'M': reverseIndex(); break;
        case 'D': lineFeed(); break;
        case 'E': v_.col = 0, wrapPending_ = false; lineFeed(); break;
        case 'c': reset(); break;
        default: break;  // keypad modes, string ends ...
    }
}

void TermEmulator::feed(std::string_view bytes) {
    size_t i = 0;
    while (i < bytes.size()) {
        const auto b = static_cast<unsigned char>(bytes[i]);
        switch (state_) {
            case State::Ground:
                if (utf8Left_ > 0) {
                    if ((b & 0xc0) == 0x80) {
                        utf8_ = (utf8_ << 6) | (b & 0x3f);
                        if (--utf8Left_ == 0) print(utf8_);
                        ++i;
                        continue;
                    }
                    utf8Left_ = 0;
                    print(U'?');  // a broken sequence; this byte is read anew
                    continue;
                }
                if (b == 0x1b) state_ = State::Escape;
                else if (b == '\r') v_.col = 0, wrapPending_ = false;
                else if (b == '\n' || b == 0x0b || b == 0x0c) lineFeed();
                else if (b == '\b') { if (v_.col > 0) --v_.col; wrapPending_ = false; }
                else if (b == '\t') v_.col = std::min(kTermCols - 1, (v_.col / 8 + 1) * 8), wrapPending_ = false;
                else if (b < 0x20 || b == 0x7f) {}  // the bell and the rest: nothing to show
                else if (b < 0x80) print(b);
                else if ((b & 0xe0) == 0xc0) utf8_ = b & 0x1f, utf8Left_ = 1;
                else if ((b & 0xf0) == 0xe0) utf8_ = b & 0x0f, utf8Left_ = 2;
                else if ((b & 0xf8) == 0xf0) utf8_ = b & 0x07, utf8Left_ = 3;
                else print(U'?');
                break;
            case State::Escape:
                if (b == '[') {
                    state_ = State::Csi;
                    private_ = 0;
                    params_.fill(0);
                    paramCount_ = 0;
                } else if (b == ']' || b == 'P' || b == 'X' || b == '^' || b == '_') {
                    state_ = State::String;  // a title, a colour query ...: read past
                } else if (b == '(' || b == ')' || b == '*' || b == '+' || b == '#' || b == '%') {
                    state_ = State::EscapeSkip;
                } else {
                    escape(static_cast<char>(b));
                    state_ = State::Ground;
                }
                break;
            case State::EscapeSkip: state_ = State::Ground; break;
            case State::Csi:
                if (b >= '0' && b <= '9') {
                    if (paramCount_ == 0) paramCount_ = 1;
                    int& p = params_[paramCount_ - 1];
                    p = std::min(p * 10 + (b - '0'), 9999);
                } else if (b == ';' || b == ':') {
                    if (paramCount_ == 0) paramCount_ = 1;
                    if (paramCount_ < params_.size()) params_[paramCount_++] = 0;
                } else if (b == '?' || b == '>' || b == '=' || b == '<') {
                    private_ = static_cast<char>(b);
                } else if (b >= 0x40 && b <= 0x7e) {
                    csi(static_cast<char>(b));
                    state_ = State::Ground;
                } else if (b == 0x1b) {
                    state_ = State::Escape;
                } else if (b == 0x18 || b == 0x1a) {
                    state_ = State::Ground;
                }  // intermediates and other controls: read past
                break;
            case State::String:
                if (b == 0x07) state_ = State::Ground;
                else if (b == 0x1b) state_ = State::StringEscape;
                break;
            case State::StringEscape:
                if (b == '\\') {
                    state_ = State::Ground;
                    break;
                }
                state_ = State::Escape;  // another sequence: read this byte as its start
                continue;
        }
        ++i;
    }
}

// ---------------------------------------------------------------- the keys

std::string terminalBytes(Key key, bool shift, bool appCursor) {
    if (key >= Key::A && key <= Key::Z) {
        const char c = static_cast<char>((shift ? 'A' : 'a') + (static_cast<int>(key) - static_cast<int>(Key::A)));
        return std::string(1, c);
    }
    if ((key >= Key::D1 && key <= Key::D0) || key == Key::Slash) return keyLabel(key);  // the digits, '.', '/'
    switch (key) {
        case Key::Space: return " ";
        case Key::PlusMinus: return "-";
        case Key::Ovfy: return "\r";
        case Key::Clr: return "\x7f";
        case Key::UpArrow: return appCursor ? "\x1bOA" : "\x1b[A";
        case Key::DownArrow: return appCursor ? "\x1bOB" : "\x1b[B";
        case Key::RightArrow: return appCursor ? "\x1bOC" : "\x1b[C";
        case Key::LeftArrow: return appCursor ? "\x1bOD" : "\x1b[D";
        default: return {};
    }
}

// ---------------------------------------------------------------- the shell

bool Terminal::start(const std::string& rcFile) {
    stop();
    ended_ = false;
    status_.clear();
    emu_.reset();
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(rcFile, ec)) {
        fs::create_directories(fs::path(rcFile).parent_path(), ec);
        std::ofstream out(rcFile);
        out << "# The MCDU's terminal (MSFS Linux Companion): your bash settings, then a prompt that fits its 24 columns. Yours to change.\n"
               "[ -f ~/.bashrc ] && . ~/.bashrc\n"
               "PS1='\\W\\$ '\n";
    }

    const int master = ::posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
    char slave[128];
    if (master < 0 || ::grantpt(master) != 0 || ::unlockpt(master) != 0 || ::ptsname_r(master, slave, sizeof slave) != 0) {
        if (master >= 0) ::close(master);
        status_ = "NO TERMINAL";
        return false;
    }
    winsize ws{};
    ws.ws_row = kTermRows;
    ws.ws_col = kTermCols;
    ::ioctl(master, TIOCSWINSZ, &ws);

    const char* homeEnv = std::getenv("HOME");
    const std::string home = homeEnv && *homeEnv ? homeEnv : "/";
    // A Flatpak runs it on the host, where the user's programs are (the sandbox has hardly any). script gives it a terminal of its
    // own there: through flatpak-spawn alone bash has no job control (Ctrl+Z, fg) and says so on every start.
    const bool flatpak = ::access("/.flatpak-info", F_OK) == 0;
    std::vector<std::string> args;
    if (flatpak) {
        std::string quoted = "'";
        for (char c : rcFile) quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
        quoted += "'";
        args = {"flatpak-spawn", "--host", "--watch-bus", "--env=TERM=xterm", "--directory=" + home,
                "script", "-q", "-f", "-c", "bash --rcfile " + quoted + " -i", "/dev/null"};
    } else {
        args = {"bash", "--rcfile", rcFile, "-i"};
    }
    std::vector<std::string> env;
    for (char** e = environ; e && *e; ++e)
        if (std::strncmp(*e, "TERM=", 5) != 0 && std::strncmp(*e, "COLUMNS=", 8) != 0 && std::strncmp(*e, "LINES=", 6) != 0) env.emplace_back(*e);
    env.emplace_back("TERM=xterm");
    std::vector<char*> argv, envp;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    for (auto& e : env) envp.push_back(e.data());
    envp.push_back(nullptr);

    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(master);
        status_ = "NO SHELL";
        return false;
    }
    if (pid == 0) {  // only async-signal-safe calls until exec
        ::setsid();
        const int s = ::open(slave, O_RDWR);
        if (s < 0) ::_exit(126);
        ::ioctl(s, TIOCSCTTY, 0);
        ::dup2(s, 0), ::dup2(s, 1), ::dup2(s, 2);
        if (s > 2) ::close(s);
        if (::chdir(home.c_str()) != 0) {}
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);
        struct sigaction dfl {};
        dfl.sa_handler = SIG_DFL;
        for (int sig : {SIGPIPE, SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGCHLD, SIGTSTP, SIGTTIN, SIGTTOU, SIGUSR1}) ::sigaction(sig, &dfl, nullptr);
        ::execvpe(argv[0], argv.data(), envp.data());
        ::_exit(127);
    }
    ::fcntl(master, F_SETFL, ::fcntl(master, F_GETFL) | O_NONBLOCK);
    pid_ = pid;
    fd_ = master;
    return true;
}

void Terminal::stop() {
    if (fd_ >= 0) ::close(fd_), fd_ = -1;  // the shell sees the terminal hang up
    if (pid_ <= 0) return;
    ::kill(-pid_, SIGHUP);
    ::kill(pid_, SIGHUP);
    for (int i = 0; i < 30; ++i) {  // at most 0.3 s, then for good
        if (::waitpid(pid_, nullptr, WNOHANG) != 0) {
            pid_ = -1;
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    ::kill(-pid_, SIGKILL);
    ::kill(pid_, SIGKILL);
    ::waitpid(pid_, nullptr, 0);
    pid_ = -1;
}

void Terminal::reap() {
    stop();
    ended_ = true;
    status_ = "SHELL ENDED";
}

bool Terminal::read() {
    if (fd_ < 0) return false;
    bool changed = false;
    size_t total = 0;
    char buf[4096];
    while (total < kMaxReadPerCall) {
        const ssize_t n = ::read(fd_, buf, sizeof buf);
        if (n > 0) {
            emu_.feed(std::string_view(buf, static_cast<size_t>(n)));
            total += static_cast<size_t>(n);
            changed = true;
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        reap();  // EIO or end: the shell is gone
        return true;
    }
    if (const std::string r = emu_.takeReplies(); !r.empty()) write(r);
    return changed;
}

void Terminal::write(const std::string& bytes) {
    if (fd_ < 0) return;
    size_t done = 0;
    while (done < bytes.size()) {
        const ssize_t n = ::write(fd_, bytes.data() + done, bytes.size() - done);
        if (n > 0) done += static_cast<size_t>(n);
        else if (n < 0 && errno == EINTR) continue;
        else break;  // full: a key that cannot be taken now is dropped
    }
}

TermView Terminal::view() const {
    TermView v = emu_.view();
    v.running = running();
    v.status = status_;
    return v;
}

}  // namespace lr::mcdu
