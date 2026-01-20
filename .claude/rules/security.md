# Security Requirements

Security rules and patterns for FPP Stream Plugin development.

## Critical Security Issues

### S1: Backend URL Validation (MUST FIX)
**Risk:** Accepts any URL, could be redirected to internal services

```cpp
// ❌ BAD - No validation
void registerBackend(const std::string& url) {
    backendUrl_ = url;  // Accepts anything!
}

// ✅ GOOD - Validate URL format
void registerBackend(const std::string& url) {
    // Check scheme
    if (url.find("http://") != 0 && url.find("https://") != 0) {
        LogErr(VB_PLUGIN, "Invalid URL scheme\n");
        return;
    }

    // Check for suspicious patterns
    if (url.find("localhost") != std::string::npos ||
        url.find("127.0.0.1") != std::string::npos ||
        url.find("169.254.") != std::string::npos) {  // Link-local
        LogWarn(VB_PLUGIN, "Backend URL points to localhost/link-local\n");
    }

    // Optional: Parse and validate hostname/port
    backendUrl_ = url;
}
```

**Required Mitigations:**
- Validate URL format (http/https only)
- Whitelist allowed schemes
- Warn on localhost/internal IPs
- Consider URL parsing library for robust validation

---

### S2: No Rate Limiting on Registration (MUST FIX)
**Risk:** Could spam backend URL changes

```cpp
// ❌ BAD - Unlimited registration changes
void registerBackend(const std::string& url) {
    backendUrl_ = url;  // Can be called 1000x/sec
}

// ✅ GOOD - Rate limit with timestamps
#include <chrono>

std::chrono::steady_clock::time_point lastRegistration_;
static constexpr int MIN_REGISTRATION_INTERVAL_SEC = 60;

bool registerBackend(const std::string& url) {
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
        now - lastRegistration_
    ).count();

    if (elapsed < MIN_REGISTRATION_INTERVAL_SEC) {
        LogWarn(VB_PLUGIN, "Registration rate limited (wait %ld seconds)\n",
                MIN_REGISTRATION_INTERVAL_SEC - elapsed);
        return false;
    }

    backendUrl_ = url;
    lastRegistration_ = now;
    return true;
}
```

**Alternative:** Require authentication token for registration.

---

### S3: Curl Follows Redirects (MEDIUM RISK)
**Risk:** Could be redirected to internal services (SSRF)

```cpp
// ❌ BAD - Default curl settings
CURL* curl = curl_easy_init();
// curl follows redirects by default!

// ✅ GOOD - Disable or limit redirects
curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);

// ✅ ACCEPTABLE - Limit redirect count
curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 3L);
```

**Recommendation:** Disable redirects (`FOLLOWLOCATION = 0`) for production.

---

### S4: No Input Length Limits (MEDIUM RISK)
**Risk:** Large JSON payloads could cause issues

```cpp
// ❌ BAD - No size limit
std::string json_body;
// Read entire POST body regardless of size

// ✅ GOOD - Limit request body size
static constexpr size_t MAX_REQUEST_BODY_SIZE = 1024 * 1024;  // 1MB

bool readRequestBody(httpserver::http_request& req, std::string& body) {
    body = req.get_content();

    if (body.size() > MAX_REQUEST_BODY_SIZE) {
        LogErr(VB_PLUGIN, "Request body too large: %zu bytes\n", body.size());
        return false;
    }

    return true;
}
```

**Limits to Consider:**
- POST body: 1MB max
- URL length: 2KB max
- Filename length: 255 bytes max
- Queue sizes: 1000 items max (already implemented)

---

## Path Traversal Prevention (CRITICAL)

### Required Pattern

**Always validate paths** before:
- Syncing to backend
- Adding to FileMonitor
- Returning in API responses
- Any file operations

```cpp
bool isValidPath(const std::string& path) {
    // 1. Check for ".." to prevent traversal
    if (path.find("..") != std::string::npos) {
        LogErr(VB_PLUGIN, "Path traversal attempt: %s\n", path.c_str());
        return false;
    }

    // 2. Ensure path starts with musicDir_ (containment)
    if (path.find(musicDir_) != 0) {
        LogErr(VB_PLUGIN, "Path outside music directory: %s\n", path.c_str());
        return false;
    }

    // 3. Optional but recommended: Resolve canonical path
    char resolved[PATH_MAX];
    if (realpath(path.c_str(), resolved)) {
        std::string canonicalPath(resolved);
        if (canonicalPath.find(musicDir_) != 0) {
            LogErr(VB_PLUGIN, "Canonical path outside music dir: %s\n", resolved);
            return false;
        }
    } else {
        // File doesn't exist yet, but prefix check above is sufficient
    }

    return true;
}
```

### Usage Example

```cpp
void syncFile(const std::string& path) {
    // ALWAYS validate first
    if (!isValidPath(path)) {
        LogErr(VB_PLUGIN, "Invalid path rejected: %s\n", path.c_str());
        return;
    }

    // Now safe to proceed
    // ...
}
```

---

## HTML/XSS Prevention in PHP

The plugin includes PHP files for FPP web UI. Prevent XSS:

```php
<!-- ❌ BAD - Direct output -->
<div><?php echo $user_input; ?></div>

<!-- ✅ GOOD - Escape HTML -->
<div><?php echo htmlspecialchars($user_input, ENT_QUOTES, 'UTF-8'); ?></div>
```

**Files to Check:**
- `status.php`
- `about.php`

**Rule:** Always use `htmlspecialchars()` for any dynamic content.

---

## API Security

### Endpoint Protection

Currently, plugin endpoints are **unprotected**. Consider:

