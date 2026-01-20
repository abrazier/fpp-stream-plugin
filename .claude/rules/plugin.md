# FPP Plugin Development Rules

C++ patterns and FPP integration best practices for the FPP Stream Plugin.

## FPP Integration Patterns

### Deferred Processing (Critical Pattern)

**Why:** FileMonitor callbacks and inotify handlers cannot:
- Call back into FileMonitor (deadlock)
- Perform blocking I/O like curl (freezes event loop)
- Modify data structures being iterated over

**Pattern:** Use queues + timer callbacks

```cpp
// BAD - Blocks in callback
void onFileEvent(const std::string& path) {
    curl_easy_perform(curl);  // Blocks FPP event loop!
    FileMonitor::AddFile(path);  // Deadlock risk!
}

// GOOD - Queue for deferred processing
std::set<std::string> filesToSync;
std::mutex filesToSyncMutex;

void onFileEvent(const std::string& path) {
    std::lock_guard<std::mutex> lock(filesToSyncMutex);
    filesToSync.insert(path);  // Queue only
}

void timerCallback() {
    // Process queue outside callback context
    for (const auto& file : filesToSync) {
        syncFileToBackend(file);  // Safe to block here
    }
}
```

### MultiSync Integration

**Required Methods:**
- `SendSyncPacket()` - Pushed at 250ms intervals (4x/sec)
- `SendMediaSyncStartPacket()` - Media playback start
- `SendMediaSyncStopPacket()` - Media playback stop

