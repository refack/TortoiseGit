# cl-shim.ps1 - a wrapper around cl.exe and clang-cl: SARIF injection and logging.
#
# Runs the compiler with the argv it was handed, plus flags the build system
# never sees, so every translation unit leaves <object>.sarif beside its object
# file for collate-sarif.ps1 to fold:
#   cl.exe    -experimental:log<object>.sarif - MSVC writes the file itself.
#   clang-cl  -clang:-fdiagnostics-format=sarif - clang writes SARIF to stderr
#             *instead of* its text diagnostics. This script writes the file,
#             reshaped to MSVC's layout so collate-sarif.jq has one dialect to
#             read (see ConvertTo-MsvcShape), and prints the results back to
#             the console as file(line,col): lines, so the build log stays
#             readable and CLion keeps its clickable errors.
# Doing this here rather than in CMake keeps the flags out of the codemodel
# CLion probes with, out of compile_commands.json, and out of every
# CMakeLists.txt - the diagnostics pipeline is a preset decision
# (CMAKE_<LANG>_COMPILER_LAUNCHER, CMAKE_MAKE_PROGRAM) and the project
# description stays clean of it.
#
# It also writes the complete output to a timestamped file, and passes
# everything EXCEPT the lines naming the MSVC system include directory through
# to stdout. The build stays readable; the full /showIncludes trail stays on
# disk.
#
# Usage, either shape:
#   cl-shim.ps1 <cl args...>                 - resolves cl.exe from PATH
#   cl-shim.ps1 <path\to\cl.exe> <args...>   - uses the compiler it is given
# The second shape is what CMAKE_<LANG>_COMPILER_LAUNCHER produces: CMake
# prefixes the launcher to the compiler command, so argv[0] is the compiler it
# resolved. Preferring that one over PATH matters - PATH may hold a different
# host/target architecture than the one CMake configured with.
#
# Environment:
#   CL_SHIM_LOGDIR    where logs go            (default: <this dir>\.cl-logs)
#   CL_SHIM_FILTER    substring to suppress    (default: the MSVC include dir)
#   CL_SHIM_NOFILTER  set to anything to pass the output through untouched
#   CL_SHIM_NOSARIF   set to anything to skip the SARIF injection (both compilers)
#
# Note on CL_SHIM_NOFILTER: under Ninja, CMake compiles with /showIncludes and
# ninja parses those very lines out of this script's stdout to build its header
# dependency database (deps = msvc). Suppressing them here also removes them
# from ninja's dependencies - which is harmless for system headers, since the
# toolset does not change under you, but it does mean ninja will not rebuild if
# you edit a header under the MSVC include directory. Set CL_SHIM_NOFILTER=1
# for a build whose dependencies must be exact.

#Requires -Version 7

# A non-zero exit from cl is data, not a PowerShell error. Without these two
# lines PowerShell 7.3+ turns the first failed compile into a terminating
# exception, and the build system sees the shim die instead of the compiler's
# diagnostics and exit code.
$ErrorActionPreference = 'Continue'
$PSNativeCommandUseErrorActionPreference = $false

# No param() block, deliberately, and no $args either. Both are unusable here.
#
# This script is invoked as `pwsh -File cl-shim.ps1 <the compiler's argv>`, and
# that argv contains tokens of the form -IE:\some\path. PowerShell reads
# -Name:Value as a named parameter with an inline value, so `-IE:\3party\x`
# reaches $args as the bare string `\3party\x` - the `-I` is taken for a
# parameter named IE and silently dropped. CMake emits every include directory
# in exactly that shape, so this is not a corner case: it turns each -I into a
# stray source file and the compile fails with D9024 and C1083.
#
# [Environment]::GetCommandLineArgs() returns the argv Windows itself produced
# for this process, before PowerShell's parameter binder saw any of it, so the
# tokens come back verbatim. Everything up to and including the script path
# belongs to pwsh; the rest is the compiler's.
#
# A declared param() block would be the same trap from the other direction, and
# configuration therefore arrives through the environment instead.

