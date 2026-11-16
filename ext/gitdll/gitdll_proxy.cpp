// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2008-2026 - TortoiseGit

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

// gitdll.dll as a proxy: every gitdll.h export, implemented over the wire
// protocol in gitserver_protocol.h against tgit-gitserver.exe, one server per
// working copy. doc\GitServer.md is the design this file implements; section
// names below refer to it.
//
// Ground rules (doc, "Threading" and "Lifecycle"):
// - All proxy state lives in one heap object that is created on first use and
//   never destroyed: nothing runs in DllMain or at static init, and nothing
//   waits or does I/O at static destruction.
// - One unnamed Win32 mutex is held for each round trip, including the
//   respawn, RETIRE, deferred RELEASE and replay it triggers. A thread killed
//   while holding it is reported as WAIT_ABANDONED, and the channel it was
//   using is poisoned.
// - git_close_log / git_close_diff never take that mutex: they queue
//   {generation, id} under a short SRWLOCK and do no I/O.
// - No caller callback runs under the mutex.
// - Exports are thin: they never call another export.

#include <windows.h>
#include <sddl.h>

#include <wil/resource.h>

#include <algorithm>
#include <atomic>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <deque>
#include <exception>
#include <format>
#include <memory>
#include <new>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "gitdll.h"
#include "gitserver_protocol.h"
#include "gitdll_internal.h"

extern "C" IMAGE_DOS_HEADER __ImageBase; // NOLINT(bugprone-reserved-identifier)

using gitdll::DebugLog;
using gitdll::Fail;

namespace
{

static_assert(LIBGIT_GIT_HASH_SIZE == 32, "gitdll.h's GIT_HASH holds the largest (SHA-256) object id");
static_assert(sizeof(GIT_OBJECT_OID) == 36, "GIT_OBJECT_OID must keep git's struct object_id layout");
static_assert(static_cast<int>(CONFIG_LOCAL) == TGS_CONFIG_LOCAL && static_cast<int>(CONFIG_GLOBAL) == TGS_CONFIG_GLOBAL
	&& static_cast<int>(CONFIG_XDGGLOBAL) == TGS_CONFIG_XDGGLOBAL && static_cast<int>(CONFIG_SYSTEM) == TGS_CONFIG_SYSTEM, "CONFIG_TYPE travels as tgs_config_type");

using Bytes = std::vector<unsigned char>;

// ---- strings -------------------------------------------------------------------

std::wstring Wide(const std::string_view s)
{
	if (s.empty())
		return {};
	const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
	if (n <= 0)
		return {};
	std::wstring w(static_cast<size_t>(n), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
	return w;
}

std::string Utf8(const std::wstring_view w)
{
	if (w.empty())
		return {};
	const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
	if (n <= 0)
		return {};
	std::string s(static_cast<size_t>(n), '\0');
	WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
	return s;
}

std::string SystemMessage(const DWORD error)
{
	wchar_t* buffer = nullptr;
	const DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_ALLOCATE_BUFFER, nullptr, error, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
	if (!n || !buffer)
		return std::format("error {}", error);
	const wil::unique_hlocal owner{ buffer };
	std::wstring_view text{ buffer, n };
	while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' ' || text.back() == L'.'))
		text.remove_suffix(1);
	return std::format("{} (error {})", Utf8(text), error);
}

[[noreturn]] void FailLastError(const std::string_view what)
{
	const DWORD error = GetLastError();
	Fail(std::format("gitdll: {} failed: {}", what, SystemMessage(error)));
}

/// git's paths use '/'; CreateProcessW's cwd wants a native one.
std::wstring NativePath(const std::string_view gitPath)
{
	std::wstring w = Wide(gitPath);
	std::ranges::replace(w, L'/', L'\\');
	return w;
}

std::wstring CurrentDirectory()
{
	std::wstring dir(MAX_PATH, L'\0');
	for (;;)
	{
		const DWORD n = GetCurrentDirectoryW(static_cast<DWORD>(dir.size()), dir.data());
		if (n == 0)
			FailLastError("GetCurrentDirectory");
		if (n < dir.size())
		{
			dir.resize(n);
			return dir;
		}
		dir.resize(n);
	}
}

/// Resolves a path HELLO reported relative to the directory the server was spawned in.
std::wstring Absolute(const std::wstring& path, const std::wstring& relativeTo)
{
	if (path.size() >= 2 && (path[1] == L':' || (path[0] == L'\\' && path[1] == L'\\')))
		return path;
	std::wstring joined = relativeTo;
	if (!joined.empty() && joined.back() != L'\\')
		joined.push_back(L'\\');
	joined += path;
	const DWORD n = GetFullPathNameW(joined.c_str(), 0, nullptr, nullptr);
	if (!n)
		return joined;
	std::wstring full(n, L'\0');
	const DWORD m = GetFullPathNameW(joined.c_str(), n, full.data(), nullptr);
	if (!m || m >= n)
		return joined;
	full.resize(m);
	return full;
}

std::wstring ModuleDirectory()
{
	std::wstring path(MAX_PATH, L'\0');
	for (;;)
	{
		const DWORD n = GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), path.data(), static_cast<DWORD>(path.size()));
		if (n == 0)
			FailLastError("GetModuleFileName");
		if (n < path.size())
		{
			path.resize(n);
			break;
		}
		path.resize(path.size() * 2);
	}
	const size_t slash = path.find_last_of(L"\\/");
	path.resize(slash == std::wstring::npos ? 0 : slash);
	return path;
}

// ---- environment ----------------------------------------------------------------

std::wstring_view EnvName(const std::wstring_view entry)
{
	// "=C:=C:\dir" entries: the name starts at index 0, the separator is searched from 1
	const size_t pos = entry.find(L'=', 1);
	return pos == std::wstring_view::npos ? entry : entry.substr(0, pos);
}

int CompareNames(const std::wstring_view a, const std::wstring_view b)
{
	return CompareStringOrdinal(a.empty() ? L"" : a.data(), static_cast<int>(a.size()), b.empty() ? L"" : b.data(), static_cast<int>(b.size()), TRUE);
}

std::vector<std::wstring> ParseEnvironmentBlock(const wchar_t* block)
{
	std::vector<std::wstring> vars;
	for (const wchar_t* p = block; p && *p; p += wcslen(p) + 1)
		vars.emplace_back(p);
	return vars;
}

/// A deep copy of env up to its double NUL; the process environment for nullptr.
std::vector<std::wstring> SnapshotEnvironment(const wchar_t* env)
{
	if (env)
		return ParseEnvironmentBlock(env);
	wchar_t* own = GetEnvironmentStringsW();
	if (!own)
		FailLastError("GetEnvironmentStrings");
	const auto free = wil::scope_exit([own] { FreeEnvironmentStringsW(own); });
	return ParseEnvironmentBlock(own);
}

/// doc, "Spawn and transport": the server knobs merged into the copy, sorted, double-NUL terminated.
std::vector<wchar_t> BuildServerEnvironment(std::vector<std::wstring> vars)
{
	const auto erase = [&vars](const std::wstring_view name) {
		std::erase_if(vars, [name](const std::wstring& entry) { return CompareNames(EnvName(entry), name) == CSTR_EQUAL; });
	};
	const auto has = [&vars](const std::wstring_view name) {
		return std::ranges::any_of(vars, [name](const std::wstring& entry) { return CompareNames(EnvName(entry), name) == CSTR_EQUAL; });
	};
	const auto set = [&](const std::wstring_view name, const std::wstring_view value) {
		erase(name);
		vars.push_back(std::format(L"{}={}", name, value));
	};

	// wmain honours these (mingw.c:4358-4364); they would undo the NUL std handles
	erase(L"GIT_REDIRECT_STDIN");
	erase(L"GIT_REDIRECT_STDOUT");
	erase(L"GIT_REDIRECT_STDERR");
	set(L"GIT_PAGER", L"cat");
	set(L"GIT_ATTR_NOSYSTEM", L"1");
	set(L"GIT_TERMINAL_PROMPT", L"0");
	set(L"GIT_NO_LAZY_FETCH", L"1");
	if (!has(L"GIT_CONFIG_SYSTEM"))
		set(L"GIT_CONFIG_NOSYSTEM", L"1");

	std::ranges::stable_sort(vars, [](const std::wstring& a, const std::wstring& b) { return CompareNames(EnvName(a), EnvName(b)) == CSTR_LESS_THAN; });

	std::vector<wchar_t> block;
	for (const auto& entry : vars)
	{
		block.insert(block.end(), entry.cbegin(), entry.cend());
		block.push_back(L'\0');
	}
	block.push_back(L'\0');
	if (block.size() < 2)
		block.push_back(L'\0');
	return block;
}

std::optional<std::wstring> FindInBlock(const std::vector<wchar_t>& block, const std::wstring_view name)
{
	for (const wchar_t* p = block.data(); p && *p; p += wcslen(p) + 1)
	{
		const std::wstring_view entry{ p };
		if (const auto n = EnvName(entry); CompareNames(n, name) == CSTR_EQUAL)
			return std::wstring{ entry.substr(std::min(entry.size(), n.size() + 1)) };
	}
	return std::nullopt;
}

// ---- client-side objects -------------------------------------------------------------

/// A parent cursor node; GIT_COMMIT_LIST points at one, nullptr past the last.
struct ParentNode
{
	unsigned char hash[LIBGIT_GIT_HASH_SIZE]{};
	unsigned rawsz = 0;
	ParentNode* next = nullptr;
};

/// What GIT_COMMIT::m_pGitCommit points at: the marshalled commit, owned by the caller until git_free_commit.
struct ClientCommit
{
	unsigned char hash[LIBGIT_GIT_HASH_SIZE]{};
	unsigned rawsz = 0;
	std::vector<ParentNode> parents; // never resized after construction: the nodes link into it
	std::optional<std::string> buffer; // the raw commit object; std::string adds the terminating NUL
};

struct LogRecord
{
	bool ignored = false;
	std::unique_ptr<ClientCommit> commit;
	std::optional<std::string> note;
};

