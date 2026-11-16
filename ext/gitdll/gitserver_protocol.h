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

/*
 * Wire protocol between gitdll.dll (the proxy) and tgit-gitserver.exe (the
 * server). This header is the single source of truth for it; doc\GitServer.md
 * explains the design around it (lifecycle, death handling, threading).
 *
 * Plain C, usable from C and C++. The server includes it after
 * git-compat-util.h, so git's banned.h applies here: no strcpy, strncpy,
 * strcat, sprintf and friends. It includes no windows.h and does no I/O.
 * Every identifier is prefixed tgs_ / TGS_ (never git_: the client also sees
 * libgit2).
 *
 * ------------------------------------------------------------------------
 * Transport
 * ------------------------------------------------------------------------
 * Two dedicated pipes, one per direction, inherited by the server through
 * STARTUPINFOEX + PROC_THREAD_ATTRIBUTE_HANDLE_LIST, together with a
 * SYNCHRONIZE handle to the client process. Their handle values are passed on
 * the command line (TGS_ARG_*). The server's stdin, stdout and stderr are NUL.
 * stdout is never used for the protocol: stock git prints to it (show_log(),
 * combine-diff.c's printf).
 *
 * Strictly one request in flight. The client writes one request frame, then
 * reads exactly one terminal response frame. There are no unsolicited frames
 * and no non-terminal frames. A client that stops reading before the terminal
 * frame (exception, killed thread) must close both of its pipe ends: the
 * channel is then unusable and the server exits after its current verb.
 *
 * ------------------------------------------------------------------------
 * Frame
 * ------------------------------------------------------------------------
 *   u32 length   bytes that follow this field: 6 + payload size.
 *                6 <= length <= TGS_MAX_FRAME_LENGTH.
 *   u16 code     request: a tgs_verb. response: a tgs_status.
 *   u32 seq      request: the client's counter for this server process,
 *                starting at 1. response: the seq of the request it answers.
 *                A mismatch is a desynchronized channel; the client closes it.
 *   u8  payload[length - 6]
 *
 * All integers are little-endian. The server builds a response completely
 * in memory and writes it with one claim on the "terminal frame" flag (see
 * doc\GitServer.md, Error contract), so two threads never interleave frames.
 *
 * ------------------------------------------------------------------------
 * Payload primitives
 * ------------------------------------------------------------------------
 *   u8 u16 u32 u64 i32 i64   little-endian, two's complement for signed.
 *   str      u32 byte length + that many bytes, no terminating NUL on the
 *            wire. The bytes are opaque: UTF-8 by convention, but paths,
 *            idents, reflog messages, notes and mailmap entries are raw git
 *            bytes and need not be valid UTF-8. Neither side validates or
 *            transcodes them; the client only copies and NUL-terminates.
 *   str?     as str; length TGS_NULL_LENGTH means NULL (no bytes follow).
 *   bytes?   as str?, arbitrary bytes.
 *   oid      u8 rawsz + rawsz raw bytes. rawsz is 20 (SHA-1) or 32
 *            (SHA-256). In requests it must equal the repository's hash
 *            size, else the server replies ERROR. Hashes are raw on the
 *            wire; hex is a presentation concern of each side.
 *
 * ------------------------------------------------------------------------
 * Responses (tgs_status)
 * ------------------------------------------------------------------------
 *   OK           payload as documented per verb.
 *   ERROR        str message. The request failed; the server is alive and
 *                its state is unchanged (one exception: an oversized LOG_NEXT
 *                batch has advanced its walk, see LOG_NEXT). The proxy
 *                throws std::exception.
 *                Also sent when the response would exceed
 *                TGS_MAX_FRAME_LENGTH: "response exceeds TGS_MAX_FRAME_LENGTH".
 *   FATAL        str message. git called die(), or exit() ran while a
 *                request was in flight. Written by the server's own atexit
 *                hook, which is registered first and therefore runs last:
 *                git's lockfile/tempfile and child cleanup has already run
 *                when the client sees this frame. The process exits next.
 *                The proxy throws std::exception and marks the server dead.
 *   RESTART      str reason. The request cannot be served by this server
 *                process (see LOG_OPEN). The server is alive. The proxy
 *                restarts the server and replays the request once.
 *   BAD_REQUEST  str message. Protocol violation. The server exits.
 *
 * LOG_NEXT has one more death signal: an OK frame with end = TGS_LOG_DIED
 * (see LOG_NEXT). It is the only OK frame after which the server exits.
 *
 * EOF, a broken pipe or process exit with no complete terminal frame (BUG(),
 * abort(), a killed server) is reported by the proxy as
 * "git server exited unexpectedly (exit code N)" and handled like FATAL.
 *
 * ------------------------------------------------------------------------
 * Server handles
 * ------------------------------------------------------------------------
 * LOG_OPEN and DIFF_OPEN return a u32 handle. Within one server process
 * handles are unique, never reused and never 0 (TGS_HANDLE_NONE). The first
 * id is seeded from git_rand() (wrapper.h:163), so an id from another server
 * process almost never names a live handle. Handles die with the process.
 *
 * The proxy never closes a handle synchronously. close/free queues
 * {generation, id} under a short lock of its own (never the round-trip lock,
 * never held across I/O) and does no I/O, including during static
 * destruction. Before its next request to a server, the proxy sends RELEASE
 * with the queued ids of that server's generation only; entries of any other
 * generation are dropped, and a spawn clears the queue.
 *
 * ------------------------------------------------------------------------
 * Verbs
 * ------------------------------------------------------------------------
 * "needs INIT" = the server replies ERROR unless INIT succeeded in this
 * process. "needs repo" = ERROR unless HELLO found a repository.
 *
 * HELLO           must be the first request, exactly once.
 *   req   u32 protocol_version          TGS_PROTOCOL_VERSION
 *         u8  setup_mode                tgs_setup_mode
 *   resp  u32 protocol_version
 *         u32 server_pid
 *         u8  has_repo                  1 in DISCOVER mode, 0 in NONE mode
 *         u8  hash_algo                 tgs_hash_algo; 0 when !has_repo
 *         u8  is_bare
 *         str? gitdir                   per-worktree git dir: the WC key
 *         str? common_dir
 *         str? worktree                 NULL when bare or !has_repo
 *         str? prefix                   spawn cwd relative to the worktree
 *   gitdir, common_dir and worktree are absolute (absolute_pathdup(), git's
 *   forward slashes) and do not depend on the spawn cwd: the proxy compares
 *   gitdir byte for byte across respawns (the AdminDir invariant) and uses
 *   worktree, or gitdir when bare, as the respawn cwd. prefix is exactly
 *   setup_git_directory()'s return value (NULL at the worktree root).
 *   server, DISCOVER: setup_git_directory() (setup.h:139), the dying variant.
 *   A directory that is not a repository, has dubious ownership, is a
 *   disallowed bare repository or hits a mount point replies FATAL with git's
 *   own message (InaccessibleCommand.cpp matches the safe.directory text).
 *   server, NONE: no setup; serves config verbs only.
 *
 * INIT            needs repo. May reply FATAL (broken config).
 *   req   -
 *   resp  -
 *   server: repo_config(the_repository, git_default_config, NULL); then
 *   the hash algorithm check. Kept apart from HELLO so a broken config
 *   still lets HELLO succeed and GET_CONFIG answer from that server.
 *
 * QUIT
 *   req   -
 *   resp  -                             then the server leaves its loop and
 *                                       exits 0. Closing the request pipe
 *                                       has the same effect.
 *
 * RELEASE
 *   req   u32 n, u32 handle[n]
 *   resp  -                             unknown handles are ignored
 *   A log handle: rev->diffopt.no_free = 0, then release_revisions (which
 *   calls diff_free itself); the server's notes trees are dropped with it,
 *   as the old close_log did. A diff handle: release_revisions.
 *
 * GET_OID         needs INIT. git_get_sha1.
 *   req   str  name
 *   resp  i32  ret                      repo_get_oid() result
 *         oid  id                       all-zero when ret != 0
 *
 * COMMIT          needs INIT. git_get_commit_from_hash.
 *   req   oid  id
 *   resp  i32  ret
 *         commit                        present iff ret == 0
 *
 * NOTES           needs INIT. git_get_notes, cache miss path.
 *   req   oid  id
 *   resp  str  note                     never NULL; empty when no note
 *
 * DEFAULT_NOTES_REF   works without INIT and without a repository.
 *   req   -
 *   resp  str  ref                      default_notes_ref(the_repository):
 *                                       GIT_NOTES_REF, core.notesRef or
 *                                       "refs/notes/commits"
 *   The proxy caches the answer per generation only once INIT succeeded,
 *   and never throws from git_default_notes_ref (see doc).
 *
 * REFLOG          needs INIT. git_for_each_reflog_ent.
 *   req   str  ref
 *   resp  i32  ret                      refs_for_each_reflog_ent() result
 *         u32  n, reflog_entry[n]       oldest first, as git iterates
 *
 * MAILMAP         needs INIT. git_read_mailmap.
 *   req   -
 *   resp  i32  ret                      0, or -1 when the map is empty
 *         u32  n, mailmap_entry[n]      in git's sorted order
 *
 * LOG_OPEN        needs INIT. git_open_log. May reply RESTART.
 *   req   u32  argc, str argv[argc]     argv[0] is the program name slot
 *         u8   may_restart              1 when the proxy holds no other live
 *                                       log handle on this generation
 *   resp  u32  handle
 *   A second decorated LOG_OPEN in one process replies RESTART when
 *   may_restart is 1, else ERROR (see doc, "LOG_OPEN").
 *
 * LOG_FIRST       needs INIT. git_get_log_firstcommit.
 *   req   u32  handle
 *   resp  i32  ret                      prepare_revision_walk() result
 *         i32  estimate                 commits in rev->commits without
 *                                       TREESAME/UNINTERESTING, right after
 *                                       the prepare. The proxy returns this
 *                                       value from every later
 *                                       git_get_log_estimate_commit_count.
 *   A second LOG_FIRST on one handle replies ERROR.
 *
 * LOG_NEXT        needs INIT. Feeds git_get_log_nextcommit's client queue.
 *   req   u32  handle
 *         u8   flags                    TGS_LOG_FOLLOW | TGS_LOG_NOTES
 *         u32  max_count                stop after this many records
 *         u32  max_bytes                stop once the payload exceeds this
 *         u32  max_ms                   stop once this much time passed
 *   resp  u8   end                      tgs_log_end
 *         u32  n, log_record[n]
 *         str  message                  present iff end == TGS_LOG_DIED
 *   With end == TGS_LOG_MORE the server returns at least one record.
 *   TGS_LOG_DIED: git died on the main thread during this batch. The
 *   records are the complete ones produced before the die; message is the
 *   die text. The server exits after this frame. The proxy serves the
 *   records, then throws the message and marks the server dead.
 *   LOG_NEXT before a successful LOG_FIRST replies ERROR. An ERROR "response
 *   exceeds TGS_MAX_FRAME_LENGTH" from LOG_NEXT has advanced the walk past
 *   the records it lost (only a single commit over 256 MiB can cause it), so
 *   the proxy treats that handle as dead.
 *
 * DIFF_OPEN       needs INIT. git_open_diff.
 *   req   u32  argc, str argv[argc]
 *   resp  u32  handle
 *
 * DIFF_TREES      needs INIT. git_do_diff (has_old = 1) and git_root_diff
 *                 (has_old = 0).
 *   req   u32  handle
 *         u8   isstat
 *         u8   has_old
 *         oid  old                      present iff has_old
 *         oid  new
 *   resp  u32  n, diff_entry[n]         in queue order
 *
 * UPDATE_INDEX    needs INIT. git_update_index. Takes index.lock.
 *   req   -
 *   resp  i32  ret                      refresh_index() != 0 ? 1 : 0
 *   ERROR when the index changed but the lock is held elsewhere (the old code
 *   exit(128)ed there): git's unable_to_lock_message(), which starts with
 *   "Unable to create '<index>.lock': " and goes on with git's multi-line
 *   advice. A failed
 *   write_locked_index dies (FATAL).
 *
 * CHECKOUT_FILE   needs INIT. git_checkout_file. Writes outputpath only.
 *   req   str  ref
 *         str  path                     repository path of the blob
 *         str  outputpath               created with O_EXCL, only once the
 *                                       converted data is in hand
 *   resp  i32  ret
 *
 * GET_CONFIG      works without repo and without INIT. git_get_config.
 *   req   str  key
 *   resp  u8   found
 *         str  value                    "true" for a valueless key;
 *                                       empty when !found
 *   The system file is read only when git_config_system() (config.h:414).
 *
 * SET_CONFIG      works without INIT; LOCAL needs repo. git_set_config.
 *                 Takes <file>.lock.
 *   req   str  key
 *         str? value                    NULL unsets
 *         u8   type                     tgs_config_type
 *   resp  i32  ret
 *   LOCAL without a repository and SYSTEM reply ERROR (the old code died).
 *
 * ------------------------------------------------------------------------
 * Records
 * ------------------------------------------------------------------------
 * commit
 *   oid    id
 *   u32    nparents, oid parent[nparents]
 *            For log records: the parents as rewritten by the walk at the
 *            time get_revision() returned the commit. For COMMIT: the
 *            parsed parents.
 *   bytes? buffer
 *            The raw commit object (headers, blank line, message) exactly as
 *            stored, no re-encoding, no terminating NUL. The client appends
 *            the NUL and parses it with gitdll's C-string parser, so the
 *            -4..-10 parse errors stay identical. The parser's timestamp is
 *            _strtoui64(p, &end, 10) (git's parse_timestamp is strtoumax for
 *            an unsigned timestamp_t), the time zone strtol(p, NULL, 10).
 *            NULL = no buffer.
 *
 * log_record
 *   u8     kind                      tgs_log_record_kind
 *   kind COMMIT:
 *     commit
 *     str?  note                     present iff TGS_LOG_NOTES was set;
 *                                    NULL when the commit has no note
 *   kind IGNORED:                    --follow walk, commit not shown
 *     oid   id                       diagnostic only: the client leaves
 *                                    GIT_COMMIT.m_hash zero, as gitdll did,
 *                                    and sets m_ignore = 1 and a non-null
 *                                    m_pGitCommit
 *   The server frees every walked commit after serializing it (parents,
 *   tree buffer, commit buffer, parsed = 0), IGNORED ones included, exactly
 *   as the caller's git_free_commit did in-process.
 *
 * diff_entry
 *   str    newname                   two->path
 *   str?   oldname                   one->path; NULL when equal to newname
 *                                    (the client then hands out newname)
 *   u8     status                    p->status as is; 0 without isstat
 *   u8     is_dir
 *   u8     is_bin                    1 when no diffstat entry matched
 *   i32    inc
 *   i32    dec
 *
 * reflog_entry
 *   oid    old
 *   oid    new
 *   str    committer
 *   u64    timestamp
 *   i32    tz
 *   str    msg
 *   The client calls each_reflog_ent_fn with the request's ref as refname
 *   (the files and reftable backends pass their input refname too) and
 *   fills GIT_OBJECT_OID as {hash zero-padded to 32 bytes,
 *   algo = 1 for rawsz 20, 2 for rawsz 32}.
 *
 * mailmap_entry
 *   str    key                       the email the entry is keyed by
 *   str?   name
 *   str?   email
 *   u32    nsub, mailmap_sub[nsub]
 * mailmap_sub
 *   str    key                       the name the sub-entry is keyed by
 *   str?   name
 *   str?   email
 * Both levels are sorted by tgs_namemap_cmp (below). The server sorts them
 * explicitly before sending: git's own order comes from strcasecmp, whose
 * result depends on LC_CTYPE, and init_git() sets it from the environment
 * (the server then forces "C", but does not rely on that for the order).
 * The client compares the same way at both levels: unsigned bytes, ASCII
 * 'A'-'Z' folded to lower case, every other byte (including >= 0x80)
 * unchanged. Never an upper-case fold or a locale-aware compare: '[', '\\',
 * ']', '^', '_' and '`' sort differently.
 */

