// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2026 - TortoiseGit

// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.

// You should have received a copy of the GNU General Public License
// along with this program; if not, write to the Free Software Foundation,
// 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
//

// Internal to gitdll.dll (the proxy). Not installed, not seen by consumers.
#pragma once

#include <string>
#include <string_view>

namespace gitdll
{

/**
 * The error contract every gitdll.h function keeps: a failure throws
 * std::exception carrying the message (MSVC's const char* constructor copies
 * it). The text is also kept per thread, see LastError().
 */
[[noreturn]] void Fail(std::string message);

/// The message of the last Fail() on this thread; empty if none.
const std::string& LastError() noexcept;

/// OutputDebugStringA with a "[gitdll] " prefix and a trailing newline. Never throws.
void DebugLog(std::string_view message) noexcept;

} // namespace gitdll