```cpp
// Option 1: API key in header
bool validateApiKey(httpserver::http_request& req) {
    std::string apiKey = req.get_header("X-API-Key");
    std::string expectedKey = getenv("FPP_STREAM_API_KEY");

    if (expectedKey.empty()) {
        LogWarn(VB_PLUGIN, "API key not configured\n");
        return true;  // Allow if not configured (dev mode)
    }

    return apiKey == expectedKey;  // TODO: Use constant-time compare
}

// Option 2: IP whitelist
bool validateSourceIP(httpserver::http_request& req) {
    std::string clientIP = req.get_requestor();

    // Allow localhost
    if (clientIP == "127.0.0.1" || clientIP == "::1") {
        return true;
    }

    // Check whitelist
    for (const auto& allowedIP : allowedIPs_) {
        if (clientIP == allowedIP) {
            return true;
        }
    }

    LogWarn(VB_PLUGIN, "Rejected request from %s\n", clientIP.c_str());
    return false;
}
```

**Recommendation:** IP whitelist for local network + optional API key.

---

## Data Sanitization

### JSON Parsing

```cpp
// Always validate JSON structure
Json::Value root;
Json::Reader reader;

if (!reader.parse(body, root)) {
    LogErr(VB_PLUGIN, "Invalid JSON: %s\n",
           reader.getFormattedErrorMessages().c_str());
    return httpserver::http_response::builder()
        .code(400)
        .content("Invalid JSON")
        .build();
}

// Check required fields exist
if (!root.isMember("url") || !root["url"].isString()) {
    return httpserver::http_response::builder()
        .code(400)
        .content("Missing or invalid 'url' field")
        .build();
}

std::string url = root["url"].asString();
```

### Filename Sanitization

```cpp
bool isSafeFilename(const std::string& filename) {
    // Check length
    if (filename.empty() || filename.length() > 255) {
        return false;
    }

    // Check for path separators
    if (filename.find('/') != std::string::npos ||
        filename.find('\\') != std::string::npos) {
        return false;
    }

    // Check for null bytes
    if (filename.find('\0') != std::string::npos) {
        return false;
    }

    return true;
}
```

---

## Logging Security

### DO Log
✅ File paths (non-sensitive)
✅ HTTP status codes
✅ Error messages
✅ Configuration changes

### DON'T Log
❌ API keys or tokens
❌ User passwords (N/A for this plugin)
❌ Full request bodies (may contain secrets)
❌ Session IDs

```cpp
// ❌ BAD - Logs API key
LogInfo(VB_PLUGIN, "Using API key: %s\n", apiKey.c_str());

// ✅ GOOD - Logs presence only
LogInfo(VB_PLUGIN, "API key configured: %s\n",
        apiKey.empty() ? "no" : "yes");
```

---

## Resource Limits

Already implemented (good!):

```cpp
// Queue size limits prevent DoS
static constexpr size_t MAX_QUEUE_SIZE = 1000;

if (filesToSync.size() >= MAX_QUEUE_SIZE) {
    LogWarn(VB_PLUGIN, "Sync queue full (%zu items)\n", MAX_QUEUE_SIZE);
    return;
}
```

**Verify limits on:**
- `filesToSync` ✅
- `filesToMonitor` ✅
- `filesToRemove` ✅
- `filesToDeleteFromBackend` ✅

---

## Security Review Checklist

When reviewing PRs, check:

### Input Validation
- [ ] All user inputs validated (paths, URLs, JSON)
- [ ] No path traversal possible
- [ ] String lengths checked
- [ ] Filenames sanitized

### Resource Protection
- [ ] Queue size limits enforced
- [ ] Request body size limited
- [ ] No unbounded loops or allocations

### API Security
- [ ] Sensitive endpoints protected (if applicable)
- [ ] Rate limiting on registration
- [ ] Backend URL validated

### Safe curl Usage
- [ ] Timeouts set
- [ ] Redirects disabled or limited
- [ ] Error codes checked
- [ ] No SSRF vulnerabilities

### Output Encoding
- [ ] PHP uses `htmlspecialchars()`
- [ ] No sensitive data logged
- [ ] JSON responses properly formatted

---

## Threat Model

### Threats We Protect Against
✅ Path traversal attacks
✅ XSS in web UI
✅ Resource exhaustion (queue limits)
✅ SSRF via curl redirects (if S3 fixed)

### Threats NOT Addressed (Out of Scope)
- Authentication: Plugin assumes trusted local network
- Encryption: HTTP not HTTPS (FPP limitation)
- DDoS: Rate limiting basic, not production-grade

### Assumptions
- Plugin runs on trusted FPP device
- Backend is trusted (once registered)
- Network is local/trusted (home network)
- Physical access is controlled

---

## Security Testing

### Manual Tests
```bash
# Test path traversal
curl "http://localhost:32322/api/plugin/fpp-stream-status?file=../../../../etc/passwd"

# Test long input
python3 -c "print('A' * 10000000)" | curl -X POST -d @- http://localhost:32322/api/plugin/fpp-stream/register

# Test invalid JSON
curl -X POST -d "not json" http://localhost:32322/api/plugin/fpp-stream/register
```

### Automated Tests
See `tests/test_security.sh` (9 tests, 100% coverage):
- Path traversal attempts
- XSS in PHP output
- Special characters
- Invalid JSON

---

## References

- OWASP Top 10: https://owasp.org/www-project-top-ten/
- CWE-22 (Path Traversal): https://cwe.mitre.org/data/definitions/22.html
- CWE-918 (SSRF): https://cwe.mitre.org/data/definitions/918.html
