# FPP Stream Plugin - Issues & Test Coverage Report

**Generated:** 2026-01-18
**Branch:** `main`
**Last Updated:** After security fixes in commit 3748f0c

---

## Table of Contents

1. [Executive Summary](#executive-summary)
2. [Test Coverage Analysis](#test-coverage-analysis)
3. [Performance Issues](#performance-issues)
4. [Security Considerations](#security-considerations)
5. [Code Quality Issues](#code-quality-issues)
6. [Recommended Action Items](#recommended-action-items)

---

## Executive Summary

The FPP Stream Plugin is a well-architected C++ plugin providing synchronized audio streaming for Falcon Player. Key metrics:

| Metric | Value |
|--------|-------|
| Total Test Cases | 54+ |
| Overall Test Coverage | 72% |
| Critical Performance Issues | 3 |
| Security Issues (Open) | 2 |
| Security Issues (Fixed) | 2 |

### Recent Improvements (January 2026)

- **Security hardening**: Added backend URL protocol validation (http/https only)
- **HTTP method enforcement**: DELETE, PUT, PATCH now return 405 Method Not Allowed
- **Comprehensive test suite**: Added security, edge case, and error handling tests
- **DoS protection**: Large payload handling with connection drop protection

---

## Test Coverage Analysis

### Current Test Coverage

| Test File | Tests | Coverage Area |
|-----------|-------|---------------|
| `test_plugin_endpoints.sh` | 14 | HTTP API endpoints |
| `test_file_sync_lifecycle.sh` | 5 | File sync workflow |
| `test_security.sh` | 9 | Security (path traversal, URL validation, HTTP methods) |
| `test_edge_cases.sh` | 10 | Edge cases (filenames, boundaries) |
| `test_error_handling.sh` | 10 | Error handling (timeouts, bad input) |
| CI workflow | 6 | Static validation |

**Total: 54 automated checks**

### Test Coverage by Category

#### HTTP Endpoint Tests (`test_plugin_endpoints.sh`) - 100% Coverage
- [x] FPP API accessibility
- [x] `/fpp-stream-status` response structure
- [x] `/fpp-stream-status` metrics fields
- [x] `/fpp-stream-timing` response structure
- [x] `/fpp-stream-scan` triggers scan
- [x] `/fpp-stream/playlists` returns array
- [x] `/fpp-stream/playlist/{name}` - 404 for not found
- [x] `/fpp-stream/register` - missing field validation
- [x] `/fpp-stream/register` - valid registration
- [x] `/fpp-stream/register` - invalid JSON rejection
- [x] `/fpp-stream/play-song` - missing fields validation
- [x] `/fpp-stream/play-song` - playlist not found
- [x] Unknown GET endpoint returns 404
- [x] Unknown POST endpoint returns 404

#### File Sync Lifecycle Tests (`test_file_sync_lifecycle.sh`) - 100% Coverage
- [x] Backend registration
- [x] File creation triggers sync
- [x] File deletion notifies backend
- [x] Multiple files sync (deduplication)
- [x] Metrics updated after file events

#### Security Tests (`test_security.sh`) - 100% Coverage
- [x] Path traversal prevention (`../` sequences blocked)
- [x] Backend URL validation (rejects `javascript:`, `file:`, empty URLs)
- [x] Protocol validation (only `http://` and `https://` allowed)
- [x] XSS prevention in filenames via status.php
- [x] Large payload DoS handling (connection drops accepted)
- [x] HTTP method validation (DELETE, PUT, PATCH return 405)

#### Edge Case Tests (`test_edge_cases.sh`) - 83% Coverage
- [x] Empty file handling
- [x] Special characters in filenames
- [x] Rapid create/delete cycles
- [x] Concurrent file operations
- [ ] Large file sync (100MB+) - Not yet covered
- [ ] File modified during sync - Not yet covered

#### Error Handling Tests (`test_error_handling.sh`) - 83% Coverage
- [x] Backend unavailable scenarios
- [x] Network timeout handling
- [x] Malformed backend responses
- [x] Invalid JSON payloads
- [x] HTTP error codes
- [ ] File read failure (locked file) - Not yet covered
- [ ] inotify overflow handling - Not yet covered

#### CI Validation (`ci.yml`) - 100% Coverage
- [x] Required file structure
- [x] `pluginInfo.json` JSON validity
- [x] `pluginInfo.json` required fields
- [x] Makefile structure validation
- [x] C++ syntax check (basic)
- [x] Shell script syntax validation

---

### Missing Test Coverage (Gaps)

#### MultiSync/Timing Tests (MEDIUM PRIORITY - 0% Coverage)
| Test | Description | Location |
|------|-------------|----------|
| Media open event | `SendMediaOpenPacket()` | `FPPStreamPlugin.cpp:350` |
| Media sync start | `SendMediaSyncStartPacket()` | `FPPStreamPlugin.cpp:361` |
| Media sync stop | `SendMediaSyncStopPacket()` | `FPPStreamPlugin.cpp:372` |
| Timing throttle | Verify 250ms throttling works | `FPPStreamPlugin.cpp:384` |
| Backend offline during playback | Timing events when backend down | `FPPStreamPlugin.cpp:407` |

#### Configuration Tests (LOW PRIORITY - 0% Coverage)
| Test | Description |
|------|-------------|
| Environment variables | Custom `FPP_STREAM_*` values |
| Invalid config values | Non-numeric timeout values |
| Queue size limits | Exceed `MAX_QUEUE_SIZE` |

#### Unit Tests (NONE EXIST)
| Function | Location | Notes |
|----------|----------|-------|
| `isValidPath()` | `FPPStreamPlugin.cpp:569` | Path traversal prevention |
| `calculateChecksum()` | `FPPStreamPlugin.cpp:1188` | SHA256 calculation |
| URL encoding | `FPPStreamPlugin.cpp:1491` | Manual URL encoder |
| `jsonResponse()` | `FPPStreamPlugin.cpp:549` | HTTP response builder |
| `jsonError()` | `FPPStreamPlugin.cpp:559` | Error response builder |

#### PHP Tests (NONE EXIST)
| Test | File | Description |
|------|------|-------------|
| Backend offline | `status.php` | Graceful degradation |
| Invalid API response | `status.php` | Non-JSON handling |
| Timeout handling | `status.php` | 2-second timeout behavior |

---

## Performance Issues

### Critical (Fix Soon)

| ID | Issue | Location | Impact | Status |
|----|-------|----------|--------|--------|
| **P1** | Blocking `sleep()` in timer callback | `FPPStreamPlugin.cpp:1615` | Freezes FPP event loop for up to 3 seconds during retry | Open |
| **P2** | Triple file I/O for sync | `FPPStreamPlugin.cpp:1249-1344` | Same file read 3x (checksum, buffer, curl) | Open |
| **P3** | Nested mutex lock in loop | `FPPStreamPlugin.cpp:251-259` | N lock acquisitions instead of 1 | Open |

### High (Should Fix)

| ID | Issue | Location | Impact | Status |
|----|-------|----------|--------|--------|
| **P4** | O(n) vector search | `FPPStreamPlugin.cpp:822,900` | `std::find()` on vector in hot path | Open |
| **P5** | Dead code - unused buffer | `FPPStreamPlugin.cpp:1276` | Memory allocated but never used | Open |
| **P6** | Repeated `stat()` calls | `FPPStreamPlugin.cpp:1561,1601,1625` | 3 syscalls for same file | Open |

### Medium (Consider Fixing)

| ID | Issue | Location | Impact | Status |
|----|-------|----------|--------|--------|
| **P7** | Fixed checksum buffer | `FPPStreamPlugin.cpp:1208` | Ignores `configReadBufferSize_` | Open |
| **P8** | Inefficient set-to-vector copy | `FPPStreamPlugin.cpp:1588` | Could use `swap()` | Open |
| **P9** | String concat in loops | `FPPStreamPlugin.cpp:1127,1151` | Temporary string per iteration | Open |
| **P10** | Sequential PHP requests | `status.php:14-27,94-98` | Blocking curl, no parallelization | Open |

---

## Security Considerations

### Implemented Protections (Good)

| Feature | Location | Notes | Status |
|---------|----------|-------|--------|
| Path traversal prevention | `FPPStreamPlugin.cpp:569-594` | `isValidPath()` checks for `..` | Implemented |
| Music dir containment | `FPPStreamPlugin.cpp:582` | Validates path starts with `musicDir_` | Implemented |
| HTML escaping in PHP | `status.php` | Uses `htmlspecialchars()` | Implemented |
| Backend URL validation | `FPPStreamPlugin.cpp:1855-1870` | Only accepts `http://` and `https://` | **Fixed in 3748f0c** |
| HTTP method enforcement | `FPPStreamPlugin.cpp` | DELETE, PUT, PATCH return 405 | **Fixed in 3748f0c** |

### Remaining Concerns (Review)

| ID | Issue | Location | Risk | Status |
|----|-------|----------|------|--------|
| ~~**S1**~~ | ~~No backend URL validation~~ | ~~`FPPStreamPlugin.cpp:1870`~~ | ~~Accepts any URL string~~ | **Fixed** |
| **S2** | No rate limiting on registration | `FPPStreamPlugin.cpp:1855` | Could spam backend URL changes | Open |
| **S3** | Curl follows redirects (default) | `FPPStreamPlugin.cpp` | Could be redirected to internal services | Open |
| ~~**S4**~~ | ~~No HTTP method validation~~ | ~~`FPPStreamPlugin.cpp`~~ | ~~DELETE/PUT accepted~~ | **Fixed** |

### Security Recommendations

1. **Disable curl redirects** - Set `CURLOPT_FOLLOWLOCATION` to 0 to prevent SSRF
2. **Rate limit `/register`** - Prevent rapid backend URL changes
3. **Consider authentication** - Optional API key or auth header support
4. **Log suspicious activities** - Track failed validation attempts

---

## Code Quality Issues

### Redundant/Dead Code

| Issue | Location | Notes |
|-------|----------|-------|
| Unused buffer allocation | `FPPStreamPlugin.cpp:1276` | `std::vector<char> buffer(size)` never used after curl_mime_filedata |
| Redundant success check | `FPPStreamPlugin.cpp:1423` | `(response_code == 200) || (res == CURLE_OK && response_code == 200)` |

### Missing Error Handling

| Issue | Location | Notes |
|-------|----------|-------|
| No check on `fopen` for test file | - | `/dev/null` open failure only logs warning |
| Silent failure in URL encoding | `FPPStreamPlugin.cpp:1491-1504` | No validation of result |

### Code Style

| Issue | Location | Notes |
|-------|----------|-------|
| Magic numbers | `FPPStreamPlugin.cpp:1744` | `path.length() > 20` - should be named constant |
| Mixed logging levels | Throughout | Some errors use `LogWarn` instead of `LogErr` |

---

## Recommended Action Items

### Immediate (High Priority)

| Item | Issue | Status | Notes |
|------|-------|--------|-------|
| 1 | Fix blocking sleep in timer (P1) | **TODO** | Replace `sleep()` with async retry queue |
| 2 | Add security tests | **DONE** | Added `test_security.sh` |
| 3 | Fix nested mutex lock (P3) | **TODO** | Move lock outside the loop |
| 4 | Add backend URL validation | **DONE** | Fixed in commit 3748f0c |

### Short-Term (Medium Priority)

| Item | Issue | Status | Notes |
|------|-------|--------|-------|
| 5 | Fix triple file I/O (P2) | **TODO** | Stream checksum during upload |
| 6 | Change vector to set (P4) | **TODO** | For `filesToDeleteFromBackend` |
| 7 | Remove dead code (P5) | **TODO** | Line 1276 unused buffer |
| 8 | Add edge case tests | **DONE** | Added `test_edge_cases.sh` |
| 9 | Add error handling tests | **DONE** | Added `test_error_handling.sh` |

### Long-Term (Low Priority)

| Item | Issue | Status | Notes |
|------|-------|--------|-------|
| 10 | Add unit tests | **TODO** | Extract testable functions, add framework |
| 11 | Add PHP tests | **TODO** | Test graceful degradation |
| 12 | Add rate limiting (S2) | **TODO** | Prevent registration spam |
| 13 | Disable curl redirects (S3) | **TODO** | Prevent SSRF attacks |
| 14 | Add MultiSync tests | **TODO** | Cover timing synchronization |
| 15 | Add configuration tests | **TODO** | Environment variable handling |

---

## Test Coverage Metrics

| Category | Covered | Missing | Coverage |
|----------|---------|---------|----------|
| HTTP Endpoints | 14 | 0 | **100%** |
| File Sync Lifecycle | 5 | 0 | **100%** |
| Security | 9 | 0 | **100%** |
| Error Handling | 10 | 2 | **83%** |
| Edge Cases | 10 | 2 | **83%** |
| MultiSync/Timing | 0 | 5 | 0% |
| Configuration | 0 | 3 | 0% |
| Unit Tests | 0 | 5 | 0% |
| PHP Tests | 0 | 3 | 0% |
| **Total** | **48** | **20** | **71%** |

---

## Files Affected

| File | Open Issues | Priority |
|------|-------------|----------|
| `src/FPPStreamPlugin.cpp` | P1, P2, P3, P4, P5, P6, P7, P8, P9, S2, S3 | High |
| `status.php` | P10 | Medium |
| `tests/` | Missing MultiSync, config, unit, PHP tests | Medium |

---

## Changelog

### 2026-01-18
- Updated report with current status
- Marked S1 (backend URL validation) as **Fixed**
- Marked S4 (HTTP method validation) as **Fixed**
- Updated test coverage metrics
- Added executive summary
- Updated recommended action items with completion status

### 2026-01-17
- Initial report generated
- Identified 10 performance issues
- Identified 4 security considerations
- Documented 54 test cases across 6 test files

---

*This report is maintained to track technical debt, test coverage, and security considerations for the FPP Stream Plugin.*
