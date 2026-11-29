// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Learning the MCDU's characters on the user's machine (the samples are the aircraft's font: never shipped, see ScreenReader.hpp).
// The reader hands over each character it sees (ScreenReader::setDump); a row whose text is known (typed into the scratchpad by
// the program, or corrected by the user) gives one sample per character, its cells and the text's characters taken in order.
//
// The file stays small and quick to search: a sample nearly the same as one of its character is not added, a character keeps at
// most kPerCharacter samples, and a sample of another character that looks the same as a corrected one is removed (it is what made
// the reading wrong). Every save keeps the file as it was in "<file>.bak", so the last learning can be undone.
#include <cstddef>
#include <map>
#include <string>
#include <vector>

#include "mcdu/ScreenReader.hpp"

namespace lr::mcdu {

struct LearnReport {
    int rowsUsed = 0;
    int added = 0;      // new samples
    int known = 0;      // characters the file already had a sample for that looks the same
    int replaced = 0;   // samples put in place of the closest one of a character that had its maximum
    int removed = 0;    // samples of another character that looked the same as a corrected one
    int smaller = 0;    // small-font samples made from large ones (a character with no small sample yet)
    std::vector<std::string> skipped;  // "Row 3: 5 characters on screen, 6 typed"
    std::string error;
};

inline constexpr size_t kPerCharacter = 160;  // samples of one character in one size
inline constexpr size_t kMaxBankSamples = 20000;

// Adds what the rows say to `bank`. `rows`: the reader's row number -> its text (spaces do not count). `smallFromLarge`: also make a
// small-font sample of a large character that has none yet (scaled down: the two fonts share their shapes), until real ones are learned.
LearnReport learnRows(GlyphBank& bank, const std::vector<DumpedCell>& cells, const std::map<int, std::u32string>& rows, bool smallFromLarge);

// A large-font sample made small (about 0.8 of its height and 0.85 of its width, as both aircraft families draw them).
GlyphSample smallerCopy(const GlyphSample& large);

// Saves `bank` to `path` through a temporary file; what was there before is kept as "<path>.bak" (an empty .bak: there was no file).
bool saveBankWithBackup(const GlyphBank& bank, const std::string& path, std::string& err);
bool hasBankBackup(const std::string& path);
// Puts "<path>.bak" back (or removes the file when there was none before). One step only: the .bak is used up.
bool restoreBankBackup(const std::string& path, std::string& err);

std::u32string toU32(const std::string& utf8);
std::string toUtf8(const std::u32string& text);

}  // namespace lr::mcdu
