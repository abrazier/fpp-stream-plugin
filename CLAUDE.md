# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

**FPP Stream Plugin** is a C++ plugin for [Falcon Player (FPP)](https://falconchristmas.com/) that enables synchronized audio streaming for Christmas light shows. It monitors audio files in FPP's music directory, syncs them to a backend server, and pushes real-time timing data via MultiSync for frame-accurate synchronization with mobile devices and web browsers.

### Features

- **Real-time Sync**: Uses FPP's MultiSync system to push timing updates with minimal latency (250ms throttle, 4x/sec)
- **Automatic File Sync**: Monitors music folder via inotify and syncs audio files to streaming backend with SHA256 checksums
- **Web & Mobile Support**: Works with web browsers and mobile apps via backend integration
- **REST API**: HTTP endpoints for backend registration, status monitoring, and playlist management

### Requirements

- FPP 9.0 or later
- libcurl (HTTP requests)
- libjsoncpp (JSON parsing)
- libhttpserver (HTTP API)
- OpenSSL (SHA256 checksums)
- Compatible streaming backend server

## Installation

### Via FPP Plugin Manager (Recommended)

1. Open FPP web interface
2. Go to **Content Setup** → **Plugin Manager**
3. Find "FPP Stream Plugin" and click **Install**
4. Restart FPPD when prompted

### Manual Installation (Development)

```bash
cd /home/fpp/media/plugins
git clone https://github.com/abrazier/fpp-stream-plugin.git
cd fpp-stream-plugin
make SRCDIR=/opt/fpp/src
sudo systemctl restart fppd
```

### Configuration

1. Set up the streaming backend server
2. Backend registers itself via POST to `/api/plugin/fpp-stream/register` with `{url: "http://backend:8000", http_method: "POST"}`
3. Audio files automatically sync to backend when created/uploaded to `/home/fpp/media/music/`
4. Check **Status** page in FPP web UI to verify connection

## Architecture

The plugin uses **three key mechanisms**:

### 1. inotify-based File Monitoring

Watches the FPP music directory (`/home/fpp/media/music/`) for file creation, deletion, and movement events. Uses a custom inotify instance (not FPP's FileMonitor for initial detection) for real-time event handling.

**Event Flow**:
- `IN_CREATE` → New file created → queue for sync
- `IN_MOVED_TO` → File moved into directory → queue for sync (treat as new)
- `IN_DELETE` → File deleted → notify backend, remove from monitoring
- `IN_Q_OVERFLOW` → Events lost → trigger full directory scan

### 2. MultiSync Integration

Implements FPP's `MultiSyncPlugin` interface to receive pushed timing events during media playback. Sends timing data to backend via HTTP POST with JSON payload (unlike PulseMesh which uses Unix sockets).

**Timing Data Flow**:
1. FPP plays media → calls `SendMediaSyncStartPacket()` → plugin sends "media_sync_start" event to backend
2. FPP sends sync packets (4x/sec, 250ms throttle) → `SendSyncPacket()` → POST to `/api/v1/playback/sync`
3. FPP stops media → `SendMediaSyncStopPacket()` → "media_sync_stop" event

### 3. HTTP API

Provides REST endpoints for backend registration, status queries, and manual file scanning. Implemented using `httpserver::http_resource` from libhttpserver.

### Deferred Processing Pattern

**Critical Design Pattern**: The plugin uses queues to avoid deadlocks and blocking:

- `filesToSync` (set) - Files queued for backend sync (processed every 5 seconds)
- `filesToMonitor` (vector) - Files queued for FileMonitor registration (processed every 100ms)
- `filesToRemove` (vector) - Files queued for FileMonitor removal (processed every 100ms)
- `filesToDeleteFromBackend` (vector) - Files queued for backend deletion notification

**Why deferred?** FileMonitor callbacks and inotify callbacks cannot:
- Call back into FileMonitor (causes deadlock)
- Perform blocking I/O like curl (freezes FPP's event loop)
- Modify data structures being iterated over

**File Sync Workflow**:
1. inotify detects `IN_CREATE` or `IN_MOVED_TO` → validate path → queue in `filesToSync`
2. Timer callback (5s interval) → dequeue files → calculate SHA256 checksum → upload via curl multipart/form-data
3. On success → file added to `monitoredFiles` set → queue for FileMonitor registration
4. Timer callback (100ms interval) → dequeue from `filesToMonitor` → call `FileMonitor::AddFile()`

## Common Development Commands

### Building

```bash
# Build plugin (from plugin directory)
make clean
make SRCDIR=/opt/fpp/src

# Output: libfpp-stream.so
```

**Build location**: Plugin must be in `/home/fpp/media/plugins/` for FPP to load it automatically.

**Build process**: Uses FPP's makefile system (`makefiles/common/setup.mk`) for platform-specific compilation.

### Testing

```bash
# Run all tests (54 automated checks)
./tests/run_tests.sh

# Run specific test suites
./tests/run_tests.sh --security       # Security tests (path traversal, XSS, etc.)
./tests/run_tests.sh --edge-cases     # Edge cases (special chars, empty files)
./tests/run_tests.sh --error-handling # Error handling (timeouts, bad JSON)
./tests/run_tests.sh --lifecycle      # Full lifecycle test (requires backend)

# Run tests against custom FPP instance
./tests/run_tests.sh --host 192.168.1.100 --port 32322

# Run single test file directly
./tests/test_plugin_endpoints.sh
```

**Test Architecture**: Shell-based integration tests using curl against live FPP instance.

**Test Coverage** (72% overall):
- HTTP Endpoints: 14 tests (100%)
- File Sync Lifecycle: 5 tests
- Security: 9 tests (100%)
- Edge Cases: 10 tests (83%)
- Error Handling: 10 tests (83%)
- CI Validation: 6 tests

**Missing Coverage**:
- MultiSync/Timing: 0 tests (0%)
- Configuration: 0 tests (0%)
- Unit Tests: 0 tests (0%)
- PHP: 0 tests (0%)

## API Endpoints

| Endpoint | Method | Description |
|----------|--------|-------------|
| `/api/plugin/fpp-stream-status` | GET | Plugin status, metrics, config |
| `/api/plugin/fpp-stream-timing` | GET | Current playback timing data |
| `/api/plugin/fpp-stream/register` | POST | Register backend URL (JSON: `{url, http_method}`) |
| `/api/plugin/fpp-stream-scan` | POST | Trigger manual directory scan |
| `/api/plugin/fpp-stream/playlists` | GET | List all FPP playlists |
| `/api/plugin/fpp-stream/playlist/{name}` | GET | Get playlist details with songs |
| `/api/plugin/fpp-stream/play-song` | POST | Play song (JSON: `{playlist, song}`) |

**Backend Registration**: Backend server must POST to `/register` with:
```json
{
  "url": "http://backend:8000",
  "http_method": "POST"
}
```

### Metrics Available

The `/fpp-stream-status` endpoint exposes:

```json
{
  "config": {
    "backend_registered": true,
    "backend_url": "http://backend:8000",
    "backend_http_method": "POST",
    "music_dir": "/home/fpp/media/music/",
    "inotify_fd": 12,
    "inotify_watch_fd": 1
  },
  "metrics": {
    "files_synced": 42,
    "sync_errors": 1,
    "bytes_synced": 157286400,
    "file_created_events": 45,
    "file_deleted_events": 3,
    "files_queued": 0,
    "files_being_deleted": 0
  }
}
```

## Known Issues & Action Items

### Critical Performance Issues (Fix Before Production)

| ID | Issue | Location | Impact | Fix |
|----|-------|----------|--------|-----|
| **P1** | Blocking `sleep()` in timer callback | `FPPStreamPlugin.cpp:1615` | Freezes FPP event loop for up to 3 seconds during retry | Replace with async retry queue or FPP timer |
| **P2** | Triple file I/O for sync | Lines 1249-1344 | Same file read 3x (checksum, buffer, curl) | Calculate checksum while reading for upload |
| **P3** | Nested mutex lock in loop | Lines 251-259 | N lock acquisitions instead of 1 | Move `filesToSyncMutex` lock outside loop |

### High Priority Performance Issues

| ID | Issue | Location | Impact | Fix |
|----|-------|----------|--------|-----|
| **P4** | O(n) vector search | Lines 822, 900 | `std::find()` on vector in hot path | Change `filesToDeleteFromBackend` to `std::set` |
| **P5** | Dead code - unused buffer | Line 1276 | Memory allocated but never used | Remove `std::vector<char> buffer(size)` |
| **P6** | Repeated `stat()` calls | Lines 1561, 1601, 1625 | 3 syscalls for same file | Cache stat result |

### Medium Priority Performance Issues

| ID | Issue | Location | Impact |
|----|-------|----------|--------|
| **P7** | Fixed checksum buffer | Line 1208 | Ignores `configReadBufferSize_` |
| **P8** | Inefficient set-to-vector copy | Line 1588 | Could use `swap()` |
| **P9** | String concat in loops | Lines 1127, 1151 | Temporary string per iteration |
| **P10** | Sequential PHP requests | `status.php:14-27, 94-98` | Blocking curl, no parallelization |

### Security Concerns

| ID | Issue | Location | Risk | Mitigation Needed |
|----|-------|----------|------|-------------------|
| **S1** | No backend URL validation | Line 1870 | Accepts any URL string | Validate URL format, whitelist schemes (http/https) |
| **S2** | No rate limiting on registration | Line 1855 | Could spam backend URL changes | Add rate limiting or require authentication |
| **S3** | Curl follows redirects (default) | Throughout | Could be redirected to internal services | Set `CURLOPT_FOLLOWLOCATION` to 0 or limit redirects |
| **S4** | No input length limits | Line 1857 | Large JSON payload could cause issues | Add max size check for request bodies |

### Security Features Already Implemented

| Feature | Location | Notes |
|---------|----------|-------|
| Path traversal prevention | Lines 569-594 | `isValidPath()` checks for `..` |
| Music dir containment | Line 582 | Validates path starts with `musicDir_` |
| HTML escaping in PHP | `status.php` | Uses `htmlspecialchars()` |

### Code Quality Issues

**Redundant/Dead Code**:
- Unused buffer allocation (line 1276): `std::vector<char> buffer(size)` never used after `curl_mime_filedata`
- Redundant success check (line 1423): `(response_code == 200) || (res == CURLE_OK && response_code == 200)`

**Missing Error Handling**:
- No check on `fopen` for test file: `/dev/null` open failure only logs warning
- Silent failure in URL encoding (lines 1491-1504): No validation of result

**Code Style**:
- Magic numbers (line 1744): `path.length() > 20` should be named constant
- Mixed logging levels: Some errors use `LogWarn` instead of `LogErr`

### Recommended Action Items

**Immediate (Before Release)**:
1. Fix blocking sleep in timer (P1) - Critical for production stability
2. Fix nested mutex lock (P3) - Prevents potential performance degradation
3. Add backend URL validation (S1) - Security risk
4. Add input length limits (S4) - DoS prevention

**Short-Term**:
1. Fix triple file I/O (P2) - Significant performance improvement
2. Change vector to set (P4) - O(1) vs O(n) lookups
3. Remove dead code (P5) - Code cleanliness
4. Add MultiSync timing tests - Currently 0% coverage

**Long-Term**:
1. Add unit tests - Extract testable functions, add GoogleTest
2. Add PHP tests - Test graceful degradation
3. Performance monitoring - Add timing metrics, track retry rates
4. Add rate limiting - Prevent abuse of registration endpoint

## Configuration

### Environment Variables

Override defaults by setting these before starting FPPD:

```bash
# Timer intervals (milliseconds)
export FPP_STREAM_DEFERRED_MONITOR_INTERVAL_MS=100  # Default: 100
export FPP_STREAM_FILE_SYNC_INTERVAL_MS=5000        # Default: 5000

# Queue and buffer sizes
export FPP_STREAM_MAX_QUEUE_SIZE=1000               # Default: 1000
export FPP_STREAM_READ_BUFFER_SIZE=16384            # Default: 16384

# Network timeouts (seconds)
export FPP_STREAM_CURL_TIMEOUT=30                   # Default: 30
export FPP_STREAM_CURL_CONNECT_TIMEOUT=10           # Default: 10

# Retry configuration
export FPP_STREAM_MAX_SYNC_RETRIES=3                # Default: 3

# Media sync timing
export FPP_STREAM_MEDIA_SYNC_THROTTLE_MS=250        # Default: 250
```

**Configuration Loading**: See lines 52-98 in `FPPStreamPlugin.cpp` for implementation using template-based `getEnvValue()`.

### Path Validation

**Critical Security Function**: `isValidPath()` (line 569) prevents path traversal:

```cpp
bool isValidPath(const std::string& path) {
    // Check for ".." to prevent path traversal
    if (path.find("..") != std::string::npos) {
        return false;
    }

    // Ensure path starts with musicDir_ (containment check)
    if (path.find(musicDir_) != 0) {
        return false;
    }

    return true;
}
```

**Always validate** user-provided file paths before:
- Syncing to backend
- Adding to FileMonitor
- Returning in API responses

## File Structure

```
fpp-stream-plugin/
├── src/
│   └── FPPStreamPlugin.cpp      # Main plugin (1988 lines, all logic in one file)
├── tests/
│   ├── run_tests.sh             # Test runner with suite flags
│   ├── test_plugin_endpoints.sh # HTTP API tests (14 tests)
│   ├── test_file_sync_lifecycle.sh # File sync workflow (5 tests)
│   ├── test_security.sh         # Security tests (9 tests)
│   ├── test_edge_cases.sh       # Edge cases (10 tests)
│   └── test_error_handling.sh   # Error handling (10 tests)
├── scripts/
│   ├── fpp_install.sh           # Called by FPP during install (runs make)
│   └── fpp_uninstall.sh         # Called by FPP during uninstall
├── Makefile                     # Build configuration (uses FPP makefiles)
├── pluginInfo.json              # FPP plugin metadata (name, version, repo)
├── status.php                   # FPP web UI status page
├── about.php                    # FPP web UI about page
├── menu.inc                     # FPP web UI menu integration
└── callbacks.sh                 # FPP callbacks (currently empty)
```

## Implementation Details

### Single Source File Architecture

**All plugin logic** is in `FPPStreamPlugin.cpp` (1988 lines). No header file.

**Class Definition**: `FPPStreamPlugin` inherits from multiple FPP interfaces:

```cpp
class FPPStreamPlugin :
    public FPPPlugins::Plugin,              // Lifecycle (Start/Stop)
    public FPPPlugins::APIProviderPlugin,   // HTTP API (registerApis)
    public MultiSyncPlugin,                 // Timing (SendSyncPacket, etc.)
    public httpserver::http_resource        // HTTP handlers (render_GET/POST)
```

### Key Functions Reference

| Function | Line | Purpose | Critical Notes |
|----------|------|---------|----------------|
| `processInotifyEvents()` | 597 | Reads inotify events, dispatches to handlers | Handles IN_OVERFLOW, re-adds watches on IN_IGNORED |
| `processNewFile()` | 914 | Handles IN_CREATE/IN_MOVED_TO events | Validates path, checks duplicates, queues for sync |
| `syncFileToBackend()` | 1242 | Uploads file to backend | **P2 issue**: reads file 3 times |
| `processDeferredFileMonitoring()` | 1111 | Processes queued FileMonitor operations | Called every 100ms by timer |
| `onFileChanged()` | 811 | Callback from FileMonitor | Handles modifications and deletions |
| `isValidPath()` | 569 | Path traversal prevention | **Security critical** - validates all paths |
| `calculateChecksum()` | 1188 | SHA256 checksum using OpenSSL | Uses EVP API, **P7 issue**: ignores buffer size config |
| `addControlCallbacks()` | 485 | Registers inotify fd with FPP epoll | Enables real-time event processing |
| `SendSyncPacket()` | 383 | MultiSync callback for timing data | Throttles to 250ms (4x/sec) |
| `SendMediaSyncStartPacket()` | 361 | Media playback start event | POSTs "media_sync_start" to backend |
| `SendMediaSyncStopPacket()` | 372 | Media playback stop event | POSTs "media_sync_stop" to backend |

### Curl Initialization

**Thread Safety**: Plugin uses `curl_global_init()` once with mutex guard (lines 45-48):

```cpp
static bool curl_initialized = false;
static std::mutex curl_init_mutex;

// In constructor:
std::lock_guard<std::mutex> lock(curl_init_mutex);
if (!curl_initialized) {
    curl_global_init(CURL_GLOBAL_ALL);
    curl_initialized = true;
}
```

**Critical for thread safety** - never call `curl_global_init()` multiple times or without mutex.

### Logging Best Practices

Uses FPP's logging macros with verbosity levels:

```cpp
LogErr(VB_PLUGIN, "FPP Stream Plugin: Critical error\n");      // Errors only
LogWarn(VB_PLUGIN, "FPP Stream Plugin: Warning\n");            // Warnings
LogInfo(VB_PLUGIN, "FPP Stream Plugin: Important event\n");    // Important events
LogDebug(VB_PLUGIN, "FPP Stream Plugin: Verbose details\n");   // Debug only
```

**Current Issue (Code Quality)**: Some errors use `LogWarn` instead of `LogErr`. Use appropriate levels.

## Debugging

### FPP Logs

```bash
# Watch plugin logs in real-time
tail -f /home/fpp/media/logs/fppd.log | grep "FPP Stream"

# Check for errors only
grep "FPP Stream.*error\|FPP Stream.*Error" /home/fpp/media/logs/fppd.log

# Check file sync activity
grep "FPP Stream.*sync\|FPP Stream.*Audio file" /home/fpp/media/logs/fppd.log
```

### Verify Plugin Status

```bash
# Check plugin is loaded and backend is registered
curl -s http://localhost:32322/api/plugin/fpp-stream-status | jq .

# Check inotify watch is active (fd should be >= 0)
curl -s http://localhost:32322/api/plugin/fpp-stream-status | jq '.config | {inotify_fd, inotify_watch_fd}'

# Monitor queue sizes (should be 0 or low)
curl -s http://localhost:32322/api/plugin/fpp-stream-status | jq '.metrics | {files_queued, files_being_deleted}'

# Check sync errors
curl -s http://localhost:32322/api/plugin/fpp-stream-status | jq '.metrics.sync_errors'
```

### Test Backend Connectivity

```bash
# Test backend is reachable
curl -X POST http://backend:8000/api/v1/playback/sync \
  -H "Content-Type: application/json" \
  -d '{"event":"test"}'

# Trigger manual file scan
curl -X POST http://localhost:32322/api/plugin/fpp-stream-scan

# Check timing data endpoint
curl -s http://localhost:32322/api/plugin/fpp-stream-timing | jq .
```

### Common Issues

**Queue growing unbounded** (`files_queued` increasing):
- Backend is down or unreachable
- Files failing to sync due to permissions
- Check logs for curl errors

**inotify_fd or inotify_watch_fd is -1**:
- inotify initialization failed
- Directory doesn't exist or no permissions
- Check FPP logs for inotify errors

**Files not syncing**:
1. Check backend is registered: `curl -s http://localhost:32322/api/plugin/fpp-stream-status | jq .config.backend_registered`
2. Verify file is audio format (`.mp3`, `.ogg`, `.flac`, `.wav`, etc.)
3. Check path is in music directory: `/home/fpp/media/music/`
4. Look for path validation failures in logs

**Timing data not flowing**:
1. Check media is actually playing in FPP
2. Verify backend is registered
3. Check for curl errors in logs during playback
4. Backend might not have `/api/v1/playback/sync` endpoint

### FPP Web UI

**Status Page**: http://localhost:8080/plugin.php?plugin=fpp-stream&page=status.php

Shows:
- Backend registration status
- Current metrics (files synced, errors, bytes)
- Queue sizes
- inotify status

## License & Contributing

- **License**: MIT License
- **Repository**: https://github.com/abrazier/fpp-stream-plugin
- **Issues**: https://github.com/abrazier/fpp-stream-plugin/issues
- **Minimum FPP Version**: 9.0

Issues and pull requests welcome. Before major changes, please open an issue to discuss.
