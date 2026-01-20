# Code Review Criteria

Rules for reviewing pull requests in the FPP Stream Plugin. Check these patterns before merging.

## Critical Issues (Must Fix Before Merge)

### Performance Issues

#### P1: Blocking sleep() in Event Loop
**Location:** `FPPStreamPlugin.cpp:syncFileToBackend()`
**Impact:** Freezes FPP event loop for up to 3 seconds during retry

```cpp
// ❌ BAD - Blocks event loop
if (retryCount < maxRetries) {
    sleep(3);  // Freezes entire FPP!
    return syncFileToBackend(path, retryCount + 1);
}

// ✅ GOOD - Async retry queue
if (retryCount < maxRetries) {
    scheduleRetry(path, std::chrono::seconds(3));
    return false;
}
```

**Fix:** Replace with async retry queue or FPP timer scheduling.

---

#### P2: Triple File I/O During Sync
**Location:** `FPPStreamPlugin.cpp:syncFileToBackend()`
**Impact:** Same file read 3x (checksum, buffer, curl)

```cpp
// ❌ BAD - Read file 3 times
std::string checksum = calculateChecksum(path);  // Read 1
std::vector<char> buffer = readEntireFile(path); // Read 2
curl_mime_filedata(mime, path.c_str());          // Read 3

// ✅ GOOD - Read once, calculate checksum while reading
std::vector<char> buffer;
std::string checksum = calculateChecksumAndRead(path, buffer);
curl_mime_data(mime, buffer.data(), buffer.size());
```

**Fix:** Calculate checksum while reading file for upload.

---

#### P3: Nested Mutex Lock in Loop
**Location:** `FPPStreamPlugin.cpp:processDeferredFileMonitoring()`
**Impact:** N lock acquisitions instead of 1

```cpp
// ❌ BAD - Lock inside loop
for (const auto& file : filesToProcess) {
    std::lock_guard<std::mutex> lock(filesToSyncMutex);
    syncFile(file);
}

// ✅ GOOD - Lock outside loop
{
    std::lock_guard<std::mutex> lock(filesToSyncMutex);
    for (const auto& file : filesToProcess) {
        syncFile(file);
    }
}

// ✅ BETTER - Copy then process without lock
std::vector<std::string> filesCopy;
{
    std::lock_guard<std::mutex> lock(filesToSyncMutex);
    filesCopy = filesToProcess;
}
for (const auto& file : filesCopy) {
    syncFile(file);  // Process without holding lock
}
```

**Fix:** Move mutex lock outside loop or copy data first.

---

#### P4: O(n) Vector Search in Hot Path
**Location:** `FPPStreamPlugin.cpp:onFileChanged()`, `processDeletedFile()`
**Impact:** std::find() on vector instead of set lookup

```cpp
// ❌ BAD - O(n) search
std::vector<std::string> filesToDelete;
if (std::find(filesToDelete.begin(), filesToDelete.end(), path) != filesToDelete.end()) {
    // ...
}

// ✅ GOOD - O(1) or O(log n)
std::set<std::string> filesToDelete;
if (filesToDelete.count(path) > 0) {
    // ...
}
```

**Fix:** Change `filesToDeleteFromBackend` to `std::set`.

---

#### P5: Dead Code - Unused Buffer
**Location:** `FPPStreamPlugin.cpp:syncFileToBackend()`

```cpp
// ❌ BAD - Allocated but never used
std::vector<char> buffer(size);
curl_mime_filedata(mime, path.c_str());  // Reads file again!

// ✅ GOOD - Remove dead code
// Just use curl_mime_filedata directly OR use the buffer
```

**Fix:** Remove unused `std::vector<char> buffer(size)` line.

---

#### P6: Repeated stat() Calls
**Location:** `FPPStreamPlugin.cpp:syncFileToBackend()`
**Impact:** 3 syscalls for same file (line 1561, 1601, 1625)

```cpp
// ❌ BAD - stat() called 3 times
struct stat st1;
stat(path.c_str(), &st1);  // Call 1
// ... later ...
struct stat st2;
stat(path.c_str(), &st2);  // Call 2
// ... later ...
struct stat st3;
stat(path.c_str(), &st3);  // Call 3

// ✅ GOOD - Cache stat result
struct stat st;
if (stat(path.c_str(), &st) == 0) {
    size_t size = st.st_size;
    // Use st for all checks
}
```

**Fix:** Cache `struct stat` result and reuse.

