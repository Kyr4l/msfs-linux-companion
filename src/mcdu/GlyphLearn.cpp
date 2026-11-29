// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#include "mcdu/GlyphLearn.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "mcdu/McduProtocol.hpp"

namespace lr::mcdu {

namespace {
constexpr int kPix = kGlyphW * kGlyphH;
constexpr long kSame = 255;          // two samples closer than this (sum of pixel differences, 0..255 each) are the same picture
constexpr long kConflict = 255 / 2;  // a sample of another character this close looks the same: it read the wrong character
constexpr float kConflictGeo = 1.5f; // ... and is of about the same size

long distance(const GlyphSample& a, const GlyphSample& b, long stopAbove) {
    long d = 0;
    for (int k = 0; k < kPix; ++k) {
        d += std::abs(static_cast<int>(a.pix[static_cast<size_t>(k)]) - static_cast<int>(b.pix[static_cast<size_t>(k)]));
        if (d > stopAbove) return d;  // far enough: the rest does not matter
    }
    return d;
}

char32_t normalise(char32_t ch) { return ch == U'□' ? U'☐' : ch; }  // the empty box: one character for both spellings

struct Learner {
    GlyphBank& bank;
    LearnReport& report;
    bool hasSmall(char32_t ch) const {
        for (const auto& s : bank.samples())
            if (s.ch == ch && s.small) return true;
        return false;
    }
    // adds one sample; true when it was not known
    bool add(const GlyphSample& s) {
        auto& all = bank.samples();
        std::vector<size_t> same;
        long nearest = -1;
        size_t nearestAt = 0;
        for (size_t i = 0; i < all.size(); ++i) {
            if (all[i].ch != s.ch || all[i].small != s.small) continue;
            same.push_back(i);
            const long d = distance(all[i], s, nearest < 0 ? kPix * 255L : nearest);
            if (nearest < 0 || d < nearest) nearest = d, nearestAt = i;
        }
        if (nearest >= 0 && nearest < kSame) { ++report.known; return false; }
        // a sample of another character that looks the same is what read this one wrong: it goes
        for (size_t i = all.size(); i-- > 0;) {
            const GlyphSample& o = all[i];
            if (o.ch == s.ch || std::fabs(o.geo[0] - s.geo[0]) > kConflictGeo || std::fabs(o.geo[1] - s.geo[1]) > kConflictGeo) continue;
            if (distance(o, s, kConflict) < kConflict) {
                all.erase(all.begin() + static_cast<std::ptrdiff_t>(i));
                ++report.removed;
                if (nearestAt > i) --nearestAt;
            }
        }
        if (same.size() >= kPerCharacter) {  // full: the closest one makes room (the new one shows what it did not)
            all[nearestAt] = s;
            ++report.replaced;
            return true;
        }
        if (all.size() >= kMaxBankSamples) {
            if (report.error.empty()) report.error = "The sample file is full";
            return false;
        }
        all.push_back(s);
        ++report.added;
        return true;
    }
};
}  // namespace

GlyphSample smallerCopy(const GlyphSample& large) {
    GlyphSample out;
    out.ch = large.ch;
    out.small = true;
    const int h = std::clamp(static_cast<int>(std::lround(large.geo[0])), 1, kGlyphH), w = std::clamp(static_cast<int>(std::lround(large.geo[1])), 1, kGlyphW);
    const int nh = std::max(1, static_cast<int>(std::lround(h * 0.8f))), nw = std::max(1, static_cast<int>(std::lround(w * 0.85f)));
    const int sy0 = (kGlyphH - h) / 2, sx0 = (kGlyphW - w) / 2;    // where the large character sits (centred, as the reader puts it)
    const int dy0 = (kGlyphH - nh) / 2, dx0 = (kGlyphW - nw) / 2;
    auto src = [&](int y, int x) -> float {
        y = std::clamp(y, 0, h - 1), x = std::clamp(x, 0, w - 1);
        return large.pix[static_cast<size_t>((sy0 + y) * kGlyphW + sx0 + x)];
    };
    float top = 0.f;
    for (int y = 0; y < nh; ++y)
        for (int x = 0; x < nw; ++x) {
            // the area of the large picture this pixel covers, averaged (no pixel of a thin stroke is lost)
            const float fy0 = static_cast<float>(y) * h / nh, fy1 = static_cast<float>(y + 1) * h / nh;
            const float fx0 = static_cast<float>(x) * w / nw, fx1 = static_cast<float>(x + 1) * w / nw;
            float sum = 0.f, area = 0.f;
            for (int sy = static_cast<int>(fy0); sy < static_cast<int>(std::ceil(fy1)); ++sy)
                for (int sx = static_cast<int>(fx0); sx < static_cast<int>(std::ceil(fx1)); ++sx) {
                    const float cy = std::min(fy1, sy + 1.f) - std::max(fy0, static_cast<float>(sy));
                    const float cx = std::min(fx1, sx + 1.f) - std::max(fx0, static_cast<float>(sx));
                    if (cy <= 0.f || cx <= 0.f) continue;
                    sum += src(sy, sx) * cy * cx, area += cy * cx;
                }
            top = std::max(top, area > 0.f ? sum / area : 0.f);
            out.pix[static_cast<size_t>((dy0 + y) * kGlyphW + dx0 + x)] = static_cast<uint8_t>(std::lround(area > 0.f ? sum / area : 0.f));
        }
    if (top > 0.f)  // the reader scales every character to its brightest pixel
        for (auto& p : out.pix) p = static_cast<uint8_t>(std::lround(std::min(255.f, p * 255.f / top)));
    out.geo = {static_cast<float>(nh), static_cast<float>(nw), large.geo[2] * 0.79f};
    return out;
}

LearnReport learnRows(GlyphBank& bank, const std::vector<DumpedCell>& cells, const std::map<int, std::u32string>& rows, bool smallFromLarge) {
    LearnReport report;
    Learner learner{bank, report};
    for (const auto& [row, text] : rows) {
        std::u32string want;
        for (char32_t ch : text)
            if (ch != U' ') want += normalise(ch);
        std::vector<const DumpedCell*> got;
        for (const auto& c : cells)
            if (c.row == row) got.push_back(&c);
        std::stable_sort(got.begin(), got.end(), [](const DumpedCell* a, const DumpedCell* b) { return a->col < b->col; });
        if (got.size() != want.size()) {
            char line[96];
            std::snprintf(line, sizeof line, "Row %d: %zu characters on screen, %zu typed", row + 1, got.size(), want.size());
            report.skipped.push_back(line);
            continue;
        }
        if (want.empty()) continue;
        ++report.rowsUsed;
        for (size_t i = 0; i < want.size(); ++i) {
            if (want[i] == U'?') continue;  // left as read: not known
            GlyphSample s = got[i]->sample;
            s.ch = want[i];
            learner.add(s);
            if (smallFromLarge && !s.small && !learner.hasSmall(s.ch) && learner.add(smallerCopy(s))) ++report.smaller;
        }
    }
    return report;
}

bool saveBankWithBackup(const GlyphBank& bank, const std::string& path, std::string& err) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    const std::string tmp = path + ".tmp", bak = path + ".bak";
    if (!bank.save(tmp, err)) return false;
    if (fs::exists(path, ec)) fs::copy_file(path, bak, fs::copy_options::overwrite_existing, ec);
    else std::ofstream(bak, std::ios::trunc).flush();  // empty: there was no file
    if (ec) { err = "cannot keep a copy of " + path + ": " + ec.message(); fs::remove(tmp, ec); return false; }
    fs::rename(tmp, path, ec);
    if (ec) { err = "cannot write " + path + ": " + ec.message(); return false; }
    return true;
}