struct ClientLog
{
	std::vector<std::string> argv;
	uint64_t generation = 0;
	uint32_t id = TGS_HANDLE_NONE;
	int estimate = 0;
	std::deque<LogRecord> queue;
	bool ended = false;
	std::optional<std::string> diedMessage;
};

struct DiffEntry
{
	std::string newname;
	std::optional<std::string> oldname; // nullopt: same as newname
	char status = 0;
	int isDir = 0;
	int isBin = 1;
	int inc = 0;
	int dec = 0;
};

struct ClientDiff
{
	std::vector<std::string> argv;
	uint64_t generation = 0;
	uint32_t id = TGS_HANDLE_NONE;
	std::vector<DiffEntry> files; // GIT_FILE points here
};

struct MailmapItem
{
	std::string key;
	std::optional<std::string> name;
	std::optional<std::string> email;
	std::vector<MailmapItem> subs; // sorted by tgs_namemap_cmp
};

struct ClientMailmap
{
	std::vector<MailmapItem> entries; // sorted by tgs_namemap_cmp
};

// ---- slots --------------------------------------------------------------------------

enum class SlotState
{
	Empty,  // nothing spawned (WC slot: git_init not called)
	Ready,  // a server process that answered HELLO
	Dead,   // the server died or the channel was poisoned; process handle kept until RETIRE
	Failed, // WC slot only: HELLO or a respawn failed; every repo verb throws failedMessage until git_init
};

struct Slot
{
	const char* name;
	uint8_t mode; // tgs_setup_mode
	SlotState state = SlotState::Empty;
	uint64_t generation = 0;
	wil::unique_handle process;
	DWORD pid = 0;
	wil::unique_hfile request;  // proxy's write end
	wil::unique_hfile response; // proxy's read end
	uint32_t seq = 0;
	bool inFlight = false;
	// WAIT_ABANDONED found a request in flight: the server may still be running
	// the killed caller's verb (holding index.lock), so RETIRE gives it the
	// orphan grace instead of TGS_QUIT_TIMEOUT_MS (doc, "Threading")
	bool poisonedBusy = false;
	std::string failedMessage;

	// HELLO
	uint8_t hashAlgo = TGS_HASH_UNKNOWN;
	bool hasRepo = false;
	bool isBare = false;
	std::optional<std::string> gitdir;
	std::optional<std::string> commonDir;
	std::optional<std::string> worktree;
	std::optional<std::string> prefix;

	// WC slot only
	bool initOk = false;                // the last git_init's INIT succeeded; only git_init writes it
	bool initDone = false;              // this generation answered INIT with OK
	bool restartPending = false;        // a git_init deferred while a log cursor was live (doc, "git_init restart")
	std::wstring initCwd;               // the cwd the last git_init spawned in
	std::wstring respawnCwd;            // worktree root (git dir when bare)
	std::optional<std::string> wcKey;   // gitdir of the git_init generation
};

struct ProxyState
{
	HANDLE mutex = CreateMutexW(nullptr, FALSE, nullptr); // never closed
	std::atomic<DWORD> owner{ 0 };

	Slot wc{ "working-copy", TGS_SETUP_DISCOVER };
	Slot cfg{ "config", TGS_SETUP_NONE };
	uint64_t generationCounter = 0;

	bool haveEnv = false;
	std::vector<wchar_t> envBlock; // the last git_init's copy, knobs merged
	std::vector<wchar_t> cfgEnv;   // the block the config slot runs with

	// notes the last LOG_NEXT batches carried, by raw hash, until git_get_notes asks
	std::unordered_map<std::string, std::string> servedNotes;
	const char* notesRefCache = nullptr;
	uint64_t notesRefGeneration = 0;

	// the release queue and the set of open logs: never held across I/O
	SRWLOCK releaseLock = SRWLOCK_INIT;
	std::vector<std::pair<uint64_t, uint32_t>> releaseQueue;
	std::set<ClientLog*> openLogs;

	// interned strings handed out by git_default_notes_ref; never freed
	SRWLOCK internLock = SRWLOCK_INIT;
	std::set<std::string> interned;
	std::atomic<const char*> envNotesRef{ nullptr };

	std::atomic<uint32_t> pipeCounter{ 0 };
};

ProxyState& State()
{
	static ProxyState* const state = new ProxyState(); // leaked on purpose, see the file comment
	return *state;
}

const char* Intern(std::string value)
{
	auto& s = State();
	AcquireSRWLockExclusive(&s.internLock);
	const auto release = wil::scope_exit([&s] { ReleaseSRWLockExclusive(&s.internLock); });
	return s.interned.insert(std::move(value)).first->c_str();
}

unsigned RawSize(const uint8_t hashAlgo)
{
	switch (hashAlgo)
	{
	case TGS_HASH_SHA1:
		return 20;
	case TGS_HASH_SHA256:
		return 32;
	default:
		return 0;
	}
}

// ---- round-trip mutex ---------------------------------------------------------------

void MarkDead(Slot& slot) noexcept
{
	slot.request.reset();
	slot.response.reset();
	slot.inFlight = false;
	if (slot.state == SlotState::Ready)
		slot.state = SlotState::Dead;
}

class RoundTripLock
{
public:
	RoundTripLock()
	{
		auto& s = State();
		const DWORD self = GetCurrentThreadId();
		if (s.owner.load() == self)
			Fail("gitdll: re-entrant call into the git server proxy");
		if (!s.mutex)
			Fail("gitdll: could not create the git server mutex");
		switch (WaitForSingleObject(s.mutex, INFINITE))
		{
		case WAIT_OBJECT_0:
			break;
		case WAIT_ABANDONED:
			// its owner was killed (TerminateThread) mid-call: whatever it was
			// talking to is out of step with us now
			for (Slot* slot : { &s.wc, &s.cfg })
			{
				if (slot->inFlight)
				{
					DebugLog(std::format("{} server channel poisoned: the mutex was abandoned mid-request", slot->name));
					slot->poisonedBusy = true;
					MarkDead(*slot);
				}
			}
			break;
		default:
			FailLastError("waiting for the git server mutex");
		}
		s.owner.store(self);
	}

	~RoundTripLock()
	{
		auto& s = State();
		s.owner.store(0);
		ReleaseMutex(s.mutex);
	}

	RoundTripLock(const RoundTripLock&) = delete;
	RoundTripLock& operator=(const RoundTripLock&) = delete;
};

// ---- frames --------------------------------------------------------------------------

class Request
{
public:
	explicit Request(const uint16_t verb)
	{
		tgs_writer_init(&w_);
		tgs_frame_begin(&w_, verb, 0);
	}
	~Request() { tgs_writer_release(&w_); }
	Request(const Request&) = delete;
	Request& operator=(const Request&) = delete;

	void U8(const uint8_t v) { tgs_put_u8(&w_, v); }
	void U32(const uint32_t v) { tgs_put_u32(&w_, v); }
	void Str(const std::string_view v) { tgs_put_nbytes(&w_, v.empty() ? "" : v.data(), v.size()); }
	void NStr(const char* v) { tgs_put_nstr(&w_, v); }
	void Oid(const unsigned char* raw, const unsigned rawsz)
	{
		if (rawsz != 20 && rawsz != 32)
			Fail("gitdll: the repository's object format is unknown; was git_init called?");
		tgs_put_oid(&w_, raw, rawsz);
	}

	/// The finished frame; Exchange patches the seq into it.
	unsigned char* Finish(size_t& length)
	{
		if (tgs_frame_end(&w_) != 0)
			Fail("gitdll: request too large or out of memory");
		length = w_.len;
		return w_.buf;
	}

private:
	tgs_writer w_;
};

struct Response
{
	uint16_t status = 0;
	Bytes payload;
};

class Reader
{
public:
	explicit Reader(const Bytes& payload) { tgs_reader_init(&r_, payload.data(), payload.size()); }

	uint8_t U8() { return tgs_get_u8(&r_); }
	uint32_t U32() { return tgs_get_u32(&r_); }
	int32_t I32() { return tgs_get_i32(&r_); }
	uint64_t U64() { return tgs_get_u64(&r_); }

	std::string Str()
	{
		const char* data = nullptr;
		size_t n = 0;
		tgs_get_str(&r_, &data, &n);
		return data ? std::string(data, n) : std::string{};
	}

	std::optional<std::string> NStr()
	{
		const char* data = nullptr;
		size_t n = 0;
		if (tgs_get_nbytes(&r_, &data, &n))
			return std::string(data, n);
		return std::nullopt;
	}

	unsigned Oid(unsigned char (&out)[LIBGIT_GIT_HASH_SIZE]) { return tgs_get_oid(&r_, out, sizeof(out)); }

	/// An element count, rejected when the rest of the payload cannot hold that many.
	uint32_t Count(const size_t minElementSize)
	{
		const uint32_t n = U32();
		if (r_.failed)
			return 0;
		if (n > r_.left / minElementSize)
		{
			r_.failed = 1;
			return 0;
		}
		return n;
	}

	bool Ok() const { return !r_.failed; }

	/// The payload must be consumed exactly; anything else is a protocol mismatch.
	void Done(Slot& slot)
	{
		if (!tgs_reader_done(&r_))
		{
			MarkDead(slot);
			Fail(std::format("gitdll: malformed response from the {} git server", slot.name));
		}
	}

private:
	tgs_reader r_;
};

// ---- overlapped pipe I/O --------------------------------------------------------------

/// doc, "Waiting": pending I/O never outlives its buffer. Declare the buffer before this.
class PendingIo
{
public:
	explicit PendingIo(const HANDLE file)
		: file_(file)
		, event_(CreateEventW(nullptr, TRUE, FALSE, nullptr))
	{
		if (!event_)
			FailLastError("CreateEvent");
		ov_.hEvent = event_.get();
	}
	~PendingIo() { Settle(); }
	PendingIo(const PendingIo&) = delete;
	PendingIo& operator=(const PendingIo&) = delete;

	OVERLAPPED* Ov() { return &ov_; }
	HANDLE Event() const { return event_.get(); }
	void SetPending() { pending_ = true; }