#ifndef TGIT_GITSERVER_PROTOCOL_H
#define TGIT_GITSERVER_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---- version, names, command line ------------------------------------- */

#define TGS_PROTOCOL_VERSION 1u

#define TGS_WIDEN_(s) L##s
#define TGS_WIDEN(s) TGS_WIDEN_(s)

/* Located beside gitdll.dll (GetModuleFileNameW on the DLL's own HMODULE). */
#define TGS_SERVER_EXE_NAME "tgit-gitserver.exe"
#define TGS_SERVER_EXE_NAME_W TGS_WIDEN(TGS_SERVER_EXE_NAME)

/*
 * tgit-gitserver.exe --tgit-protocol=1 --tgit-request-handle=<u64>
 *                    --tgit-response-handle=<u64> --tgit-parent-handle=<u64>
 * Handle values are unsigned decimal. The request handle is the read end of
 * the client->server pipe, the response handle the write end of the
 * server->client pipe, the parent handle a SYNCHRONIZE handle to the client
 * process. The server checks GetFileType() == FILE_TYPE_PIPE for both pipe
 * handles and exits otherwise.
 */
#define TGS_ARG_PROTOCOL "--tgit-protocol="
#define TGS_ARG_REQUEST "--tgit-request-handle="
#define TGS_ARG_RESPONSE "--tgit-response-handle="
#define TGS_ARG_PARENT "--tgit-parent-handle="
#define TGS_ARG_PROTOCOL_W TGS_WIDEN(TGS_ARG_PROTOCOL)
#define TGS_ARG_REQUEST_W TGS_WIDEN(TGS_ARG_REQUEST)
#define TGS_ARG_RESPONSE_W TGS_WIDEN(TGS_ARG_RESPONSE)
#define TGS_ARG_PARENT_W TGS_WIDEN(TGS_ARG_PARENT)