$filter = if ($env:CL_SHIM_FILTER) { $env:CL_SHIM_FILTER }
          else { 'C:\bin\dev\Microsoft\2026Community\VC\Tools\MSVC\14.51.36231\include\' }
if ($env:CL_SHIM_NOFILTER) { $filter = $null }

$logDir = if ($env:CL_SHIM_LOGDIR) { $env:CL_SHIM_LOGDIR } else { Join-Path $PSScriptRoot '.cl-logs' }

$raw = [System.Environment]::GetCommandLineArgs()
$fileAt = [System.Array]::FindIndex([string[]]$raw, [Predicate[string]] { param($a) $a -ieq '-File' })
$argv = if ($fileAt -ge 0 -and $raw.Length -gt ($fileAt + 2)) { @($raw[($fileAt + 2)..($raw.Length - 1)]) } else { @() }

# Any cl-flavoured driver counts, clang-cl included: a launcher must run the
# compiler CMake chose, never substitute another from PATH. The PATH fallback
# exists only for the bare "cl-shim.ps1 <args>" shape.
if ($argv.Count -gt 0 -and $argv[0] -match '(^|[\\/])(clang-)?cl(\.exe)?$')
{
	$cl   = $argv[0]
	$argv = @($argv | Select-Object -Skip 1)
}
else
{
	$cl = Get-Command 'cl.exe' -CommandType Application -ErrorAction SilentlyContinue |
		Select-Object -First 1 -ExpandProperty Source
}

if (-not $cl)
{
	# 9009 is cmd.exe's "command not found", which is what a missing compiler
	# would have produced without this shim in the way.
	Write-Host 'cl-shim: no compiler argument and no cl.exe on PATH'
	exit 9009
}

# SARIF injection. The log is named after the primary output so the collator
# can pair the two and drop logs whose object is gone. CMake's Ninja rules put
# /Fo<obj> for object compiles and "-ifcOutput <bmi>" for MSVC's BMI-only
# compiles of synthetic module targets; a command with neither (dependency
# scanning, preprocessing probes) is passed through untouched.
$isMsvc  = $cl -match '(^|[\\/])cl(\.exe)?$'
$isClang = $cl -match '(^|[\\/])clang-cl(\.exe)?$'

$out = $null
$fo = $argv | Where-Object { $_ -match '^[-/]Fo(.+)$' } | Select-Object -Last 1
if ($fo) { $out = $fo.Substring(3).Trim('"') }
else
{
	$i = [System.Array]::IndexOf([string[]]$argv, '-ifcOutput')
	if ($i -ge 0 -and $i + 1 -lt $argv.Count) { $out = $argv[$i + 1].Trim('"') }
}

# MSVC: the glued spelling is deliberate - one token, so any tool that does see
# the command line treats it as one unknown option rather than as an option
# plus a stray source file.
if (-not $env:CL_SHIM_NOSARIF -and $isMsvc -and $out -and -not ($argv -match '^[-/]experimental:log'))
{
	$argv += "-experimental:log$out.sarif"
}

# clang-cl: the flags go in front of "--", never after it. CMake's clang-cl
# rules end in "-c -- $in", and everything after "--" is a source file, so an
# appended flag would become a second input (and "cannot specify /Fo when
# compiling multiple source files"). -Wno-sarif-format-unstable drops the
# driver's one-line warning that would otherwise precede the JSON every time.
$clangSarif = $null
if (-not $env:CL_SHIM_NOSARIF -and $isClang -and $out -and -not ($argv -match 'fdiagnostics-format'))
{
	$clangSarif = "$out.sarif"
	$flags = @('-clang:-fdiagnostics-format=sarif', '-Wno-sarif-format-unstable')
	$dd = [System.Array]::IndexOf([string[]]$argv, '--')
	$argv = if ($dd -ge 0) { @($argv | Select-Object -First $dd) + $flags + @($argv | Select-Object -Skip $dd) }
	        else { $argv + $flags }
}

# Name the log after the translation unit so the directory is navigable. The
# PID keeps parallel jobs apart - each cl invocation is its own pwsh process -
# and the millisecond stamp covers PID reuse.
$tu    = $argv | Where-Object { $_ -match '\.(c|cc|cpp|cxx|ixx|cppm)$' } | Select-Object -Last 1
$tag   = if ($tu) { [System.IO.Path]::GetFileName($tu) } else { 'no-tu' }
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss.fff'

[void][System.IO.Directory]::CreateDirectory($logDir)
$log = Join-Path $logDir "$stamp-$PID-$tag.log"

Set-Content -Path $log -Encoding utf8 -Value @(
	"# $stamp  pid $PID"
	"# cwd: $((Get-Location).Path)"
	"# cmd: $cl $($argv -join ' ')"
	''
)

# IndexOf with OrdinalIgnoreCase rather than -like: a -like pattern would treat
# [ and ] in a user-supplied CL_SHIM_FILTER as character classes, and cl echoes
# include paths in whatever case it resolved them, which need not match the
# case in INCLUDE.
function Test-ShownLine([string] $line)
{
	return -not $filter `
		-or -not $line.StartsWith('Note: including file:') `
		-or $line.IndexOf($filter, [System.StringComparison]::OrdinalIgnoreCase) -lt 0
}


# =============================================================================
# clang-cl SARIF -> MSVC's layout
# =============================================================================
#
# collate-sarif.jq was written against MSVC's logs, and the two compilers lay
# out the same information differently:
#
#   MSVC   one result per diagnostic; its notes ride along as relatedLocations,
#          the template instantiation stack under a heading note ("the template
#          instantiation context (the oldest one first) is") with the frames
#          one level deeper, oldest first. analysisTarget names the TU.
#   clang  every note is a result of its own (level "note") following the
#          diagnostic it belongs to; stack frames are notes too, newest first;
#          no analysisTarget. And clang prints a stack only when it differs
#          from the last one printed, so a follow-up error in the same
#          instantiation carries no frames at all.
#
# The jq leans on exactly that structure: a result reported in a foreign
# header (<format>, gtest.h) is pointed back at the newest in-tree frame, or
# failing that at the TU. Rewriting clang's log into MSVC's shape here, once
# per TU, keeps the collator single-dialect.

# Notes that are stack frames, by the wording clang gives every one of them.
# Two stacks, with different printing rules:
#   instantiation  template instantiation, constraint checking, deduction.
#                  Printed only when it differs from the last one printed.
#   call           constexpr evaluation ("in call to"). Printed with every
#                  diagnostic it applies to, so it is never inherited.
# Everything else ("declared here", "because ... evaluated to false") is an
# ordinary note.
$ClangInstantiationFrame = '^(in instantiation of |while |during |in evaluation of )'
$ClangCallFrame          = '^in call to '
# MSVC's heading for the stack; collate-sarif.jq's is_context matches this text.
$MsvcContext = 'the template instantiation context (the oldest one first) is'

function Get-PhysicalLocation($result)
{
	if ($result.locations -and $result.locations.Count -gt 0) { return $result.locations[0].physicalLocation }
	return $null
}

# A note result as one of MSVC's relatedLocations entries. nestingLevel is
# omitted at depth 0, as MSVC omits it.
function ConvertTo-RelatedLocation($note, [int] $level)
{
	$related = [ordered]@{}
	$at = Get-PhysicalLocation $note
	if ($at) { $related.physicalLocation = $at }
	$related.message = $note.message
	if ($level -gt 0) { $related.properties = [ordered]@{ nestingLevel = $level } }
	return $related
}

function ConvertTo-MsvcShape($sarif, [string] $tuUri)
{
	foreach ($run in @($sarif.runs))
	{
		# Pass 1: each diagnostic with the notes that follow it. A note with
		# nothing before it stays a result of its own.
		$groups = [System.Collections.Generic.List[object]]::new()
		foreach ($r in @($run.results))
		{
			if ($r.level -eq 'note' -and $groups.Count -gt 0)
			{
				$g = $groups[$groups.Count - 1]
				$text = [string]$r.message.text
				if     ($text -match $ClangInstantiationFrame) { $g.Instantiation.Add($r) }
				elseif ($text -match $ClangCallFrame)          { $g.Calls.Add($r) }
				else                                           { $g.Notes.Add($r) }
				continue
			}
			$groups.Add([pscustomobject]@{
				Result        = $r
				Instantiation = [System.Collections.Generic.List[object]]::new()
				Calls         = [System.Collections.Generic.List[object]]::new()
				Notes         = [System.Collections.Generic.List[object]]::new()
			})
		}

		# Pass 2: fold the notes in. Both stacks go under the one heading, oldest
		# first: the instantiation (outermost template first), then the constexpr
		# calls made inside its innermost frame. That keeps the jq's "newest
		# in-tree frame" the line nearest the failure.
		#
		# A diagnostic without an instantiation stack of its own inherits the
		# previous one - clang's "same stack as last time" - only when both are
		# reported in the same file and that file is not the TU. Inheriting is
		# for follow-up errors deep in a foreign header (<format>:2815 after
		# <format>:2814), which the jq can only send home through a stack; a
		# result in the TU is home already, and consecutive unrelated
		# diagnostics there are the common case.
		$results = [System.Collections.Generic.List[object]]::new()
		$inherited = @()
		$prevUri   = $null
		foreach ($g in $groups)
		{
			$uri = (Get-PhysicalLocation $g.Result).artifactLocation.uri
			if ($g.Instantiation.Count -gt 0)
			{
				$inherited = @(for ($i = $g.Instantiation.Count - 1; $i -ge 0; $i--) { ConvertTo-RelatedLocation $g.Instantiation[$i] 1 })
			}
			elseif (-not $uri -or $uri -ne $prevUri -or $uri -eq $tuUri)
			{
				$inherited = @()
			}
			$prevUri = $uri
			$stack = @($inherited) + @(for ($i = $g.Calls.Count - 1; $i -ge 0; $i--) { ConvertTo-RelatedLocation $g.Calls[$i] 1 })

			# clang's own relatedLocations are the include/import chain - text
			# mode's "In file included from x:2:" - and carry no message. MSVC has
			# no counterpart; they are kept, first as in clang's text, and labelled
			# so the collator's flow shows a step rather than a blank line.
			$related = [System.Collections.Generic.List[object]]::new()
			foreach ($x in @($g.Result.relatedLocations))
			{
				if (-not $x) { continue }
				if (-not $x.message) { $x.message = [ordered]@{ text = 'included or imported from here' } }
				$related.Add($x)
			}
			if ($stack.Count -gt 0)
			{
				$related.Add([ordered]@{ message = [ordered]@{ text = $MsvcContext } })
				foreach ($frame in $stack) { $related.Add($frame) }
			}
			foreach ($n in $g.Notes) { $related.Add((ConvertTo-RelatedLocation $n 0)) }

			$r = $g.Result
			if ($related.Count -gt 0) { $r.relatedLocations = $related }
			if ($tuUri -and -not $r.analysisTarget) { $r.analysisTarget = [ordered]@{ uri = $tuUri } }
			$results.Add($r)
		}
		$run.results = $results
	}
}

# One result as clang-cl's own text diagnostic would have put it -
# path(line,col): level: message - which is the shape CLion makes clickable.
# The rule id stands in for the [-Wflag] suffix the SARIF form does not carry.
function Format-ClangResult($result)
{
	$text = "$($result.level): $($result.message.text)"
	if ($result.level -ne 'note' -and $result.ruleId) { $text += " [$($result.ruleId)]" }
	$at = Get-PhysicalLocation $result
	if ($at -and $at.artifactLocation.uri)
	{
		$path = try { ([System.Uri] $at.artifactLocation.uri).LocalPath } catch { $at.artifactLocation.uri }
		$line = $at.region.startLine
		$col  = $at.region.startColumn
		$text = if ($line -and $col) { "${path}(${line},${col}): $text" }
		        elseif ($line)       { "${path}(${line}): $text" }
		        else                 { "${path}: $text" }
	}
	return $text
}


# =============================================================================
# Run
# =============================================================================

if (-not $clangSarif)
{
	& $cl @argv 2>&1 |
		Tee-Object -FilePath $log -Append |
		Where-Object { Test-ShownLine ([string]$_) }

	# $LASTEXITCODE is still cl's own: every downstream stage of that pipeline is
	# a cmdlet, not a native command, so nothing overwrote it. Propagating it is
	# what keeps a failed compile a failed build step.
	exit ([int]$LASTEXITCODE)
}

# clang-cl with SARIF. The two streams are read apart and decoded as UTF-8
# explicitly: stderr is now data, not text for a console, and PowerShell's own
# native-command decoding follows the console code page - which a process
# started by ninja under CLion may not even have.
$utf8 = [System.Text.UTF8Encoding]::new($false)
$psi = [System.Diagnostics.ProcessStartInfo]::new($cl)
foreach ($a in $argv) { $psi.ArgumentList.Add($a) }
$psi.UseShellExecute        = $false
$psi.RedirectStandardOutput = $true
$psi.RedirectStandardError  = $true
$psi.StandardOutputEncoding = $utf8
$psi.StandardErrorEncoding  = $utf8

$proc    = [System.Diagnostics.Process]::Start($psi)
$errTask = $proc.StandardError.ReadToEndAsync()   # both pipes drain at once, or a full one deadlocks
$stdout  = $proc.StandardOutput.ReadToEnd()
$proc.WaitForExit()
$stderr  = $errTask.GetAwaiter().GetResult()
$exit    = $proc.ExitCode

Add-Content -Path $log -Encoding utf8 -Value $stdout, $stderr

foreach ($line in ($stdout -split '\r?\n')) { if ($line -and (Test-ShownLine $line)) { $line } }

$sarifPath = [System.IO.Path]::GetFullPath($clangSarif, (Get-Location).Path)

# The JSON is the block from a line opening with "{" to the last line closing
# with "}"; around it clang may still print plain text - "2 errors generated.",
# or a crash backtrace with no JSON at all.
$json  = [regex]::Match($stderr, '(?ms)^\{.*\}\r?$')
$sarif = $null
if ($json.Success)
{
	try { $sarif = ConvertFrom-Json -InputObject $json.Value -AsHashtable -Depth 200 } catch { $sarif = $null }
}

if ($null -eq $sarif)
{
	# Nothing to reshape: show stderr as it came, and remove the previous log
	# rather than let it describe a compile that no longer happened that way.
	foreach ($line in ($stderr -split '\r?\n')) { if ($line) { $line } }
	Remove-Item -LiteralPath $sarifPath -ErrorAction SilentlyContinue
	exit $exit
}

# Console first, from the log as clang wrote it - every note in clang's own
# order - then the text clang printed around the JSON.
foreach ($run in @($sarif.runs)) { foreach ($r in @($run.results)) { if ($r) { Format-ClangResult $r } } }
foreach ($line in (($stderr.Substring(0, $json.Index) + "`n" + $stderr.Substring($json.Index + $json.Length)) -split '\r?\n'))
{
	if ($line.Trim()) { $line }
}

# Then the file, always - a clean compile writes an empty run, which replaces
# whatever the previous compile of this TU left behind.
$tuUri = if ($tu) { [System.Uri]::new([System.IO.Path]::GetFullPath($tu, (Get-Location).Path)).AbsoluteUri } else { $null }
ConvertTo-MsvcShape $sarif $tuUri
[System.IO.File]::WriteAllText($sarifPath, (ConvertTo-Json -InputObject $sarif -Depth 100 -Compress), $utf8)

exit $exit
