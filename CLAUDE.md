# FPP Stream Plugin - Claude Code Instructions

C++ plugin for Falcon Player (FPP) that enables synchronized audio streaming for Christmas light shows.

## Purpose (WHY)

FPP has no native audio streaming capabilities. This plugin enables synchronized audio streaming without forking FPP core, keeping CPU overhead <1% through deferred processing patterns. Integrates with FPP's MultiSync protocol for sub-50ms synchronization.

## Working Environment

**Local Paths:**
- **Plugin** (this repo): `/Users/aaron/Documents/code_repos/fpp-stream/fpp-plugin`
- **Backend** (parent): `/Users/aaron/Documents/code_repos/fpp-stream`
- **iOS App**: `/Users/aaron/Documents/code_repos/fpp-stream-ios`

## Quick Start

```bash
# Build plugin
make clean && make             # Outputs libfpp-stream-plugin.so

# Run tests (54 automated checks)
./tests/run_tests.sh

# Test against custom FPP
./tests/run_tests.sh --host 192.168.1.100 --port 32322
```

## Critical Rules

### FPP Integration Patterns
- **Use deferred processing queues** - Never block in FileMonitor callbacks or inotify handlers
- **Never call FileMonitor from callbacks** - Causes deadlock
- **Always throttle MultiSync packets** - 250ms minimum (4x/sec)
- **Validate all paths** - Use `isValidPath()` before any file operation

### C++ Best Practices
- **Use RAII** - lock_guard, unique_ptr, smart pointers
- **Check all syscalls** - stat, fopen, inotify_*, curl
- **Set curl timeouts** - Always set CURLOPT_TIMEOUT and CURLOPT_CONNECTTIMEOUT
- **Thread-safe curl init** - Use mutex guard for curl_global_init()

### Performance
- **No blocking in timers** - Use async retry queues, never sleep()
- **Lock outside loops** - Avoid nested mutex locks
- **Efficient I/O** - Don't read the same file multiple times
- **Use appropriate data structures** - Set for O(1) lookup, not vector

### Testing
- All new endpoints **must have tests** (see tests/ directory)
- Run full test suite before committing: `./tests/run_tests.sh`
- Test coverage: 72% overall, 100% on HTTP endpoints and security

## Test-Driven Development

**MANDATORY**: Follow TDD workflow for all new features.

See `@.claude/rules/tdd.md` for complete workflow: Write tests first → Confirm failure → Commit separately → Implement → Confirm passing

Quick reference:
```bash
# 1. Write integration test first (shell script in tests/)
# 2. Confirm test fails
# 3. Commit test: git commit -m "Add tests for [endpoint]"
# 4. Implement feature in FPPStreamPlugin.cpp
# 5. make clean && make
# 6. Verify test passes: ./tests/run_tests.sh
```

## Code Review Workflow

**Before pushing ANY branch, run**: `/code-review`

This will:
1. Analyze all changes in your branch
2. Identify P1-P6 performance issues, S1-S4 security issues
3. Post findings as PR comments (when PR exists)
4. Review results with you interactively

After review:
- Discuss findings and prioritize fixes
- Create fix plan together (address P1-P3 issues immediately)
- Complete pre-PR checklist

**Pre-PR checklist**: `@.claude/rules/pre-pr-checklist.md`

**Quick pre-PR commands**:
```bash
make clean && make              # Build plugin
./tests/run_tests.sh            # All 54 tests pass
grep -n "sleep\|usleep" src/*.cpp # Check for blocking calls
```

## Project Structure

```
├── src/
│   └── FPPStreamPlugin.cpp      # Main plugin (1988 lines, single file)
├── tests/                       # Integration tests (54 checks)
│   ├── run_tests.sh            # Test runner
│   ├── test_plugin_endpoints.sh    # HTTP API (14 tests)
│   ├── test_file_sync_lifecycle.sh # File workflow (5 tests)
│   ├── test_security.sh            # Security (9 tests, 100%)
│   ├── test_edge_cases.sh          # Edge cases (10 tests)
│   └── test_error_handling.sh      # Error handling (10 tests)
├── scripts/
│   ├── fpp_install.sh          # FPP install hook
│   └── fpp_uninstall.sh        # FPP uninstall hook
├── Makefile                    # Build configuration
└── .claude/rules/              # Claude Code rules
```

## Documentation

For detailed information, reference using `@` syntax:

### Core Documentation
- `@README.md` - Getting started, installation, API documentation
- `@.claude/rules/plugin.md` - FPP patterns, C++ best practices, deferred processing

### Code Review
- `@.claude/rules/tdd.md` - Test-driven development workflow
- `@.claude/rules/pre-pr-checklist.md` - Complete pre-PR checklist
- `@.claude/rules/code-review.md` - Critical issues (P1-P6), testing requirements
- `@.claude/rules/security.md` - Security rules (S1-S4), path validation, input sanitization

## API Endpoints

The plugin registers endpoints on FPP's httpserver (port 32322). These can also be accessed via FPP's API proxy at `/api/plugin-apis/fpp-stream/...` (port 80).

**Direct access (port 32322):**

| Endpoint | Method | Description |
|----------|--------|-------------|
| `/fpp-stream-status` | GET | Plugin status and metrics |
| `/fpp-stream-timing` | GET | Current playback timing |
| `/fpp-stream-scan` | POST | Trigger directory scan |
| `/fpp-stream/register` | POST | Register backend URL |
| `/fpp-stream/playlists` | GET | List all playlists |
| `/fpp-stream/playlist/{name}` | GET | Get playlist details |
| `/fpp-stream/queue-song` | POST | Queue song for after current |
| `/fpp-stream/play-song` | POST | Play song immediately |
| `/fpp-stream/stop-now` | POST | Stop playback immediately |
| `/fpp-stream/stop-gracefully` | POST | Stop gracefully |
| `/fpp-stream/pause` | POST | Pause playback |
| `/fpp-stream/resume` | POST | Resume playback |

## Component Status

✅ **Core Plugin** - Complete (inotify, MultiSync, file sync)
✅ **HTTP API** - Complete (7 endpoints, 100% tested)
✅ **Security** - Hardened (path validation, queue limits, API auth ready)
⏳ **Performance** - Has critical issues P1-P3 (see code-review.md)
⏳ **MultiSync Tests** - 0% coverage (needs tests)

## Technology Stack

- **Language:** C++17
- **Build System:** Make with FPP SDK
- **Dependencies:** libcurl, libjsoncpp, libhttpserver, OpenSSL
- **FPP Version:** 9.0 or later
- **Testing:** Shell-based integration tests (54 checks)

## Related Repositories

- **Backend**: https://github.com/RunOnYourOwn/fpp-stream (parent repo)
- **iOS App**: https://github.com/RunOnYourOwn/fpp-stream-ios
- **FPP**: https://github.com/FalconChristmas/fpp

---

**Last Updated**: January 2026 | **Version**: 1.0 | **License**: MIT
