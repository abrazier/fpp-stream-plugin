# FPP Stream Plugin - Claude Code Instructions

C++ plugin for Falcon Player (FPP) that enables synchronized audio streaming for Christmas light shows.

## Purpose (WHY)

FPP has no native audio streaming capabilities. This plugin enables synchronized audio streaming without forking FPP core, keeping CPU overhead <1% through deferred processing patterns. Integrates with FPP's MultiSync protocol for sub-50ms synchronization.

## Quick Start

```bash
# Build plugin
make clean && make             # Outputs libfpp-stream.so

# Run tests (54 automated checks)
./tests/run_tests.sh

# Test against custom FPP
./tests/run_tests.sh --host 192.168.1.100 --port 32322
```

## Essential Commands

### Build
```bash
make clean && make             # Build plugin
make SRCDIR=/opt/fpp/src       # Build with custom FPP source path
```

### Testing
```bash
./tests/run_tests.sh                 # All tests (54 checks)
./tests/run_tests.sh --security      # Security tests only
./tests/run_tests.sh --edge-cases    # Edge cases only
./tests/run_tests.sh --lifecycle     # File sync workflow
```

### Development
```bash
# Check logs
tail -f /home/fpp/media/logs/fppd.log | grep "FPP Stream"

# Check plugin status
curl -s http://localhost:32322/api/plugin/fpp-stream-status | jq .

# Trigger manual file scan
curl -X POST http://localhost:32322/api/plugin/fpp-stream-scan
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
├── status.php                  # FPP web UI status page
├── about.php                   # FPP web UI about page
├── Makefile                    # Build configuration
├── pluginInfo.json             # FPP plugin metadata
└── .claude/rules/              # Claude Code rules (see below)
```

## Documentation

For detailed information, reference these documents using `@` syntax:

### Core Documentation
- `@README.md` - Getting started, installation, API documentation
- `@.claude/rules/plugin.md` - FPP patterns, C++ best practices, deferred processing

### Code Review
- `@.claude/rules/code-review.md` - Critical issues (P1-P6), testing requirements
- `@.claude/rules/security.md` - Security rules (S1-S4), path validation, input sanitization

## Code Review Rules

When reviewing PRs or writing code, follow these rules:

- `@.claude/rules/plugin.md` - C++ patterns, FPP integration, performance
- `@.claude/rules/code-review.md` - Critical issues (P1-P6), testing requirements
- `@.claude/rules/security.md` - Security requirements (S1-S4), path validation

## Technology Stack

- **Language:** C++17
- **Build System:** Make with FPP SDK
- **Dependencies:** libcurl, libjsoncpp, libhttpserver, OpenSSL
- **FPP Version:** 9.0 or later
- **Testing:** Shell-based integration tests (54 checks)

## API Endpoints

| Endpoint | Method | Description |
|----------|--------|-------------|
| `/api/plugin/fpp-stream-status` | GET | Plugin status and metrics |
| `/api/plugin/fpp-stream-timing` | GET | Current playback timing |
| `/api/plugin/fpp-stream/register` | POST | Register backend URL |
| `/api/plugin/fpp-stream-scan` | POST | Trigger directory scan |
| `/api/plugin/fpp-stream/playlists` | GET | List all playlists |
| `/api/plugin/fpp-stream/playlist/{name}` | GET | Get playlist details |

## Component Status

✅ **Core Plugin** - Complete (inotify, MultiSync, file sync)
✅ **HTTP API** - Complete (7 endpoints, 100% tested)
✅ **Security** - Hardened (path validation, queue limits, API auth ready)
⏳ **Performance** - Has critical issues P1-P3 (see code-review.md)
⏳ **MultiSync Tests** - 0% coverage (needs tests)

## Test Coverage

- **Overall:** 72% (54 tests / 75 possible)
- **HTTP Endpoints:** 100% (14/14 tests)
- **Security:** 100% (9/9 tests)
- **Edge Cases:** 83% (10/12 tests)
- **File Sync:** Good (5 tests)
- **MultiSync/Timing:** 0% (0 tests) ⚠️
- **Configuration:** 0% (0 tests) ⚠️

## Related Repositories

**Local Paths:**
- **Plugin** (this repo): `/Users/aaron/Documents/code_repos/fpp-stream/fpp-plugin`
- **Backend**: `/Users/aaron/Documents/code_repos/fpp-stream` (parent repo)
- **iOS App**: `/Users/aaron/Documents/code_repos/fpp-stream-ios`

**GitHub:**
- **Plugin**: https://github.com/abrazier/fpp-stream-plugin
- **Backend**: https://github.com/RunOnYourOwn/fpp-stream
- **iOS App**: https://github.com/RunOnYourOwn/fpp-stream-ios
- **FPP**: https://github.com/FalconChristmas/fpp

## Getting Help

- **Plugin Repo:** https://github.com/abrazier/fpp-stream-plugin
- **Issues:** https://github.com/abrazier/fpp-stream-plugin/issues
- **CI/CD:** `.github/workflows/ci.yml`

## Maintaining This Documentation

**Update CLAUDE.md when:**
- Completing major features (Claude has full context)
- Claude repeatedly asks for the same information
- Code review reveals undocumented patterns
- C++ patterns or FPP integration changes

**Update README.md** when plugin API or installation process changes. Include documentation updates in the same PR as code changes.

---

**Last Updated:** January 2026 | **Version:** 1.0 | **License:** MIT