**Rules:**
- Always throttle sync packets (don't spam)
- Send timing data with `timestamp_ms` field
- POST to backend, don't use Unix sockets (unlike PulseMesh)

### Logging Verbosity

```cpp
// Use appropriate log levels
LogErr(VB_PLUGIN, "Critical error\n");      // Errors only
LogWarn(VB_PLUGIN, "Warning\n");            // Warnings
LogInfo(VB_PLUGIN, "Important event\n");    // Important events only
LogDebug(VB_PLUGIN, "Verbose debug\n");     // Debug info

// DON'T spam logs
// ❌ LogDebug on every sync packet (4x/sec)
// ✅ LogInfo when sync starts/stops only
```

## C++ Best Practices

### Memory Management

```cpp
// GOOD - Use RAII
{
    std::lock_guard<std::mutex> lock(mutex);
    // Auto-unlocked when scope exits
}

// GOOD - Smart pointers
std::unique_ptr<Resource> resource = std::make_unique<Resource>();

// BAD - Manual memory management
Resource* resource = new Resource();
// Easy to forget delete or leak on exception
```

### Error Handling

```cpp
// GOOD - Check all syscalls
int fd = inotify_init();
if (fd < 0) {
    LogErr(VB_PLUGIN, "inotify_init failed: %s\n", strerror(errno));
    return false;
}

// GOOD - Check file operations
FILE* f = fopen(path.c_str(), "rb");
if (!f) {
    LogErr(VB_PLUGIN, "Failed to open %s: %s\n", path.c_str(), strerror(errno));
    return false;
}
```

### Mutex Usage

```cpp
// BAD - Nested locks in loop
for (const auto& file : files) {
    std::lock_guard<std::mutex> lock(mutex);  // Lock N times!
    process(file);
}

// GOOD - Lock once outside loop
{
    std::lock_guard<std::mutex> lock(mutex);
    for (const auto& file : files) {
        process(file);
    }
}

// GOOD - Copy then process without lock
std::vector<std::string> filesCopy;
{
    std::lock_guard<std::mutex> lock(mutex);
    filesCopy = files;  // Quick copy
}
for (const auto& file : filesCopy) {
    process(file);  // Process without holding lock
}
```

### Efficient File I/O

```cpp
// BAD - Read file 3 times
std::string checksum = calculateChecksum(path);  // Read 1
std::vector<char> buffer = readFile(path);       // Read 2
curl_easy_setopt(curl, CURLOPT_READDATA, path); // Read 3

// GOOD - Read once
std::vector<char> buffer;
std::string checksum = calculateChecksumWhileReading(path, buffer);
curl_mime_data(mime, buffer.data(), buffer.size());
```

### String Operations

```cpp
// BAD - String concat in loop
std::string result;
for (const auto& item : items) {
    result += item + ",";  // Creates temporary on each iteration
}

// GOOD - Use stringstream
std::ostringstream oss;
for (const auto& item : items) {
    oss << item << ",";
}
std::string result = oss.str();
```

## Configuration

**Environment Variables:** All settings should be configurable

```cpp
// Template for type-safe environment variable reading
template<typename T>
T getEnvValue(const char* name, T defaultValue) {
    const char* val = getenv(name);
    if (!val) return defaultValue;

    if constexpr (std::is_same_v<T, int>) {
        return std::atoi(val);
    } else if constexpr (std::is_same_v<T, std::string>) {
        return std::string(val);
    }
    return defaultValue;
}

// Usage
int timeout = getEnvValue("FPP_STREAM_CURL_TIMEOUT", 30);
```

## libcurl Usage

### Thread Safety

```cpp
// ONE TIME - Application init (use mutex guard)
static std::mutex curl_init_mutex;
static bool curl_initialized = false;

{
    std::lock_guard<std::mutex> lock(curl_init_mutex);
    if (!curl_initialized) {
        curl_global_init(CURL_GLOBAL_ALL);
        curl_initialized = true;
    }
}
```

### Error Handling

```cpp
// Check curl result AND HTTP status
CURLcode res = curl_easy_perform(curl);
long response_code = 0;
curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response_code);

if (res == CURLE_OK && response_code == 200) {
    // Success
} else {
    LogErr(VB_PLUGIN, "curl failed: %s (HTTP %ld)\n",
           curl_easy_strerror(res), response_code);
}
```

### Timeouts

```cpp
// Always set timeouts
curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
```

## Path Validation (Security Critical)

```cpp
bool isValidPath(const std::string& path) {
    // Check for path traversal
    if (path.find("..") != std::string::npos) {
        return false;
    }

    // Ensure path is within music directory
    if (path.find(musicDir_) != 0) {
        return false;
    }

    // Optional: Resolve canonical path and verify containment
    char resolved[PATH_MAX];
    if (realpath(path.c_str(), resolved)) {
        if (std::string(resolved).find(musicDir_) != 0) {
            return false;
        }
    }

    return true;
}
```

## Performance

### Avoid Blocking in Timers

```cpp
// BAD - Blocks event loop during retry
void timerCallback() {
    if (!syncFile()) {
        sleep(3);  // Freezes FPP for 3 seconds!
        syncFile();
    }
}

// GOOD - Use async retry queue
void timerCallback() {
    if (!syncFile()) {
        scheduleRetry(file, delay);  // Queue for later
    }
}
```

### Use Appropriate Data Structures

```cpp
// BAD - O(n) search on vector
std::vector<std::string> files;
if (std::find(files.begin(), files.end(), path) != files.end()) {
    // ...
}

// GOOD - O(1) or O(log n) with set
std::set<std::string> files;
if (files.count(path) > 0) {
    // ...
}
```

## Constants and Magic Numbers

```cpp
// BAD - Magic numbers
if (path.length() > 20) {  // What is 20?
    // ...
}

// GOOD - Named constants
static constexpr size_t MIN_ABSOLUTE_PATH_LENGTH = 20;
if (path.length() > MIN_ABSOLUTE_PATH_LENGTH) {
    // ...
}
```

## DO / DON'T Summary

### DO
✅ Use deferred processing queues for all blocking operations
✅ Validate all paths with `isValidPath()` before use
✅ Check return values from all syscalls and file operations
✅ Use RAII (lock_guard, unique_ptr, etc.)
✅ Log at appropriate verbosity levels
✅ Set curl timeouts
✅ Use environment variables for configuration

### DON'T
❌ Block in FileMonitor callbacks
❌ Call FileMonitor functions from within callbacks
❌ Perform curl operations in inotify handlers
❌ Sleep in timer callbacks
❌ Use raw pointers when smart pointers work
❌ Ignore syscall return values
❌ Create nested locks in loops
❌ Read the same file multiple times
