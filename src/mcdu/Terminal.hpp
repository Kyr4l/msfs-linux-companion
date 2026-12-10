// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// The MCDU's terminal (ATC COMM on the desktop): bash on a pseudo-terminal of 24 x 13 characters. TermEmulator is plain logic (bytes in,
// a grid out: the part of xterm a shell and its tools use, colours as the unit's); Terminal runs the shell, on the host when the
// companion is a Flatpak (flatpak-spawn --host).
#include <sys/types.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

#include "mcdu/McduProtocol.hpp"

namespace lr::mcdu {

inline constexpr int kTermRows = 13, kTermCols = 24;

struct TermCell {
    char32_t ch = U' ';
    Color color = Color::White;
    bool operator==(const TermCell&) const = default;
};

struct TermView {
    std::array<TermCell, static_cast<size_t>(kTermRows * kTermCols)> cells{};
    int row = 0, col = 0;         // the cursor
    bool cursorShown = true;
    bool appCursor = false;       // the arrows send ESC O x (DECCKM), as full-screen programs ask
    bool running = false;         // the shell runs
    std::string status;           // why it does not: "SHELL ENDED", "NO HOST ACCESS" ...
    const TermCell& at(int r, int c) const { return cells[static_cast<size_t>(r * kTermCols + c)]; }
    bool operator==(const TermView&) const = default;
};

class TermEmulator {
public:
    TermEmulator() { reset(); }
    void feed(std::string_view bytes);
    void reset();
    const TermView& view() const { return v_; }
    std::string takeReplies();  // what the terminal answers the program (cursor position, device attributes)

private:
    using Grid = std::array<TermCell, static_cast<size_t>(kTermRows * kTermCols)>;
    TermCell& cell(int r, int c) { return v_.cells[static_cast<size_t>(r * kTermCols + c)]; }
    void print(char32_t ch);
    void lineFeed();
    void reverseIndex();
    void scrollUp(int top, int bottom, int n);
    void scrollDown(int top, int bottom, int n);
    void clearCells(int r, int from, int to);  // columns from..to-1 of row r
    void csi(char final);
    void sgr();
    void escape(char c);
    void altScreen(bool on);
    int param(size_t i, int fallback) const;

    enum class State { Ground, Escape, EscapeSkip, Csi, String, StringEscape };
    TermView v_;
    State state_ = State::Ground;
    bool wrapPending_ = false;
    Color color_ = Color::White;
    int top_ = 0, bottom_ = kTermRows - 1;  // the scrolling region
    int savedRow_ = 0, savedCol_ = 0;
    Color savedColor_ = Color::White;
    bool alt_ = false;
    Grid mainCells_{};
    int mainRow_ = 0, mainCol_ = 0;
    // a sequence being read
    char private_ = 0;
    std::array<int, 16> params_{};
    size_t paramCount_ = 0;
    bool paramStarted_ = false;
    // UTF-8 being read
    char32_t utf8_ = 0;
    int utf8Left_ = 0;
    std::string replies_;
};

// The keys of the unit as the bytes a terminal sends: letters, digits, '.', '/', space, '+/-' as '-', OVFY as Enter, CLR as
// backspace, the arrows. Empty for a key that types nothing here.
std::string terminalBytes(Key key, bool shift, bool appCursor);

class Terminal {
public:
    Terminal() = default;
    ~Terminal() { stop(); }
    Terminal(const Terminal&) = delete;
    Terminal& operator=(const Terminal&) = delete;

    // Starts bash (with `rcFile`, which reads ~/.bashrc and then sets a short prompt; written when missing). False when it cannot run.
    bool start(const std::string& rcFile);
    void stop();
    bool running() const { return pid_ > 0; }
    bool ended() const { return ended_; }  // it ran and ended (exit, Ctrl+D): not started again until asked
    int fd() const { return fd_; }
    bool read();                            // what came since; true when the screen changed
    void write(const std::string& bytes);
    TermView view() const;

private:
    void reap();

    TermEmulator emu_;
    pid_t pid_ = -1;
    int fd_ = -1;
    bool ended_ = false;
    std::string status_;
};

}  // namespace lr::mcdu