/* ---- limits ------------------------------------------------------------ */

#define TGS_FRAME_HEADER_SIZE 10u                    /* u32 length + u16 code + u32 seq */
#define TGS_MAX_FRAME_LENGTH (256u * 1024u * 1024u)  /* value of the length field */
#define TGS_MAX_PAYLOAD (TGS_MAX_FRAME_LENGTH - 6u)
#define TGS_NULL_LENGTH 0xFFFFFFFFu                  /* str? / bytes? NULL marker */
#define TGS_MAX_ARGC 4096u
#define TGS_HANDLE_NONE 0u

#define TGS_PIPE_BUFFER_SIZE (64u * 1024u)
#define TGS_LOG_BATCH_MAX_COUNT 256u
#define TGS_LOG_BATCH_MAX_BYTES (1024u * 1024u)
#define TGS_LOG_BATCH_MAX_MS 50u
/* Proxy: wait this long for a previous server process to exit (after its
 * request pipe closed, or after it died) before TerminateProcess. */
#define TGS_QUIT_TIMEOUT_MS 5000u
/* Server: after the client process died during a verb, let the verb finish
 * for this long, then exit(128) so git's atexit lock cleanup runs. */
#define TGS_ORPHAN_GRACE_MS 30000u

/*
 * Client-side return code of git_get_log_firstcommit and
 * git_get_log_nextcommit for a GIT_LOG opened on an earlier server
 * generation. Not -2 (end of walk) and not -4..-10 (commit parse errors):
 * both walkers report any other non-zero ret and stop, without a throw.
 */