	/// After the event fired: the result of the completed operation.
	bool Complete(DWORD& transferred)
	{
		transferred = 0;
		const BOOL ok = GetOverlappedResult(file_, &ov_, &transferred, FALSE);
		pending_ = false;
		return ok != FALSE;
	}

	/// Cancels and waits for the operation; returns the bytes that did transfer.
	DWORD Settle() noexcept
	{
		if (!pending_)
			return 0;
		CancelIoEx(file_, &ov_);
		DWORD transferred = 0;
		GetOverlappedResult(file_, &ov_, &transferred, TRUE);
		pending_ = false;
		return transferred;
	}

private:
	HANDLE file_;
	OVERLAPPED ov_{};
	wil::unique_handle event_;
	bool pending_ = false;
};

constexpr DWORD kIoChunk = 1u << 20;

/// Writes all of data; on failure written holds the bytes that reached the pipe.
bool WriteAll(Slot& slot, const unsigned char* data, const size_t size, size_t& written)
{
	written = 0;
	const HANDLE h = slot.request.get();
	while (written < size)
	{
		PendingIo io(h);
		const DWORD chunk = static_cast<DWORD>(std::min<size_t>(size - written, kIoChunk));
		if (!WriteFile(h, data + written, chunk, nullptr, io.Ov()) && GetLastError() != ERROR_IO_PENDING)
			return false;
		io.SetPending();
		const HANDLE waits[2] = { io.Event(), slot.process.get() };
		if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0)
		{
			DWORD n = 0;
			const bool ok = io.Complete(n);
			written += n;
			if (!ok)
				return false;
			continue;
		}
		written += io.Settle();
		return false;
	}
	return true;
}

/// After the server exited: read only what PeekNamedPipe reports, never wait for more.
bool DrainAvailable(const HANDLE h, unsigned char* buffer, const size_t size)
{
	size_t got = 0;
	while (got < size)
	{
		DWORD available = 0;
		if (!PeekNamedPipe(h, nullptr, 0, nullptr, &available, nullptr) || available == 0)
			return false;
		PendingIo io(h);
		const DWORD chunk = static_cast<DWORD>(std::min<size_t>({ size - got, available, kIoChunk }));
		if (!ReadFile(h, buffer + got, chunk, nullptr, io.Ov()) && GetLastError() != ERROR_IO_PENDING)
			return false;
		io.SetPending();
		// the bytes are already in the pipe: this completes without the server
		if (WaitForSingleObject(io.Event(), 1000) != WAIT_OBJECT_0)
			return false;
		DWORD n = 0;
		if (!io.Complete(n) || n == 0)
			return false;
		got += n;
	}
	return true;
}

/// Reads exactly size bytes; false on EOF or when the server exited before they all arrived.
bool ReadExact(Slot& slot, bool& serverExited, unsigned char* buffer, const size_t size)
{
	const HANDLE h = slot.response.get();
	size_t got = 0;
	while (got < size)
	{
		if (serverExited)
			return DrainAvailable(h, buffer + got, size - got);
		PendingIo io(h);
		const DWORD chunk = static_cast<DWORD>(std::min<size_t>(size - got, kIoChunk));
		if (!ReadFile(h, buffer + got, chunk, nullptr, io.Ov()) && GetLastError() != ERROR_IO_PENDING)
			return false; // ERROR_BROKEN_PIPE: EOF
		io.SetPending();
		const HANDLE waits[2] = { io.Event(), slot.process.get() };
		if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0)
		{
			DWORD n = 0;
			const bool ok = io.Complete(n);
			got += n;
			if (!ok)
				return false;
			continue;
		}
		got += io.Settle();
		serverExited = true;
	}
	return true;
}

std::string DeathMessage(Slot& slot)
{
	DWORD code = STILL_ACTIVE;
	if (slot.process)
	{
		WaitForSingleObject(slot.process.get(), 1000);
		if (!GetExitCodeProcess(slot.process.get(), &code))
			code = STILL_ACTIVE;
	}
	if (code == STILL_ACTIVE)
		return "git server exited unexpectedly (the connection was lost)";
	return std::format("git server exited unexpectedly (exit code {})", code);
}

struct LostInfo
{
	bool nothingSent = false;
	std::string message;
};

/**
 * One request, one terminal response frame. On any transport failure the slot
 * is poisoned (doc, "Threading": unless the complete terminal frame was read,
 * both pipe ends close and the slot goes Dead with its process handle kept)
 * and false is returned with lost describing it.
 */
bool Exchange(Slot& slot, Request& request, Response& response, LostInfo& lost)
{
	if (slot.state != SlotState::Ready || !slot.request || !slot.response)
	{
		lost.nothingSent = true;
		lost.message = std::format("gitdll: the {} git server is not running", slot.name);
		return false;
	}

	size_t length = 0;
	unsigned char* frame = request.Finish(length);
	const uint32_t seq = ++slot.seq;
	tgs_store_le32(frame + 6, seq);

	slot.inFlight = true;
	bool complete = false;
	const auto poison = wil::scope_exit([&] {
		slot.inFlight = false;
		if (!complete)
			MarkDead(slot);
	});

	size_t written = 0;
	if (!WriteAll(slot, frame, length, written))
	{
		lost.nothingSent = written == 0;
		lost.message = DeathMessage(slot);
		return false;
	}

	bool serverExited = false;
	unsigned char header[TGS_FRAME_HEADER_SIZE];
	if (!ReadExact(slot, serverExited, header, sizeof(header)))
	{
		lost.message = DeathMessage(slot);
		return false;
	}
	uint32_t payloadSize = 0;
	uint16_t code = 0;
	uint32_t responseSeq = 0;
	if (tgs_decode_header(header, &payloadSize, &code, &responseSeq) != 0)
	{
		lost.message = std::format("gitdll: the {} git server sent a malformed frame", slot.name);
		return false;
	}
	if (responseSeq != seq)
	{
		lost.message = std::format("gitdll: the {} git server answered request {} with {}; channel desynchronized", slot.name, seq, responseSeq);
		return false;
	}

	response.status = code;
	response.payload.resize(payloadSize);
	if (payloadSize && !ReadExact(slot, serverExited, response.payload.data(), payloadSize))
	{
		lost.message = DeathMessage(slot);
		return false;
	}
	complete = true;
	return true;
}

/// Interprets a terminal frame; returns a reader over an OK payload, throws for everything else.
Reader Expect(Slot& slot, const Response& response)
{
	Reader reader(response.payload);
	switch (response.status)
	{
	case TGS_STATUS_OK:
		return reader;
	case TGS_STATUS_ERROR:
		Fail(reader.Str());
	case TGS_STATUS_FATAL:
	{
		std::string message = reader.Str();
		MarkDead(slot);
		Fail(std::move(message));
	}
	case TGS_STATUS_BAD_REQUEST:
	{
		std::string message = reader.Str();
		MarkDead(slot);
		Fail(std::format("gitdll: the {} git server rejected a request: {}", slot.name, message));
	}
	case TGS_STATUS_RESTART:
		Fail(std::format("gitdll: unexpected restart request from the {} git server: {}", slot.name, reader.Str()));
	default:
		MarkDead(slot);
		Fail(std::format("gitdll: unknown status {} from the {} git server", response.status, slot.name));
	}
}

// ---- spawn ---------------------------------------------------------------------------------

wil::unique_hlocal OwnerOnlySecurityDescriptor()
{
	const HANDLE token = GetCurrentThreadEffectiveToken();
	DWORD size = 0;
	GetTokenInformation(token, TokenUser, nullptr, 0, &size);
	std::vector<unsigned char> buffer(size ? size : sizeof(TOKEN_USER));
	if (!GetTokenInformation(token, TokenUser, buffer.data(), static_cast<DWORD>(buffer.size()), &size))
		FailLastError("GetTokenInformation(TokenUser)");
	const auto* user = reinterpret_cast<const TOKEN_USER*>(buffer.data());

	wchar_t* sidString = nullptr;
	if (!ConvertSidToStringSidW(user->User.Sid, &sidString))
		FailLastError("ConvertSidToStringSid");
	const wil::unique_hlocal sidOwner{ sidString };

	const std::wstring sddl = std::format(L"D:P(A;;GA;;;{})", sidString);
	PSECURITY_DESCRIPTOR descriptor = nullptr;
	if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr))
		FailLastError("ConvertStringSecurityDescriptorToSecurityDescriptor");
	return wil::unique_hlocal{ descriptor };
}

std::wstring PipeName()
{
	static std::random_device random;
	const uint64_t nonce = (static_cast<uint64_t>(random()) << 32) | random();
	return std::format(L"\\\\.\\pipe\\tgit-gitserver-{}-{}-{:016x}", GetCurrentProcessId(), ++State().pipeCounter, nonce);
}

struct PipePair
{
	wil::unique_hfile proxyEnd;
	wil::unique_hfile serverEnd;
};

/// doc, "Deviation from anonymous pipes": a one-instance, owner-only, local named pipe whose client end is opened at once.
PipePair CreatePipePair(const bool proxyWrites, SECURITY_ATTRIBUTES& sa)
{
	const std::wstring name = PipeName();
	PipePair pair;
	pair.proxyEnd.reset(CreateNamedPipeW(
		name.c_str(),
		(proxyWrites ? PIPE_ACCESS_OUTBOUND : PIPE_ACCESS_INBOUND) | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
		PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
		1, TGS_PIPE_BUFFER_SIZE, TGS_PIPE_BUFFER_SIZE, 0, &sa));
	if (!pair.proxyEnd)
		FailLastError("CreateNamedPipe");
	pair.serverEnd.reset(CreateFileW(name.c_str(), proxyWrites ? GENERIC_READ : GENERIC_WRITE, 0, &sa, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr));
	if (!pair.serverEnd)
		FailLastError("opening the git server pipe"); // ERROR_PIPE_BUSY: something else connected first
	return pair;
}