---

### Code Quality Issues

#### Missing Error Handling

```cpp
// ❌ BAD - No check on fopen
FILE* f = fopen(path.c_str(), "rb");
// What if f is NULL?

// ✅ GOOD - Always check
FILE* f = fopen(path.c_str(), "rb");
if (!f) {
    LogErr(VB_PLUGIN, "Failed to open %s: %s\n", path.c_str(), strerror(errno));
    return false;
}
```

**Rule:** Always check return values from `fopen`, `stat`, `inotify_*`, etc.

---

#### Redundant Success Checks

```cpp
// ❌ BAD - Redundant check
if ((response_code == 200) || (res == CURLE_OK && response_code == 200)) {
    // Second condition is subset of first
}

// ✅ GOOD - Simplify
if (res == CURLE_OK && response_code == 200) {
    // ...
}
```

---

#### Magic Numbers

```cpp
// ❌ BAD - What is 20?
if (path.length() > 20) {
    // ...
}

// ✅ GOOD - Named constant
static constexpr size_t MIN_ABSOLUTE_PATH_LENGTH = 20;
if (path.length() > MIN_ABSOLUTE_PATH_LENGTH) {
    // ...
}
```

---

## Security Review Checklist

When reviewing PRs, verify:

### Path Validation
- [ ] All user-provided paths validated with `isValidPath()`
- [ ] No `..` traversal possible
- [ ] Paths contained within `musicDir_`

### Input Validation
- [ ] Backend URL validated (no arbitrary URLs accepted)
- [ ] JSON input size limited
- [ ] File sizes checked before processing

### Resource Management
- [ ] All file handles closed (RAII preferred)
- [ ] No resource leaks on error paths
- [ ] Proper cleanup in destructors

### Logging
- [ ] No sensitive data logged (paths OK, but no tokens/keys)
- [ ] Appropriate log levels used
- [ ] No log spam (e.g., logging every sync packet)

---

## Testing Requirements

Before merging:

### Must Have Tests
- [ ] All new HTTP endpoints tested (see `tests/test_plugin_endpoints.sh`)
- [ ] File lifecycle tested if modified (see `tests/test_file_sync_lifecycle.sh`)
- [ ] Security checks pass (see `tests/test_security.sh`)

### Test Coverage
- **HTTP Endpoints:** 100% (14 tests)
- **File Sync:** Good (5 tests)
- **Security:** 100% (9 tests)
- **Edge Cases:** 83% (10 tests)
- **Overall:** 72%

### Missing Coverage
- MultiSync/Timing: 0% (needs tests)
- Configuration: 0% (needs tests)
- Unit tests: 0% (needs GoogleTest setup)

---

## Review Process

1. **Run Tests**
   ```bash
   ./tests/run_tests.sh
   ```

2. **Check Build**
   ```bash
   make clean && make
   ```

3. **Lint C++ (if available)**
   ```bash
   g++ -fsyntax-only -std=c++17 -Wall -Wextra src/FPPStreamPlugin.cpp
   ```

4. **Check for Issues**
   - Search for P1-P6 patterns above
   - Verify security checklist
   - Check error handling
   - Look for blocking calls in callbacks

5. **Review Logs**
   - No log spam
   - Appropriate verbosity
   - No sensitive data

---

## Common Anti-Patterns to Reject

### ❌ Blocking in Callbacks
```cpp
void onFileChanged() {
    curl_easy_perform(curl);  // NO!
}
```

### ❌ Calling FileMonitor from Callbacks
```cpp
void onFileChanged() {
    FileMonitor::AddFile(path);  // DEADLOCK!
}
```

### ❌ No Path Validation
```cpp
void syncFile(const std::string& path) {
    // Missing: if (!isValidPath(path)) return;
}
```

### ❌ Ignoring Return Values
```cpp
stat(path.c_str(), &st);  // What if it fails?
curl_easy_perform(curl);  // Check result!
```

### ❌ Memory Leaks
```cpp
char* buffer = new char[size];
// ... no delete[] on error path
```

---

## Final Checks

Before approving PR:
- [ ] All tests pass
- [ ] No P1-P3 issues present (critical performance)
- [ ] Path validation on all user inputs
- [ ] Error handling on all syscalls
- [ ] No blocking calls in callbacks/timers
- [ ] RAII used for resource management
- [ ] Appropriate logging levels
- [ ] No code quality issues (magic numbers, dead code, etc.)