bool hasBankBackup(const std::string& path) {
    std::error_code ec;
    return std::filesystem::exists(path + ".bak", ec);
}

bool restoreBankBackup(const std::string& path, std::string& err) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const std::string bak = path + ".bak";
    if (!fs::exists(bak, ec)) { err = "nothing to undo"; return false; }
    if (fs::file_size(bak, ec) == 0) fs::remove(path, ec);
    else fs::rename(bak, path, ec);
    if (ec) { err = "cannot restore " + path + ": " + ec.message(); return false; }
    fs::remove(bak, ec);
    return true;
}

std::u32string toU32(const std::string& utf8) {
    const auto v = decodeUtf8(utf8);
    return std::u32string(v.begin(), v.end());
}

std::string toUtf8(const std::u32string& text) {
    std::string out;
    for (char32_t c : text) {
        if (c < 0x80) out += static_cast<char>(c);
        else if (c < 0x800) out += static_cast<char>(0xC0 | (c >> 6)), out += static_cast<char>(0x80 | (c & 0x3F));
        else if (c < 0x10000) out += static_cast<char>(0xE0 | (c >> 12)), out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)), out += static_cast<char>(0x80 | (c & 0x3F));
        else out += static_cast<char>(0xF0 | (c >> 18)), out += static_cast<char>(0x80 | ((c >> 12) & 0x3F)), out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)), out += static_cast<char>(0x80 | (c & 0x3F));
    }
    return out;
}

}  // namespace lr::mcdu