struct SpawnedServer
{
	wil::unique_handle process;
	DWORD pid = 0;
	wil::unique_hfile request;
	wil::unique_hfile response;
};

/// doc, "Spawn and transport".
SpawnedServer Spawn(const std::wstring& cwd, std::vector<wchar_t> env)
{
	const std::wstring exe = ModuleDirectory() + L"\\" TGS_SERVER_EXE_NAME_W;

	const wil::unique_hlocal descriptor = OwnerOnlySecurityDescriptor();
	SECURITY_ATTRIBUTES sa{ sizeof(sa), descriptor.get(), FALSE };
	PipePair requestPipe = CreatePipePair(true, sa);
	PipePair responsePipe = CreatePipePair(false, sa);

	SECURITY_ATTRIBUTES plain{ sizeof(plain), nullptr, FALSE };
	const wil::unique_hfile nul{ CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &plain, OPEN_EXISTING, 0, nullptr) };
	if (!nul)
		FailLastError("opening NUL");

	wil::unique_handle parent;
	if (!DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), parent.put(), SYNCHRONIZE, FALSE, 0))
		FailLastError("DuplicateHandle(parent)");

	HANDLE inherited[4] = { nul.get(), requestPipe.serverEnd.get(), responsePipe.serverEnd.get(), parent.get() };

	SIZE_T attributeSize = 0;
	InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeSize);
	std::vector<unsigned char> attributeBuffer(attributeSize);
	const auto attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributeBuffer.data());
	if (!InitializeProcThreadAttributeList(attributes, 1, 0, &attributeSize))
		FailLastError("InitializeProcThreadAttributeList");
	const auto deleteAttributes = wil::scope_exit([attributes] { DeleteProcThreadAttributeList(attributes); });
	if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited), nullptr, nullptr))
		FailLastError("UpdateProcThreadAttribute(HANDLE_LIST)");

	std::wstring commandLine = std::format(L"\"{}\" {}{} {}{} {}{} {}{}",
		exe,
		TGS_ARG_PROTOCOL_W, TGS_PROTOCOL_VERSION,
		TGS_ARG_REQUEST_W, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(requestPipe.serverEnd.get())),
		TGS_ARG_RESPONSE_W, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(responsePipe.serverEnd.get())),
		TGS_ARG_PARENT_W, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(parent.get())));

	STARTUPINFOEXW si{};
	si.StartupInfo.cb = sizeof(si);
	si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	si.StartupInfo.hStdInput = nul.get();
	si.StartupInfo.hStdOutput = nul.get();
	si.StartupInfo.hStdError = nul.get();
	si.lpAttributeList = attributes;

	// Inheritable only for the CreateProcessW call itself; the handle list keeps
	// them away from this child's siblings' handle lists, and we close our copies
	// right after (doc, "Pipes" and "Deviation from anonymous pipes").
	for (const HANDLE h : inherited)
		SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);

	PROCESS_INFORMATION pi{};
	const BOOL created = CreateProcessW(
		exe.c_str(), commandLine.data(), nullptr, nullptr, TRUE,
		DETACHED_PROCESS | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
		env.data(), cwd.empty() ? nullptr : cwd.c_str(), &si.StartupInfo, &pi);
	const DWORD error = GetLastError();

	for (const HANDLE h : inherited)
		SetHandleInformation(h, HANDLE_FLAG_INHERIT, 0);

	if (!created)
		Fail(std::format("could not start {} in \"{}\": {}", Utf8(exe), Utf8(cwd), SystemMessage(error)));

	CloseHandle(pi.hThread);
	SpawnedServer server;
	server.process.reset(pi.hProcess);
	server.pid = pi.dwProcessId;
	server.request = std::move(requestPipe.proxyEnd);
	server.response = std::move(responsePipe.proxyEnd);
	// the server ends, NUL and the parent handle close here: the server owns its copies
	return server;
}

// ---- slot lifecycle -------------------------------------------------------------------------

void ClearReleaseQueue()
{
	auto& s = State();
	AcquireSRWLockExclusive(&s.releaseLock);
	s.releaseQueue.clear();
	ReleaseSRWLockExclusive(&s.releaseLock);
}

/**
 * doc, "RETIRE": close the channel, wait for the process, TerminateProcess after
 * TGS_QUIT_TIMEOUT_MS - or after TGS_ORPHAN_GRACE_MS when the channel was
 * poisoned mid-request: that server is still running the killed caller's verb,
 * and exits by itself (atexit lock cleanup included) once its response write
 * fails. Killing it inside write_locked_index would leave index.lock behind.
 */
void Retire(Slot& slot)
{
	slot.request.reset();
	slot.response.reset();
	slot.inFlight = false;
	const DWORD timeout = slot.poisonedBusy ? TGS_ORPHAN_GRACE_MS : TGS_QUIT_TIMEOUT_MS;
	slot.poisonedBusy = false;
	if (!slot.process)
		return;
	if (WaitForSingleObject(slot.process.get(), timeout) != WAIT_OBJECT_0)
	{
		DebugLog(std::format("{} server {} did not exit within {} ms; terminating it", slot.name, slot.pid, timeout));
		TerminateProcess(slot.process.get(), 1);
		WaitForSingleObject(slot.process.get(), TGS_QUIT_TIMEOUT_MS);
	}
	DWORD code = 0;
	GetExitCodeProcess(slot.process.get(), &code);
	DebugLog(std::format("{} server {} (generation {}) exited with code {}", slot.name, slot.pid, slot.generation, code));
	slot.process.reset();
	slot.pid = 0;
}

void CheckAlive(Slot& slot)
{
	if (slot.state == SlotState::Ready && slot.process && WaitForSingleObject(slot.process.get(), 0) == WAIT_OBJECT_0)
	{
		DebugLog(std::format("{} server {} died while idle", slot.name, slot.pid));
		MarkDead(slot);
	}
}

void ResetHello(Slot& slot)
{
	slot.hashAlgo = TGS_HASH_UNKNOWN;
	slot.hasRepo = false;
	slot.isBare = false;
	slot.gitdir.reset();
	slot.commonDir.reset();
	slot.worktree.reset();
	slot.prefix.reset();
}

void Hello(Slot& slot)
{
	Request request(TGS_VERB_HELLO);
	request.U32(TGS_PROTOCOL_VERSION);
	request.U8(slot.mode);
	Response response;
	LostInfo lost;
	if (!Exchange(slot, request, response, lost))
		Fail(std::move(lost.message));
	Reader reader = Expect(slot, response);
	const uint32_t version = reader.U32();
	if (version != TGS_PROTOCOL_VERSION)
	{
		MarkDead(slot);
		Fail(std::format("gitdll: protocol version {} does not match {} version {}", TGS_PROTOCOL_VERSION, TGS_SERVER_EXE_NAME, version));
	}
	const uint32_t pid = reader.U32();
	slot.hasRepo = reader.U8() != 0;
	slot.hashAlgo = reader.U8();
	slot.isBare = reader.U8() != 0;
	slot.gitdir = reader.NStr();
	slot.commonDir = reader.NStr();
	slot.worktree = reader.NStr();
	slot.prefix = reader.NStr();
	reader.Done(slot);
	DebugLog(std::format("{} server {} (generation {}) ready: gitdir {}", slot.name, pid, slot.generation, slot.gitdir.value_or("(none)")));
}

/// Spawn + HELLO. A WC slot failure latches Failed(message); a config slot failure leaves it Dead.
void StartServer(Slot& slot, const std::wstring& cwd, const std::vector<wchar_t>& env)
{
	auto& s = State();
	ResetHello(slot);
	slot.initDone = false;       // a new process has run no INIT
	slot.restartPending = false; // any new generation is the restart a deferred git_init asked for
	try
	{
		SpawnedServer server = Spawn(cwd, env);
		slot.process = std::move(server.process);
		slot.pid = server.pid;
		slot.request = std::move(server.request);
		slot.response = std::move(server.response);
		slot.seq = 0;
		slot.generation = ++s.generationCounter;
		slot.state = SlotState::Ready;
		if (&slot == &s.wc)
			ClearReleaseQueue(); // a spawn clears the queue
		Hello(slot);
	}
	catch (const std::exception& e)
	{
		MarkDead(slot);
		ResetHello(slot);
		if (&slot == &s.wc)
		{
			slot.state = SlotState::Failed;
			slot.failedMessage = e.what();
		}
		else
			slot.state = SlotState::Dead;
		throw;
	}
}

/**
 * INIT on the WC slot; a FATAL leaves it Dead (doc, "INIT"). Only initDone,
 * the per-generation flag, is written here: initOk records what the last
 * git_init's own INIT did, and a respawn's failure must not overwrite it, or
 * every later respawn would skip INIT for good.
 */
void RunInit(Slot& wc)
{
	wc.initDone = false;
	Request request(TGS_VERB_INIT);
	Response response;
	LostInfo lost;
	if (!Exchange(wc, request, response, lost))
		Fail(std::move(lost.message));
	Expect(wc, response).Done(wc);
	wc.initDone = true;
}

/**
 * Lazy respawn of the WC slot from the saved cwd and env copy (doc, "Respawn").
 * INIT runs whenever the last git_init's did, unless runInit is false: the
 * config-read retry after a failed INIT wants a HELLO-only server.
 */
void RespawnWc(Slot& wc, const bool runInit = true)
{
	auto& s = State();
	Retire(wc);
	StartServer(wc, wc.respawnCwd, s.envBlock);
	if (wc.gitdir != wc.wcKey)
	{
		Retire(wc);
		ResetHello(wc);
		wc.state = SlotState::Failed;
		wc.failedMessage = "working copy changed under the git server";
		Fail(wc.failedMessage);
	}
	if (runInit && wc.initOk)
		RunInit(wc);
}

/// Some log cursor is still live on generation (opened, not ended, not died).
bool AnyLiveLog(const uint64_t generation)
{
	auto& s = State();
	AcquireSRWLockShared(&s.releaseLock);
	const auto release = wil::scope_exit([&s] { ReleaseSRWLockShared(&s.releaseLock); });
	return std::ranges::any_of(s.openLogs, [generation](const ClientLog* log) {
		return log->id != TGS_HANDLE_NONE && log->generation == generation && !log->ended && !log->diedMessage;
	});
}

