// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2008-2011, 2013, 2016-2017, 2026 - TortoiseGit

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

// The proxy's error contract. git no longer runs in this process, so there is
// no die routine, no vc_exit and no close_all here any more: git dies in
// tgit-gitserver.exe, which reports the message as a FATAL frame, and the proxy
// rethrows it through Fail() exactly as die_dll used to throw it.

#include <windows.h>

#include <exception>
#include <string>
#include <string_view>
#include <utility>

#include "gitdll_internal.h"

namespace gitdll
{

namespace
{
// Per thread: two threads failing at once must not overwrite each other's text.
thread_local std::string t_lastError;
} // namespace

void Fail(std::string message)
{
	t_lastError = std::move(message);
	throw std::exception{ t_lastError.c_str() };
}

const std::string& LastError() noexcept
{
	return t_lastError;
}

void DebugLog(const std::string_view message) noexcept
{
	try
	{
		std::string line{ "[gitdll] " };
		line.append(message);
		line.push_back('\n');
		OutputDebugStringA(line.c_str());
	}
	catch (...)
	{
	}
}

} // namespace gitdll
