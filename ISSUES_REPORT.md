# FPP Stream Plugin - Issues & Test Coverage Report

**Generated:** 2026-01-17
**Branch:** `claude/analyze-performance-issues-X8e6F`

---

## Table of Contents

1. [Test Coverage Analysis](#test-coverage-analysis)
2. [Performance Issues](#performance-issues)
3. [Security Considerations](#security-considerations)
4. [Code Quality Issues](#code-quality-issues)
5. [Recommended Action Items](#recommended-action-items)

---

## Test Coverage Analysis

### Current Test Coverage

| Test File | Tests | Coverage Area |
|-----------|-------|---------------|
| `test_plugin_endpoints.sh` | 14 | HTTP API endpoints |
| `test_file_sync_lifecycle.sh` | 5 | File sync workflow |
| `test_security.sh` | 9 | Security (path traversal, input validation) |
| `test_edge_cases.sh` | 10 | Edge cases (filenames, boundaries) |
| `test_error_handling.sh` | 10 | Error handling (timeouts, bad input) |
| CI workflow | 6 | Static validation |

**Total: 54 automated checks**

### Existing Tests (What's Covered)

#### HTTP Endpoint Tests (`test_plugin_endpoints.sh`)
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

#### File Sync Lifecycle Tests (`test_file_sync_lifecycle.sh`)
- [x] Backend registration
- [x] File creation triggers sync
- [x] File deletion notifies backend
- [x] Multiple files sync (deduplication)
- [x] Metrics updated after file events

#### CI Validation (`ci.yml`)
- [x] Required file structure
- [x] `pluginInfo.json` JSON validity
- [x] `pluginInfo.json` required fields
- [x] Makefile structure validation
- [x] C++ syntax check (basic)
- [x] Shell script syntax validation

---

### Missing Test Coverage (GAPS)

#### 1. Security Tests - ✅ COVERED
| Test | Description | Status |
|------|-------------|--------|
| Path traversal | Test `../../../etc/passwd` in filenames | ✅ `test_security.sh` |
| Backend URL validation | Test malicious URLs in `/register` | ✅ `test_security.sh` |
| XSS in filenames | Test `<script>` tags in filenames via status.php | ✅ `test_security.sh` |
| Large payload DoS | Test oversized JSON in POST requests | ✅ `test_security.sh` |

#### 2. Error Handling Tests - ✅ MOSTLY COVERED
| Test | Description | Status |
|------|-------------|--------|
| Backend unavailable | Sync when backend is down | ✅ `test_error_handling.sh` |
| Network timeout | Curl timeout handling | ✅ `test_error_handling.sh` |
| Malformed backend response | Non-JSON response handling | ✅ `test_error_handling.sh` |
| File read failure | Checksum calculation on locked file | ⏳ Not yet covered |
| inotify overflow | `IN_Q_OVERFLOW` handling | ⏳ Not yet covered |

#### 3. Edge Case Tests - ✅ MOSTLY COVERED
| Test | Description | Status |
|------|-------------|--------|
| Empty file sync | 0-byte audio file | ✅ `test_edge_cases.sh` |
| Large file sync | 100MB+ audio file (memory pressure) | ⏳ Not yet covered |
| Special characters | Filename with spaces, quotes, unicode | ✅ `test_edge_cases.sh` |
| Rapid create/delete | File deleted before sync completes | ✅ `test_edge_cases.sh` |
| Concurrent operations | Multiple files created simultaneously | ✅ `test_edge_cases.sh` |
| File modified during sync | Content changes while uploading | ⏳ Not yet covered |

#### 4. MultiSync/Timing Tests (MEDIUM PRIORITY)
| Test | Description | File:Line |
|------|-------------|-----------|
| Media open event | `SendMediaOpenPacket()` | `FPPStreamPlugin.cpp:350` |
| Media sync start | `SendMediaSyncStartPacket()` | `FPPStreamPlugin.cpp:361` |
| Media sync stop | `SendMediaSyncStopPacket()` | `FPPStreamPlugin.cpp:372` |
| Timing throttle | Verify 250ms throttling works | `FPPStreamPlugin.cpp:384` |
| Backend offline during playback | Timing events when backend down | `FPPStreamPlugin.cpp:407` |

#### 5. Configuration Tests (LOW PRIORITY)
| Test | Description |
|------|-------------|
| Environment variables | Custom `FPP_STREAM_*` values |
| Invalid config values | Non-numeric timeout values |
| Queue size limits | Exceed `MAX_QUEUE_SIZE` |

#### 6. Unit Tests (NONE EXIST)
| Function | File:Line | Notes |
|----------|-----------|-------|
| `isValidPath()` | `FPPStreamPlugin.cpp:569` | Path traversal prevention |
| `calculateChecksum()` | `FPPStreamPlugin.cpp:1188` | SHA256 calculation |
| URL encoding | `FPPStreamPlugin.cpp:1491` | Manual URL encoder |
| `jsonResponse()` | `FPPStreamPlugin.cpp:549` | HTTP response builder |
| `jsonError()` | `FPPStreamPlugin.cpp:559` | Error response builder |

#### 7. PHP Tests (NONE EXIST)
| Test | File | Description |
|------|------|-------------|
| Backend offline | `status.php` | Graceful degradation |
| Invalid API response | `status.php` | Non-JSON handling |
| Timeout handling | `status.php` | 2-second timeout behavior |

---

## Performance Issues

### Critical (Fix Soon)

| ID | Issue | Location | Impact |
|----|-------|----------|--------|
| **P1** | Blocking `sleep()` in timer callback | `FPPStreamPlugin.cpp:1615` | Freezes FPP event loop for up to 3 seconds during retry |
| **P2** | Triple file I/O for sync | `FPPStreamPlugin.cpp:1249-1344` | Same file read 3x (checksum, buffer, curl) |
| **P3** | Nested mutex lock in loop | `FPPStreamPlugin.cpp:251-259` | N lock acquisitions instead of 1 |

### High (Should Fix)

| ID | Issue | Location | Impact |
|----|-------|----------|--------|
| **P4** | O(n) vector search | `FPPStreamPlugin.cpp:822,900` | `std::find()` on vector in hot path |
| **P5** | Dead code - unused buffer | `FPPStreamPlugin.cpp:1276` | Memory allocated but never used |
| **P6** | Repeated `stat()` calls | `FPPStreamPlugin.cpp:1561,1601,1625` | 3 syscalls for same file |

### Medium (Consider Fixing)

| ID | Issue | Location | Impact |
|----|-------|----------|--------|
| **P7** | Fixed checksum buffer | `FPPStreamPlugin.cpp:1208` | Ignores `configReadBufferSize_` |
| **P8** | Inefficient set-to-vector copy | `FPPStreamPlugin.cpp:1588` | Could use `swap()` |
| **P9** | String concat in loops | `FPPStreamPlugin.cpp:1127,1151` | Temporary string per iteration |
| **P10** | Sequential PHP requests | `status.php:14-27,94-98` | Blocking curl, no parallelization |

---

## Security Considerations

### Implemented (Good)

| Feature | Location | Notes |
|---------|----------|-------|
| Path traversal prevention | `FPPStreamPlugin.cpp:569-594` | `isValidPath()` checks for `..` |
| Music dir containment | `FPPStreamPlugin.cpp:582` | Validates path starts with `musicDir_` |
| HTML escaping in PHP | `status.php` | Uses `htmlspecialchars()` |

### Potential Concerns (Review)

| ID | Issue | Location | Risk |
|----|-------|----------|------|
| **S1** | No backend URL validation | `FPPStreamPlugin.cpp:1870` | Accepts any URL string |
| **S2** | No rate limiting on registration | `FPPStreamPlugin.cpp:1855` | Could spam backend URL changes |
| **S3** | Curl follows redirects (default) | `FPPStreamPlugin.cpp` | Could be redirected to internal services |
| **S4** | No input length limits | `FPPStreamPlugin.cpp:1857` | Large JSON payload could cause issues |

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

### Immediate (Before Release)

1. **Fix blocking sleep in timer** (P1)
   - Replace `sleep()` with async retry queue or FPP timer
   - File: `FPPStreamPlugin.cpp:1615`

2. **Add security tests**
   - Path traversal test
   - Backend URL validation test

3. **Fix nested mutex lock** (P3)
   - Move `filesToSyncMutex` lock outside the loop
   - File: `FPPStreamPlugin.cpp:251-259`

### Short-Term

4. **Fix triple file I/O** (P2)
   - Calculate checksum while reading file for upload
   - Or use streaming upload with chunked checksum

5. **Change vector to set** (P4)
   - Change `filesToDeleteFromBackend` from `std::vector` to `std::set`
   - File: `FPPStreamPlugin.cpp:137`

6. **Remove dead code** (P5)
   - Remove unused buffer allocation at line 1276

7. **Add edge case tests**
   - Empty file, large file, special characters

### Long-Term

8. **Add unit tests**
   - Extract testable functions
   - Add GoogleTest or similar framework

9. **Add PHP tests**
   - Test graceful degradation

10. **Performance monitoring**
    - Add timing metrics for sync operations
    - Track retry rates

---

## Test Coverage Metrics

| Category | Covered | Missing | Coverage |
|----------|---------|---------|----------|
| HTTP Endpoints | 14 | 0 | **100%** |
| Error Handling | 10 | 2 | **83%** |
| Security | 9 | 0 | **100%** |
| Edge Cases | 10 | 2 | **83%** |
| MultiSync | 0 | 5 | 0% |
| Configuration | 0 | 3 | 0% |
| Unit Tests | 0 | 5 | 0% |
| **Total** | **43** | **17** | **72%** |

---

## Files Affected

| File | Issues | Priority |
|------|--------|----------|
| `src/FPPStreamPlugin.cpp` | P1, P2, P3, P4, P5, P6, P7, P8, P9, S1, S2, S3, S4 | High |
| `status.php` | P10 | Medium |
| `tests/` | Missing security, edge case, unit tests | High |

---

*This report was generated by analyzing the codebase for performance anti-patterns, test coverage gaps, and security considerations.*