/// Sends RELEASE for the queued handles of this generation; false when the server was lost doing so.
bool FlushReleases(Slot& wc)
{
	auto& s = State();
	std::vector<uint32_t> ids;
	AcquireSRWLockExclusive(&s.releaseLock);
	for (const auto& [generation, id] : s.releaseQueue)
	{
		if (generation == wc.generation)
			ids.push_back(id);
	}
	s.releaseQueue.clear();
	ReleaseSRWLockExclusive(&s.releaseLock);
	if (ids.empty())
		return true;

	Request request(TGS_VERB_RELEASE);
	request.U32(static_cast<uint32_t>(ids.size()));
	for (const uint32_t id : ids)
		request.U32(id);
	Response response;
	LostInfo lost;
	if (!Exchange(wc, request, response, lost))
		return false;
	Expect(wc, response).Done(wc);
	return true;
}

/**
 * The WC slot, ready to serve (doc, "Which server answers"). For repo verbs it
 * throws when there is none; for config verbs it returns nullptr instead, and
 * the caller asks the config slot.
 */
Slot* EnsureWc(const bool forConfig)
{
	Slot& wc = State().wc;
	bool helloOnly = false;
	for (int attempt = 0; attempt < 3; ++attempt)
	{
		CheckAlive(wc);
		switch (wc.state)
		{
		case SlotState::Empty:
			if (forConfig)
				return nullptr;
			Fail("git_init was not called");
		case SlotState::Failed:
			if (forConfig)
				return nullptr;
			Fail(wc.failedMessage);
		case SlotState::Ready:
			// A live server still owes a restart when a git_init was deferred behind
			// a log cursor that has since ended, or, for a repo verb, when it is the
			// HELLO-only generation a config read left after a failed INIT although
			// the last git_init's INIT succeeded (doc, "Which server answers").
			if (helloOnly || !((wc.restartPending && !AnyLiveLog(wc.generation)) || (!forConfig && wc.initOk && !wc.initDone)))
				break;
			[[fallthrough]];
		case SlotState::Dead:
			try
			{
				RespawnWc(wc, !helloOnly);
			}
			catch (const std::exception&)
			{
				if (forConfig && wc.state == SlotState::Failed)
					return nullptr;
				if (forConfig && attempt == 0)
				{
					helloOnly = true; // INIT failed: the next round respawns HELLO-only, which serves config
					continue;
				}
				throw;
			}
			break;
		}
		if (FlushReleases(wc))
			return &wc;
	}
	Fail(DeathMessage(wc));
}

Slot& EnsureCfg()
{
	auto& s = State();
	Slot& cfg = s.cfg;
	CheckAlive(cfg);
	if (cfg.state == SlotState::Ready)
		return cfg;
	Retire(cfg);
	// before any git_init: the process environment with the knobs (no GIT_CONFIG_SYSTEM yet)
	s.cfgEnv = s.haveEnv ? s.envBlock : BuildServerEnvironment(SnapshotEnvironment(nullptr));
	StartServer(cfg, ModuleDirectory(), s.cfgEnv);
	return cfg;
}

Slot& EnsureRepo()
{
	return *EnsureWc(false);
}

Slot& EnsureConfig()
{
	if (Slot* wc = EnsureWc(true))
		return *wc;
	return EnsureCfg();
}

struct CallResult
{
	Slot* slot = nullptr;
	Response response;
};

/// One request to the slot ensure() returns; resent once when the server was lost before it read any of it.
template <class Ensure, class Build>
CallResult Call(const uint16_t verb, Ensure&& ensure, Build&& build)
{
	for (int attempt = 0;; ++attempt)
	{
		Slot& slot = ensure();
		Request request(verb);
		build(slot, request);
		CallResult result{ &slot, {} };
		LostInfo lost;
		if (Exchange(slot, request, result.response, lost))
			return result;
		if (!lost.nothingSent || attempt > 0)
			Fail(std::move(lost.message));
	}
}

// ---- commits --------------------------------------------------------------------------------

bool IsAsciiDigit(const char c)
{
	return c >= '0' && c <= '9';
}

int ParseAuthor(GIT_COMMIT_AUTHOR* author, const char* pbuff)
{
	const char* end = std::strchr(pbuff, '<');
	if (!end || end - pbuff - 1 >= INT_MAX)
		return -1;
	author->Name = pbuff;
	author->NameSize = static_cast<int>(end - pbuff - 1);

	pbuff = end + 1;
	end = std::strchr(pbuff, '>');
	if (!end || end[1] != ' ' || end - pbuff >= INT_MAX)
		return -1;
	author->Email = pbuff;
	author->EmailSize = static_cast<int>(end - pbuff);

	pbuff = end + 2;

	char* timestampEnd = nullptr;
	author->Date = static_cast<long long>(_strtoui64(pbuff, &timestampEnd, 10)); // git's parse_timestamp: strtoumax
	end = timestampEnd;
	if (end == pbuff || !end || *end != ' ' || (end[1] != '+' && end[1] != '-') || !IsAsciiDigit(end[2]) || !IsAsciiDigit(end[3]) || !IsAsciiDigit(end[4]) || !IsAsciiDigit(end[5]))
		return -1;
	pbuff = end + 1;
	author->TimeZone = std::strtol(pbuff, nullptr, 10);

	return 0;
}

/// gitdll.c's git_parse_commit over the client copy; the -4..-10 codes are unchanged.
int ParseCommit(GIT_COMMIT* commit)
{
	const auto* p = static_cast<const ClientCommit*>(commit->m_pGitCommit);
	if (!p)
		return -1;

	std::memcpy(commit->m_hash, p->hash, p->rawsz);

	commit->m_Encode = nullptr;
	commit->m_EncodeSize = 0;

	commit->buffer = p->buffer ? p->buffer->c_str() : nullptr;

	const char* pbuf = static_cast<const char*>(commit->buffer);
	while (pbuf)
	{
		if (std::strncmp(pbuf, "author ", std::strlen("author ")) == 0)
		{
			if (ParseAuthor(&commit->m_Author, pbuf + std::strlen("author ")))
				return -4;
		}
		else if (std::strncmp(pbuf, "committer ", std::strlen("committer ")) == 0)
		{
			if (ParseAuthor(&commit->m_Committer, pbuf + std::strlen("committer ")))
				return -5;

			pbuf = std::strchr(pbuf, '\n');
			if (pbuf == nullptr)
				return -6;
		}
		else if (std::strncmp(pbuf, "encoding ", std::strlen("encoding ")) == 0)
		{
			pbuf += std::strlen("encoding ");
			commit->m_Encode = pbuf;
			const char* end = std::strchr(pbuf, '\n');
			if (!end || end - pbuf >= INT_MAX) // gitdll.c tested pbuf here and used a null end
				return -7;
			commit->m_EncodeSize = static_cast<int>(end - pbuf);
		}

		// the headers end after the first empty line
		else if (*pbuf == '\n')
		{
			++pbuf;

			commit->m_Subject = pbuf;
			const char* end = std::strchr(pbuf, '\n');
			if (!end)
			{
				const size_t subjLen = std::strlen(pbuf);
				if (subjLen >= INT_MAX)
					return -8;
				commit->m_SubjectSize = static_cast<int>(subjLen);
			}
			else
			{
				if (end - pbuf >= INT_MAX)
					return -9;
				commit->m_SubjectSize = static_cast<int>(end - pbuf);
				pbuf = end + 1;
				commit->m_Body = pbuf;
				const size_t bodyLen = std::strlen(pbuf);
				if (bodyLen >= INT_MAX)
					return -10;
				commit->m_BodySize = static_cast<int>(bodyLen);
				return 0;
			}
		}

		pbuf = std::strchr(pbuf, '\n');
		if (pbuf)
			++pbuf;
	}
	return 0;
}

/// Hands the commit to the caller; on a parse error it is freed and *commit zeroed (no caller frees after an error).
int FillCommit(GIT_COMMIT* commit, std::unique_ptr<ClientCommit> client)
{
	std::memset(commit, 0, sizeof(*commit));
	commit->m_pGitCommit = client.get();
	const int ret = ParseCommit(commit);
	if (ret)
	{
		std::memset(commit, 0, sizeof(*commit));
		return ret;
	}
	client.release();
	return 0;
}

/// commit record: oid, u32 nparents, oid parent[nparents], bytes? buffer.
std::unique_ptr<ClientCommit> ReadCommit(Reader& reader)
{
	auto commit = std::make_unique<ClientCommit>();
	commit->rawsz = reader.Oid(commit->hash);
	const uint32_t n = reader.Count(21);
	commit->parents.resize(n);
	for (auto& parent : commit->parents)
		parent.rawsz = reader.Oid(parent.hash);
	for (size_t i = 0; i + 1 < commit->parents.size(); ++i)
		commit->parents[i].next = &commit->parents[i + 1];
	commit->buffer = reader.NStr();
	return commit;
}

void PutOid(Request& request, const Slot& slot, const unsigned char* hash)
{
	request.Oid(hash, RawSize(slot.hashAlgo));
}

// ---- logs ---------------------------------------------------------------------------------------

/// The WC slot when log's server handle is still live there; nullptr for a stale cursor (no respawn).
Slot* LiveSlotFor(const ClientLog& log)
{
	Slot& wc = State().wc;
	CheckAlive(wc);
	if (wc.state != SlotState::Ready || log.id == TGS_HANDLE_NONE || log.generation != wc.generation)
		return nullptr;
	if (!FlushReleases(wc))
		return nullptr;
	return &wc;
}

bool NoOtherLiveLog(const ClientLog& self, const uint64_t generation)
{
	auto& s = State();
	AcquireSRWLockShared(&s.releaseLock);
	const auto release = wil::scope_exit([&s] { ReleaseSRWLockShared(&s.releaseLock); });
	return std::ranges::none_of(s.openLogs, [&](const ClientLog* log) {
		return log != &self && log->id != TGS_HANDLE_NONE && log->generation == generation && !log->ended && !log->diedMessage;
	});
}

