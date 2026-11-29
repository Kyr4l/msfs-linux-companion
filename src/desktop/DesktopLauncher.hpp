// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Kyr4l
#pragma once
// Opens things on the desktop for the Direct To page of the MCDU: KRunner with a text filled in, and web addresses in the default browser.
#include <string>

namespace lr::desktop {

bool showInKRunner(const std::string& text);
bool openWebAddress(const std::string& url);

// The address of a search: every %s of `address` becomes the text typed, made safe for an address (added at the end when there is none).
std::string searchAddress(const std::string& address, const std::string& text);

}  // namespace lr::desktop
