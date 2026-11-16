# gitdll out of process: proxy DLL and tgit-gitserver.exe

Status: design, 2026-11-15, revised after review (see "Design review" at the
end). Nothing here is built yet. The wire format is frozen in
[`ext/gitdll/gitserver_protocol.h`](../ext/gitdll/gitserver_protocol.h);
this document explains the design around it.

## Why

gitdll used to link real git (`libgit.lib` from the `tgit-libgit` port) into a
DLL. That needed three fork patches:

- **0001 "We are a DLL, not a process"**: exports, pager stubs, `exit()` turned
  into a C++ throw, handle tracking, subprocesses disabled, atexit dispatch.
- **0002 "One process, many repositories"**: reset hooks for setup, the
  environment, the ref store, decorations and packs.
- **0003 "Finding the user's git installation"**: system config from the
  `MSysGit` registry value.

Decision (user, 2026-11-15): 0001-0003 become a no-op. 0004, 0005 and 0006
stay as they are. git moves out of process, where it is an ordinary git
program again.

## Architecture

```
TortoiseGitProc / Blame / tests          tgit-gitserver.exe (one per WC)
  ~70 call sites, unchanged                main() = init_git(argv) + loop
        |                                  links libgit.lib + zlib only
        v                                         ^
  gitdll.dll  (proxy, same gitdll.h ABI)          |
    - client-side handles, commit parsing         |
    - exclude lists, mailmap lookup,     request pipe / response pipe
      mkdir: in-process, no server        (stdout/stderr = NUL)
    - one Win32 mutex per round trip -------------'
    - a second, WC-independent           tgit-gitserver.exe (TGS_SETUP_NONE,
      config-only server  -------------->  cwd = the exe's directory)
```

- **gitdll.dll becomes a proxy.** It keeps every `gitdll.h` export. It links
  neither libgit nor zlib. Think COM proxy/stub, over plain pipes, with no
  registration.
- **tgit-gitserver.exe is a real git program.** `main()` mirrors git's
  `common-main.c`: `init_git(argv)`, then a request loop instead of
  `cmd_main`. `compat/mingw.c`'s `wmain` runs first, as for git.exe.
- **One server per working copy.** The server is bound to its WC at spawn.
  It is never re-pointed at another repository (the AdminDir invariant).
  Repository setup runs once per process, as git expects.
- **`git_init()` is the restart trap door.** git keeps no unserialized state,
  only caches, so a restart is a complete reset. TortoiseGit already calls
  `git_init` on WC change and through `ForceReInitDll()` (Git.ixx:822;
  callers LogDataVector.cpp, TortoiseGitBlameDoc.cpp).
- **Two server slots.** The **WC slot** holds the server bound to the working
  copy. The **config slot** holds a `TGS_SETUP_NONE` server spawned in the
  exe's own directory; it answers config verbs whenever the WC slot cannot
  (see "Which server answers").
- **Some verbs never reach a server.** Explorer (TortoiseShell) and TGitCache
  never call `git_init`, but they call the exclude verbs on every path. Those,
  and every verb that is pure data handling, are implemented in the proxy.

## Spawn and transport

The proxy spawns a WC server in `git_init`, and lazily after a death.