void OpenLogOnServer(ClientLog& log)
{
	auto& s = State();
	for (int restarts = 0;; ++restarts)
	{
		CallResult call = Call(TGS_VERB_LOG_OPEN, EnsureRepo, [&log](const Slot& wc, Request& request) {
			request.U32(static_cast<uint32_t>(log.argv.size()));
			for (const auto& arg : log.argv)
				request.Str(arg);
			request.U8(NoOtherLiveLog(log, wc.generation) ? 1 : 0);
		});
		if (call.response.status == TGS_STATUS_RESTART && restarts == 0)
		{
			// doc, "LOG_OPEN" step 9: decorations already loaded and no other cursor is live
			DebugLog(std::format("restarting the working-copy server for a decorated log: {}", Reader(call.response.payload).Str()));
			RespawnWc(s.wc);
			continue;
		}
		Reader reader = Expect(*call.slot, call.response);
		const uint32_t id = reader.U32();
		reader.Done(*call.slot);
		log.generation = call.slot->generation;
		log.id = id;
		return;
	}
}

void RememberNote(const ClientCommit& commit, std::optional<std::string> note)
{
	auto& s = State();
	if (s.servedNotes.size() >= 4096)
		s.servedNotes.clear();
	s.servedNotes.insert_or_assign(std::string(reinterpret_cast<const char*>(commit.hash), commit.rawsz), std::move(note).value_or(std::string{}));
}

void QueueRelease(uint64_t generation, uint32_t id, ClientLog* closingLog) noexcept;

/// One LOG_NEXT batch into log.queue; false for a stale cursor.
bool FetchBatch(ClientLog& log, const int follow)
{
	Slot* wc = LiveSlotFor(log);
	if (!wc)
		return false;

	Request request(TGS_VERB_LOG_NEXT);
	request.U32(log.id);
	request.U8(static_cast<uint8_t>((follow ? TGS_LOG_FOLLOW : 0) | TGS_LOG_NOTES));
	request.U32(TGS_LOG_BATCH_MAX_COUNT);
	request.U32(TGS_LOG_BATCH_MAX_BYTES);
	request.U32(TGS_LOG_BATCH_MAX_MS);
	Response response;
	LostInfo lost;
	if (!Exchange(*wc, request, response, lost))
	{
		if (lost.nothingSent)
			return false; // the server it lived on is gone: the cursor is stale
		Fail(std::move(lost.message));
	}
	if (response.status == TGS_STATUS_ERROR)
	{
		// The header, LOG_NEXT: an ERROR may have advanced the walk past records it
		// lost (an oversized batch), so this cursor is dead. Its server handle is
		// released; later calls see a stale cursor (-11) and Expect throws now.
		QueueRelease(log.generation, log.id, nullptr);
		log.id = TGS_HANDLE_NONE;
	}

	Reader reader = Expect(*wc, response);
	const uint8_t end = reader.U8();
	const uint32_t n = reader.Count(1);
	std::vector<LogRecord> records;
	records.reserve(n);
	for (uint32_t i = 0; i < n && reader.Ok(); ++i)
	{
		LogRecord record;
		switch (reader.U8())
		{
		case TGS_LOG_RECORD_COMMIT:
			record.commit = ReadCommit(reader);
			record.note = reader.NStr();
			break;
		case TGS_LOG_RECORD_IGNORED:
		{
			unsigned char ignoredId[LIBGIT_GIT_HASH_SIZE];
			reader.Oid(ignoredId); // diagnostic only
			record.ignored = true;
			break;
		}
		default:
			MarkDead(*wc);
			Fail("gitdll: unknown log record kind from the git server");
		}
		records.push_back(std::move(record));
	}
	std::optional<std::string> diedMessage;
	if (end == TGS_LOG_DIED)
		diedMessage = reader.Str();
	reader.Done(*wc);
	if (end > TGS_LOG_DIED || (end == TGS_LOG_MORE && records.empty()))
	{
		MarkDead(*wc);
		Fail("gitdll: malformed LOG_NEXT response from the git server");
	}

	for (auto& record : records)
		log.queue.push_back(std::move(record));
	if (end == TGS_LOG_END)
		log.ended = true;
	else if (end == TGS_LOG_DIED)
	{
		log.diedMessage = std::move(diedMessage);
		MarkDead(*wc); // the only OK frame after which the server exits
	}
	return true;
}

int ServeRecord(ClientLog& log, GIT_COMMIT* commit)
{
	LogRecord record = std::move(log.queue.front());
	log.queue.pop_front();

	if (record.ignored)
	{
		// as gitdll returned them: m_hash zero, a non-null m_pGitCommit, m_ignore = 1
		commit->m_pGitCommit = new ClientCommit{};
		commit->m_ignore = 1;
		return 0;
	}

	RememberNote(*record.commit, std::move(record.note));
	return FillCommit(commit, std::move(record.commit));
}

void QueueRelease(const uint64_t generation, const uint32_t id, ClientLog* closingLog) noexcept
{
	auto& s = State();
	AcquireSRWLockExclusive(&s.releaseLock);
	try
	{
		if (closingLog)
			s.openLogs.erase(closingLog);
		if (id != TGS_HANDLE_NONE)
			s.releaseQueue.emplace_back(generation, id);
	}
	catch (...)
	{
		// out of memory: the server keeps the handle until it exits
	}
	ReleaseSRWLockExclusive(&s.releaseLock);
}

// ---- diffs ------------------------------------------------------------------------------------

void EnsureDiffOpen(Slot& wc, ClientDiff& diff)
{
	if (diff.id != TGS_HANDLE_NONE && diff.generation == wc.generation)
		return;
	// replayable: the argv is kept client-side and re-sent on a new generation
	Request request(TGS_VERB_DIFF_OPEN);
	request.U32(static_cast<uint32_t>(diff.argv.size()));
	for (const auto& arg : diff.argv)
		request.Str(arg);
	Response response;
	LostInfo lost;
	if (!Exchange(wc, request, response, lost))
		Fail(std::move(lost.message));
	Reader reader = Expect(wc, response);
	const uint32_t id = reader.U32();
	reader.Done(wc);
	diff.id = id;
	diff.generation = wc.generation;
}

int DiffTrees(const GIT_DIFF handle, const unsigned char* oldHash, const unsigned char* newHash, GIT_FILE* file, int* count, const int isstat)
{
	if (!handle || !newHash)
		return -1;
	auto& diff = *static_cast<ClientDiff*>(handle);
	RoundTripLock lock;
	diff.files.clear();

	CallResult call = Call(TGS_VERB_DIFF_TREES, [&diff]() -> Slot& {
		Slot& wc = EnsureRepo();
		EnsureDiffOpen(wc, diff);
		return wc; }, [&](const Slot& wc, Request& request) {
		request.U32(diff.id);
		request.U8(isstat ? 1 : 0);
		request.U8(oldHash ? 1 : 0);
		if (oldHash)
			PutOid(request, wc, oldHash);
		PutOid(request, wc, newHash);
	});

	Reader reader = Expect(*call.slot, call.response);
	const uint32_t n = reader.Count(4 + 4 + 1 + 1 + 1 + 4 + 4);
	std::vector<DiffEntry> files;
	files.reserve(n);
	for (uint32_t i = 0; i < n && reader.Ok(); ++i)
	{
		DiffEntry entry;
		entry.newname = reader.Str();
		entry.oldname = reader.NStr();
		entry.status = static_cast<char>(reader.U8());
		entry.isDir = reader.U8();
		entry.isBin = reader.U8();
		entry.inc = reader.I32();
		entry.dec = reader.I32();
		files.push_back(std::move(entry));
	}
	reader.Done(*call.slot);

	diff.files = std::move(files);
	if (file)
		*file = &diff.files;
	if (count)
		*count = static_cast<int>(diff.files.size());
	return 0;
}

// ---- mailmap ------------------------------------------------------------------------------------

std::vector<MailmapItem> ReadMailmapItems(Reader& reader, const bool withSubs)
{
	const uint32_t n = reader.Count(withSubs ? 4 + 4 + 4 + 4 : 4 + 4 + 4);
	std::vector<MailmapItem> items;
	items.reserve(n);
	for (uint32_t i = 0; i < n && reader.Ok(); ++i)
	{
		MailmapItem item;
		item.key = reader.Str();
		item.name = reader.NStr();
		item.email = reader.NStr();
		if (withSubs)
			item.subs = ReadMailmapItems(reader, false);
		items.push_back(std::move(item));
	}
	return items;
}

/// git's string_list_lookup with namemap_cmp, over the order the server sent.
const MailmapItem* FindMailmapItem(const std::vector<MailmapItem>& items, const char* key)
{
	const auto it = std::lower_bound(items.cbegin(), items.cend(), key, [](const MailmapItem& item, const char* k) { return tgs_namemap_cmp(item.key.c_str(), k) < 0; });
	if (it != items.cend() && tgs_namemap_cmp(it->key.c_str(), key) == 0)
		return &*it;
	return nullptr;
}

char* DupForCaller(const std::string& text) noexcept
{
	auto* copy = static_cast<char*>(std::malloc(text.size() + 1)); // the caller free()s it (same /MD CRT)
	if (copy)
	{
		std::memcpy(copy, text.data(), text.size());
		copy[text.size()] = '\0';
	}
	return copy;
}

} // namespace

// =================================================================================================
// gitdll.h exports
// =================================================================================================

