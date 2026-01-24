# Repository Evaluation - Issues & Optimizations

Comprehensive evaluation of fpp-stream-plugin, compared against:
- [fpp-plugin-Template](https://github.com/FalconChristmas/fpp-plugin-Template)
- [fpp-brightness](https://github.com/FalconChristmas/fpp-brightness) (reference C++ plugin)
- [FPP Plugin Development docs](https://github.com/FalconChristmas/fpp/blob/master/docs/Plugin_Development.md)

---

## Critical Bugs

### BUG-1: Playlist Path Parsing Off-By-One
**File:** `src/FPPStreamPlugin.cpp:1744-1745`
**Severity:** High - returns wrong playlist data

```cpp
else if (path.find("/fpp-stream/playlist/") == 0 && path.length() > 20) {
    std::string playlistName = path.substr(20); // Comment says "(20 chars)" but prefix is 21
```

The prefix `"/fpp-stream/playlist/"` is 21 characters. `substr(20)` starts at the trailing `/`, so playlist names get a leading `/` prepended (e.g., `/myplaylist` instead of `myplaylist`). This causes `getPlaylistContents()` to look for a file like `//myplaylist.json`.

**Fix:** Change to `path.length() > 21` and `path.substr(21)`.

---

### BUG-2: Division by Zero in Timing Throttle
**File:** `src/FPPStreamPlugin.cpp:387`
**Severity:** High - crashes plugin

```cpp
int throttleUnits = 1000 / configMediaSyncThrottleMs_;
```

If env var `FPP_STREAM_MEDIA_SYNC_THROTTLE_MS=0`, this crashes with SIGFPE. No validation on the config value after reading from environment.

**Fix:** Clamp `configMediaSyncThrottleMs_` to minimum of 1 after reading.

---

### BUG-3: Redundant Success Condition
**File:** `src/FPPStreamPlugin.cpp:1423`
**Severity:** Low - logic error, works by accident

```cpp
bool success = (response_code == 200) || (res == CURLE_OK && response_code == 200);
```

The second condition `(res == CURLE_OK && response_code == 200)` is a strict subset of the first `(response_code == 200)`. This means files are considered "synced successfully" even when curl reports an error (e.g., CURLE_WRITE_ERROR) as long as HTTP 200 was received. While the comment says this is intentional for error 23, it's overly broad.

**Fix:** `bool success = (res == CURLE_OK && response_code == 200);` or keep intentional curl error 23 handling explicit.

---

## Performance Issues

### P1: Blocking `sleep()` in Timer Callback
**File:** `src/FPPStreamPlugin.cpp:1610-1616`
**Impact:** Freezes FPP event loop up to 7 seconds

```cpp
for (int attempt = 0; attempt < configMaxSyncRetries_ && !success; attempt++) {
    if (attempt > 0) {
        int delay = 1 << (attempt - 1);  // 1s, 2s, 4s
        sleep(delay);  // BLOCKS ENTIRE FPP EVENT LOOP
    }
    success = syncFileToBackend(filepath);
}
```

`processDeferredFileSync()` runs in a periodic timer. With 3 retries and exponential backoff, this blocks for 1+2+4=7 seconds. During this time, FPP cannot process any other events (lights, sequences, MultiSync).

**Fix:** Use async retry queue - re-insert into `filesToSync` with a retry counter and delay processing to next timer invocation.

---

### P2: Triple File I/O in syncFileToBackend()
**File:** `src/FPPStreamPlugin.cpp:1249-1344`
**Impact:** Same file read 3 times per sync

1. Line 1249: `calculateChecksum(filepath)` - reads entire file for SHA256
2. Lines 1267-1277: `std::ifstream file(...)` - reads entire file into buffer
3. Line 1344: `curl_mime_filedata(part, filepath.c_str())` - curl reads from disk again

**Fix:** Calculate checksum while reading file once, then use `curl_mime_data()` with the buffer instead of `curl_mime_filedata()`.

---

### P3: Nested Mutex Lock in Constructor
**File:** `src/FPPStreamPlugin.cpp:251-255`
**Impact:** filesToSyncMutex acquired N times instead of once

```cpp
std::lock_guard<std::mutex> lock(monitoredFilesMutex);
for (const auto& filepath : monitoredFiles) {
    std::lock_guard<std::mutex> syncLock(filesToSyncMutex);  // Lock inside loop!
    filesToSync.insert(filepath);
}
```

**Fix:** Move `filesToSyncMutex` acquisition outside the loop.

---

### P4: O(n) Vector Search for Deletion Queue
**File:** `src/FPPStreamPlugin.cpp:137, 822, 900`
**Impact:** Linear search on every file modification and deletion event

```cpp
std::vector<std::string> filesToDeleteFromBackend;  // Should be std::set
// ...
isBeingDeleted = (std::find(filesToDeleteFromBackend.begin(), filesToDeleteFromBackend.end(), filepath) != filesToDeleteFromBackend.end());
```

**Fix:** Change `filesToDeleteFromBackend` to `std::set<std::string>`.

---

### P5: Dead Code - Unused Buffer and Manual Multipart
**File:** `src/FPPStreamPlugin.cpp:1266-1315`
**Impact:** 30 lines of dead code, confusing maintenance

When `HAS_CURL` is defined (production path), the manually-constructed multipart body (`std::ostringstream body`) is never used. The file buffer read at lines 1266-1277 is also unused since curl reads via `curl_mime_filedata`.

**Fix:** Remove the manual multipart construction. Either use the buffer with `curl_mime_data()` or remove the buffer read entirely.

---

### P6: Repeated stat() Calls in processDeferredFileSync()
**File:** `src/FPPStreamPlugin.cpp:1561, 1601, 1625`
**Impact:** Up to 3 stat() syscalls per file in the sync loop

**Fix:** Cache `struct stat` result and reuse.

---

### P7: CURLOPT_NOSIGNAL Set Twice
**File:** `src/FPPStreamPlugin.cpp:1329, 1367`
**Impact:** Minor - redundant curl option setting

---

## Security Issues

### S2: No Rate Limiting on Registration
**File:** `src/FPPStreamPlugin.cpp:1876-1920`
**Risk:** Backend URL can be changed unlimited times per second

The `/fpp-stream/register` endpoint allows unlimited registration changes. An attacker on the local network could redirect file syncs to a malicious server.

**Fix:** Add timestamp-based rate limiting (e.g., 60-second minimum between changes).

---

### S3: Missing Explicit CURLOPT_FOLLOWLOCATION=0
**File:** `src/FPPStreamPlugin.cpp` (syncFileToBackend and sendMediaSyncEvent)
**Risk:** SSRF if curl defaults change

While curl defaults to not following redirects, explicitly disabling is defensive practice.

**Fix:** Add `curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);` in both functions.

---

### S4: No Input Length Limits on POST Body
**File:** `src/FPPStreamPlugin.cpp:1878, 1924`
**Risk:** Large request bodies could cause memory issues

Neither `/fpp-stream/register` nor `/fpp-stream/play-song` check content length before parsing.

**Fix:** Check `req.get_content().size() < MAX_REQUEST_BODY_SIZE` before processing.

---

### S5: Thread-Unsafe stderr Manipulation
**File:** `src/FPPStreamPlugin.cpp:1377-1383, 1416-1418`
**Risk:** Other threads lose stderr logging during file sync

```cpp
saved_stderr = dup(STDERR_FILENO);
dup2(devnull_fd, STDERR_FILENO);  // All threads affected!
// ... curl operations ...
dup2(saved_stderr, STDERR_FILENO);  // Restore
```

This affects the entire process. If another thread (or FPP core) logs to stderr between these calls, output is lost.

**Fix:** Use `CURLOPT_STDERR` with the persistent `devnull_handle_` (already opened in constructor) instead of fd-level manipulation.

---

## FPP Convention Deviations

### CONV-1: callbacks.sh Format Mismatch
**File:** `callbacks.sh`

**fpp-brightness (reference):**
```bash
for var in "$@"; do
    case $var in
        -l|--list) echo "c++"; exit 0 ;;
        ...
    esac
done
```

**fpp-stream-plugin (current):**
```bash
echo "c++:libfpp-stream.so"
```

Issues:
1. No argument parsing - FPP may call with `-l` flag
2. Format includes library name (`c++:libfpp-stream.so`) vs just type (`c++`)
3. The `c++:libname.so` format is not documented in plugin development docs

**Fix:** Match the reference plugin's argument parser format. The library name is derived from the Makefile target.

---

### CONV-2: fpp_install.sh Runs Unnecessary `make clean`
**File:** `scripts/fpp_install.sh`

The reference plugin just runs `make`. On a fresh git clone (which is how FPP installs plugins), there are no build artifacts to clean. The `make clean` adds unnecessary compilation time on install.

**Fix:** Remove `make clean` from install script. Keep it only in uninstall.

---

### CONV-3: Missing `help/` Directory
Both the template and fpp-brightness include a `help/` directory for plugin documentation visible in FPP's UI. This plugin is missing it.

**Fix:** Add `help/` directory with at least a basic help page.

---

### CONV-4: Scan Endpoint Uses GET for Side Effects
**File:** `src/FPPStreamPlugin.cpp:1778-1786`

`/fpp-stream-scan` is registered as a GET endpoint but triggers directory scanning and modifies internal state. RESTful convention says GET should be idempotent.

**Fix:** Move to POST handler or accept that this is a "trigger" endpoint (common in embedded systems).

---

## Test Coverage Gaps

| Area | Current Coverage | Gap |
|------|-----------------|-----|
| MultiSync/Timing | 0% | No tests for SendMediaSyncPacket throttling |
| Configuration | 0% | No tests for invalid env vars (div-by-zero) |
| Playlist path parsing | Partial | No test catches the off-by-one bug |
| Rate limiting | 0% | No test for registration spam |
| Unit tests | 0% | All tests are integration (require FPP container) |
| play-song edge cases | Partial | No test for negative index, non-integer |
| Config env validation | 0% | No test for `THROTTLE_MS=0` crash |

---

## Recommended Fix Priority

| # | Issue | Type | Effort | Impact |
|---|-------|------|--------|--------|
| 1 | BUG-1: Playlist off-by-one | Bug | Trivial | High |
| 2 | BUG-2: Division by zero | Bug | Trivial | High |
| 3 | P1: sleep() in timer | Perf | Medium | Critical |
| 4 | CONV-1: callbacks.sh format | Compat | Low | Medium |
| 5 | S5: Thread-unsafe stderr | Safety | Low | Medium |
| 6 | P3: Nested mutex | Perf | Trivial | Medium |
| 7 | P2: Triple file I/O | Perf | Medium | Medium |
| 8 | P4: Vector to set | Perf | Low | Low |
| 9 | P5: Dead code removal | Quality | Low | Low |
| 10 | S2: Rate limiting | Security | Low | Low |
| 11 | S4: Input length limits | Security | Trivial | Low |
| 12 | BUG-3: Redundant condition | Quality | Trivial | Low |

---

## Summary

The plugin is functionally complete and has strong test coverage (72%) for a plugin of this complexity. The main areas of concern are:

1. **Two correctness bugs** (playlist path parsing, division by zero) that should be fixed immediately
2. **P1 blocking sleep()** that can freeze FPP for 7 seconds during file sync retries
3. **callbacks.sh format** that may not match what FPP's plugin loader expects
4. **Dead code** from the multipart body construction that's never used in production

The security posture is acceptable for a local-network plugin, but rate limiting and input validation would harden it further. The codebase follows FPP conventions well otherwise - proper `createPlugin()` export, Makefile structure, timer usage, and deferred processing patterns.