#define TGS_RET_SERVER_RESTARTED (-11)

/* ---- enums ------------------------------------------------------------- */

enum tgs_verb {
	TGS_VERB_HELLO = 0x0001,
	TGS_VERB_INIT = 0x0002,
	TGS_VERB_QUIT = 0x0003,
	TGS_VERB_RELEASE = 0x0004,

	TGS_VERB_GET_OID = 0x0010,
	TGS_VERB_COMMIT = 0x0011,
	TGS_VERB_NOTES = 0x0012,
	TGS_VERB_DEFAULT_NOTES_REF = 0x0013,
	TGS_VERB_REFLOG = 0x0014,
	TGS_VERB_MAILMAP = 0x0015,

	TGS_VERB_LOG_OPEN = 0x0020,
	TGS_VERB_LOG_FIRST = 0x0021,
	/* 0x0022 was LOG_ESTIMATE: the estimate is client-side from LOG_FIRST. */
	TGS_VERB_LOG_NEXT = 0x0023,

	TGS_VERB_DIFF_OPEN = 0x0030,
	TGS_VERB_DIFF_TREES = 0x0031,

	TGS_VERB_UPDATE_INDEX = 0x0040,
	TGS_VERB_CHECKOUT_FILE = 0x0041,

	TGS_VERB_GET_CONFIG = 0x0050,
	TGS_VERB_SET_CONFIG = 0x0051,
};