int git_init(const wchar_t* env)
{
	RoundTripLock lock;
	auto& s = State();

	// doc, "Environment block": a deep copy, saved before the spawn so a failed
	// git_init still leaves its GIT_CONFIG_SYSTEM for the config slot
	std::vector<wchar_t> block = BuildServerEnvironment(SnapshotEnvironment(env));
	if (const auto notesRef = FindInBlock(block, L"GIT_NOTES_REF"); notesRef && !notesRef->empty())
		s.envNotesRef.store(Intern(Utf8(*notesRef)));
	else
		s.envNotesRef.store(nullptr);
	if (s.cfg.state != SlotState::Empty && s.cfgEnv != block)
	{
		Retire(s.cfg);
		s.cfg.state = SlotState::Empty;
	}
	const bool sameEnv = s.haveEnv && s.envBlock == block;
	s.envBlock = std::move(block);
	s.haveEnv = true;

	Slot& wc = s.wc;
	const std::wstring cwd = CurrentDirectory();

	// doc, "git_init restart": the same working copy (same cwd, same env copy)
	// while another thread's log cursor is still live on this server. Restarting
	// now would cut that walk off with -11, which both walkers report as an
	// error; in process, a git_init left a running walk alone. So the restart is
	// deferred: the next verb that finds no live cursor performs it.
	CheckAlive(wc);
	if (sameEnv && cwd == wc.initCwd && wc.state == SlotState::Ready && wc.initOk && wc.initDone && AnyLiveLog(wc.generation))
	{
		DebugLog(std::format("git_init deferred: a log cursor is live on generation {}", wc.generation));
		wc.restartPending = true;
		return 0;
	}

	// the restart trap door: close the old server cleanly, RETIRE, spawn in the current directory
	Retire(wc);
	wc.state = SlotState::Empty;
	wc.initOk = false;
	wc.wcKey.reset();
	wc.failedMessage.clear();
	wc.initCwd = cwd;
	s.servedNotes.clear();

	StartServer(wc, cwd, s.envBlock); // FATAL from setup_git_directory: Failed(git's message), thrown
	wc.wcKey = wc.gitdir;
	if (wc.worktree)
		wc.respawnCwd = Absolute(NativePath(*wc.worktree), cwd);
	else if (wc.gitdir)
		wc.respawnCwd = Absolute(NativePath(*wc.gitdir), cwd);
	else
		wc.respawnCwd = cwd;

	RunInit(wc); // a broken config dies here: Dead(initOk = 0), thrown
	wc.initOk = true;
	return 0;
}

int git_get_hash_algo(void)
{
	RoundTripLock lock;
	const Slot& wc = State().wc;
	if (wc.state == SlotState::Empty || wc.state == SlotState::Failed)
		return TGS_HASH_UNKNOWN;
	return wc.hashAlgo;
}

int git_get_sha1(const char* name, GIT_HASH sha1)
{
	if (!name)
		return -1;
	RoundTripLock lock;
	CallResult call = Call(TGS_VERB_GET_OID, EnsureRepo, [name](const Slot&, Request& request) { request.Str(name); });
	Reader reader = Expect(*call.slot, call.response);
	const int ret = reader.I32();
	unsigned char oid[LIBGIT_GIT_HASH_SIZE]{};
	const unsigned rawsz = reader.Oid(oid);
	reader.Done(*call.slot);
	if (sha1)
		std::memcpy(sha1, oid, rawsz); // hashcpy: the repository's size, zero when ret != 0
	return ret;
}

int git_open_log(GIT_LOG* handle, const int argc, const char** argv)
{
	if (!handle || argc < 0 || (argc && !argv))
		return -1;

	ClientLog* log = nullptr;
	try
	{
		auto owned = std::make_unique<ClientLog>();
		for (int i = 0; i < argc; ++i)
			owned->argv.emplace_back(argv[i] ? argv[i] : "");
		auto& s = State();
		AcquireSRWLockExclusive(&s.releaseLock);
		const auto release = wil::scope_exit([&s] { ReleaseSRWLockExclusive(&s.releaseLock); });
		s.openLogs.insert(owned.get());
		log = owned.release();
	}
	catch (const std::bad_alloc&)
	{
		return -1;
	}
	// before the round trip: the caller's git_close_log after a throw frees it exactly once
	*handle = log;

	RoundTripLock lock;
	State().servedNotes.clear();
	OpenLogOnServer(*log);
	return 0;
}

int git_get_log_firstcommit(const GIT_LOG handle)
{
	if (!handle)
		return -1;
	auto& log = *static_cast<ClientLog*>(handle);
	RoundTripLock lock;
	Slot* wc = LiveSlotFor(log);
	if (!wc)
		return TGS_RET_SERVER_RESTARTED;

	Request request(TGS_VERB_LOG_FIRST);
	request.U32(log.id);
	Response response;
	LostInfo lost;
	if (!Exchange(*wc, request, response, lost))
	{
		if (lost.nothingSent)
			return TGS_RET_SERVER_RESTARTED;
		Fail(std::move(lost.message));
	}
	Reader reader = Expect(*wc, response);
	const int ret = reader.I32();
	const int estimate = reader.I32();
	reader.Done(*wc);
	log.estimate = estimate;
	return ret;
}

int git_get_log_estimate_commit_count(const GIT_LOG handle)
{
	return handle ? static_cast<const ClientLog*>(handle)->estimate : 0;
}

int git_get_log_nextcommit(const GIT_LOG handle, GIT_COMMIT* commit, const int follow)
{
	if (!handle || !commit)
		return -1;
	std::memset(commit, 0, sizeof(*commit));
	auto& log = *static_cast<ClientLog*>(handle);
	RoundTripLock lock;

	if (log.queue.empty() && !log.ended && !log.diedMessage)
		FetchBatch(log, follow);

	if (!log.queue.empty())
		return ServeRecord(log, commit);

	if (log.diedMessage)
	{
		// the walk stops at the same commit as in-process: everything before the die was returned
		std::string message = std::move(*log.diedMessage);
		log.diedMessage.reset();
		Fail(std::move(message));
	}
	if (log.ended)
		return -2;
	return TGS_RET_SERVER_RESTARTED;
}

int git_close_log(const GIT_LOG handle, const int /*releaseRevsisions: the server always releases*/)
{
	if (!handle)
		return 0;
	auto* log = static_cast<ClientLog*>(handle);
	QueueRelease(log->generation, log->id, log);
	delete log;
	return 0;
}

int git_get_commit_from_hash(GIT_COMMIT* commit, const GIT_HASH hash)
{
	if (!commit)
		return -1;
	std::memset(commit, 0, sizeof(*commit));
	if (!hash)
		return -1;

	RoundTripLock lock;
	CallResult call = Call(TGS_VERB_COMMIT, EnsureRepo, [hash](const Slot& wc, Request& request) { PutOid(request, wc, hash); });
	Reader reader = Expect(*call.slot, call.response);
	const int ret = reader.I32();
	std::unique_ptr<ClientCommit> client;
	if (ret == 0)
		client = ReadCommit(reader);
	reader.Done(*call.slot);
	if (ret)
		return ret;
	return FillCommit(commit, std::move(client));
}

int git_parse_commit(GIT_COMMIT* commit)
{
	if (!commit)
		return -1;
	return ParseCommit(commit);
}

int git_commit_is_root(const GIT_COMMIT* commit)
{
	// returns 1 when the commit HAS parents; callers test == 0 for a root
	const auto* client = commit ? static_cast<const ClientCommit*>(commit->m_pGitCommit) : nullptr;
	return client && !client->parents.empty() ? 1 : 0;
}

int git_get_commit_first_parent(const GIT_COMMIT* commit, GIT_COMMIT_LIST* list)
{
	if (list == nullptr)
		return -1;
	auto* client = commit ? static_cast<ClientCommit*>(commit->m_pGitCommit) : nullptr;
	*list = client && !client->parents.empty() ? &client->parents.front() : nullptr;
	return 0;
}

int git_get_commit_next_parent(GIT_COMMIT_LIST* list, GIT_HASH hash)
{
	if (list == nullptr || *list == nullptr)
		return -1;
	const auto* node = static_cast<const ParentNode*>(*list);
	if (hash)
		std::memcpy(hash, node->hash, node->rawsz);
	*list = node->next;
	return 0;
}

int git_free_commit(GIT_COMMIT* commit)
{
	if (!commit)
		return 0;
	delete static_cast<ClientCommit*>(commit->m_pGitCommit);
	std::memset(commit, 0, sizeof(*commit));
	return 0;
}

int git_open_diff(GIT_DIFF* diff, const int argc, const char** argv)
{
	if (!diff || argc < 0 || (argc && !argv))
		return -1;
	ClientDiff* client = nullptr;
	try
	{
		auto owned = std::make_unique<ClientDiff>();
		for (int i = 0; i < argc; ++i)
			owned->argv.emplace_back(argv[i] ? argv[i] : "");
		client = owned.release();
	}
	catch (const std::bad_alloc&)
	{
		return -1;
	}
	// before the round trip: a later git_do_diff replays DIFF_OPEN if this one throws
	*diff = client;

	RoundTripLock lock;
	EnsureDiffOpen(EnsureRepo(), *client);
	return 0;
}

int git_do_diff(const GIT_DIFF diff, const GIT_HASH hash1, const GIT_HASH hash2, GIT_FILE* file, int* count, const int isstat)
{
	if (!hash1)
		return -1;
	return DiffTrees(diff, hash1, hash2, file, count, isstat);
}

int git_root_diff(const GIT_DIFF diff, const GIT_HASH hash, GIT_FILE* file, int* count, const int isstat)
{
	return DiffTrees(diff, nullptr, hash, file, count, isstat);
}

int git_diff_flush(const GIT_DIFF diff)
{
	if (diff)
		static_cast<ClientDiff*>(diff)->files.clear();
	return 0;
}

int git_close_diff(const GIT_DIFF diff)
{
	if (!diff)
		return 0;
	auto* client = static_cast<ClientDiff*>(diff);
	QueueRelease(client->generation, client->id, nullptr);
	delete client;
	return 0;
}

