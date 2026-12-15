// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once

#include <cctype>
#include <cstddef>
#include <set>
#include <string>
#include <vector>

namespace lr::sim {

// MobiFlight takes at most 1023 bytes a message, "MF.SimVars.Set." included: the longest calculator code one message holds.
inline constexpr size_t kCalcCodeMax = 1023 - 15;

// Calculator code too long for one MobiFlight message, cut into pieces of at most `limit` bytes that run one after the other
// as separate commands. A cut falls only between whole statements: where nothing is left on the stack, and never between a
// register's store (sN, spN) and a later read of it (lN), as registers do not outlive a command. The code itself when it fits;
// empty when it cannot be cut safely: if{ } blocks, jumps, a word it does not know, or one statement longer than `limit`.
inline std::vector<std::string> splitCalcCode(const std::string& code, size_t limit = kCalcCodeMax) {
    if (code.size() <= limit) return {code};
    // the words, a "( ... )" variable or event (it may hold spaces) or a 'text' being one word
    std::vector<std::string> words;
    for (size_t i = 0; i < code.size();) {
        if (std::isspace(static_cast<unsigned char>(code[i]))) { ++i; continue; }
        size_t end = i;
        if (code[i] == '(') end = code.find(')', i);
        else if (code[i] == '\'') end = code.find('\'', i + 1);
        else {
            while (end + 1 < code.size() && !std::isspace(static_cast<unsigned char>(code[end + 1]))) ++end;
        }
        if (end == std::string::npos) return {};
        words.push_back(code.substr(i, end - i + 1));
        i = end + 1;
    }
    static const std::set<std::string> kTwoToOne = {"+", "-", "*", "/", "%", "min", "max", "==", "!=", "<", ">", "<=", ">=", "and", "or",
                                                    "&&", "||", "&", "|", "^", "<<", ">>", "eq", "ne", "lt", "gt", "le", "ge", "pow", "atg2", "scat"};
    static const std::set<std::string> kOneToOne = {"!", "~", "not", "neg", "abs", "flr", "ceil", "int", "near", "sqr", "sqrt", "sin", "cos", "tan",
                                                    "asin", "acos", "atan", "log", "ln", "exp", "dnor", "d360", "rdeg", "rddg", "dgrd", "++", "--", "r"};
    auto isNumber = [](const std::string& w) {
        size_t i = w[0] == '-' && w.size() > 1 ? 1 : 0;
        bool digit = false;
        for (; i < w.size(); ++i) {
            if (std::isdigit(static_cast<unsigned char>(w[i]))) digit = true;
            else if (w[i] != '.') return false;
        }
        return digit;
    };
    auto registerOf = [](const std::string& w, size_t from) {
        if (w.size() <= from || w.size() - from > 3) return -1;  // registers are 0..49: a longer number is no register (and stoi would throw)
        for (size_t i = from; i < w.size(); ++i)
            if (!std::isdigit(static_cast<unsigned char>(w[i]))) return -1;
        return std::stoi(w.substr(from));
    };

    // statements: the words up to each point where the stack is empty again
    struct Statement {
        std::string text;
        std::set<int> stores, readsEarlier;  // readsEarlier: registers it reads before storing them itself
    };
    std::vector<Statement> statements;
    int depth = 0;
    Statement cur;
    for (const std::string& w : words) {
        int change = 0;
        if (w[0] == '(' && w.size() > 2 && w[1] == '>') {  // a write: an H event takes nothing, K:n: takes n values, the rest one
            if (w.compare(2, 2, "H:") == 0) change = 0;
            else if (w.compare(2, 2, "K:") == 0 && w.size() > 5 && std::isdigit(static_cast<unsigned char>(w[4])) && w[5] == ':') change = -(w[4] - '0');
            else change = -1;
        } else if (w[0] == '(' || w[0] == '\'' || isNumber(w)) {
            change = 1;
        } else if (kTwoToOne.count(w)) {
            change = -1;
        } else if (kOneToOne.count(w)) {
            change = 0;
        } else if (w == "d") {
            change = 1;
        } else if (w == "p") {
            change = -1;
        } else if (w.rfind("sp", 0) == 0 && registerOf(w, 2) >= 0) {
            cur.stores.insert(registerOf(w, 2));
            change = -1;
        } else if (w[0] == 's' && registerOf(w, 1) >= 0) {
            cur.stores.insert(registerOf(w, 1));
        } else if (w[0] == 'l' && registerOf(w, 1) >= 0) {
            if (!cur.stores.count(registerOf(w, 1))) cur.readsEarlier.insert(registerOf(w, 1));
            change = 1;
        } else {
            return {};  // if{ els{ }, case, jumps, quit, or a word not known here
        }
        depth += change;
        if (depth < 0) return {};
        cur.text += (cur.text.empty() ? "" : " ") + w;
        if (depth == 0) {
            statements.push_back(cur);
            cur = {};
        }
    }
    if (depth != 0 || !cur.text.empty()) return {};

    // a statement that reads a register stored before it stays with the statements back to (and with) the ones that store it
    std::vector<Statement> groups;  // readsEarlier of a group: what it needs from before it
    for (const Statement& st : statements) {
        Statement g = st;
        while (!g.readsEarlier.empty() && !groups.empty()) {
            Statement before = groups.back();
            groups.pop_back();
            std::set<int> still;
            for (int r : g.readsEarlier)
                if (!before.stores.count(r)) still.insert(r);
            before.text += " " + g.text;
            before.stores.insert(g.stores.begin(), g.stores.end());
            g.readsEarlier = still;
            g.text = before.text, g.stores = before.stores;
            g.readsEarlier.insert(before.readsEarlier.begin(), before.readsEarlier.end());
        }
        groups.push_back(g);
    }
    std::vector<std::string> pieces;
    for (const Statement& g : groups) {
        if (g.text.size() > limit) return {};
        if (!pieces.empty() && pieces.back().size() + 1 + g.text.size() <= limit) pieces.back() += " " + g.text;
        else pieces.push_back(g.text);
    }
    return pieces;
}

}  // namespace lr::sim