enum tgs_status {
	TGS_STATUS_OK = 0,
	TGS_STATUS_ERROR = 1,
	TGS_STATUS_FATAL = 2,
	TGS_STATUS_RESTART = 3,
	TGS_STATUS_BAD_REQUEST = 4,
};

enum tgs_setup_mode {
	TGS_SETUP_DISCOVER = 0, /* setup_git_directory() from the spawn cwd; dies outside a repo */
	TGS_SETUP_NONE = 1,     /* no setup: WC-independent config-only server */
};

/* git's own GIT_HASH_* indices, as git_get_hash_algo() returns them. */
enum tgs_hash_algo {
	TGS_HASH_UNKNOWN = 0,
	TGS_HASH_SHA1 = 1,
	TGS_HASH_SHA256 = 2,
};

/* Numerically equal to gitdll.h's CONFIG_TYPE. */
enum tgs_config_type {
	TGS_CONFIG_LOCAL = 0,
	TGS_CONFIG_GLOBAL = 1,
	TGS_CONFIG_XDGGLOBAL = 2,
	TGS_CONFIG_SYSTEM = 3,
};

enum tgs_log_flags {
	TGS_LOG_FOLLOW = 0x01,
	TGS_LOG_NOTES = 0x02,
};

enum tgs_log_end {
	TGS_LOG_MORE = 0, /* the walk continues */
	TGS_LOG_END = 1,  /* get_revision() returned NULL */
	TGS_LOG_DIED = 2, /* git died mid-batch; str message follows; server exits */
};