int git_get_diff_file(const GIT_DIFF /*diff*/, const GIT_FILE file, const int i, char** newname, char** oldname, int* IsDir, char* status, int* IsBin, int* inc, int* dec)
{
	if (file == nullptr)
		return -1;
	auto& files = *static_cast<std::vector<DiffEntry>*>(file);
	if (i < 0 || static_cast<size_t>(i) >= files.size())
		return -1;

	DiffEntry& entry = files[static_cast<size_t>(i)];
	if (newname)
		*newname = entry.newname.data();
	if (oldname)
		*oldname = entry.oldname ? entry.oldname->data() : entry.newname.data();
	if (status)
		*status = entry.status;
	if (IsDir)
		*IsDir = entry.isDir;
	if (IsBin)
		*IsBin = entry.isBin;
	if (inc)
		*inc = entry.inc;
	if (dec)
		*dec = entry.dec;
	return 0;
}

int git_get_notes(const GIT_HASH hash, char** p_note)
{
	if (!p_note)
		return -1;
	*p_note = nullptr;
	if (!hash)
		return -1;

	RoundTripLock lock;
	auto& s = State();
	std::string note;
	bool cached = false;
	if (const unsigned rawsz = RawSize(s.wc.hashAlgo); rawsz)
	{
		if (const auto it = s.servedNotes.find(std::string(reinterpret_cast<const char*>(hash), rawsz)); it != s.servedNotes.end())
		{
			note = std::move(it->second);
			s.servedNotes.erase(it);
			cached = true;
		}
	}
	if (!cached)
	{
		CallResult call = Call(TGS_VERB_NOTES, EnsureRepo, [hash](const Slot& wc, Request& request) { PutOid(request, wc, hash); });
		Reader reader = Expect(*call.slot, call.response);
		note = reader.Str();
		reader.Done(*call.slot);
	}

	*p_note = DupForCaller(note);
	return *p_note ? 0 : -1;
}

int git_update_index(void)
{
	RoundTripLock lock;
	CallResult call = Call(TGS_VERB_UPDATE_INDEX, EnsureRepo, [](const Slot&, Request&) {});
	Reader reader = Expect(*call.slot, call.response);
	const int ret = reader.I32();
	reader.Done(*call.slot);
	return ret;
}

void git_exit_cleanup(void)
{
	// git's atexit handlers (lockfile and tempfile cleanup) run when the server exits
}

void git_server_stop(void)
{
	// doc, open question 2: QUIT (close the request pipe), RETIRE, and leave the
	// slot DEAD with no process, so the next verb respawns it from the saved
	// cwd and env (INIT included when the last git_init's succeeded). EMPTY and
	// FAILED have no process and stay as they are.
	try
	{
		RoundTripLock lock;
		Slot& wc = State().wc;
		Retire(wc);
		if (wc.state == SlotState::Ready)
			wc.state = SlotState::Dead;
		wc.restartPending = false; // the respawn is the restart
	}
	catch (...)
	{
	}
}

int git_for_each_reflog_ent(const char* ref, each_reflog_ent_fn fn, void* cb_data)
{
	struct Entry
	{
		GIT_OBJECT_OID oldOid{};
		GIT_OBJECT_OID newOid{};
		std::string committer;
		uint64_t timestamp = 0;
		int tz = 0;
		std::string msg;
	};

	const std::string refname = ref ? ref : "";
	std::vector<Entry> entries;
	int ret = 0;
	{
		RoundTripLock lock;
		CallResult call = Call(TGS_VERB_REFLOG, EnsureRepo, [&refname](const Slot&, Request& request) { request.Str(refname); });
		Reader reader = Expect(*call.slot, call.response);
		ret = reader.I32();
		const uint32_t n = reader.Count(1 + 20 + 1 + 20 + 4 + 8 + 4 + 4);
		entries.reserve(n);
		const auto readOid = [&reader](GIT_OBJECT_OID& oid) {
			unsigned char raw[LIBGIT_GIT_HASH_SIZE]{};
			const unsigned rawsz = reader.Oid(raw);
			std::memcpy(oid.hash, raw, sizeof(oid.hash)); // zero-padded to 32
			oid.algo = rawsz == 32 ? TGS_HASH_SHA256 : TGS_HASH_SHA1;
		};
		for (uint32_t i = 0; i < n && reader.Ok(); ++i)
		{
			Entry entry;
			readOid(entry.oldOid);
			readOid(entry.newOid);
			entry.committer = reader.Str();
			entry.timestamp = reader.U64();
			entry.tz = reader.I32();
			entry.msg = reader.Str();
			entries.push_back(std::move(entry));
		}
		reader.Done(*call.slot);
	}

	// outside the proxy mutex, oldest first, stopping at the first non-zero return as git does
	for (auto& entry : entries)
	{
		if (!fn)
			break;
		if (const int stop = fn(refname.c_str(), reinterpret_cast<GIT_OBJECT_OIDi*>(&entry.oldOid), reinterpret_cast<GIT_OBJECT_OIDi*>(&entry.newOid),
		                        entry.committer.c_str(), entry.timestamp, entry.tz, entry.msg.c_str(), cb_data))
			return stop;
	}
	return ret;
}

int git_checkout_file(const char* ref, const char* path, char* outputpath)
{
	if (!ref || !path || !outputpath)
		return -1;
	RoundTripLock lock;
	CallResult call = Call(TGS_VERB_CHECKOUT_FILE, EnsureRepo, [&](const Slot&, Request& request) {
		request.Str(ref);
		request.Str(path);
		request.Str(outputpath);
	});
	Reader reader = Expect(*call.slot, call.response);
	const int ret = reader.I32();
	reader.Done(*call.slot);
	return ret;
}

int git_get_config(const char* key, char* buffer, const int size)
{
	if (!key)
		return -1;
	RoundTripLock lock;
	CallResult call = Call(TGS_VERB_GET_CONFIG, EnsureConfig, [key](const Slot&, Request& request) { request.Str(key); });
	Reader reader = Expect(*call.slot, call.response);
	const bool found = reader.U8() != 0;
	const std::string value = reader.Str();
	reader.Done(*call.slot);
	if (!found)
		return 1;
	if (buffer && size > 0)
	{
		// truncates; gitdll.c's strncpy_s invoked the invalid-parameter handler instead
		const size_t n = std::min(value.size(), static_cast<size_t>(size) - 1);
		std::memcpy(buffer, value.data(), n);
		buffer[n] = '\0';
	}
	return 0;
}

int git_set_config(const char* key, const char* value, const CONFIG_TYPE type)
{
	if (!key)
		return -1;
	RoundTripLock lock;
	const auto ensure = [type]() -> Slot& {
		if (type != CONFIG_LOCAL)
			return EnsureConfig();
		Slot* wc = EnsureWc(true);
		if (!wc)
			Fail("repository not correctly initialized.");
		return *wc;
	};
	CallResult call = Call(TGS_VERB_SET_CONFIG, ensure, [&](const Slot&, Request& request) {
		request.Str(key);
		request.NStr(value);
		request.U8(static_cast<uint8_t>(type));
	});
	Reader reader = Expect(*call.slot, call.response);
	const int ret = reader.I32();
	reader.Done(*call.slot);
	return ret;
}

const wchar_t* wget_msysgit_etc(const LPWSTR* /*env*/)
{
	// Stub: the server cannot know the user's git installation (0003 is gone).
	// TortoiseGit's GetGitSystemConfig computes the path itself. Never nullptr:
	// Git.ixx builds an fs::path from it at static-init time, Explorer included.
	return L"";
}

const char* git_default_notes_ref(void)
{
	// never throws (doc, "Which server answers")
	try
	{
		RoundTripLock lock;
		auto& s = State();
		if (s.wc.state == SlotState::Ready && s.wc.initDone && s.notesRefCache && s.notesRefGeneration == s.wc.generation)
			return s.notesRefCache;

		CallResult call = Call(TGS_VERB_DEFAULT_NOTES_REF, EnsureConfig, [](const Slot&, Request&) {});
		Reader reader = Expect(*call.slot, call.response);
		std::string ref = reader.Str();
		reader.Done(*call.slot);
		const char* interned = Intern(std::move(ref));
		if (call.slot == &s.wc && s.wc.initDone)
		{
			s.notesRefCache = interned;
			s.notesRefGeneration = s.wc.generation;
		}
		return interned;
	}
	catch (...)
	{
	}
	if (const char* fromEnv = State().envNotesRef.load())
		return fromEnv;
	return "refs/notes/commits";
}

int git_read_mailmap(GIT_MAILMAP* mailmap)
{
	if (!mailmap)
		return -1;
	*mailmap = nullptr;

	RoundTripLock lock;
	CallResult call = Call(TGS_VERB_MAILMAP, EnsureRepo, [](const Slot&, Request&) {});
	Reader reader = Expect(*call.slot, call.response);
	const int ret = reader.I32();
	auto client = std::make_unique<ClientMailmap>();
	client->entries = ReadMailmapItems(reader, true);
	reader.Done(*call.slot);
	if (ret != 0)
		return ret;
	if (client->entries.empty())
		return -1;
	*mailmap = client.release();
	return 0;
}

int git_lookup_mailmap(const GIT_MAILMAP mailmap, const char** email1, const char** name1, const char* email2, void* payload, const char* (*author2_cb)(void*))
{
	if (!mailmap || !email2)
		return -1;

	const auto& map = *static_cast<const ClientMailmap*>(mailmap);
	const MailmapItem* entry = FindMailmapItem(map.entries, email2);
	if (!entry)
		return -1;

	if (!entry->subs.empty() && author2_cb)
	{
		/* The item has multiple items */
		if (const char* author2 = author2_cb(payload))
		{
			if (const MailmapItem* sub = FindMailmapItem(entry->subs, author2))
				entry = sub;
		}
	}

	if (email1)
		*email1 = entry->email ? entry->email->c_str() : nullptr;
	if (name1)
		*name1 = entry->name ? entry->name->c_str() : nullptr;
	return 0;
}

void git_free_mailmap(const GIT_MAILMAP mailmap)
{
	delete static_cast<ClientMailmap*>(mailmap);
}

// just for regression tests
int git_mkdir(const char* path)
{
	if (!path)
		return -1;
	const std::wstring wide = Wide(path);
	return !wide.empty() && CreateDirectoryW(wide.c_str(), nullptr) ? 0 : -1;
}