| item | value |
| --- | --- |
| exe | `tgit-gitserver.exe` beside gitdll.dll (`GetModuleFileNameW` on the DLL's own `HMODULE`) |
| cwd | First spawn of a `git_init`: `GetCurrentDirectoryW()` at that time. Respawns: the worktree root HELLO reported (the git dir for a bare repository). Config slot: the exe's directory. See "cwd and prefix". |
| environment | a deep copy of the `env` block passed to `git_init` (below), plus server knobs, `CREATE_UNICODE_ENVIRONMENT` |
| flags | `DETACHED_PROCESS`, `EXTENDED_STARTUPINFO_PRESENT` |
| std handles | `STARTF_USESTDHANDLES`. stdin, stdout and stderr are one inheritable handle to `NUL`. |
| inheritance | `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` = {NUL, server's request read end, server's response write end, parent handle}. NUL is listed once: a duplicate entry fails `CreateProcess`. |
| command line | `"<exe>" --tgit-protocol=1 --tgit-request-handle=<u64> --tgit-response-handle=<u64> --tgit-parent-handle=<u64>` |

The parent handle is `DuplicateHandle(GetCurrentProcess())` with
`SYNCHRONIZE` access only, inheritable, closed by the proxy right after
`CreateProcessW`.

**`DETACHED_PROCESS`, not `CREATE_NO_WINDOW`.** The first draft mandated
`CREATE_NO_WINDOW`; that was wrong. It gives the server a hidden console, so
`mingw_spawnve_fd` finds `CONOUT$` (mingw.c:2252-2275) and does not detach the
children. Every filter child then shares an invisible console, and a
`git credential fill` that falls back to `git_terminal_prompt` blocks forever
on `CONIN$`. With `DETACHED_PROCESS` the server has no console and no
`conhost.exe`, its children get `DETACHED_PROCESS` from mingw.c, and
`CONIN$` fails fast. GitCall.ixx:298 already spawns `git.exe` that way, and
mingw.c's comment notes ssh needs it too.

**Environment block.** `git_init` receives `g_Environment.get()`, a pointer
into a buffer that `CheckMsysGitDir` may rebuild later, and `nullptr` when the
environment is empty (ShellEnvironment.ixx:93-109). `git_init` therefore
deep-copies the block up to its double NUL; with `nullptr` it starts from
`GetEnvironmentStringsW()`. The knobs are merged into that copy, and every
respawn, and the config slot, uses only the copy. The copy is saved on every
`git_init` call, before the spawn, so a failed `git_init` still leaves the
`GIT_CONFIG_SYSTEM` it carried for the config slot.

Server knobs the proxy merges into the copy:

- `GIT_PAGER=cat`. `setup_pager` is never called; this is a second guard.
- `GIT_ATTR_NOSYSTEM=1`. See "System gitattributes" below.
- `GIT_CONFIG_NOSYSTEM=1`, only when the block has no `GIT_CONFIG_SYSTEM`.
  Without it git would read `/etc/gitconfig` from the root of the server's
  cwd drive (`RUNTIME_PREFIX=OFF`). `do_git_config_sequence` honours it
  (config.c:1583). GET_CONFIG calls `git_system_config()` directly, which
  does not (config.c:1508-1515), so the GET_CONFIG code checks
  `git_config_system()` (config.h:414) itself.
- `GIT_TERMINAL_PROMPT=0`. Children inherit it, so a credential helper or
  askpass that is cancelled fails instead of falling back to a terminal
  prompt (prompt.c:65, compat/terminal.c:249-293). A second guard next to
  `DETACHED_PROCESS`.
- `GIT_NO_LAZY_FETCH=1`. `init_git` honours it (common-init.c:49-50 sets
  `fetch_if_missing = 0`). Without it a missing object in a partial clone
  runs `git fetch` from inside the server (odb.c:589), with credential
  prompts, on every diffstat, `--follow` check and CHECKOUT_FILE. 0001 had
  stubbed `start_command`, so a missing object just failed; it still does.
- `GIT_REDIRECT_STDIN`, `GIT_REDIRECT_STDOUT` and `GIT_REDIRECT_STDERR` are
  removed. `wmain` honours them (mingw.c:4358-4364), and they would undo the
  NUL handles.

**Pipes.** One pipe per direction. The proxy's ends are non-inheritable and
opened for overlapped I/O. The server's ends are synchronous and inheritable;
the proxy closes its copies right after `CreateProcessW`.

**Deviation from "anonymous pipes", and why.** `CreatePipe` cannot do
overlapped I/O. The proxy needs it, because EOF is not a reliable death
signal here. `GitCall.ixx:304`, `Hooks.ixx:775` and
`src\libgit2\patches\system-call.c:179` all call `CreateProcess` with
`bInheritHandles=TRUE` and no handle list. A `git.exe` spawned on another
thread in the window between "server end made inheritable" and "proxy closes
its copy" inherits the server's response write end. The proxy would then
never see EOF when the server dies. So the proxy creates each pipe with
`CreateNamedPipeW` (random name `\\.\pipe\tgit-gitserver-<pid>-<n>-<random>`,
`FILE_FLAG_FIRST_PIPE_INSTANCE`, `PIPE_REJECT_REMOTE_CLIENTS`, one instance,
and a security descriptor whose DACL grants access to the current user's SID
only) and opens the server end with `CreateFileW` at once. If that
`CreateFileW` fails (`ERROR_PIPE_BUSY`: something else connected first), the
spawn fails; nothing is sent on that pipe. Externally this behaves like an
anonymous pipe: nothing is registered, and the handles reach the server only
through the handle list. (The alternative, `CreatePipe` plus a thread-pool
wait that calls `CancelSynchronousIo`, has a race between arming the read and
the cancel.)

**Waiting.** Every read and write waits on {I/O event, server process handle}
with `WaitForMultipleObjects`. Server death ends any wait, whoever holds a
leaked handle. The I/O event comes first in the array and is checked first.

- **Pending I/O never outlives its buffer.** A wait can end on the process
  handle, or a write can fail, while an overlapped `ReadFile`/`WriteFile` is
  still queued. With a leaked handle (above) or a write larger than the pipe
  buffer it would stay queued forever, and complete later into a freed
  `OVERLAPPED` or buffer. One RAII "pending-io" guard covers reads and
  writes: it owns the `OVERLAPPED` and refers to a buffer declared before it,
  and on every exit with I/O pending (return, throw, process signalled) it
  calls `CancelIoEx(h, &ov)` and then `GetOverlappedResult(h, &ov, &n, TRUE)`,
  accounting for the `n` bytes that did transfer.
- **Draining after death.** When the process handle fires, the proxy first
  lets the guard settle the pending read, then reads only what
  `PeekNamedPipe` reports as available, with no further waits. If those
  bytes do not complete a frame, there is no frame: the proxy reports the
  exit code. A `ReadFile` that asks for the rest of a partial frame is never
  issued after death, because with a leaked write end it would never return.

**Server-side hygiene.** At startup the server parses its three handles,
checks `GetFileType(h) == FILE_TYPE_PIPE` for both pipe handles, and exits
otherwise (a manual or stale launch must not write frames into whatever
handle has that value). It clears `HANDLE_FLAG_INHERIT` on all three. git's
own `mingw_spawnve_fd` uses a handle list but falls back to inheriting
everything (mingw.c:2379-2386), so filter children must not be able to
inherit protocol handles. The server reads and writes them with
`ReadFile`/`WriteFile`, not CRT fds. On the request handle,
`ERROR_BROKEN_PIPE`, `ERROR_PIPE_NOT_CONNECTED` and `ERROR_NO_DATA` mean EOF:
`exit(0)`, never `die()`.

## Lifecycle

### Server main()

In this order, before any request:

1. Register the server's own `atexit` hook. It is registered before any git
   code runs, so the CRT runs it last (LIFO): after git's lazily registered
   `remove_tempfiles_on_exit` (tempfile.c:118) and `cleanup_children_on_exit`
   (run-command.c:104). Under pthreads `atexit` is the CRT's
   (compat/posix.h:474-477 only redirects it with `NO_PTHREADS`).
2. `init_git(argv)`.
3. Parse and check the protocol handles (above); start the parent watcher.
4. Prime the async machinery: one `start_async` + `finish_async` with
   `async.in = async.out = 0` and a `proc` that returns 0. No pipes are
   created (run-command.c:1170-1203). This sets `main_thread_set`, and with
   it installs `die_async` once (run-command.c:1236-1247), at a known time.
5. `set_die_routine(server_die)`, once. Because `main_thread_set` is already
   1, no later `start_async` replaces it. No re-arming per request.
6. `set_error_routine`/`set_warn_routine` (see Error contract).
7. Request loop.

### Slot states

The proxy has two slots. Each keeps a generation counter (u64, incremented
per spawn) and, across generations, the previous process handle until that
process is known to have exited.

```
WC slot
                git_init(env)
  EMPTY ------------------------------+
                                      v
  +---------------------------->  RETIRE  wait for the previous process
  |                                   |    (TGS_QUIT_TIMEOUT_MS), then
  |                                   |    TerminateProcess; close handle
  |                                   v
  |                                 SPAWN   CreateProcessW, generation + 1
  |                                   |
  |                                   v
  |                                 HELLO --FATAL/EOF/spawn error--> FAILED(msg)
  |                                   |     (gitdir mismatch on a respawn,
  |                                   |      missing respawn cwd: FAILED too)
  |                                   v
  |                                 INIT  --FATAL--> DEAD (init_ok unchanged
  |                                   |     on a respawn; 0 in git_init)
  |                                   |     (only when the last git_init's
  |                                   |      INIT succeeded, or in git_init)
  |                                   v
  |              +-------------->  READY  <-------------+
  |              |  OK / ERROR /     |  request         |
  |              +--- RESTART ---  BUSY                 |
  |                                  |  FATAL / EOF / LOG_DIED / poison
  |                                  v                  |
  +--- next verb (lazy respawn) -- DEAD(init_ok) -------+
       or git_init                 (process handle kept until RETIRE)

  READY --git_init--> close the request pipe (the server reads EOF, leaves
                      its loop, exit(0) runs atexit/lockfile cleanup), then
                      RETIRE -> SPAWN with the new cwd/env. Same cwd and env
                      while a log cursor is live: restart pending instead,
                      taken by the first verb that finds no live cursor.
  READY, INIT not run in this generation (the HELLO-only respawn a config
        read made) but init_ok = 1: the next repo verb respawns with INIT.
  init_ok is what the last git_init's own INIT did; only git_init writes it.
        Each generation tracks separately whether it ran INIT.
  FAILED(msg): every repo verb throws msg without spawning. Config verbs go
               to the config slot. Only git_init leaves FAILED.

config slot
  EMPTY --first config verb the WC slot cannot answer--> SPAWN (cwd = exe
  dir, env = the last git_init's copy, else the process environment)
  -> HELLO(TGS_SETUP_NONE) -> READY. git_init with a different env copy
  closes it (back to EMPTY). Death -> DEAD -> lazy respawn.
```

- **Spawn.** `CreateProcessW` as above. The proxy sends HELLO.
- **HELLO.** In `TGS_SETUP_DISCOVER` the server runs the dying
  `setup_git_directory()` (setup.h:139). It replies with protocol version,
  pid, `has_repo` (always 1 here), hash algo, `is_bare`, gitdir, common dir,
  worktree and prefix. gitdir, common dir and worktree are absolute
  (`absolute_pathdup`, git's forward slashes) and independent of the spawn
  cwd; prefix is exactly what `setup_git_directory` returned. The proxy logs
  gitdir: it is the WC key, compared byte for byte on every respawn, and the
  worktree (gitdir when bare) is the respawn cwd. A
  non-repository, dubious ownership (`safe.directory`), a disallowed bare
  repository or a mount-point stop all reply FATAL with git's own message,
  because `setup_git_directory_gently` swallows those reasons
  (setup.c:2007-2051). `git_init` rethrows it, so InaccessibleCommand.cpp:51-52
  still finds the "detected dubious ownership" text and offers
  `safe.directory`. The WC slot goes FAILED; config verbs move to the config
  slot.
- **INIT.** `repo_config(git_default_config)` (config.h:228) and the hash algo
  check (`hash_algo_by_ptr`, hash.h:385). A broken config dies here, and
  `git_init` throws, as the BrokenConfig test expects. The slot goes
  DEAD(init_ok = 0): the next verb respawns HELLO-only, and that server
  stays alive serving GET_CONFIG (including local config, as
  `ReadConfigValue`, Git.ixx:1993-2000, expects after swallowing the
  failure). One extra spawn, not one per read.
  A respawn's INIT failing does not touch init_ok: the next respawn retries
  INIT, so a config fixed after a later die() is picked up without a new
  `git_init`. A config read whose respawn's INIT failed retries HELLO-only
  and is served by that server; the next repo verb finds a READY server
  without INIT and respawns it with INIT (a fresh process, because the
  HELLO-only one may hold the broken config in its cache).
- **Serve.** One request, one terminal response.
- **Liveness check.** Before each request the proxy checks
  `WaitForSingleObject(hProcess, 0)`. A server that died while idle (killed by
  the user or AV, or by the TerminateProcess path) goes DEAD and is respawned
  before the request is sent. If the request write fails with zero bytes of it
  transferred, the server cannot have read it, and the proxy respawns and
  resends it once, for every verb.
- **Die.** The server's die routine records the message and calls
  `exit(128)`. The atexit hook writes FATAL after git's cleanup. The proxy
  throws, marks the slot DEAD and **keeps the process handle**.
- **RETIRE.** Before any respawn or `git_init` spawn, the proxy waits on the
  previous process for at most `TGS_QUIT_TIMEOUT_MS`, then
  `TerminateProcess`. A server whose channel was poisoned with a request in
  flight (`WAIT_ABANDONED`, Threading) gets `TGS_ORPHAN_GRACE_MS` instead,
  the grace the server's own watcher gives a busy orphan: it is still running
  the killed caller's verb and exits by itself once its response write fails.
  Only then does it close the handle (logging the exit
  code). So a new server never races a dying one for `index.lock` or
  `config.lock`, and a server stuck in `cleanup_children_on_exit` does not
  live on unseen.
- **Respawn.** Lazily, on the next verb that needs the server, from the saved
  respawn cwd and the env copy. HELLO's gitdir must equal the previous
  generation's. A mismatch, or a respawn cwd that no longer exists, sends the
  slot to FAILED("working copy changed under the git server" / the
  `CreateProcessW` error): it throws that cached message on every repo verb
  and does not spawn again until `git_init`.
- **git_init restart.** Close the old server cleanly (above), RETIRE, spawn a
  new one in the current directory with the new env. All under the round-trip
  mutex, so no request is in flight when the request pipe closes.
  **Deferred** when the restart would change nothing but cut off a walk: the
  cwd and the env copy equal the last `git_init`'s, the server is READY with
  INIT done, and a log cursor (opened, not ended, not died) is live on its
  generation. Then `git_init` returns 0 and only marks the slot "restart
  pending"; the first verb that goes through the WC slot and finds no live
  cursor restarts it (RETIRE, respawn from the worktree root, INIT). In
  process, a `git_init` on the same repository left another thread's walk
  running; restarting at once would end it with -11, which both walkers show
  as an error (`ForceReInitDll` from `CLogDataVector::ParserFromLog` while
  LogThread loads). The deferring caller is served by the old server. Refs
  are still fresh (LOG_OPEN resets the ref store per open), but a
  `--simplify-by-decoration` open on a server whose decorations are loaded
  gets LOG_OPEN's ERROR ("close the other log first") while the other cursor
  is live, where the immediate restart would have served it by ending the
  other walk. Its config (and anything else INIT cached) is the old
  server's until the deferred restart.
- **Process exit.** The proxy does no I/O in `DllMain` or static destructors.
  The OS closes the proxy's pipe ends; an idle server reads EOF and exits
  normally. A busy server learns of it from the parent watch (below).

### Parent watch

A busy server does not read its request pipe, so it cannot see the client
exit. Without a watch, a server stuck in a long LOG_NEXT, an UPDATE_INDEX on a
big WC, or a filter child blocked on a prompt would outlive TortoiseGitProc,
pinning the WC directory and possibly holding `index.lock`.

- The server's watcher thread waits on the parent handle.
- Client died, server idle: `exit(0)`.
- Client died, server busy: the watcher waits up to `TGS_ORPHAN_GRACE_MS` on
  the "verb finished" event. If the verb finishes, the main thread's response
  write fails and it exits quietly. If not, the watcher calls `exit(128)` so
  the atexit lockfile and child cleanup run.
- A failed `WriteFile` of an OK or ERROR response is a quiet `exit(0)`, never
  `die()`. That is also how a server whose channel the proxy poisoned
  (Threading) finishes: the verb completes, the write fails, it exits.

**`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE` is rejected.** The job handle closes on
every normal client exit too, so a `RefreshGitIndex` still running on
AsyncDiffThread or a dialog worker would be killed inside
`write_locked_index` and leave a stale `index.lock`. It would also kill an
fsmonitor daemon the server auto-started (fsmonitor-ipc.c:58-70; git spawns
it without a breakaway flag).

### Handles outlive servers

Every handle is a client-side object carrying the generation it was opened
on and its open recipe.

| handle | on a new generation | close/free of a stale handle |
| --- | --- | --- |
| `GIT_DIFF` | replayable: argv kept client-side, `DIFF_OPEN` re-sent transparently | queued release dropped (generation differs); client object freed |
| `GIT_LOG` | cursor: cannot resume. Already queued records are still served; then `git_get_log_nextcommit` and `git_get_log_firstcommit` **return** `TGS_RET_SERVER_RESTARTED` (-11), never throw. `git_get_log_estimate_commit_count` returns the value cached from LOG_FIRST (0 before it). | queued release dropped; client object freed |
| `GIT_COMMIT` | pure client data, unaffected | freed |
| `GIT_MAILMAP` | pure client data, unaffected | freed |
| `EXCLUDE_LIST` | pure client data, never touches a server | freed |

A stale cursor still happens: another thread's `die()`, a `git_init` for a
different working copy or environment, or a decorated LOG_OPEN's RESTART
start a new generation. A `ForceReInitDll` on the same working copy while a
walk is live (LogDataVector.cpp:85, 203; blame) no longer does: that restart
is deferred ("git_init restart"). Both walkers treat
any ret other than 0 and -2 by unlocking `m_critGitDllSec` and showing a
MessageBox (GitLogListBase.ixx:3396-3400, LogDataVector.cpp:140-144), and
both treat a negative `firstcommit` the same way (GitLogListBase.ixx:3349,
LogDataVector.cpp:108). A throw would escape their `catch (const char*)` and
the MFC thread proc with the lock held, ending in `std::terminate`.

This matters most for `CGit::m_GitDiff` and `m_GitSimpleListDiff`. They are
opened once and kept for the life of the `CGit`, across every `git_init`.
Their argv carries no pathspec (Git.ixx:873, 885), so a replay resolves the
same way whatever prefix the new generation has.

`git_open_log` and `git_open_diff` set `*handle` to the client object before
the round trip. The callers' `git_close_log` after a throw then frees it
exactly once (as gitdll.c:410-412 arranged).

### Which server answers

| verb | WC slot READY/BUSY | WC slot DEAD | WC slot EMPTY or FAILED |
| --- | --- | --- | --- |
| repo verbs (needs INIT) | WC server (respawned with INIT first if this generation never ran it, or a deferred restart is due) | respawn, then WC server | throw (FAILED: the cached message; EMPTY: "git_init was not called") |
| GET_CONFIG | WC server (sees local config) | respawn (HELLO-only if `init_ok = 0`) | config slot |
| SET_CONFIG GLOBAL/XDG | WC server | respawn | config slot |
| SET_CONFIG LOCAL | WC server | respawn | throw, as without a repository before |
| DEFAULT_NOTES_REF | cached per generation once INIT succeeded, else asked | respawn | config slot; on any failure the proxy answers `GIT_NOTES_REF` from the env copy, else `refs/notes/commits`. It never throws. |

In-process, a config read before or after a failed `git_init` saw no local
config either (`have_git_dir` was false), so the config slot is exactly
equivalent there.

### cwd and prefix

In-process, `setup_git_directory` chdir'd the whole TortoiseGit process to
the worktree root (setup.c:1997-1998): after the first `git_init` the
caller's cwd was the WC root, and every later `git_init` ran from the root
with prefix NULL. The proxy does not move the process cwd: a hidden
process-wide side effect is not reproduced. Instead:

- the first generation of a `git_init` runs from the caller's cwd, so its
  prefix is what the old first `git_init` had;
- respawns run from the worktree root HELLO reported, so their prefix is
  NULL, as the old later `git_init`s had. This also makes a deleted
  subdirectory harmless.

Behaviour change: after `CheckAndInitDll` the process cwd is whatever the
caller set. The callers that matter already set it to the WC root first
(TortoiseProcApp.cpp:290-291, TortoiseGitBlameDoc.cpp:128-129). To audit when
the proxy lands: code that runs after `CheckAndInitDll` and assumes cwd is the
WC root, and the unit tests' fixtures.

## Per-verb table

Header:line references are in the fork at `tgit-server-three-patches`. "R"
means read-only, "W" means it writes. Replay classes: **SC** = stateless call,
retry-safe; **RH** = replayable handle; **CUR** = cursor that cannot resume;
**client** = no round trip.

| gitdll.h function | verb | server implementation | public git API | replay | R/W |
| --- | --- | --- | --- | --- | --- |
| `git_init(env)` | spawn + HELLO + INIT | restart (see Lifecycle) | `init_git` (common-init.h:4), `setup_git_directory` (setup.h:139), `repo_config` (config.h:228), `hash_algo_by_ptr` (hash.h:385) | restart | R |
| `git_get_hash_algo` | client | value from HELLO | - | client | - |
| `git_get_sha1` | GET_OID | `repo_get_oid`; zero oid on failure, as before | object-name.h:60 | SC | R |
| `git_open_log` | LOG_OPEN | see "LOG_OPEN" below | revision.h:455, 466, 474; object.h:173, 178; commit.h:204; tree.h:30; refs.h:170; repository.h:82; log-tree.h:38; refs.h:1267; config.h (`repo_config_get_string_multi`, `repo_config_get_string`) | CUR | R |
| `git_get_log_firstcommit` | LOG_FIRST | `prepare_revision_walk`; also returns the estimate. Stale handle: -11, no round trip | revision.h:505 | CUR | R |
| `git_get_log_estimate_commit_count` | client | the LOG_FIRST estimate; 0 before LOG_FIRST. Callers ask only right after `firstcommit` (GitLogListBase.ixx:3357). | - | client | - |
| `git_get_log_nextcommit` | LOG_NEXT (batched) | per commit: `get_revision`; with FOLLOW `log_tree_commit` under `no_free = 1`, not shown = IGNORED record; serialize oid, rewritten parents, raw buffer, note; then free as `git_free_commit` did (IGNORED included). Stale handle: -11 once the queue is empty | revision.h:514, log-tree.h:28, commit.h:149/159 (`repo_get_commit_buffer`/`repo_unuse_commit_buffer`), commit.h:166, 204 | CUR | R |
| `git_close_log` | RELEASE (deferred) | `rev->diffopt.no_free = 0`, then `release_revisions` (always; the flag is ignored), which calls `diff_free` itself; free notes trees | revision.h:483, diff.h:670, notes.h:255 | - | R |
| `git_get_commit_from_hash` | COMMIT | `lookup_commit` + `repo_parse_commit`; serialize; then free parents, tree buffer and commit buffer and clear `parsed`, exactly as `git_free_commit` did (open question 8) | commit.h:78, 101, 149, 166, 204 | SC | R |
| `git_parse_commit` | client | gitdll.c's parser over the client copy; timestamp via `_strtoui64`, time zone via `strtol` (see header) | - | client | - |
| `git_commit_is_root` | client | returns 1 when the commit **has** parents (inverted name, kept) | - | client | - |
| `git_get_commit_first_parent` / `next_parent` | client | cursor over the marshalled parents; `*list = nullptr` for a root commit | - | client | - |
| `git_free_commit` | client | frees the client copy; the server freed at serialize time | - | client | - |
| `git_open_diff` | DIFF_OPEN | `repo_init_revisions`, `repo_config(git_diff_basic_config)`, `abbrev=0`, `diff=1`, `setup_revisions` | revision.h:455, 474; diff.h:597 | RH | R |
| `git_do_diff` / `git_root_diff` | DIFF_TREES | `diff_tree_oid` / `diff_root_tree_oid`; with isstat `diffcore_std` + `compute_diffstat`; per pair: names (`oldname` NULL when equal), status, IsDir rule, IsBin/inc/dec by diffstat name match; then free queue and diffstat | diff.h:492, 495, 637, 582, 584; diffcore.h:147, 175, 177 | SC (given the handle) | R |
| `git_get_diff_file` | client | reads the handle's result list | - | client | - |
| `git_diff_flush` | client | clears the handle's result list | - | client | - |
| `git_close_diff` | RELEASE (deferred) | `release_revisions` | revision.h:483 | - | - |
| `git_create_exclude_list`, `git_add_exclude`, `git_check_excluded_1`, `git_free_exclude_list` | client | in-process matcher (open question 1); `ignorecase` honoured per call | - | client | - |
| `git_get_notes` | client cache / NOTES | LOG_NEXT carries notes; a cache hit costs nothing. Miss: server-owned notes trees, `get_note` + `odb_read_object`, `format_note` raw=1 output reproduced | notes.h:322, 334, 327, 152; config.h:633 | SC | R |
| `git_update_index` | UPDATE_INDEX | the composition under "UPDATE_INDEX" below; never `cmd_update_index` (it calls `exit(128)` on lock contention, update-index.c:1310-1312) | fscache.h:20, attr.h:228, repo-settings.h:79, repository.h:286-287, read-cache-ll.h:287, 308, 310, 435, 454, 460 | SC, idempotent | **W** index.lock |
| `git_exit_cleanup` | client no-op | atexit handlers run at server exit | - | client | - |
| `git_for_each_reflog_ent` | REFLOG | `refs_for_each_reflog_ent` into a list; the proxy runs the callbacks after the reply, outside its mutex, with the request's ref as `refname`, and stops at the first non-zero | refs.h:674 | SC | R |
| `git_checkout_file` | CHECKOUT_FILE | the composition under "CHECKOUT_FILE" below | tree.h:33-34, 56; pathspec.h:119; entry.h:60; convert.h:91, 106, 173; wrapper.h:16, 48; odb.h:175, 193 | SC (client deletes a partial file before retry) | **W** outputpath only |
| `git_get_config` | GET_CONFIG | local (if `have_git_dir`), XDG, global, system (only if `git_config_system()`), first hit wins; valueless key = "true" | config.h:249, 414, 420, 422; environment.h:232 | SC | R |
| `git_set_config` | SET_CONFIG | file by type; `repo_config_set_multivar_in_file_gently`; LOCAL without repo and SYSTEM = ERROR | config.h:372, 422 | SC, idempotent | **W** `<file>.lock` |
| `wget_msysgit_etc` | client stub | returns a static `L""`, never `nullptr` | - | client | - |
| `git_default_notes_ref` | DEFAULT_NOTES_REF | `default_notes_ref(the_repository)`; works without INIT; never throws (see "Which server answers") | notes.h:74 | SC | R |
| `git_read_mailmap` | MAILMAP | `read_mailmap` into a string_list; the whole map shipped; empty map = -1 and `*mailmap = NULL` | mailmap.h:15, 16 | SC (re-read each call) | R |
| `git_lookup_mailmap` | client | binary search at both levels with `tgs_namemap_cmp` (ASCII-only lower-case fold, unsigned bytes). The server sorts both levels with the same function before sending: git's `strcasecmp` order depends on LC_CTYPE, which `init_git` sets from the environment; `author2_cb` called only when the entry has sub-entries; pointers live until `git_free_mailmap` | - | client | - |
| `git_free_mailmap` | client | frees the client map | - | client | - |
| `git_mkdir` | client | UTF-8 to UTF-16, `CreateDirectoryW`; 0 or -1 | - | client | W fs |

Every request ends with `odb_close` (odb.h:175) and `clear_delta_base_cache`
(packfile.h:246) on the server, so `git gc` in another process can delete
packs on Windows. git re-prepares the pack list on a lookup miss by itself.

**Large responses.** A response is limited to `TGS_MAX_FRAME_LENGTH`
(256 MiB). DIFF_TREES sends `oldname` as NULL when it equals `newname`, which
roughly halves a root or vendor-import diff. If the writer still fails, the
server discards it and replies ERROR "response exceeds TGS_MAX_FRAME_LENGTH";
it stays alive. From LOG_NEXT that ERROR has already advanced the walk past
the lost records (only a single commit over 256 MiB can cause it), so the
proxy releases the handle and the cursor is stale (-11) from then on.

### LOG_OPEN

1. Clear flags on every indexed object; for parsed commits free parents and
   the tree buffer and clear `parsed` (gitdll.c:377-396, unchanged).
2. Reset the ref store: `ref_store_release(repo->refs_private)` and
   `FREE_AND_NULL(repo->refs_private)`, as `repo_clear` does
   (repository.c:428-431). The files backend caches loose refs otherwise.
3. Drop notes trees from the previous log.
4. `repo_init_revisions(the_repository, rev, prefix)`, then
   `rev->diff = 1`, `rev->diffopt.flags.recursive = 1`,
   `rev->show_root_diff = 1`.
5. `setup_revisions(argc, argv, rev, &opt)` with `opt.def = "HEAD"`. Leftover
   arguments reply ERROR "unrecognized argument" (log.c:319-320 died).
6. `rev->diffopt.output_format = DIFF_FORMAT_NO_OUTPUT`. stdout is NUL anyway,
   because combine-diff.c:1504-1512 prints regardless.
7. `rev->diffopt.no_free = 1`, kept for the whole walk (gitdll.c:464).
   `log_tree_commit` saves and restores it and then calls `diff_free`
   (log-tree.c:1272, 1316-1318). With `no_free = 0` every `--follow` step
   would clear the followed pathspec, and in multi-tip walks (`--all`,
   `--branches`, ...) the other tips would run with an empty pathspec and
   report commits as shown instead of IGNORED. RELEASE sets `no_free = 0`
   before `release_revisions` (gitdll.c:486), which then frees, `diff_free`
   included.
8. If `rev->simplify_by_decoration`: port `set_default_decoration_filter`
   (log.c:223-264) in full: append `log.excludeDecoration` values; then, if
   `log.initialDecorationSet` is `all`, use no default include list; else,
   if no pattern list is set, include every `ref_namespace` entry with
   `decoration`. Then `load_ref_decorations`.
9. If this process already loaded decorations, `load_ref_decorations` would
   be a no-op (log-tree.c:223) and stale. `clear_ref_decorations` was 0002;
   there is no public equivalent. Then:
   - `may_restart = 1` (the proxy holds no other live `GIT_LOG` on this
     generation): reply **RESTART**. The proxy restarts the server and
     replays LOG_OPEN once.
   - otherwise reply ERROR "ref decorations already loaded in this git
     server; close the other log first".

   This is an **explicit, justified deviation** from the rule "no public
   equivalent: a stub that returns an error". The stub behaviour is kept
   whenever restarting would cost something: a RESTART starts a new
   generation, which would turn every other live cursor into
   `TGS_RET_SERVER_RESTARTED`. When no other cursor exists, a restart loses
   nothing but caches, and the walk gets fresh decorations as in-process
   `clear_ref_decorations` gave it.

`setup_pager` is never called, and `cmd_log_init_finish` is not used: its
statics accumulate across calls (log.c:150-153, 272), and it is static anyway.

### LOG_NEXT batching

- The proxy keeps a queue per `GIT_LOG`. `git_get_log_nextcommit` pops from it
  and sends LOG_NEXT only when it is empty and the walk has not ended.
- A batch stops at `max_count` records, `max_bytes` of payload or `max_ms` of
  wall time, whichever comes first, but always holds at least one record.
  The time budget keeps path-limited and `--follow` walks responsive.
- `follow` is per call in the ABI. The proxy sends the value of the call that
  triggered the batch. Records already queued keep the value they were
  produced with; a change takes effect at the next batch. Callers pass a
  per-walk constant (GitLogListBase.ixx:3389, LogDataVector.cpp).
- The proxy always sets `TGS_LOG_NOTES`. Both walkers call `git_get_notes`
  once per commit, under the lock (GitLogListBase.ixx:3423,
  LogDataVector.cpp:160). The proxy answers from the notes of the batch it
  holds, so a walk is one round trip per batch, not two per commit.
- IGNORED records become `GIT_COMMIT{m_ignore = 1}` with `m_hash` zero and a
  non-null `m_pGitCommit` (a client object), as gitdll returned them. The
  server already applied `git_free_commit`'s frees to the commit (parents,
  tree buffer, `parsed = 0`), which the caller's `git_free_commit`
  (GitLogListBase.ixx:3404) used to do in-process.
- Commit parse errors (-4 .. -10) are produced when the caller consumes the
  record, so they surface at the same call as before.
- **A die mid-batch keeps the records already produced.** The server marks
  the writer after each complete record. When git dies on the main thread
  during LOG_NEXT, the atexit hook truncates the writer to the last mark,
  patches `n`, sets `end = TGS_LOG_DIED`, appends the die message and sends
  that OK frame instead of FATAL. The proxy serves the queued records, then
  throws the message and marks the server DEAD: the walk stops at the same
  commit as in-process, where every commit before the die was returned and the
  next call threw. A die on an async thread sends plain FATAL (the main
  thread may be mid-append).
- **Stale cursor.** When the handle's generation is not current, the proxy
  serves what is queued, then returns `TGS_RET_SERVER_RESTARTED` (-11), with
  no round trip and no throw.
- **Order.** A second LOG_FIRST on one handle, and LOG_NEXT before a
  successful LOG_FIRST, reply ERROR.

### UPDATE_INDEX

The public equivalent of `update-index -q --refresh` (refresh() at
update-index.c:734-752, tail at 1309-1321) that cannot `exit()`:

1. `fscache_flush()`.
2. `git_attr_set_direction(GIT_ATTR_INDEX)` then `(GIT_ATTR_CHECKIN)`: the only
   public way to drop the attribute stacks.
3. `prepare_repo_settings`; `command_requires_full_index = 0`.
4. `fd = repo_hold_locked_index(r, &lk, 0)`.
5. `repo_read_index`, then `istate->updated_skipworktree = 1`, as
   cmd_update_index does (update-index.c:1114), so the post-index-change
   hook gets the same arguments as `git update-index --refresh`.
6. `has_errors = refresh_index(istate, REFRESH_QUIET, NULL, NULL, NULL)`.
7. `has_racy_timestamp` sets `SOMETHING_CHANGED`.
8. If `istate->cache_changed`:
   - `fd < 0`: roll back and reply ERROR with git's
     `unable_to_lock_message`, which starts with "Unable to create
     '<index>.lock': " and goes on with git's multi-line advice.
     The old code `exit(128)`ed (update-index.c:1310-1312), which 0001 turned
     into a throw that `RefreshGitIndex`'s `catch (...)` (Git.ixx:1203)
     returned as GFail; the proxy throws, so it still does.
   - else `write_locked_index(COMMIT_LOCK)`; failure dies ("Unable to write
     new index file", FATAL).
   Otherwise roll back.
9. `discard_index`. Otherwise the next `repo_read_index` is a no-op on a
   stale index.
10. `ret = has_errors ? 1 : 0` (update-index.c:1321).

### CHECKOUT_FILE

Order matters: `write_entry` checked the mode before creating anything.

1. `repo_get_oid(ref)`, `odb_reprepare`, `parse_tree_indirect`; pathspec +
   `read_tree` to find `path`.
2. Validate `ce_mode`: only `S_IFREG` or `S_IFLNK`. Mode 0 (path not in the
   tree) or a gitlink replies `ret = -1` and creates no file.
3. `read_blob_entry` and `convert_to_working_tree_ca`. A failure replies -1,
   still with no file.
4. Only now `xopen(outputpath, O_WRONLY | O_CREAT | O_EXCL)` and
   `write_in_full`. A write failure unlinks the file and replies -1.

A symlink entry is always written as a file holding the link text (see
behaviour changes).

## Dropped symbols and their public replacements

| symbol gitdll.c used | from | replacement |
| --- | --- | --- |
| `libgit_initialize` (DllMain) | 0001 | `wmain` + `init_git(argv)` (common-init.h:4) |
| `cleanup_chdir_notify` | 0001 | none needed: one setup per process |
| `drop_all_attr_stacks` | 0001 | `git_attr_set_direction` twice (attr.h:228), UPDATE_INDEX only |
| `cmd_log_init_tgit` | 0001 | `repo_init_revisions` + `setup_revisions` + explicit defaults (LOG_OPEN) |
| `write_entry` | 0001 | `read_blob_entry` + `convert_to_working_tree_ca` + `xopen` + `write_in_full`, mode checked first |
| `diff_flush_stat`, `check_pair_status` | 0001 | `compute_diffstat` (diff.h:582). It skips `DIFF_STATUS_UNKNOWN`, which does not occur after `diffcore_std`. |
| `rev_info.pPrivate`, `rev_info.diffstat` | 0001 | server handle struct {rev_info, argv copy, diffstat_t} |
| `display_notes_trees` | 0001 | server-owned trees: `load_notes_trees` (notes.h:322), `free_notes` (notes.h:255). gitdll.c:480's own *definition* of this symbol would still link and silently never free notes; it goes. |
| `git_atexit_dispatch`, `git_atexit_clear` | 0001 | the real `atexit` at server exit |
| `vc_exit` / `exit` macro | 0001 | stock `common_exit`; the die routine records, the server's atexit hook writes FATAL |
| `close_all` (handle tracking) | 0001 | process exit; `odb_close` after each request |
| pager stubs | 0001 | never call `setup_pager`; `GIT_PAGER=cat`; stdout NUL |
| `show_log` suppression in `log_tree_diff_flush` | 0001 | stdout NUL + `DIFF_FORMAT_NO_OUTPUT`. Stock `show_log` sets `loginfo=NULL` itself, so `m_ignore` is unchanged (log-tree.c:1219, 1255). |
| `start_command`/`start_async`/`subprocess_start` stubs | 0001 | none: subprocesses run (see behaviour changes) |
| `reset_setup` | 0002 | one setup per process |
| `reset_git_env`, `build_libgit_environment` | 0002 | `CreateProcessW(lpEnvironment)` |
| `ref_store_release_and_clear` | 0002 | `ref_store_release` (refs.h:170) + `FREE_AND_NULL(repo->refs_private)` (repository.h:82) |
| `clear_ref_decorations`, `free_decoration` | 0002 | **none**: RESTART on a second decorated LOG_OPEN when no other cursor is live, else ERROR |
| `odb_close_tgit`, `packfile_store_close_tgit` | 0002 | `odb_close` + `clear_delta_base_cache`; `odb_reprepare` (odb.h:193) before tree reads; git's own reprepare on a lookup miss |
| `is_cygwin_msys2_hack_active` | 0002 | TortoiseGit builds the env block (drop `APPDATA` for the hacks) |
| `system_prefix` (registry) | 0003 | `GIT_CONFIG_SYSTEM` in the env block from TortoiseGit |
| `git_attr_system_file` `..\` prefix | 0003 | **none**: `GIT_ATTR_NOSYSTEM=1` (regression below) |
| global `ignore_case` | v2.56 itself | client-side matcher takes `ignorecase` per call |

## What moved out of the fork (0001-0003, hunk by hunk)

### 0001 "We are a DLL, not a process" (e32f021b0c)

| hunk | gone because |
| --- | --- |
| attr.c: `drop_all_attr_stacks` exported | one process per WC; UPDATE_INDEX uses `git_attr_set_direction` |
| builtin/log.c: `cmd_log_init_tgit` | LOG_OPEN composes public calls; `cmd_log_init_finish` is not REPL-safe |
| chdir-notify.c: `cleanup_chdir_notify` | setup runs once per process |
| compat/mingw-posix.h, mingw.c: `close`/`fclose` wrappers, handle tracking, `close_all` | a dying server closes everything by exiting |
| compat/mingw.c: `libgit_initialize` | `wmain` and `init_git` do it, as for git.exe |
| compat/posix.h: unconditional `atexit` interception | atexit runs at server exit |
| diff.c: `diff_flush_stat`, `check_pair_status` exported | `compute_diffstat` is public |
| entry.c: `write_entry` exported | public composition in CHECKOUT_FILE |
| git-compat-util.h: `exit` routed to `vc_exit` | exit means exit again; the atexit hook writes FATAL |
| log-tree.c: `show_log` suppressed in `log_tree_diff_flush` | stdout is NUL |
| notes.c: `display_notes_trees` non-static | the server owns its notes trees |
| pager.c: pager disabled | `setup_pager` is never called; `GIT_PAGER=cat` |
| revision.h: `pPrivate`, `diffstat` in `rev_info` | the server's own handle struct |
| run-command.c: `start_command`/`start_async` stubbed, atexit dispatch exported | a process may spawn and exits normally |
| sub-process.c: `subprocess_start` stubbed | same |

### 0002 "One process, many repositories" (c159a9d754)

| hunk | gone because |
| --- | --- |
| compat/mingw.c, mingw-posix.h: separate libgit environment, `build_libgit_environment`, `is_cygwin_msys2_hack_active` | the environment is the process environment, set at spawn |
| decorate.c/.h: `free_decoration` | RESTART instead of clearing decorations |
| environment.c: `reset_git_env` | one repository per process |
| log-tree.c: `clear_ref_decorations` | RESTART |
| odb.c, packfile.c: `odb_close_tgit`, `packfile_store_close_tgit` | `odb_close` per request; git rediscovers packs itself |
| refs.c: `ref_store_release_and_clear` | two public calls do the same |
| setup.c: `reset_setup` | setup runs once per process |

### 0003 "Finding the user's git installation" (61ce14921a)

| hunk | gone because |
| --- | --- |
| exec-cmd.c: `system_prefix` from the `MSysGit`/`Msys2Hack` registry values | TortoiseGit passes `GIT_CONFIG_SYSTEM`; the server does not guess the git install |
| config.c: `..\` prefix for the system config | same |
| attr.c: `..\` prefix for the system gitattributes | no replacement; `GIT_ATTR_NOSYSTEM=1` |
| path.c: `APPDATA` XDG config skipped for Cygwin/Msys2 | TortoiseGit drops `APPDATA` from the server block for those users |
| compat/msvc.h: comment only | nothing to explain once the hunk is gone; stock msvc.h defines no paths |

0004 (MSVC compatibility), 0005 (features TortoiseGit has no API for) and 0006
stay. 0006 (`repo_clear` resetting `initialized`) is now unexercised: the
server never sets up a repository twice. The 0004 comment in
`contrib/buildsystems/CMakeLists.txt:244-252` still mentions the dropped 0003,
and its comment at 733-746 names `cmd_log_init_tgit`. Both are stale; neither
is edited here.

## System config (TortoiseGit side)

- **The proxy cannot know the git installation.** That knowledge is
  `CGit::CheckMsysGitDir` (Git.ixx:3069-3207). 0003 must not be re-ported into
  the client.
- **New source of truth.** `GetGitSystemConfig()` (Git.ixx:703) stops calling
  `wget_msysgit_etc`. It returns `<git root>\etc\gitconfig`. The git root is
  `ms_LastMsysGitDir` with the longest matching known suffix stripped:
  `mingw64\bin`, `mingw32\bin`, `clangarm64\bin`, `usr\bin`, `cmd`, `bin`.
  That covers Git for Windows (`cmd`, `bin`, and the `<arch>\bin` git dirs,
  whose system config is still top-level `etc`), Cygwin (`bin`) and Msys2
  (`usr\bin`). A git dir with no known suffix yields no system config file
  (and `GIT_CONFIG_NOSYSTEM=1` for the server). It must not use
  `ms_MsysGitRootDir`'s `mingw64` suffix. libgit2's search path
  (Git.ixx:3168), the `SystemConfig` registry value read by TGitCache and
  TortoiseShell (Git.ixx:3149-3153), and the settings UI all follow it
  unchanged.
- **Who sets `GIT_CONFIG_SYSTEM`.** `CheckAndInitDll` (Git.ixx:841) passes a
  copy of `g_Environment` with `GIT_CONFIG_SYSTEM=<GetGitSystemConfig()>`
  added (and `APPDATA` removed under the Cygwin/Msys2 hacks). It is not added
  to `g_Environment` itself: that block is every `git.exe` child's
  environment, including Cygwin/Msys2 builds that expect POSIX paths, and
  CheckMsysGitDir deliberately unsets it (Git.ixx:3087-3088).
- **`wget_msysgit_etc` stays exported and returns `L""`.** Never `nullptr`:
  Git.ixx:704 builds an `fs::path` from it at static-init time in every binary,
  Explorer included (failure mode 5 in CLAUDE.md). Returning `L""` is safe
  only together with the `GetGitSystemConfig` rewrite; they land in one step.
- This also fixes the existing breakage on this machine: the registry holds
  `SystemConfig = (null)/..\../etc/gitconfig`, because 0003's `system_prefix`
  strips neither `cmd` nor `libexec/git-core` from a `...\bin` path.

Implemented as above (Git.ixx `GetGitSystemConfig`, `CGit::CheckAndInitDll`).
The server's block is never empty: if `g_Environment` is, the copy takes the
process environment first, because one added variable would otherwise turn
"inherit" into "only this".

### Init failure latch (TortoiseGit side, lands with the proxy)

Implemented as `CGit::m_initFailedFor` / `m_initFailedMessage`. The unit-test
fixture (`RepositoryFixtures.ixx`) resets it together with `m_IsGitDllInited`.

`CheckAndInitDll` sets `m_IsGitDllInited` only after `git_init` succeeds, and
`ReadConfigValue`/`WriteConfigValue` swallow its throw and call it again on
every read (Git.ixx:1993-1995, ~990). Out of process each retry costs a
RETIRE wait, a spawn and a HELLO, so a settings dialog reading dozens of keys
outside a repository would spawn dozens of servers. `CGit` therefore latches
the failure: on a throw it stores `m_initFailedFor = m_CurrentDir` and the
message, and while `m_CurrentDir` is unchanged `CheckAndInitDll` rethrows the
cached message without calling `git_init`. `ForceReInitDll` clears the latch,
so the explicit retry paths (LogDataVector, blame) still retry, and so does
`RetryDllInit`, which the Log dialog's load (`BeginFetchLog`, on open and on
F5) calls instead of `CheckAndInitDll`: after the user fixes a broken config
or adds a `safe.directory`, a refresh retries rather than rethrowing the
stale message. `RetryDllInit` does not restart a healthy server, unlike
`ForceReInitDll`. Together with
the HELLO-only respawn after an INIT failure and the config slot, a failed
init costs one or two spawns per directory, not two per config read.

## Stubs, behaviour changes, regressions

**Stubs** (no public git equivalent, or no server equivalent):

- `wget_msysgit_etc`: returns `L""`. Replaced by `GetGitSystemConfig` in Git.ixx.
- `git_exit_cleanup`: no-op. `git_atexit_dispatch` was a 0001 export. Under
  pthreads `atexit` is the CRT's and runs at server exit.- Decoration reset inside `git_open_log`: no public `clear_ref_decorations`.
  ERROR (the stub behaviour) while another log cursor is live on the server;
  RESTART + replay only when none is (justified deviation, see LOG_OPEN).

**Regression: system gitattributes.** v2.56.1 + 0004-0006 has no path override
for `git_attr_system_file` (`system_path(ETC_GITATTRIBUTES)`, cached,
attr.c:874-880). The only switch is `GIT_ATTR_NOSYSTEM`. Without 0003 the
default path resolves against the root of the server's cwd drive. The server
therefore runs with `GIT_ATTR_NOSYSTEM=1`. Smuggling the file in through
`core.attributesFile` would displace the user's global attributes file.

- Git for Windows ships `etc/gitattributes` with only `diff=astextplain`
  lines. No server verb is affected by those.
- Affected: a user or admin who puts `eol`/`text`/`filter`/`binary`/`-diff`
  rules in the system file loses them in UPDATE_INDEX (default path), the
  diffstat +/- counts (default path) and CHECKOUT_FILE (only when gitdll is
  selected). libgit2 paths keep them through the search path.

**Behaviour changes:**

- **Subprocesses run.** 0001 stubbed `start_command`; now smudge and process
  filters (git-lfs) run in CHECKOUT_FILE, clean filters and fsmonitor in
  UPDATE_INDEX. git-lfs and `sh` must be on the server's PATH; CheckMsysGitDir
  already extends PATH. 0005's "skip conversion filters" still hashes an empty
  buffer for required clean filters on the stream path, so stat-dirty
  required-filter files stay "needs update" after a refresh. Nothing is
  written wrongly.
- **The post-index-change hook runs.** `write_locked_index` runs it
  (read-cache.c:3181) on every RefreshGitIndex that writes the index, with
  the same arguments as `git update-index --refresh` (UPDATE_INDEX step 5).
  It needs `sh` on PATH, like any hook.
- **Lazy fetch stays off.** `GIT_NO_LAZY_FETCH=1`: in a partial or blobless
  clone a missing object still fails, as it did when `start_command` was
  stubbed, instead of fetching from the promisor remote.
- **No terminal prompts.** `GIT_TERMINAL_PROMPT=0` and `DETACHED_PROCESS`: a
  cancelled askpass fails the operation instead of hanging the server.
- **die() kills the server.** All server state goes with it: an open log
  cursor of another thread returns -11 at its next fetch. Before, a die left
  the in-process state mostly usable. A die on a filter's async thread now
  ends the server too, not only that thread.
- **`git_close_log`'s `releaseRevisions` is ignored.** The server always calls
  `release_revisions`; a die no longer leaves half-built state behind.
- **`GIT_FILE` is per `GIT_DIFF` handle**, not the global
  `diff_queued_diff`. Callers already hold the lock from `do_diff` to
  `diff_flush`, so nothing observable changes.
- **`git_get_config` truncates** a value longer than the buffer. Before,
  `strncpy_s` invoked the CRT invalid-parameter handler (gitdll.c:841).
- **`git_check_excluded_1` honours `ignorecase` per call** and no longer
  writes a git global, which was a data race (gitdll.c:713; that line does not
  compile on v2.56 anyway).
- **Reflog callbacks run after the whole reflog is read**, outside the proxy
  mutex. Stopping at the first non-zero return is preserved.
- **`git_init` no longer moves the process cwd** (see "cwd and prefix").
- **`core.symlinks=true` in CHECKOUT_FILE.** The old `write_entry` created a
  symlink at `outputpath`; the composition writes the link text into a
  regular file. Callers use the output as a file to diff or open, which a
  dangling or directory symlink would break anyway.
- **Config reads before any `git_init`** have no `GIT_CONFIG_SYSTEM` (the
  block comes from `CheckAndInitDll`), so they skip the system file. Every
  current caller calls `CheckAndInitDll` first, which saves the block even
  when it fails.
- **Cost.** One process spawn per `git_init`, which runs on WC change,
  `ForceReInitDll` (each LogDataVector load, blame; deferred, not repeated,
  while a walk is live) and after a failed init only once per directory
  (latch) plus once per Log dialog load or refresh (`RetryDllInit`). A log
  walk is one round trip per batch.
- **Concurrent walks** in one process still share the server's object pool, as
  they shared the in-process one. A second `git_open_log` clears the object
  flags of a running walk, as before. Not made an error, because the 17 dead
  `catch (const char*)` sites would turn it into `std::terminate`.

## Error contract

- **Unchanged for callers:** failures throw `std::exception{message}`
  (MSVC's `const char*` constructor, as die.cpp:44-122 does today). Return
  codes are as documented in the caller map and unchanged, plus
  `TGS_RET_SERVER_RESTARTED` (-11) for a stale `GIT_LOG`.
- ERROR: throw; the server lives. Used where the old code died for argument
  reasons (SET_CONFIG LOCAL without repo, SYSTEM), for a bad handle, a wrong
  hash size, a verb before INIT, leftover log arguments, index lock
  contention in UPDATE_INDEX, a second decorated LOG_OPEN with another cursor
  live, and an oversized response.
- **FATAL, and who writes it.**
  1. The die routine (`set_die_routine`, git-compat-util.h:482), installed
     once after the async priming (Lifecycle, server main), formats the
     message into a static buffer. The first caller (claimed with
     `InterlockedCompareExchange`) stashes it together with `in_async()`
     (run-command.h:389); every caller then calls `exit(128)`, on whatever
     thread it is.
  2. `exit` runs atexit handlers LIFO: git's `remove_tempfiles_on_exit`
     (removes `index.lock`, `config.lock`) and `cleanup_children_on_exit`
     first, the server's hook last.
  3. The hook writes the terminal frame only if a request is in flight and it
     wins the "terminal frame" claim (`InterlockedCompareExchange`; the main
     thread claims the same flag before writing an OK or ERROR, and the loser
     never writes). It writes the LOG_NEXT `TGS_LOG_DIED` frame when the die
     was on the main thread during LOG_NEXT, otherwise FATAL with the stashed
     message, otherwise (git called `exit()` directly) FATAL "git server
     exited during <verb>". A failed write is ignored.
  So the proxy sees FATAL only after the dying server released its locks, and
  RETIRE covers the rest of its exit.
- `die_async` is never reached: it is installed by the priming call and
  replaced at once. A `die()` on an async filter thread reaches the server's
  routine, which exits the process where `die_async` would only have ended
  the thread. Deliberate: the server cannot reach `die_async`'s private thread
  state, and its message is now captured rather than lost to the NUL stderr.
- No complete frame, then EOF or process exit: "git server exited
  unexpectedly (exit code N)", handled like FATAL. This covers `BUG()` and
  `abort()`, which skip atexit, and a server killed from outside.
- `set_error_routine` and `set_warn_routine` (git-compat-util.h:484, 486) call
  `OutputDebugStringA` in the server, prefixed `[tgit-gitserver <pid>]`. There
  are no non-fatal frames; the proxy's read loop stays one frame per request.
- `git_init` outside a repository throws git's own message from the dying
  `setup_git_directory` (FATAL during HELLO): "not a git repository ...",
  "detected dubious ownership ... safe.directory ...", "cannot use bare
  repository ...", or the mount-point text.
- **Locks.** The server never runs `TerminateProcess` on itself. The proxy
  uses it only in RETIRE, on a server it has already closed or seen die,
  after `TGS_QUIT_TIMEOUT_MS` - or after `TGS_ORPHAN_GRACE_MS` when the
  channel was poisoned mid-request, because that server is busy by
  definition. A server killed there mid-write can leave `index.lock` behind:
  one whose verb outlasts the grace, or one that does not exit within
  `TGS_QUIT_TIMEOUT_MS` after an ordinary close. The bound trades that rare
  case against a UI hung behind the proxy mutex.
  The parent watch exits through `exit(128)`, so lock cleanup runs.

Tests that pin this: BrokenConfig (`git_init` throws on a bad `push.default`),
StoreUninitializedRepositoryConfig (`git_init` and LOCAL `set_config` throw
outside a repo), ReadConfigValue (config is read after a swallowed init
failure), Mailmap (to be extended with an email containing `_`, which sorts
differently under an upper-case fold).

## Threading

- **Callers mostly serialize already.** `g_Git.m_critGitDllSec` (Git.ixx:766)
  is held around most gitdll calls, and the log thread locks and unlocks it
  by hand. Some sites call without it: LogDataVector.cpp:149, 169-170, 203,
  238-239; GitMailmap.ixx:34, 39, 73, 91; Git.ixx:913; InaccessibleCommand.cpp:33;
  and every exclude verb.
- **The proxy serializes itself with a Win32 mutex** (`CreateMutexW`, unnamed),
  not `std::mutex`. It is held for each request/response round trip,
  including any deferred RELEASE, respawn, RETIRE and replay it triggers. The
  unlocked call sites are therefore safe. Workers that make git calls are
  killed with `TerminateThread` (CommitDlg.cpp:1694, SyncDlg.cpp:1515,
  ProgressDlg.ixx:846); a `std::mutex` owned by a killed thread is never
  released and every later gitdll call would deadlock. The Win32 mutex reports
  `WAIT_ABANDONED` instead, and that caller poisons the channel (below) and
  proceeds. A Win32 mutex is recursive; the proxy records the owner thread and
  treats re-entry as a bug (no callback runs under it, so none occurs).
- **Poisoning.** A scope guard in the round trip: unless the complete
  terminal frame was read, it closes both proxy pipe ends and marks the slot
  DEAD (keeping the process handle for RETIRE). That covers `bad_alloc` on a
  large frame, a decode failure, any exception in the reader, a `seq`
  mismatch, and, via `WAIT_ABANDONED`, a killed owner. The server's next
  `WriteFile` fails and it exits quietly after finishing its verb, and a
  stale response can never be read as the answer to the next request. A
  slot poisoned by `WAIT_ABANDONED` with a request in flight is marked busy,
  and its RETIRE waits `TGS_ORPHAN_GRACE_MS` for that exit before
  `TerminateProcess`, so a verb that finishes within the grace leaves no lock
  behind (see "Locks" for the bound).
- **The release queue has its own lock.** `git_close_log`/`git_close_diff`
  push {generation, id} under an `SRWLOCK` that is never held across I/O and
  never taken together with the round-trip mutex's I/O. So `~CGit` closing
  `m_GitDiff` during the EXE's static destruction (inside `exit()`, with
  worker threads still alive) never waits behind another thread's LOG_NEXT
  or UPDATE_INDEX.
- **No callback runs under the proxy mutex.** Reflog callbacks run after the
  reply is decoded. `author2_cb` runs on client-side mailmap data with no
  lock. Neither re-enters gitdll today.
- **Exclude lists take no lock.** They are client data owned by the caller, as
  before.
- **Memory handed to callers** (`git_get_notes`) is allocated with the CRT
  `malloc`, so the caller's `free` matches (both sides /MD or /MDd).

## Build wiring (for the implementation step)

- `ext\gitserver\CMakeLists.txt`: `add_executable(tgit-gitserver)`, C only. It
  links the full path of `libgit.lib` (so a rebuilt port relinks), `ZLIB::ZLIB`,
  `ws2_32`, `ntdll`. Include dirs: the five `tgit-libgit/compat/*` dirs only;
  this header is included by relative path (`../gitdll/gitserver_protocol.h`),
  so `ext\gitdll` and its `version.h` stay off the server's include path. Never
  the `tgit-libgit` root either, whose `version.h` would shadow ours.
  `tgit-libgit-defines.h` comes first in every TU.
- Link options as git's programs (contrib/buildsystems/CMakeLists.txt:798):
  `/IGNORE:4217 /IGNORE:4049 /ENTRY:wmainCRTStartup /SUBSYSTEM:CONSOLE
  invalidcontinue.obj`. `/ENTRY` is load-bearing: without it the linker picks
  `mainCRTStartup` and skips mingw.c's `wmain`. `main` must be exactly
  `int main(int argc, const char **argv)` (compat/mingw.h:270).
  `/SUBSYSTEM:CONSOLE` is fine with `DETACHED_PROCESS`: no console is created.
- The server must not pull objects that need the symbols libgit.lib leaves
  unresolved (`load_builtin_commands`, `fsmonitor_batch__*`,
  `fsmonitor_publish`, `get_version_info`); see the port's portfile header.
  If one is pulled in, the server stubs it, and the doc lists it. (The first
  link pulled none of them: no stubs exist.)
- Root: `add_subdirectory(ext/gitserver)` right before `ext/gitdll` (so before
  the TGitUnitTests collection). `ext\gitdll\CMakeLists.txt` owns
  `add_dependencies(gitdll tgit-gitserver)`.
- gitdll drops `libgit`, `ZLIB::ZLIB` and the compat include dirs, and adds
  `/EHc-` (open question 5).
- WiX: `tgit-gitserver.exe` joins component `C__gitlibs`
  (StructureFragment.wxi:275-288).

## Open questions

1. **In-process exclude matching.** The proxy cannot link libgit (its `wmain`
   needs a `main`; that was 0001's job). Options: (a) a C++ reimplementation in
   the proxy of `wildmatch` plus dir.c's `parse_path_pattern`,
   `match_basename`, `match_pathname` and last-match-wins list walk, tested
   against git's t3070 wildmatch vectors; (b) the port builds a second small
   static lib from `wildmatch.c` + `ctype.c` (no fork patch, but a portfile
   change). Not a stub candidate: a stub disables ignore matching in every
   overlay. Recommendation: (a).
2. *Implemented, pending the user's decision on the ABI.* **Tests deleting
   working copies.** A live server holds its cwd and may hold files in the
   WC, so `RemoveDirectory` fails until it exits (every gitdll-backed fixture
   left its `tgit-tests-<pid>-<n>` root behind). One additive export,
   `git_server_stop(void)` (QUIT, RETIRE, slot DEAD with no process, lazy
   respawn on the next verb; never throws), is called from
   `RepositoryFixtures` TearDown. No existing export changes. It is its own
   commit so it can be dropped if the ABI should not widen. Not addressed:
   TortoiseGit's own remove/rename of a working copy its server is bound to;
   those paths would call it the same way. A full run still leaves 7 roots
   (was 37): 5 come from the standalone `libgit.*` tests (reproduced with
   `--gtest_filter=libgit.*`), which leave the test process's cwd inside
   their temp dir and do not stop their server; the cause of the other 2 is
   not established. (The config slot runs in the exe's directory and pins no
   WC.)
3. *Resolved.* Verbs before any `git_init`: config verbs go to the config
   slot (as in-process, they saw no local config then);
   `git_default_notes_ref` never throws ("Which server answers"); repo verbs
   throw "git_init was not called". No implicit WC spawn.
4. *Resolved, landed with the proxy:* all 17 are `catch (const std::exception&)`.
   **The 17 dead `catch (const char*)` sites lands with the proxy**
   (LogDataVector.cpp, GitLogListBase.ixx, TortoiseGitBlame*,
   LogListBlameAction.cpp, TortoiseProcApp.cpp, InaccessibleCommand.cpp).
   A lost cursor no longer throws (-11), but a real die during a walk still
   throws `std::exception`, which escapes LogThread with `m_critGitDllSec`
   held by its manual `lock()` (GitLogListBase.ixx:3387) and ends in
   `std::terminate`. These become `catch (const std::exception&)` in the
   same step as the proxy; not optional.
5. *Half resolved.* gitdll itself now compiles with `/EHc-`: under `/EHsc`
   a throw from `git_init` skipped the round-trip lock's destructor (no unwind
   code in an `extern "C"` function), and the next call failed as re-entrant
   (the unit tests' BrokenConfig then Mailmap aborted). Consumers still use
   `/EHsc`; an optimized build may drop cleanups or handlers around a gitdll
   call it believes cannot throw.
   **`extern "C"` and `/EHsc`.** The proxy throws from `extern "C"` functions.
   Under `/EHsc` callers may assume those never throw. This is the same as
   today's die.cpp; not changed here, but worth a look (`/EHs` for consumers).
6. **`GetGitSystemConfig` source.** Computed from `ms_LastMsysGitDir` by
   suffix stripping (above), or delegated to `git var GIT_CONFIG_SYSTEM` once
   in TortoiseProc and cached in the registry. The first needs no spawn at
   static init; the second is exact but returns POSIX paths for Cygwin/Msys2.
7. **The NUL stderr loses git's non-fatal diagnostics** (warnings from
   filters and children; the server's own error/warn go to
   `OutputDebugStringA`). Die messages, including those from async threads,
   are now captured by the die routine. An option is for the proxy to hand the
   server a delete-on-close temp file as stderr, note its size before each
   request, and read the tail when a server dies without a frame. That would
   also give a debug log.
8. **COMMIT frees commits a live walk may still need.** It frees like
   `git_free_commit` did, including on commits an active walk parsed, as
   gitdll did. Freeing only what COMMIT itself parsed would protect a live walk.
   But a commit left parsed by a finished path-limited walk would then keep its
   simplified parents until the next LOG_OPEN. A middle ground is to apply
   the narrower rule only while a log handle is live.

## Design review

Review of the first frozen draft, 2026-11-15. Each issue is accepted (A),
partly accepted (P) or rejected (R), with the reason.

1. A - Stale cursor returns -11 from `firstcommit`/`nextcommit`, never throws; the estimate is client-side so it cannot go stale; open question 4 promoted to "lands with the proxy".
2. A - The die routine only records and exits; the server's first-registered atexit hook writes FATAL after git's lock and child cleanup; the proxy keeps the handle and RETIREs it before any spawn.
3. A - One no-op `start_async`/`finish_async` at startup fixes `die_async`'s install time; `set_die_routine` once; first-message and terminal-frame claims are interlocked.
4. A - One RAII pending-io guard: `CancelIoEx` + `GetOverlappedResult(TRUE)` on every exit with I/O pending.
5. A - Round-trip scope guard poisons the channel unless the terminal frame was read; Win32 mutex with `WAIT_ABANDONED`; `seq` added to the frame header.
6. A - Parent handle (`TGS_ARG_PARENT`) and watcher: idle exits 0, busy gets `TGS_ORPHAN_GRACE_MS` then `exit(128)`; `KILL_ON_JOB_CLOSE` rejected with the reason recorded; failed response write exits quietly.
7. A - `DETACHED_PROCESS` replaces `CREATE_NO_WINDOW` (the mandated flag was wrong) and `GIT_TERMINAL_PROMPT=0` joins the knobs.
8. A - `CGit` latches a failed init per `m_CurrentDir` (`ForceReInitDll` clears it), and after an INIT failure the respawn is HELLO-only and stays alive for config.
9. A - Release queue entries carry their generation and are dropped across generations; the queue is cleared on spawn; handle ids are seeded from `git_rand()`.
10. P - The config-only `TGS_SETUP_NONE` server runs in the exe's directory and a failed respawn latches the slot as FAILED; but GET_CONFIG goes to it only when the WC slot cannot answer, because a healthy WC server must still see local config.
11. A - RESTART only when no other cursor is live on the generation (`may_restart`), else ERROR; recorded as an explicit, justified deviation from the stub rule.
12. A - After process exit, read only what `PeekNamedPipe` reports; an incomplete frame is no frame.
13. A - `WaitForSingleObject(hProcess, 0)` before each request; resend once only when zero bytes of the request were written, which the issue's "write failed" needs to be exact for multi-buffer requests.
14. A - The release queue uses its own `SRWLOCK`, never the round-trip mutex.
15. A - An oversized response replies ERROR and the server lives; the cap is raised to 256 MiB.
16. A - Owner-only pipe DACL, failed `CreateFileW` = spawn failure, `GetFileType` check on the server, broken-pipe errors on the request handle = EOF.
17. A - `git_init` deep-copies the block (from `GetEnvironmentStringsW()` for `nullptr`) and respawns use only the copy.
18. A - GET_CONFIG reads the system file only when `git_config_system()`; the knob's description now covers it.
19. A - `GIT_NO_LAZY_FETCH=1` added and listed under behaviour changes.
20. A - `no_free = 1` for the whole walk, `no_free = 0` before RELEASE frees, both in LOG_OPEN/RELEASE.
21. A - DISCOVER calls the dying `setup_git_directory()`, so git's exact message (safe.directory included) reaches `git_init`; `nongit_reason` is dropped.
22. A - Comparator pinned as ASCII-only lower-case fold over unsigned bytes (`tgs_namemap_cmp` in the header), with the Mailmap test extended by an `_` email.
23. A - Lock contention with a changed index replies ERROR; a failed write dies; `ret = refresh_index() ? 1 : 0`; write only when `cache_changed`, as cmd_update_index does.
24. A - The post-index-change hook is listed and `updated_skipworktree = 1` is set after `repo_read_index`.
25. A - DEFAULT_NOTES_REF works without INIT, falls back client-side and never throws; it is cached only after INIT.
26. P - Recorded as a behaviour change and respawns now start at the worktree root (matching the old prefix sequence), but the proxy does not reproduce the process-wide chdir, since the callers already chdir to the WC root first.
27. A - A main-thread die mid-LOG_NEXT sends the complete records with `end = TGS_LOG_DIED` and the message; async-thread dies still send FATAL because the main thread may be mid-append.
28. A - CHECKOUT_FILE validates the mode and reads/converts before `xopen`; the `core.symlinks` difference is listed.
29. A - `oldname` is `str?` with NULL meaning "same as newname", and writer failure replies ERROR (same answer as 15).
30. A - `str` is opaque bytes, never validated or transcoded.
31. A - `set_default_decoration_filter` is ported in full, including `log.initialDecorationSet=all`.
32. A - The client passes the request's ref as `refname` and fills `GIT_OBJECT_OID` with the zero-padded hash and `algo` 1/2.
33. A - The client parser uses `_strtoui64` for the timestamp and `strtol` for the time zone, as gitdll's `parse_timestamp` did.
34. A - The git root is found by stripping the longest known suffix; open question 6 keeps `git var` as the alternative.
35. A - IGNORED records get the server-side free and a non-null client `m_pGitCommit` with zero `m_hash`; LOG_ESTIMATE is dropped and the estimate always comes from LOG_FIRST.