enum tgs_log_record_kind {
	TGS_LOG_RECORD_COMMIT = 0,
	TGS_LOG_RECORD_IGNORED = 1,
};

/* ---- little-endian scalars --------------------------------------------- */

static inline void tgs_store_le16(unsigned char* p, uint16_t v)
{
	p[0] = (unsigned char)(v & 0xFFu);
	p[1] = (unsigned char)(v >> 8);
}

static inline void tgs_store_le32(unsigned char* p, uint32_t v)
{
	p[0] = (unsigned char)(v & 0xFFu);
	p[1] = (unsigned char)((v >> 8) & 0xFFu);
	p[2] = (unsigned char)((v >> 16) & 0xFFu);
	p[3] = (unsigned char)(v >> 24);
}

static inline void tgs_store_le64(unsigned char* p, uint64_t v)
{
	tgs_store_le32(p, (uint32_t)(v & 0xFFFFFFFFu));
	tgs_store_le32(p + 4, (uint32_t)(v >> 32));
}

static inline uint16_t tgs_load_le16(const unsigned char* p)
{
	return (uint16_t)(p[0] | (p[1] << 8));
}

static inline uint32_t tgs_load_le32(const unsigned char* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint64_t tgs_load_le64(const unsigned char* p)
{
	return (uint64_t)tgs_load_le32(p) | ((uint64_t)tgs_load_le32(p + 4) << 32);
}

/* ---- frame header ------------------------------------------------------ */

static inline void tgs_encode_header(unsigned char* out, uint32_t payload_size, uint16_t code, uint32_t seq)
{
	tgs_store_le32(out, payload_size + 6u);
	tgs_store_le16(out + 4, code);
	tgs_store_le32(out + 6, seq);
}

/* 0 on success; -1 when the length field is out of range. */
static inline int tgs_decode_header(const unsigned char* in, uint32_t* payload_size, uint16_t* code, uint32_t* seq)
{
	const uint32_t length = tgs_load_le32(in);
	if (length < 6u || length > TGS_MAX_FRAME_LENGTH)
		return -1;
	*payload_size = length - 6u;
	*code = tgs_load_le16(in + 4);
	*seq = tgs_load_le32(in + 6);
	return 0;
}

/* ---- writer: builds one whole frame in memory --------------------------- */

typedef struct tgs_writer {
	unsigned char* buf;
	size_t len;
	size_t cap;
	int failed; /* sticky: out of memory or a size limit was hit */
} tgs_writer;

static inline void tgs_writer_init(tgs_writer* w)
{
	w->buf = NULL;
	w->len = 0;
	w->cap = 0;
	w->failed = 0;
}

static inline void tgs_writer_release(tgs_writer* w)
{
	free(w->buf);
	tgs_writer_init(w);
}

/* Returns a pointer to n writable bytes appended to the buffer, or NULL. */
static inline unsigned char* tgs_writer_extend(tgs_writer* w, size_t n)
{
	if (w->failed)
		return NULL;
	if (n > (size_t)TGS_MAX_FRAME_LENGTH + 4u - w->len) {
		w->failed = 1;
		return NULL;
	}
	if (w->len + n > w->cap) {
		size_t cap = w->cap ? w->cap : 256u;
		while (cap < w->len + n)
			cap *= 2u;
		unsigned char* grown = (unsigned char*)realloc(w->buf, cap);
		if (!grown) {
			w->failed = 1;
			return NULL;
		}
		w->buf = grown;
		w->cap = cap;
	}
	unsigned char* p = w->buf + w->len;
	w->len += n;
	return p;
}

/* Starts a frame: discards previous content and reserves the header. */
static inline void tgs_frame_begin(tgs_writer* w, uint16_t code, uint32_t seq)
{
	w->len = 0;
	w->failed = 0;
	unsigned char* p = tgs_writer_extend(w, TGS_FRAME_HEADER_SIZE);
	if (p)
		tgs_encode_header(p, 0, code, seq);
}

/*
 * Cuts the frame back to len bytes (a mark taken earlier with w->len) and
 * clears a failure that happened after it. Used to drop a half-written
 * LOG_NEXT record before appending TGS_LOG_DIED's message.
 */
static inline void tgs_writer_truncate(tgs_writer* w, size_t len)
{
	if (len >= TGS_FRAME_HEADER_SIZE && len <= w->len) {
		w->len = len;
		w->failed = 0;
	}
}

/* Patches the length field. 0 on success; -1 if anything failed. */
static inline int tgs_frame_end(tgs_writer* w)
{
	if (w->failed || w->len < TGS_FRAME_HEADER_SIZE)
		return -1;
	const size_t payload = w->len - TGS_FRAME_HEADER_SIZE;
	if (payload > TGS_MAX_PAYLOAD)
		return -1;
	tgs_store_le32(w->buf, (uint32_t)payload + 6u);
	return 0;
}

static inline void tgs_put_u8(tgs_writer* w, uint8_t v)
{
	unsigned char* p = tgs_writer_extend(w, 1);
	if (p)
		p[0] = v;
}

static inline void tgs_put_u16(tgs_writer* w, uint16_t v)
{
	unsigned char* p = tgs_writer_extend(w, 2);
	if (p)
		tgs_store_le16(p, v);
}

static inline void tgs_put_u32(tgs_writer* w, uint32_t v)
{
	unsigned char* p = tgs_writer_extend(w, 4);
	if (p)
		tgs_store_le32(p, v);
}

static inline void tgs_put_i32(tgs_writer* w, int32_t v)
{
	tgs_put_u32(w, (uint32_t)v);
}

static inline void tgs_put_u64(tgs_writer* w, uint64_t v)
{
	unsigned char* p = tgs_writer_extend(w, 8);
	if (p)
		tgs_store_le64(p, v);
}

static inline void tgs_put_i64(tgs_writer* w, int64_t v)
{
	tgs_put_u64(w, (uint64_t)v);
}

/* bytes? : data == NULL encodes NULL. */
static inline void tgs_put_nbytes(tgs_writer* w, const void* data, size_t n)
{
	if (!data) {
		tgs_put_u32(w, TGS_NULL_LENGTH);
		return;
	}
	if (n >= TGS_NULL_LENGTH || n > TGS_MAX_PAYLOAD) {
		w->failed = 1;
		return;
	}
	tgs_put_u32(w, (uint32_t)n);
	unsigned char* p = tgs_writer_extend(w, n);
	if (p && n)
		memcpy(p, data, n);
}

/* str : a NULL s is a caller bug; it is encoded as the empty string. */
static inline void tgs_put_str(tgs_writer* w, const char* s)
{
	tgs_put_nbytes(w, s ? s : "", s ? strlen(s) : 0);
}

/* str? */
static inline void tgs_put_nstr(tgs_writer* w, const char* s)
{
	tgs_put_nbytes(w, s, s ? strlen(s) : 0);
}

/* oid : rawsz must be 20 or 32. */
static inline void tgs_put_oid(tgs_writer* w, const unsigned char* raw, unsigned rawsz)
{
	if (rawsz != 20u && rawsz != 32u) {
		w->failed = 1;
		return;
	}
	tgs_put_u8(w, (uint8_t)rawsz);
	unsigned char* p = tgs_writer_extend(w, rawsz);
	if (p)
		memcpy(p, raw, rawsz);
}

/* ---- reader: decodes one payload in place ------------------------------- */

typedef struct tgs_reader {
	const unsigned char* p;
	size_t left;
	int failed; /* sticky: underflow or malformed field */
} tgs_reader;

static inline void tgs_reader_init(tgs_reader* r, const void* payload, size_t n)
{
	r->p = (const unsigned char*)payload;
	r->left = n;
	r->failed = 0;
}

/* 1 when every byte was consumed and nothing failed. */
static inline int tgs_reader_done(const tgs_reader* r)
{
	return !r->failed && r->left == 0;
}

static inline const unsigned char* tgs_take(tgs_reader* r, size_t n)
{
	if (r->failed || n > r->left) {
		r->failed = 1;
		return NULL;
	}
	const unsigned char* p = r->p;
	r->p += n;
	r->left -= n;
	return p;
}

static inline uint8_t tgs_get_u8(tgs_reader* r)
{
	const unsigned char* p = tgs_take(r, 1);
	return p ? p[0] : 0;
}

static inline uint16_t tgs_get_u16(tgs_reader* r)
{
	const unsigned char* p = tgs_take(r, 2);
	return p ? tgs_load_le16(p) : 0;
}

static inline uint32_t tgs_get_u32(tgs_reader* r)
{
	const unsigned char* p = tgs_take(r, 4);
	return p ? tgs_load_le32(p) : 0;
}

static inline int32_t tgs_get_i32(tgs_reader* r)
{
	return (int32_t)tgs_get_u32(r);
}

static inline uint64_t tgs_get_u64(tgs_reader* r)
{
	const unsigned char* p = tgs_take(r, 8);
	return p ? tgs_load_le64(p) : 0;
}

static inline int64_t tgs_get_i64(tgs_reader* r)
{
	return (int64_t)tgs_get_u64(r);
}

/*
 * bytes? / str? / str. Points *data into the payload (not NUL-terminated).
 * Returns 1 when present, 0 when NULL or on failure (check r->failed).
 */
static inline int tgs_get_nbytes(tgs_reader* r, const char** data, size_t* n)
{
	*data = NULL;
	*n = 0;
	const uint32_t len = tgs_get_u32(r);
	if (r->failed || len == TGS_NULL_LENGTH)
		return 0;
	const unsigned char* p = tgs_take(r, len);
	if (!p)
		return 0;
	*data = (const char*)p;
	*n = len;
	return 1;
}

/* str : like tgs_get_nbytes, but NULL is malformed. */
static inline void tgs_get_str(tgs_reader* r, const char** data, size_t* n)
{
	if (!tgs_get_nbytes(r, data, n) && !r->failed)
		r->failed = 1;
}

/*
 * oid. Copies rawsz bytes into out and zero-fills the rest of out.
 * Fails when rawsz is not 20 or 32, or exceeds outsz.
 */
static inline unsigned tgs_get_oid(tgs_reader* r, unsigned char* out, size_t outsz)
{
	const unsigned rawsz = tgs_get_u8(r);
	if (r->failed)
		return 0;
	if ((rawsz != 20u && rawsz != 32u) || rawsz > outsz) {
		r->failed = 1;
		return 0;
	}
	const unsigned char* p = tgs_take(r, rawsz);
	if (!p)
		return 0;
	memcpy(out, p, rawsz);
	if (outsz > rawsz)
		memset(out + rawsz, 0, outsz - rawsz);
	return rawsz;
}

/* ---- mailmap ordering ---------------------------------------------------- */

/*
 * The mailmap order on the wire, at both levels. git's namemap_cmp
 * (mailmap.c:53-56) is strcasecmp, which is this only in the "C" LC_CTYPE, so
 * the server sorts with this function itself rather than trusting git's
 * order. Unsigned bytes; only ASCII 'A'-'Z' fold, to lower case. a and b are
 * NUL-terminated.
 */
static inline int tgs_namemap_cmp(const char* a, const char* b)
{
	for (;; ++a, ++b) {
		unsigned ca = (unsigned char)*a;
		unsigned cb = (unsigned char)*b;
		if (ca >= 'A' && ca <= 'Z')
			ca += 'a' - 'A';
		if (cb >= 'A' && cb <= 'Z')
			cb += 'a' - 'A';
		if (ca != cb || !ca)
			return (int)ca - (int)cb;
	}
}

/* ---- command line ------------------------------------------------------- */

/*
 * If arg starts with prefix, parses the unsigned decimal after it into *out.
 * Returns 1 on success, 0 if the prefix does not match, -1 if malformed.
 */
static inline int tgs_parse_u64_arg(const char* arg, const char* prefix, uint64_t* out)
{
	const size_t plen = strlen(prefix);
	if (strlen(arg) < plen || memcmp(arg, prefix, plen) != 0)
		return 0;
	const char* s = arg + plen;
	if (!*s)
		return -1;
	uint64_t v = 0;
	for (; *s; ++s) {
		if (*s < '0' || *s > '9')
			return -1;
		const uint64_t digit = (uint64_t)(*s - '0');
		if (v > (UINT64_MAX - digit) / 10u)
			return -1;
		v = v * 10u + digit;
	}
	*out = v;
	return 1;
}

#endif /* TGIT_GITSERVER_PROTOCOL_H */
