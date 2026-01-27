#include <fpp-pch.h>

#include <httpserver.hpp>
#include <dirent.h>
#include <sys/stat.h>
#include <set>
#include <mutex>
#include <atomic>
#include <map>
#include <functional>
#include <cstring>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <vector>
#include <algorithm>
#include <chrono>
#include "common.h"
#include "Plugin.h"
#include "Plugins.h"
#include "log.h"
#include "Player.h"
#include "FileMonitor.h"
#include "settings.h"
#include "mediaoutput/mediaoutput.h"
#include "Timers.h"
#include "MultiSync.h"

#if __has_include(<sys/inotify.h>)
#define HAS_INOTIFY 1
#include <sys/inotify.h>
#endif

#if __has_include(<openssl/evp.h>)
#define HAS_OPENSSL 1
#include <openssl/evp.h>
#endif

#if __has_include(<curl/curl.h>)
#define HAS_CURL 1
#include <curl/curl.h>

// Static flag to ensure curl_global_init is only called once
static bool curl_initialized = false;
static std::mutex curl_init_mutex;
#endif

// ============================================================================
// Configuration Defaults
// These values can be overridden via environment variables
// ============================================================================

// Timer intervals (milliseconds)
static const int DEFAULT_DEFERRED_MONITOR_INTERVAL_MS = 100;    // How often to process deferred file operations
static const int DEFAULT_FILE_SYNC_INTERVAL_MS = 5000;          // How often to sync files to backend

// Queue and buffer sizes
static const size_t DEFAULT_MAX_QUEUE_SIZE = 1000;              // Maximum files in any queue
static const size_t DEFAULT_READ_BUFFER_SIZE = 16384;           // Buffer size for file reads

// Network timeouts (seconds)
static const long DEFAULT_CURL_TIMEOUT = 30;                    // Total request timeout
static const long DEFAULT_CURL_CONNECT_TIMEOUT = 10;            // Connection timeout

// Retry configuration
static const int DEFAULT_MAX_SYNC_RETRIES = 3;                  // Number of sync retry attempts

// Media sync timing configuration
static const int DEFAULT_MEDIA_SYNC_THROTTLE_MS = 250;          // Send timing updates every 250ms (more responsive than PulseMesh's 500ms)

// Input validation limits
static constexpr size_t MAX_REQUEST_BODY_SIZE = 1024 * 1024;    // 1MB max POST body

// Template helper to get typed value from environment variable with default
template<typename T>
static T getEnvValue(const char* name, T defaultValue, T (*converter)(const std::string&)) {
    const char* value = getenv(name);
    if (value) {
        try {
            return converter(std::string(value));
        } catch (...) {
            // Invalid value, use default
        }
    }
    return defaultValue;
}

// Convenience wrappers for common types
static int getEnvInt(const char* name, int defaultValue) {
    return getEnvValue<int>(name, defaultValue, [](const std::string& s) { return std::stoi(s); });
}

static long getEnvLong(const char* name, long defaultValue) {
    return getEnvValue<long>(name, defaultValue, [](const std::string& s) { return std::stol(s); });
}

static size_t getEnvSizeT(const char* name, size_t defaultValue) {
    return getEnvValue<size_t>(name, defaultValue, [](const std::string& s) { return static_cast<size_t>(std::stoul(s)); });
}

class FPPStreamPlugin : public FPPPlugins::Plugin, public FPPPlugins::APIProviderPlugin, public MultiSyncPlugin, public httpserver::http_resource {
private:
    // Track which files we're monitoring to avoid duplicates
    std::set<std::string> monitoredFiles;
    std::mutex monitoredFilesMutex;
    
    // Media sync state (for MultiSyncPlugin - pushed timing from FPP)
    std::atomic<int> lastSyncQuarterSecond_{-1};  // Throttle to 250ms updates (4x/sec vs PulseMesh's 2x/sec)
    std::string currentMediaFile_;
    std::mutex mediaSyncMutex_;
    int configMediaSyncThrottleMs_;

    // Queue of files to monitor (deferred to avoid deadlock)
    std::vector<std::string> filesToMonitor;
    std::mutex filesToMonitorMutex;

    // Queue of files to remove from FileMonitor (deferred to avoid deadlock)
    std::vector<std::string> filesToRemove;
    std::mutex filesToRemoveMutex;

    // Metrics for determining optimal throttle value (atomic for thread safety)
    std::atomic<int> totalFileEvents{0};
    std::atomic<int> fileCreatedEvents{0};
    std::atomic<int> fileModifiedEvents{0};
    std::atomic<int> fileDeletedEvents{0};
    std::atomic<int> syncSuccessCount{0};
    std::atomic<int> syncFailCount{0};

    // Inotify for music directory monitoring (handles IN_CREATE, IN_DELETE, IN_MOVED_TO)
    int musicDirInotifyFd_ = -1;
    int musicDirWatchFd_ = -1;
    std::string musicDir_;

    // File sync queue (deferred to avoid blocking inotify callbacks)
    // Using set instead of vector to automatically deduplicate (same file queued multiple times)
    std::set<std::string> filesToSync;
    std::mutex filesToSyncMutex;

    // File deletion notification queue (deferred to avoid blocking FileMonitor callbacks)
    std::set<std::string> filesToDeleteFromBackend;
    std::mutex filesToDeleteFromBackendMutex;

    // Retry counter for failed file syncs (tracks attempts per file path)
    std::map<std::string, int> syncRetryCount;
    // Note: protected by filesToSyncMutex (same lock as filesToSync)

    // Backend URL configuration
    std::string backendUrl_;
    bool backendRegistered_;
    std::chrono::steady_clock::time_point lastRegistrationTime_;
    static constexpr int MIN_REGISTRATION_INTERVAL_SEC = 5;

    // Persistent /dev/null file handle for curl stderr redirection
    // Opened once at plugin initialization and kept open for lifetime
    // This prevents crashes from curl trying to use freed FILE* pointers
    FILE* devnull_handle_ = nullptr;

    // ========================================================================
    // Configuration values (initialized from environment or defaults)
    // ========================================================================
    int configDeferredMonitorIntervalMs_;
    int configFileSyncIntervalMs_;
    size_t configMaxQueueSize_;
    size_t configReadBufferSize_;
    long configCurlTimeout_;
    long configCurlConnectTimeout_;
    int configMaxSyncRetries_;

public:
    FPPStreamPlugin() : FPPPlugins::Plugin("fpp-stream"), FPPPlugins::APIProviderPlugin() {
        LogInfo(VB_PLUGIN, "FPP Stream Plugin: Constructor called\n");

        // ====================================================================
        // Load configuration from environment variables (with defaults)
        // ====================================================================
        configDeferredMonitorIntervalMs_ = getEnvInt("FPP_STREAM_DEFERRED_MONITOR_INTERVAL_MS", DEFAULT_DEFERRED_MONITOR_INTERVAL_MS);
        configFileSyncIntervalMs_ = getEnvInt("FPP_STREAM_FILE_SYNC_INTERVAL_MS", DEFAULT_FILE_SYNC_INTERVAL_MS);
        configMaxQueueSize_ = getEnvSizeT("FPP_STREAM_MAX_QUEUE_SIZE", DEFAULT_MAX_QUEUE_SIZE);
        configReadBufferSize_ = getEnvSizeT("FPP_STREAM_READ_BUFFER_SIZE", DEFAULT_READ_BUFFER_SIZE);
        configCurlTimeout_ = getEnvLong("FPP_STREAM_CURL_TIMEOUT", DEFAULT_CURL_TIMEOUT);
        configCurlConnectTimeout_ = getEnvLong("FPP_STREAM_CURL_CONNECT_TIMEOUT", DEFAULT_CURL_CONNECT_TIMEOUT);
        configMaxSyncRetries_ = getEnvInt("FPP_STREAM_MAX_SYNC_RETRIES", DEFAULT_MAX_SYNC_RETRIES);
        configMediaSyncThrottleMs_ = getEnvInt("FPP_STREAM_MEDIA_SYNC_THROTTLE_MS", DEFAULT_MEDIA_SYNC_THROTTLE_MS);
        if (configMediaSyncThrottleMs_ < 1) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Media sync throttle %d ms is invalid, clamping to 1 ms\n", configMediaSyncThrottleMs_);
            configMediaSyncThrottleMs_ = 1;
        }

        LogInfo(VB_PLUGIN, "FPP Stream Plugin: Configuration loaded:\n");
        LogInfo(VB_PLUGIN, "  - Deferred monitor interval: %d ms\n", configDeferredMonitorIntervalMs_);
        LogInfo(VB_PLUGIN, "  - File sync interval: %d ms\n", configFileSyncIntervalMs_);
        LogInfo(VB_PLUGIN, "  - Max queue size: %zu\n", configMaxQueueSize_);
        LogInfo(VB_PLUGIN, "  - Read buffer size: %zu bytes\n", configReadBufferSize_);
        LogInfo(VB_PLUGIN, "  - Curl timeout: %ld s\n", configCurlTimeout_);
        LogInfo(VB_PLUGIN, "  - Curl connect timeout: %ld s\n", configCurlConnectTimeout_);
        LogInfo(VB_PLUGIN, "  - Max sync retries: %d\n", configMaxSyncRetries_);
        LogInfo(VB_PLUGIN, "  - Media sync throttle: %d ms\n", configMediaSyncThrottleMs_);

        // Register with FPP's MultiSync system to receive pushed timing updates
        // This is more efficient than polling - FPP pushes timing data directly to us
        MultiSync::INSTANCE.addMultiSyncPlugin(this);
        LogInfo(VB_PLUGIN, "FPP Stream Plugin: Registered with MultiSync for pushed timing updates\n");

#ifdef HAS_CURL
        // Initialize curl globally for thread-safe use (only once, even if multiple plugin instances)
        {
            std::lock_guard<std::mutex> lock(curl_init_mutex);
            if (!curl_initialized) {
                CURLcode curlInitResult = curl_global_init(CURL_GLOBAL_ALL);
                if (curlInitResult != CURLE_OK) {
                    LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to initialize curl globally: %s\n", 
                            curl_easy_strerror(curlInitResult));
                } else {
                    curl_initialized = true;
                    LogInfo(VB_PLUGIN, "FPP Stream Plugin: Curl initialized globally for thread-safe use\n");
                }
            } else {
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Curl already initialized globally\n");
            }
        }
#endif

        // Open /dev/null once for curl stderr redirection
        // Keep it open for the entire plugin lifetime to avoid FILE* pointer issues
        devnull_handle_ = fopen("/dev/null", "w");
        if (!devnull_handle_) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to open /dev/null for curl stderr redirection: %s\n",
                    strerror(errno));
        }

        // Set up directory monitoring using our own inotify instance
        // This allows us to watch for IN_CREATE, IN_DELETE, and IN_MOVED_TO events
        musicDir_ = FPP_DIR_MUSIC("");
        LogInfo(VB_PLUGIN, "FPP Stream Plugin: Monitoring music directory: %s\n", musicDir_.c_str());
        
#ifdef HAS_INOTIFY
        // Initialize inotify instance
        musicDirInotifyFd_ = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (musicDirInotifyFd_ < 0) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to initialize inotify: %s\n", strerror(errno));
        } else {
            // Add watch for music directory - watch for create, delete, move events, and overflow
            musicDirWatchFd_ = inotify_add_watch(musicDirInotifyFd_, musicDir_.c_str(), 
                                                 IN_CREATE | IN_DELETE | IN_MOVED_TO | IN_Q_OVERFLOW);
            if (musicDirWatchFd_ < 0) {
                LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to add inotify watch for %s: %s\n", 
                        musicDir_.c_str(), strerror(errno));
                close(musicDirInotifyFd_);
                musicDirInotifyFd_ = -1;
            } else {
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Successfully added inotify watch for %s (watch fd: %d)\n", 
                        musicDir_.c_str(), musicDirWatchFd_);
            }
        }
#else
        LogWarn(VB_PLUGIN, "FPP Stream Plugin: inotify not available, falling back to periodic scanning\n");
#endif
        
        // Do initial scan to monitor existing files
        scanAndMonitorMusicDirectory(musicDir_);
        
        // Sync existing files to backend (queue them for sync)
        {
            std::lock_guard<std::mutex> lock(monitoredFilesMutex);
            std::lock_guard<std::mutex> syncLock(filesToSyncMutex);
            for (const auto& filepath : monitoredFiles) {
                filesToSync.insert(filepath);
            }
            if (!monitoredFiles.empty()) {
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Queued %d existing file(s) for sync to backend\n",
                        (int)monitoredFiles.size());
            }
        }
        
        // Set up a timer to process deferred file monitoring (avoids deadlock)
        // Process deferred files at configured interval (default 100ms)
        Timers::INSTANCE.addPeriodicTimer("FPPStreamDeferredMonitor", configDeferredMonitorIntervalMs_, [this]() {
            this->processDeferredFileMonitoring();
        });
        
        // Backend URL will be set when backend registers via /fpp-stream/register endpoint
        // For now, check if there's an environment variable override (for testing/development)
        const char* backendUrlEnv = getenv("FPP_STREAM_BACKEND_URL");
        if (backendUrlEnv) {
            backendUrl_ = std::string(backendUrlEnv);
            backendRegistered_ = true;
            LogInfo(VB_PLUGIN, "FPP Stream Plugin: Backend URL from environment: %s\n", backendUrl_.c_str());
        } else {
            backendUrl_ = "";
            backendRegistered_ = false;
            LogInfo(VB_PLUGIN, "FPP Stream Plugin: Waiting for backend registration via /fpp-stream/register endpoint\n");
        }
        
        // Set up a timer to process deferred file sync at configured interval (default 5 seconds)
        Timers::INSTANCE.addPeriodicTimer("FPPStreamFileSync", configFileSyncIntervalMs_, [this]() {
            this->processDeferredFileSync();
        });
        
        LogInfo(VB_PLUGIN, "FPP Stream Plugin: Music directory monitoring initialized\n");
    }
    
    virtual ~FPPStreamPlugin() {
        LogInfo(VB_PLUGIN, "FPP Stream Plugin: Destructor called\n");
        
        // Unregister from MultiSync first to prevent callbacks during destruction
        MultiSync::INSTANCE.removeMultiSyncPlugin(this);
        LogInfo(VB_PLUGIN, "FPP Stream Plugin: Unregistered from MultiSync\n");
        
        // Stop periodic timers to prevent callbacks from running after object destruction
        // Note: FPP Timers API uses stopPeriodicTimer (not removeTimer) for cleanup
        try {
            Timers::INSTANCE.stopPeriodicTimer("FPPStreamDeferredMonitor");
            Timers::INSTANCE.stopPeriodicTimer("FPPStreamFileSync");
            LogInfo(VB_PLUGIN, "FPP Stream Plugin: Periodic timers stopped\n");
        } catch (...) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Error stopping timers in destructor\n");
        }
        
#ifdef HAS_CURL
        // Note: We don't call curl_global_cleanup() here because:
        // 1. Other plugin instances might still be using curl
        // 2. curl_global_cleanup() should only be called when all curl usage is done
        // 3. FPP will handle cleanup on shutdown
        // curl_global_cleanup() is not thread-safe for multiple plugin instances
#endif
        
        // Clean up inotify watch
#ifdef HAS_INOTIFY
        if (musicDirInotifyFd_ >= 0) {
            if (musicDirWatchFd_ >= 0) {
                inotify_rm_watch(musicDirInotifyFd_, musicDirWatchFd_);
            }
            close(musicDirInotifyFd_);
            musicDirInotifyFd_ = -1;
            musicDirWatchFd_ = -1;
        }
#endif
        
        // Clean up individual file monitoring
        std::lock_guard<std::mutex> lock(monitoredFilesMutex);
        for (const auto& filepath : monitoredFiles) {
            FileMonitor::INSTANCE.RemoveFile("fpp-stream-file-" + filepath, filepath);
            FileMonitor::INSTANCE.RemoveFile("fpp-stream-file-delete-" + filepath, filepath);
        }

        // Close /dev/null file handle used for curl stderr redirection
        if (devnull_handle_) {
            fclose(devnull_handle_);
            devnull_handle_ = nullptr;
        }

        LogInfo(VB_PLUGIN, "FPP Stream Plugin: Destructor complete\n");
    }
    
    // ========================================================================
    // MultiSyncPlugin Implementation - Receive pushed timing updates from FPP
    // 
    // Unlike PulseMesh which uses Unix sockets to an external daemon,
    // we POST JSON directly to our backend with full context.
    // This is simpler (no daemon) and more informative (includes playlist/status).
    // ========================================================================
    
    virtual void SendMediaOpenPacket(const std::string &filename) override {
        std::lock_guard<std::mutex> lock(mediaSyncMutex_);
        currentMediaFile_ = filename;
        lastSyncQuarterSecond_ = -1;  // Reset throttle for new media
        
        LogInfo(VB_PLUGIN, "FPP Stream Plugin: MultiSync - Media opened: %s\n", filename.c_str());
        
        // Send media open event to backend
        sendMediaSyncEvent("media_open", filename, 0.0f);
    }
    
    virtual void SendMediaSyncStartPacket(const std::string &filename) override {
        std::lock_guard<std::mutex> lock(mediaSyncMutex_);
        currentMediaFile_ = filename;
        lastSyncQuarterSecond_ = -1;
        
        LogInfo(VB_PLUGIN, "FPP Stream Plugin: MultiSync - Playback started: %s\n", filename.c_str());
        
        // Send playback start event to backend
        sendMediaSyncEvent("playback_start", filename, 0.0f);
    }
    
    virtual void SendMediaSyncStopPacket(const std::string &filename) override {
        std::lock_guard<std::mutex> lock(mediaSyncMutex_);
        
        LogInfo(VB_PLUGIN, "FPP Stream Plugin: MultiSync - Playback stopped: %s\n", filename.c_str());
        
        // Send playback stop event to backend
        sendMediaSyncEvent("playback_stop", filename, 0.0f);
        
        currentMediaFile_.clear();
        lastSyncQuarterSecond_ = -1;
    }
    
    virtual void SendMediaSyncPacket(const std::string &filename, float seconds) override {
        // Throttle updates - configurable interval (default 250ms = 4 updates/sec)
        // This is more responsive than PulseMesh's 500ms (2 updates/sec)
        int throttleUnits = 1000 / configMediaSyncThrottleMs_;  // How many intervals per second
        int currentUnit = static_cast<int>(seconds * throttleUnits);
        
        {
            std::lock_guard<std::mutex> lock(mediaSyncMutex_);
            if (lastSyncQuarterSecond_ == currentUnit) {
                return;  // Already sent update for this time slice
            }
            lastSyncQuarterSecond_ = currentUnit;
        }
        
        // Send timing sync to backend (non-blocking via queue would be ideal, but for now direct)
        LogDebug(VB_PLUGIN, "FPP Stream Plugin: MultiSync - Timing: %s @ %.2fs\n", filename.c_str(), seconds);
        
        sendMediaSyncEvent("timing_sync", filename, seconds);
    }
    
private:
    // Send media sync event to backend via HTTP POST
    // Uses JSON format with full context (unlike PulseMesh's simple string format)
    void sendMediaSyncEvent(const std::string& eventType, const std::string& filename, float seconds) {
        if (!backendRegistered_ || backendUrl_.empty()) {
            LogDebug(VB_PLUGIN, "FPP Stream Plugin: Backend not registered, skipping media sync event\n");
            return;
        }
        
        // Build JSON payload with full context (more info than PulseMesh provides)
        Json::Value payload;
        payload["event_type"] = eventType;
        payload["filename"] = filename;
        payload["seconds"] = seconds;
        payload["timestamp"] = (Json::UInt64)std::time(nullptr);
        payload["timestamp_ms"] = (Json::UInt64)(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
        
        // Add playback context (more than just filename/seconds)
        Json::Value status;
        Player::INSTANCE.GetCurrentStatus(status);
        
        if (status.isMember("playlist")) {
            payload["playlist"] = status["playlist"];
        }
        if (status.isMember("seconds_remaining")) {
            payload["seconds_remaining"] = status["seconds_remaining"];
        }
        if (status.isMember("status_name")) {
            payload["playback_status"] = status["status_name"];
        }
        
        // Convert to string
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        std::string jsonStr = Json::writeString(builder, payload);
        
        // POST JSON to backend using curl (need to set Content-Type header)
        std::string url = backendUrl_ + "/api/v1/playback/sync";
        
#ifdef HAS_CURL
        CURL *curl = curl_easy_init();
        if (!curl) {
            if (eventType != "timing_sync") {
                LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to init curl for sync event\n");
            }
            return;
        }
        
        // Set up headers for JSON
        struct curl_slist *headers = nullptr;
        headers = curl_slist_append(headers, "Content-Type: application/json");
        
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, jsonStr.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);  // Disable redirects (SSRF prevention)
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 2L);  // Short timeout for sync events
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 1L);
        
        // Suppress output
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](void*, size_t size, size_t nmemb, void*) -> size_t {
            return size * nmemb;
        });
        
        CURLcode res = curl_easy_perform(curl);
        
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        
        if (res != CURLE_OK && eventType != "timing_sync") {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to send %s event: %s\n", 
                    eventType.c_str(), curl_easy_strerror(res));
        }
#else
        // Fallback without curl - just use urlPost (won't have correct content-type)
        std::string result;
        urlPost(url, jsonStr, result);
#endif
    }
    
    void addControlCallbacks(std::map<int, std::function<bool(int)>>& callbacks) override {
        // Register our inotify file descriptor with FPP's callback system
        // This allows us to receive real-time notifications for directory events
        // The callback will be called by FPP's epoll system whenever events are available
#ifdef HAS_INOTIFY
        if (musicDirInotifyFd_ >= 0) {
            callbacks[musicDirInotifyFd_] = [this](int fd) {
                // Log callback invocation at debug level (too verbose for info)
                LogDebug(VB_PLUGIN, "FPP Stream Plugin: Inotify callback invoked for fd %d (watch fd: %d)\n",
                        fd, this->musicDirWatchFd_);
                
                // Verify fd matches (defensive check)
                if (fd != this->musicDirInotifyFd_) {
                    LogWarn(VB_PLUGIN, "FPP Stream Plugin: Callback called with wrong fd %d (expected %d)\n", 
                            fd, this->musicDirInotifyFd_);
                    return false;
                }
                
                // Verify inotify fd is still valid
                if (this->musicDirInotifyFd_ < 0) {
                    LogWarn(VB_PLUGIN, "FPP Stream Plugin: Callback invoked but inotify fd is invalid\n");
                    return false;
                }
                
                // Verify watch is still valid
                if (this->musicDirWatchFd_ < 0) {
                    LogWarn(VB_PLUGIN, "FPP Stream Plugin: Callback invoked but watch fd is invalid, will re-add\n");
                }
                
                // Process all available events (will drain queue until EAGAIN)
                this->processInotifyEvents();
                
                // Verify watch is still valid after processing
                if (this->musicDirWatchFd_ < 0) {
                    LogWarn(VB_PLUGIN, "FPP Stream Plugin: Watch fd became invalid during event processing, re-adding\n");
                    // Re-add watch if it became invalid
                    this->musicDirWatchFd_ = inotify_add_watch(this->musicDirInotifyFd_, 
                                                              this->musicDir_.c_str(),
                                                              IN_CREATE | IN_DELETE | IN_MOVED_TO | IN_Q_OVERFLOW);
                    if (this->musicDirWatchFd_ >= 0) {
                        LogDebug(VB_PLUGIN, "FPP Stream Plugin: Successfully re-added inotify watch (watch fd: %d)\n",
                                this->musicDirWatchFd_);
                    } else {
                        LogErr(VB_PLUGIN, "FPP Stream Plugin: Failed to re-add inotify watch: %s\n", 
                               strerror(errno));
                    }
                }
                
                // Log that callback processing is complete
                LogDebug(VB_PLUGIN, "FPP Stream Plugin: Inotify callback processing complete for fd %d\n", fd);
                
                // Return false to keep callback registered (true would remove it)
                return false;
            };
            LogInfo(VB_PLUGIN, "FPP Stream Plugin: Registered inotify fd %d with FPP callback system\n", 
                    musicDirInotifyFd_);
        } else {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Cannot register inotify callback - fd is invalid\n");
        }
#endif
    }
    
private:
    // Helper to create JSON HTTP response
    std::shared_ptr<httpserver::http_response> jsonResponse(const Json::Value& data, int status_code = 200) {
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        std::string jsonString = Json::writeString(builder, data);
        return std::shared_ptr<httpserver::http_response>(
            new httpserver::string_response(jsonString, status_code, "application/json")
        );
    }

    // Helper to create JSON error response
    std::shared_ptr<httpserver::http_response> jsonError(const std::string& error, const std::string& error_code, int status_code = 400) {
        Json::Value result;
        result["plugin"] = "fpp-stream";
        result["version"] = "0.1.0";
        result["error"] = error;
        result["error_code"] = error_code;
        return jsonResponse(result, status_code);
    }

    // Path validation helper to prevent path traversal attacks
    bool isValidPath(const std::string& filepath) const {
        // Check for empty path
        if (filepath.empty()) {
            return false;
        }

        // Check for path traversal patterns
        if (filepath.find("..") != std::string::npos) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Path validation failed - contains '..' : %s\n", filepath.c_str());
            return false;
        }

        // Ensure path starts with musicDir_
        if (filepath.find(musicDir_) != 0) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Path validation failed - not within music directory: %s\n", filepath.c_str());
            return false;
        }

        // Check for absolute path outside music directory
        if (filepath[0] == '/' && filepath.find(musicDir_) != 0) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Path validation failed - absolute path outside music directory: %s\n", filepath.c_str());
            return false;
        }

        return true;
    }

    void processInotifyEvents() {
#ifdef HAS_INOTIFY
        if (musicDirInotifyFd_ < 0) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: processInotifyEvents() called but inotify fd is invalid\n");
            return;
        }
        
        // Verify watch is still valid - if not, re-add it
        if (musicDirWatchFd_ < 0) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Watch fd is invalid, re-adding watch\n");
            musicDirWatchFd_ = inotify_add_watch(musicDirInotifyFd_, musicDir_.c_str(), 
                                               IN_CREATE | IN_DELETE | IN_MOVED_TO | IN_Q_OVERFLOW);
            if (musicDirWatchFd_ < 0) {
                LogErr(VB_PLUGIN, "FPP Stream Plugin: Failed to re-add inotify watch: %s\n", strerror(errno));
                return;
            } else {
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Re-added inotify watch (watch fd: %d)\n", musicDirWatchFd_);
            }
        }
        
        // Read ALL available events in a loop until queue is empty
        // This ensures we don't miss events when multiple files are uploaded
        int totalEventsProcessed = 0;
        int totalEventsSkipped = 0;
        int totalReads = 0;
        bool moreEvents = true;
        bool firstRead = true;
        
        while (moreEvents) {
            char buffer[16384];
            size_t buffer_i;
            struct inotify_event* pevent;
            ssize_t r;
            size_t event_size;
            
            memset(buffer, 0, sizeof(buffer));
            totalReads++;
            r = read(musicDirInotifyFd_, buffer, sizeof(buffer));
            if (r < 0) {
                // Error reading from inotify
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    // No more data available (non-blocking mode) - we're done
                    if (firstRead && totalEventsProcessed == 0) {
                        // Only log if this was the first read and no events found (from fallback timer)
                        // Don't spam logs when callback fires with no events
                        // LogInfo(VB_PLUGIN, "FPP Stream Plugin: processInotifyEvents() called, no events available\n");
                    }
                    moreEvents = false;
                    break;
                } else {
                    // Real error
                    LogWarn(VB_PLUGIN, "FPP Stream Plugin: Error reading from inotify fd: %s\n", strerror(errno));
                    moreEvents = false;
                    break;
                }
            }
            if (r == 0) {
                // EOF - shouldn't happen with inotify, but handle it
                LogWarn(VB_PLUGIN, "FPP Stream Plugin: Unexpected EOF from inotify fd\n");
                moreEvents = false;
                break;
            }
            
            if (firstRead) {
                LogDebug(VB_PLUGIN, "FPP Stream Plugin: processInotifyEvents() called, read %zd bytes\n", r);
                firstRead = false;
            } else {
                // Log subsequent reads to see if we're draining the queue properly
                LogDebug(VB_PLUGIN, "FPP Stream Plugin: Continuing to drain queue, read %zd more bytes\n", r);
            }
            
            buffer_i = 0;
            int eventsProcessed = 0;
            int eventsSkipped = 0;
            while (buffer_i < r) {
                // Parse events
                pevent = (struct inotify_event*)&buffer[buffer_i];
                event_size = offsetof(struct inotify_event, name) + pevent->len;
                buffer_i += event_size;
                eventsProcessed++;
                totalEventsProcessed++;
                
                LogDebug(VB_PLUGIN, "FPP Stream Plugin: Processing inotify event %d: wd=%d, mask=0x%x, len=%u, name='%s'\n",
                        totalEventsProcessed, pevent->wd, pevent->mask, pevent->len,
                        pevent->len > 0 ? pevent->name : "(no name)");
            
                // Verify this event is from our watch
                if (pevent->wd != musicDirWatchFd_) {
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: Event wd=%d doesn't match our watch fd=%d, skipping\n",
                            pevent->wd, musicDirWatchFd_);
                    eventsSkipped++;
                    totalEventsSkipped++;
                    continue;  // Not our watch, skip
                }
                
                // Handle IN_IGNORED (watch was removed)
                if (pevent->mask & IN_IGNORED) {
                    LogWarn(VB_PLUGIN, "FPP Stream Plugin: inotify watch was removed (IN_IGNORED) - watch fd was %d\n", musicDirWatchFd_);
                    // Watch was removed - we need to re-add it
                    musicDirWatchFd_ = -1;
                    // Try to re-add the watch
                    musicDirWatchFd_ = inotify_add_watch(musicDirInotifyFd_, musicDir_.c_str(), 
                                                         IN_CREATE | IN_DELETE | IN_MOVED_TO | IN_Q_OVERFLOW);
                    if (musicDirWatchFd_ < 0) {
                        LogErr(VB_PLUGIN, "FPP Stream Plugin: Failed to re-add inotify watch after IN_IGNORED: %s\n", strerror(errno));
                        moreEvents = false;
                        break;
                    } else {
                        LogDebug(VB_PLUGIN, "FPP Stream Plugin: Successfully re-added inotify watch (new watch fd: %d)\n", musicDirWatchFd_);
                        // Note: We can't re-register the callback here, but the fd should still be in epoll
                        // The callback should continue to work with the same fd
                    }
                    moreEvents = false;  // Stop processing this batch
                    break;
                }
                
                // Handle IN_Q_OVERFLOW (events were lost)
                if (pevent->mask & IN_Q_OVERFLOW) {
                    LogWarn(VB_PLUGIN, "FPP Stream Plugin: inotify queue overflow - some events may have been lost, performing directory scan\n");
                    // Fall back to directory scan to catch any missed files
                    scanAndMonitorMusicDirectory(musicDir_);
                    eventsSkipped++;
                    totalEventsSkipped++;
                    continue;
                }
                
                // Validate event has a filename
                if (pevent->len == 0) {
                    LogWarn(VB_PLUGIN, "FPP Stream Plugin: inotify event has no filename (len=0), mask=0x%x, skipping\n", pevent->mask);
                    eventsSkipped++;
                    totalEventsSkipped++;
                    continue;
                }
                
                // Build full file path
                std::string filepath = musicDir_ + "/" + std::string(pevent->name);

                // Validate path to prevent path traversal attacks
                if (!isValidPath(filepath)) {
                    LogWarn(VB_PLUGIN, "FPP Stream Plugin: Skipping inotify event for invalid path: %s\n", filepath.c_str());
                    eventsSkipped++;
                    totalEventsSkipped++;
                    continue;
                }

                // Check if this is a combined event (IN_MOVED_TO can have IN_ISDIR flag)
                bool isDirectory = (pevent->mask & IN_ISDIR) != 0;
                if (isDirectory) {
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: Event is for directory '%s', skipping (we only monitor files)\n", pevent->name);
                    eventsSkipped++;
                    totalEventsSkipped++;
                    continue;  // Skip directory events, we only care about files
                }
                
                if (pevent->mask & IN_MOVED_TO) {
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: inotify IN_MOVED_TO event: %s\n", filepath.c_str());
                    // File moved into directory - always treat as new (even if same name, it's a new file)
                    // Remove from monitoredFiles if it exists (file was deleted and re-uploaded)
                    {
                        std::lock_guard<std::mutex> lock(monitoredFilesMutex);
                        monitoredFiles.erase(filepath);
                    }
                    processNewFile(filepath, true);  // forceNew = true for IN_MOVED_TO
                } else if (pevent->mask & IN_CREATE) {
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: inotify IN_CREATE event: %s\n", filepath.c_str());
                    // New file created - process it directly (we know the exact file path)
                    processNewFile(filepath, false);  // forceNew = false, check for duplicates
                } else if (pevent->mask & IN_DELETE) {
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: inotify IN_DELETE event: %s\n", filepath.c_str());

                    // Check if it's an audio file by extension
                    std::string ext = GetFileExtension(filepath);
                    if (!IsExtensionAudio(ext)) {
                        LogDebug(VB_PLUGIN, "FPP Stream Plugin: IN_DELETE event for non-audio file, ignoring: %s\n", filepath.c_str());
                        continue;
                    }

                    // Always notify backend for audio file deletions
                    // Backend handles missing files gracefully (DELETE returns 200 even if not found)
                    // This prevents orphaned database entries from race conditions
                    // NOTE: Don't erase from monitoredFiles here - let onFileChanged() handle it
                    // so the wasMonitored check works correctly
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: Processing IN_DELETE for audio file: %s\n", filepath.c_str());
                    queueDeletionDirectly(filepath);
                }
            }
            
            // Continue reading until we get EAGAIN/EWOULDBLOCK (queue is empty)
            // Don't stop just because buffer isn't full - there might be more events
            // The while loop condition will check for EAGAIN/EWOULDBLOCK on next read
        }
        
        if (totalEventsProcessed > 0 || totalReads > 1) {
            LogDebug(VB_PLUGIN, "FPP Stream Plugin: processInotifyEvents() processed %d total event(s), skipped %d event(s) in %d read(s)\n",
                    totalEventsProcessed, totalEventsSkipped, totalReads);
        }
#endif
    }
    
        void onFileChanged(const std::string& filepath, const std::string& eventType) {
            totalFileEvents++;
            
            // Queue files even if backend not registered yet - they'll be processed when backend registers
            if (eventType == "created") {
                fileCreatedEvents++;
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Audio file created: %s\n", filepath.c_str());
                // Queue file for sync (don't block inotify callback)
                {
                    std::lock_guard<std::mutex> lock(filesToSyncMutex);
                    if (filesToSync.size() >= configMaxQueueSize_) {
                        LogWarn(VB_PLUGIN, "FPP Stream Plugin: Sync queue full (%zu files), dropping oldest entry\n", filesToSync.size());
                        // Remove oldest entry (first element in set)
                        filesToSync.erase(filesToSync.begin());
                    }
                    filesToSync.insert(filepath);
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: Queued file for sync: %s (queue size now: %d)\n",
                            filepath.c_str(), (int)filesToSync.size());
                }
            } else if (eventType == "modified") {
                fileModifiedEvents++;
                LogDebug(VB_PLUGIN, "FPP Stream Plugin: Audio file modified: %s\n", filepath.c_str());
                // Queue file for re-sync (checksum changed)
                // BUT: Don't queue if file is about to be deleted (check if it's in deletion queue)
                bool isBeingDeleted = false;
                {
                    std::lock_guard<std::mutex> deleteLock(filesToDeleteFromBackendMutex);
                    isBeingDeleted = (filesToDeleteFromBackend.count(filepath) > 0);
                }
                if (!isBeingDeleted) {
                    std::lock_guard<std::mutex> lock(filesToSyncMutex);
                    if (filesToSync.size() >= configMaxQueueSize_) {
                        LogWarn(VB_PLUGIN, "FPP Stream Plugin: Sync queue full (%zu files), dropping oldest entry\n", filesToSync.size());
                        filesToSync.erase(filesToSync.begin());
                    }
                    filesToSync.insert(filepath);
                } else {
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: Skipping sync queue for modified file that's being deleted: %s\n", filepath.c_str());
                }
            } else if (eventType == "deleted") {
                // Check if file is still being monitored (avoid duplicate deletion events)
                bool wasMonitored = false;
                {
                    std::lock_guard<std::mutex> lock(monitoredFilesMutex);
                    wasMonitored = (monitoredFiles.find(filepath) != monitoredFiles.end());
                    if (wasMonitored) {
                        monitoredFiles.erase(filepath);
                    }
                }
                
                if (wasMonitored) {
                    fileDeletedEvents++;
                    LogInfo(VB_PLUGIN, "FPP Stream Plugin: Audio file deleted: %s\n", filepath.c_str());
                    // Queue backend deletion notification (don't call curl from FileMonitor callback)
                    {
                        std::lock_guard<std::mutex> deleteLock(filesToDeleteFromBackendMutex);
                        if (filesToDeleteFromBackend.size() >= configMaxQueueSize_) {
                            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Delete queue full (%zu files), dropping oldest entry\n", filesToDeleteFromBackend.size());
                            filesToDeleteFromBackend.erase(filesToDeleteFromBackend.begin());
                        }
                        filesToDeleteFromBackend.insert(filepath);
                    }
                    
                    // Queue file for deferred removal to avoid deadlock
                    // (can't call FileMonitor::RemoveFile from within a FileMonitor callback)
                    {
                        std::lock_guard<std::mutex> queueLock(filesToRemoveMutex);
                        if (filesToRemove.size() >= configMaxQueueSize_) {
                            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Remove queue full (%zu files), dropping oldest entry\n", filesToRemove.size());
                            filesToRemove.erase(filesToRemove.begin());
                        }
                        filesToRemove.push_back(filepath);
                    }
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: Queued %s for deferred removal from FileMonitor and backend deletion\n", filepath.c_str());
                } else {
                    // File was already processed as deleted, ignore duplicate event
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: Ignoring duplicate deletion event for: %s\n", filepath.c_str());
                }
            }
        }
    
    void queueDeletionDirectly(const std::string& filepath) {
        // Queue a file deletion directly without checking wasMonitored
        // This is used by the inotify IN_DELETE handler to avoid race conditions
        // where the monitoredFiles set is modified before onFileChanged() can check it

        // Remove from monitoredFiles (cleanup)
        {
            std::lock_guard<std::mutex> lock(monitoredFilesMutex);
            monitoredFiles.erase(filepath);
        }

        // Remove from sync queue if present (no point syncing a deleted file)
        {
            std::lock_guard<std::mutex> lock(filesToSyncMutex);
            filesToSync.erase(filepath);
        }

        fileDeletedEvents++;
        LogInfo(VB_PLUGIN, "FPP Stream Plugin: Audio file deleted: %s\n", filepath.c_str());

        // Queue backend deletion notification
        {
            std::lock_guard<std::mutex> deleteLock(filesToDeleteFromBackendMutex);
            // std::set handles deduplication automatically
            if (filesToDeleteFromBackend.count(filepath) > 0) {
                LogDebug(VB_PLUGIN, "FPP Stream Plugin: File %s already queued for deletion, skipping duplicate\n", filepath.c_str());
                return;
            }
            if (filesToDeleteFromBackend.size() >= configMaxQueueSize_) {
                LogWarn(VB_PLUGIN, "FPP Stream Plugin: Delete queue full (%zu files), dropping oldest entry\n", filesToDeleteFromBackend.size());
                filesToDeleteFromBackend.erase(filesToDeleteFromBackend.begin());
            }
            filesToDeleteFromBackend.insert(filepath);
        }

        LogDebug(VB_PLUGIN, "FPP Stream Plugin: Queued %s for backend deletion\n", filepath.c_str());
    }

    void processNewFile(const std::string& filepath, bool forceNew = false) {
        // Process a single new file (from IN_CREATE or IN_MOVED_TO event)
        // This is more efficient than scanning the entire directory
        // forceNew: if true, always treat as new file (for IN_MOVED_TO events)

        // Validate path to prevent path traversal attacks
        if (!isValidPath(filepath)) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Skipping processNewFile for invalid path: %s\n", filepath.c_str());
            return;
        }

        // Check if it's an audio file
        std::string ext = GetFileExtension(filepath);
        if (!IsExtensionAudio(ext)) {
            LogDebug(VB_PLUGIN, "FPP Stream Plugin: %s is not an audio file (ext: %s), ignoring inotify event\n",
                    filepath.c_str(), ext.c_str());
            return;
        }

        // Check if file exists and get its size
        struct stat fileStat;
        if (stat(filepath.c_str(), &fileStat) != 0) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: stat() failed for %s, file may not exist yet - falling back to directory scan\n",
                    filepath.c_str());
            // File might not be fully written yet, fall back to directory scan
            scanAndMonitorMusicDirectory(musicDir_);
            return;
        }

        if (!S_ISREG(fileStat.st_mode)) {
            LogDebug(VB_PLUGIN, "FPP Stream Plugin: %s is not a regular file, ignoring\n", filepath.c_str());
            return;
        }
        
        // Check if we're already monitoring this file
        bool isNewFile = false;
        {
            std::lock_guard<std::mutex> lock(monitoredFilesMutex);
            bool wasAlreadyMonitored = (monitoredFiles.find(filepath) != monitoredFiles.end());
            
            if (forceNew) {
                // IN_MOVED_TO events are always new (file moved into directory)
                // Remove from monitoredFiles if it exists (handles delete + re-upload case)
                if (wasAlreadyMonitored) {
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: %s was in monitoredFiles but IN_MOVED_TO event received, treating as new file\n",
                            filepath.c_str());
                    monitoredFiles.erase(filepath);
                }
                isNewFile = true;
                monitoredFiles.insert(filepath);
            } else {
                // IN_CREATE events - check if it's a duplicate
                if (wasAlreadyMonitored) {
                    // File is already being monitored - this is a duplicate event
                    // (likely IN_CREATE after IN_MOVED_TO)
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: %s is already being monitored, ignoring duplicate IN_CREATE event\n",
                            filepath.c_str());
                    return;
                } else {
                    // Not in monitoredFiles - new file
                    isNewFile = true;
                    monitoredFiles.insert(filepath);
                }
            }
        }
        
        if (isNewFile) {
            LogInfo(VB_PLUGIN, "FPP Stream Plugin: Processing new audio file from inotify: %s (extension: %s, size: %ld bytes)\n", 
                    filepath.c_str(), ext.c_str(), fileStat.st_size);
            
            // Queue for deferred monitoring (to avoid deadlock)
            {
                std::lock_guard<std::mutex> queueLock(filesToMonitorMutex);
                if (filesToMonitor.size() >= configMaxQueueSize_) {
                    LogWarn(VB_PLUGIN, "FPP Stream Plugin: Monitor queue full (%zu files), dropping oldest entry\n", filesToMonitor.size());
                    filesToMonitor.erase(filesToMonitor.begin());
                }
                filesToMonitor.push_back(filepath);
            }
            
            // Trigger created event
            onFileChanged(filepath, "created");
        }
    }
    
    struct ScanResult {
        int totalFiles = 0;
        int newFiles = 0;
        int deletedFiles = 0;
        int totalMonitored = 0;
        bool success = false;
    };

    ScanResult scanAndMonitorMusicDirectory(const std::string& dirPath) {
        ScanResult scanResult;
        LogDebug(VB_PLUGIN, "FPP Stream Plugin: Starting directory scan: %s\n", dirPath.c_str());
        DIR* dir = opendir(dirPath.c_str());
        if (!dir) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Cannot open music directory: %s\n", dirPath.c_str());
            return scanResult;
        }
        LogDebug(VB_PLUGIN, "FPP Stream Plugin: Directory opened successfully, starting to read entries\n");
        
        struct dirent* entry;
        int newFilesFound = 0;
        int totalFilesFound = 0;
        std::set<std::string> existingFiles;  // Track files that currently exist in directory

        while ((entry = readdir(dir)) != nullptr) {
            // Skip . and ..
            if (entry->d_name[0] == '.') {
                continue;
            }

            std::string filepath = dirPath + "/" + std::string(entry->d_name);

            // Validate path to prevent path traversal attacks
            if (!isValidPath(filepath)) {
                LogWarn(VB_PLUGIN, "FPP Stream Plugin: Skipping invalid path during directory scan: %s\n", filepath.c_str());
                continue;
            }

            // Check if it's a file (not a directory)
            struct stat fileStat;
            if (stat(filepath.c_str(), &fileStat) != 0) {
                LogDebug(VB_PLUGIN, "FPP Stream Plugin: stat() failed for %s: %s\n", filepath.c_str(), strerror(errno));
                continue;
            }
            if (!S_ISREG(fileStat.st_mode)) {
                continue; // Skip directories
            }

            // Check if it's an audio file
            std::string ext = GetFileExtension(filepath);

            if (IsExtensionAudio(ext)) {
                totalFilesFound++;
                existingFiles.insert(filepath);  // Track that this file exists

                // Check if we're already monitoring this file
                bool isNewFile = false;
                {
                    std::lock_guard<std::mutex> lock(monitoredFilesMutex);
                    if (monitoredFiles.find(filepath) == monitoredFiles.end()) {
                        // New file - mark it for monitoring
                        monitoredFiles.insert(filepath);
                        isNewFile = true;
                        newFilesFound++;
                    }
                }

                if (isNewFile) {
                    // Queue the file for deferred monitoring to avoid deadlock
                    // (can't call FileMonitor::AddFile from within a FileMonitor callback)
                    {
                        std::lock_guard<std::mutex> queueLock(filesToMonitorMutex);
                        if (filesToMonitor.size() >= configMaxQueueSize_) {
                            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Monitor queue full (%zu files), dropping oldest entry\n", filesToMonitor.size());
                            filesToMonitor.erase(filesToMonitor.begin());
                        }
                        filesToMonitor.push_back(filepath);
                    }

                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: Now monitoring audio file: %s (extension: %s, size: %ld bytes)\n",
                            entry->d_name, ext.c_str(), fileStat.st_size);

                    // Trigger created event for new file
                    onFileChanged(filepath, "created");
                }
            }
        }

        closedir(dir);

        // Find files that were being monitored but no longer exist in the directory (deleted)
        std::vector<std::string> deletedFiles;
        {
            std::lock_guard<std::mutex> lock(monitoredFilesMutex);
            for (const auto& filepath : monitoredFiles) {
                if (existingFiles.find(filepath) == existingFiles.end()) {
                    // File was being monitored but no longer exists in directory
                    deletedFiles.push_back(filepath);
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: File %s was being monitored but no longer exists - marked for deletion\n", filepath.c_str());
                }
            }
        }

        // Process deleted files (fallback for directory scan detection)
        for (const auto& filepath : deletedFiles) {
            LogDebug(VB_PLUGIN, "FPP Stream Plugin: Detected deleted file via directory scan: %s\n", filepath.c_str());
            onFileChanged(filepath, "deleted");
        }

        // Summary logging (keep as LogInfo for important information)
        {
            std::lock_guard<std::mutex> lock(monitoredFilesMutex);
            scanResult.totalFiles = totalFilesFound;
            scanResult.newFiles = newFilesFound;
            scanResult.deletedFiles = (int)deletedFiles.size();
            scanResult.totalMonitored = (int)monitoredFiles.size();
            scanResult.success = true;
            if (newFilesFound > 0 || deletedFiles.size() > 0) {
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Directory scan complete - found %d total audio file(s), %d new file(s), %d deleted file(s), monitoring %d total\n",
                        totalFilesFound, newFilesFound, (int)deletedFiles.size(), (int)monitoredFiles.size());
            } else {
                LogDebug(VB_PLUGIN, "FPP Stream Plugin: Directory scan complete - no changes, monitoring %d total\n",
                        (int)monitoredFiles.size());
            }
        }
        return scanResult;
    }
    
    void processDeferredFileMonitoring() {
        // Process file removals first (deferred to avoid deadlock)
        std::vector<std::string> filesToRemoveProcess;
        {
            std::lock_guard<std::mutex> queueLock(filesToRemoveMutex);
            if (!filesToRemove.empty()) {
                filesToRemoveProcess = filesToRemove;
                filesToRemove.clear();
            }
        }
        
        if (!filesToRemoveProcess.empty()) {
            LogDebug(VB_PLUGIN, "FPP Stream Plugin: Processing %d deferred file removal(s)\n", (int)filesToRemoveProcess.size());
            for (const auto& filepath : filesToRemoveProcess) {
                LogDebug(VB_PLUGIN, "FPP Stream Plugin: Removing file monitor for %s\n", filepath.c_str());
                // Now safe to call FileMonitor::RemoveFile (not from within a callback)
                FileMonitor::INSTANCE.RemoveFile("fpp-stream-file-" + filepath, filepath);
                FileMonitor::INSTANCE.RemoveFile("fpp-stream-file-delete-" + filepath, filepath);
                LogDebug(VB_PLUGIN, "FPP Stream Plugin: Successfully removed file monitor for %s\n", filepath.c_str());
            }
        }
        
        // Process file additions
        std::vector<std::string> filesToProcess;
        {
            std::lock_guard<std::mutex> queueLock(filesToMonitorMutex);
            if (filesToMonitor.empty()) {
                return; // Nothing to process
            }
            filesToProcess = filesToMonitor;
            filesToMonitor.clear();
        }
        
        LogDebug(VB_PLUGIN, "FPP Stream Plugin: Processing %d deferred file(s) for monitoring\n", (int)filesToProcess.size());

        for (const auto& filepath : filesToProcess) {
            LogDebug(VB_PLUGIN, "FPP Stream Plugin: Adding file monitor for %s\n", filepath.c_str());
            // Now safe to call FileMonitor::AddFile (not from within a callback)
            // Add monitor for modifications
            FileMonitor::INSTANCE.AddFile(
                "fpp-stream-file-" + filepath,
                filepath,
                [this, filepath]() {
                    this->onFileChanged(filepath, "modified");
                },
                true  // modificationsOnly=true - we only care about modifications, not create/delete
            );

            // Pre-register file in FileMonitor for deletion detection
            // This ensures IN_DELETE events will trigger callbacks
            // modificationsOnly=false to get delete events
            FileMonitor::INSTANCE.AddFile(
                "fpp-stream-file-delete-" + filepath,
                filepath,
                [this, filepath]() {
                    // This callback fires when file is deleted
                    // FileMonitor will call this when IN_DELETE is detected
                    // BUT: FileMonitor may also fire this on modifications in some cases
                    // Check if file actually exists before treating as deletion
                    struct stat fileStat;
                    if (stat(filepath.c_str(), &fileStat) == 0) {
                        // File still exists - this is likely a false positive from FileMonitor
                        // Don't treat as deletion, just log it
                        LogDebug(VB_PLUGIN, "FPP Stream Plugin: FileMonitor callback fired for %s but file still exists (likely modification, not deletion)\n", filepath.c_str());
                        return;
                    }
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: FileMonitor deletion callback fired for: %s (file confirmed deleted)\n", filepath.c_str());
                    onFileChanged(filepath, "deleted");
                },
                false  // modificationsOnly=false to get delete events
            );

            LogDebug(VB_PLUGIN, "FPP Stream Plugin: Successfully added file monitor for %s\n", filepath.c_str());
        }
    }
    
    // Calculate SHA256 checksum of a file using OpenSSL 3.0+ EVP API
    std::string calculateChecksum(const std::string& filepath) {
#ifdef HAS_OPENSSL
        std::ifstream file(filepath, std::ios::binary);
        if (!file.is_open()) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to open file for checksum: %s\n", filepath.c_str());
            return "";
        }
        
        EVP_MD_CTX* ctx = EVP_MD_CTX_new();
        if (!ctx) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to create EVP_MD_CTX for checksum\n");
            return "";
        }
        
        if (EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) != 1) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to initialize SHA256 digest\n");
            EVP_MD_CTX_free(ctx);
            return "";
        }
        
        char buffer[8192];
        while (file.read(buffer, sizeof(buffer)) || file.gcount() > 0) {
            if (EVP_DigestUpdate(ctx, buffer, file.gcount()) != 1) {
                LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to update SHA256 digest\n");
                EVP_MD_CTX_free(ctx);
                return "";
            }
        }
        
        unsigned char hash[EVP_MAX_MD_SIZE];
        unsigned int hashLen = 0;
        if (EVP_DigestFinal_ex(ctx, hash, &hashLen) != 1) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to finalize SHA256 digest\n");
            EVP_MD_CTX_free(ctx);
            return "";
        }
        
        EVP_MD_CTX_free(ctx);
        
        // Convert to hex string
        std::ostringstream oss;
        oss << std::hex << std::setfill('0');
        for (unsigned int i = 0; i < hashLen; i++) {
            oss << std::setw(2) << static_cast<unsigned>(hash[i]);
        }
        
        return oss.str();
#else
        LogWarn(VB_PLUGIN, "FPP Stream Plugin: OpenSSL not available, cannot calculate checksum\n");
        return "";
#endif
    }
    
    // Calculate SHA256 checksum from an in-memory buffer
    std::string calculateChecksumFromBuffer(const std::vector<char>& buffer) {
#ifdef HAS_OPENSSL
        EVP_MD_CTX* ctx = EVP_MD_CTX_new();
        if (!ctx) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to create EVP_MD_CTX for buffer checksum\n");
            return "";
        }

        if (EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) != 1) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to initialize SHA256 digest for buffer\n");
            EVP_MD_CTX_free(ctx);
            return "";
        }

        if (!buffer.empty()) {
            if (EVP_DigestUpdate(ctx, buffer.data(), buffer.size()) != 1) {
                LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to update SHA256 digest for buffer\n");
                EVP_MD_CTX_free(ctx);
                return "";
            }
        }

        unsigned char hash[EVP_MAX_MD_SIZE];
        unsigned int hashLen = 0;
        if (EVP_DigestFinal_ex(ctx, hash, &hashLen) != 1) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to finalize SHA256 digest for buffer\n");
            EVP_MD_CTX_free(ctx);
            return "";
        }

        EVP_MD_CTX_free(ctx);

        std::ostringstream oss;
        oss << std::hex << std::setfill('0');
        for (unsigned int i = 0; i < hashLen; i++) {
            oss << std::setw(2) << static_cast<unsigned>(hash[i]);
        }
        return oss.str();
#else
        LogWarn(VB_PLUGIN, "FPP Stream Plugin: OpenSSL not available, cannot calculate checksum\n");
        return "";
#endif
    }

    // Sync file to backend
    bool syncFileToBackend(const std::string& filepath) {
        if (!backendRegistered_ || backendUrl_.empty()) {
            LogDebug(VB_PLUGIN, "FPP Stream Plugin: Backend not registered yet, skipping file sync for %s\n", filepath.c_str());
            return false;
        }
        
        // 1. Read file into memory (single read for both checksum and upload)
        std::ifstream file(filepath, std::ios::binary | std::ios::ate);
        if (!file.is_open()) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to open file: %s\n", filepath.c_str());
            return false;
        }

        size_t fileSize = file.tellg();
        file.seekg(0, std::ios::beg);

        std::vector<char> buffer(fileSize);
        file.read(buffer.data(), fileSize);

        if (!file || static_cast<size_t>(file.gcount()) != fileSize) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to read file completely: %s (expected %zu bytes, got %zu)\n",
                    filepath.c_str(), fileSize, static_cast<size_t>(file.gcount()));
            file.close();
            return false;
        }
        file.close();

        // 2. Calculate checksum from buffer (no second file read)
        std::string checksum = calculateChecksumFromBuffer(buffer);
        if (checksum.empty()) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to calculate checksum for %s\n", filepath.c_str());
            return false;
        }

        // 3. Extract filename from path
        std::string filename = filepath.substr(filepath.find_last_of("/\\") + 1);

        std::string url = backendUrl_ + "/api/v1/files/sync";
        
#ifdef HAS_CURL
        // Use libcurl for multipart/form-data upload
        // Note: curl_global_init should have been called in constructor
        CURL *curl = curl_easy_init();
        if (!curl) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to initialize curl handle\n");
            return false;
        }
        
        // Ensure curl handle is properly configured for thread-safe use
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);  // Disable redirects (SSRF prevention)
        
        // Use modern MIME API (curl 7.56.0+) instead of deprecated curl_formadd
        curl_mime *mime = curl_mime_init(curl);
        if (!mime) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to initialize curl mime\n");
            curl_easy_cleanup(curl);
            return false;
        }
        
        curl_mimepart *part;

        // Add file field (use buffer data, not curl_mime_filedata which would re-read the file)
        part = curl_mime_addpart(mime);
        curl_mime_name(part, "file");
        curl_mime_data(part, buffer.data(), buffer.size());
        curl_mime_filename(part, filename.c_str());
        
        // Add filename field
        part = curl_mime_addpart(mime);
        curl_mime_name(part, "filename");
        curl_mime_data(part, filename.c_str(), CURL_ZERO_TERMINATED);
        
        // Add checksum field
        part = curl_mime_addpart(mime);
        curl_mime_name(part, "checksum");
        curl_mime_data(part, checksum.c_str(), CURL_ZERO_TERMINATED);
        
        // Add file_size field
        std::string fileSizeStr = std::to_string(fileSize);
        part = curl_mime_addpart(mime);
        curl_mime_name(part, "file_size");
        curl_mime_data(part, fileSizeStr.c_str(), CURL_ZERO_TERMINATED);
        
        // Set URL
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_MIMEPOST, mime);

        // Completely disable ALL curl output to prevent fwrite crashes
        curl_easy_setopt(curl, CURLOPT_VERBOSE, 0L);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 1L);

        // Redirect curl's stderr to /dev/null using persistent handle (thread-safe)
        if (devnull_handle_) {
            curl_easy_setopt(curl, CURLOPT_STDERR, devnull_handle_);
        }

        // Set error buffer to capture errors (doesn't use FILE*)
        char curl_error_buffer[CURL_ERROR_SIZE] = {0};
        curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, curl_error_buffer);

        // Set timeouts from configuration
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, configCurlTimeout_);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, configCurlConnectTimeout_);

        // Simple response capture - just accumulate into a string
        std::string responseData;
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](void *contents, size_t size, size_t nmemb, void *userp) -> size_t {
            std::string *response = static_cast<std::string*>(userp);
            size_t totalSize = size * nmemb;
            if (response && totalSize > 0 && response->size() < 1024 * 1024) {
                response->append(static_cast<const char*>(contents), totalSize);
            }
            return totalSize;  // Always return totalSize to indicate success
        });
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &responseData);

        // Perform request
        CURLcode res = curl_easy_perform(curl);

        long response_code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response_code);

        // Cleanup curl resources (use curl_mime_free instead of deprecated curl_formfree)
        curl_mime_free(mime);
        curl_easy_cleanup(curl);

        // Consider success if curl completed OK with HTTP 200, or if we got HTTP 200
        // despite curl error 23 (CURLE_WRITE_ERROR) which is a false positive when
        // our write callback caps response size
        bool success = (res == CURLE_OK && response_code == 200) ||
                       (res == CURLE_WRITE_ERROR && response_code == 200);

        if (success) {
            // Parse response to check for errors (only if we have data)
            if (!responseData.empty()) {
                Json::Value response;
                if (LoadJsonFromString(responseData, response)) {
                    if (response.isMember("status") && response["status"].asString() == "ok") {
                        LogInfo(VB_PLUGIN, "FPP Stream Plugin: Successfully synced file %s (checksum: %s...)\n",
                                filename.c_str(), checksum.substr(0, 16).c_str());
                        return true;
                    } else if (response.isMember("error") || response.isMember("detail")) {
                        std::string errorMsg = response.isMember("error") ? response["error"].asString() : response["detail"].asString();
                        LogWarn(VB_PLUGIN, "FPP Stream Plugin: Backend error syncing %s: %s\n",
                                filename.c_str(), errorMsg.c_str());
                    }
                } else {
                    // Response received but not valid JSON - still consider it success if HTTP 200
                    LogInfo(VB_PLUGIN, "FPP Stream Plugin: Successfully synced file %s (HTTP 200, response not JSON)\n",
                            filename.c_str());
                    return true;
                }
            } else {
                // Empty response but HTTP 200 - consider success
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Successfully synced file %s (HTTP 200, empty response)\n",
                        filename.c_str());
                return true;
            }
        } else {
            const char* curlError = curl_easy_strerror(res);
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to sync file %s: curl error %d (%s), HTTP %ld\n", 
                    filename.c_str(), res, curlError, response_code);
        }
        
        return false;
#else
        // Fallback without curl - urlPost doesn't support multipart file uploads
        LogWarn(VB_PLUGIN, "FPP Stream Plugin: Cannot sync file %s (libcurl not available)\n", filename.c_str());
        return false;
#endif
    }
    
    // Notify backend that file was deleted
    void notifyBackendFileDeleted(const std::string& filepath) {
        if (!backendRegistered_ || backendUrl_.empty()) {
            LogDebug(VB_PLUGIN, "FPP Stream Plugin: Backend not registered yet, skipping file deletion notification for %s\n", filepath.c_str());
            return;
        }
        
        // Extract filename from path
        std::string filename = filepath.substr(filepath.find_last_of("/\\") + 1);
        
        // URL encode the filename manually (simple encoding for common cases)
        std::string encodedFilename;
        for (char c : filename) {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || 
                c == '-' || c == '_' || c == '.' || c == '~') {
                encodedFilename += c;
            } else if (c == ' ') {
                encodedFilename += "%20";
            } else {
                // For other characters, use simple hex encoding
                char hex[4];
                snprintf(hex, sizeof(hex), "%%%02X", (unsigned char)c);
                encodedFilename += hex;
            }
        }
        
        std::string url = backendUrl_ + "/api/v1/files/" + encodedFilename;
        std::string result;
        
        // Use FPP's urlDelete - it's simpler and more stable than curl in this context
        bool success = urlDelete(url, result);
        
        if (success) {
            LogInfo(VB_PLUGIN, "FPP Stream Plugin: Successfully notified backend of file deletion: %s\n", filename.c_str());
        } else {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to notify backend of file deletion: %s (result: %s)\n", 
                    filename.c_str(), result.c_str());
        }
    }
    
    // Process deferred file sync queue
    void processDeferredFileSync() {
        // Skip processing if backend is not registered yet
        if (!backendRegistered_ || backendUrl_.empty()) {
            return;
        }

        // Check if there's any work to do before logging
        bool hasDeleteWork = false;
        bool hasSyncWork = false;
        {
            std::lock_guard<std::mutex> lock(filesToDeleteFromBackendMutex);
            hasDeleteWork = !filesToDeleteFromBackend.empty();
        }
        {
            std::lock_guard<std::mutex> lock(filesToSyncMutex);
            hasSyncWork = !filesToSync.empty();
        }

        // Early return if no work - don't log anything
        if (!hasDeleteWork && !hasSyncWork) {
            return;
        }

        // First, process file deletions (simpler operations, do them first)
        std::vector<std::string> filesToDelete;
        {
            std::lock_guard<std::mutex> lock(filesToDeleteFromBackendMutex);
            if (!filesToDeleteFromBackend.empty()) {
                filesToDelete.assign(filesToDeleteFromBackend.begin(), filesToDeleteFromBackend.end());
                filesToDeleteFromBackend.clear();
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Processing %d file deletion(s)\n", (int)filesToDelete.size());
            }
        }

        // Remove deleted files from sync queue to prevent trying to sync deleted files
        // BUT: Only remove if file actually doesn't exist (verify deletion)
        if (!filesToDelete.empty()) {
            std::lock_guard<std::mutex> syncLock(filesToSyncMutex);
            for (const auto& deletedFile : filesToDelete) {
                // Verify file actually doesn't exist before removing from sync queue
                struct stat fileStat;
                if (stat(deletedFile.c_str(), &fileStat) != 0) {
                    // File doesn't exist - safe to remove from sync queue
                    // set::erase returns number of elements removed (0 or 1)
                    size_t removed = filesToSync.erase(deletedFile);
                    if (removed > 0) {
                        LogDebug(VB_PLUGIN, "FPP Stream Plugin: Removed deleted file from sync queue: %s\n", deletedFile.c_str());
                    }
                } else {
                    // File still exists - don't remove from sync queue, it should be synced
                    LogDebug(VB_PLUGIN, "FPP Stream Plugin: File marked as deleted but still exists, keeping in sync queue: %s\n", deletedFile.c_str());
                }
            }
        }

        for (const auto& filepath : filesToDelete) {
            LogDebug(VB_PLUGIN, "FPP Stream Plugin: Notifying backend of file deletion: %s\n", filepath.c_str());
            notifyBackendFileDeleted(filepath);
        }

        // Then, process file syncs
        std::vector<std::string> filesToProcess;

        // Copy queue and clear
        {
            std::lock_guard<std::mutex> lock(filesToSyncMutex);
            if (!filesToSync.empty()) {
                filesToProcess.assign(filesToSync.begin(), filesToSync.end());
                filesToSync.clear();
            }
        }

        // Log and process syncs
        if (!filesToProcess.empty()) {
            LogInfo(VB_PLUGIN, "FPP Stream Plugin: Syncing %d file(s) to backend\n", (int)filesToProcess.size());
        }

        // Process each file (one attempt per timer invocation, no blocking)
        for (const auto& filepath : filesToProcess) {
            // Check if file still exists before trying to sync
            struct stat fileStat;
            if (stat(filepath.c_str(), &fileStat) != 0) {
                LogDebug(VB_PLUGIN, "FPP Stream Plugin: File no longer exists, skipping: %s\n", filepath.c_str());
                std::lock_guard<std::mutex> lock(filesToSyncMutex);
                syncRetryCount.erase(filepath);
                continue;
            }

            bool success = syncFileToBackend(filepath);

            if (!success) {
                // Re-queue for later retry without blocking (next timer invocation)
                std::lock_guard<std::mutex> lock(filesToSyncMutex);
                int retries = ++syncRetryCount[filepath];
                if (retries >= configMaxSyncRetries_) {
                    LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to sync after %d attempts, giving up: %s\n",
                            retries, filepath.c_str());
                    syncRetryCount.erase(filepath);
                    syncFailCount++;
                } else if (filesToSync.size() < configMaxQueueSize_) {
                    filesToSync.insert(filepath);
                    LogInfo(VB_PLUGIN, "FPP Stream Plugin: Re-queued for retry %d/%d: %s\n",
                            retries, configMaxSyncRetries_, filepath.c_str());
                } else {
                    LogWarn(VB_PLUGIN, "FPP Stream Plugin: Cannot re-queue (queue full): %s\n", filepath.c_str());
                    syncRetryCount.erase(filepath);
                    syncFailCount++;
                }
            } else {
                // Success - clear retry counter
                syncSuccessCount++;
                std::lock_guard<std::mutex> lock(filesToSyncMutex);
                syncRetryCount.erase(filepath);
            }
        }
    }
    
    // Helper method to list all playlists
    Json::Value listPlaylists() {
        Json::Value result(Json::arrayValue);
        std::string playlistDir = FPP_DIR_PLAYLIST("");
        
        DIR* dir = opendir(playlistDir.c_str());
        if (!dir) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to open playlist directory: %s\n", playlistDir.c_str());
            return result;
        }
        
        struct dirent* entry;
        while ((entry = readdir(dir)) != nullptr) {
            // Skip . and ..
            if (entry->d_name[0] == '.') {
                continue;
            }
            
            // Check if it's a .json file
            std::string filename = std::string(entry->d_name);
            if (filename.length() < 5 || filename.substr(filename.length() - 5) != ".json") {
                continue;
            }
            
            // Get playlist name (without .json extension)
            std::string playlistName = filename.substr(0, filename.length() - 5);
            
            // Get full path and modification time
            std::string fullPath = playlistDir + "/" + filename;
            struct stat fileStat;
            if (stat(fullPath.c_str(), &fileStat) == 0) {
                Json::Value playlist;
                playlist["name"] = playlistName;
                playlist["filename"] = filename;
                playlist["last_modified"] = (Json::UInt64)fileStat.st_mtime;
                result.append(playlist);
            }
        }
        
        closedir(dir);
        return result;
    }
    
    // Helper method to get playlist contents
    bool getPlaylistContents(const std::string& playlistName, Json::Value& result) {
        std::string playlistFile = FPP_DIR_PLAYLIST("/" + playlistName + ".json");
        
        // Check if file exists
        struct stat fileStat;
        if (stat(playlistFile.c_str(), &fileStat) != 0) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Playlist file not found: %s\n", playlistFile.c_str());
            return false;
        }
        
        // Load JSON from file
        Json::Value playlistData;
        if (!LoadJsonFromFile(playlistFile, playlistData)) {
            LogWarn(VB_PLUGIN, "FPP Stream Plugin: Failed to parse playlist JSON: %s\n", playlistFile.c_str());
            return false;
        }
        
        result["plugin"] = "fpp-stream";
        result["version"] = "0.1.0";
        result["playlist_name"] = playlistName;
        result["playlist_data"] = playlistData;
        
        return true;
    }
    
        void unregisterApis(httpserver::webserver* m_ws) override {
            if (m_ws) {
                m_ws->unregister_resource("/fpp-stream-status");
                m_ws->unregister_resource("/fpp-stream-timing");
                m_ws->unregister_resource("/fpp-stream-scan");
                m_ws->unregister_resource("/fpp-stream/playlists");
                m_ws->unregister_resource("/fpp-stream/playlist");
                m_ws->unregister_resource("/fpp-stream/play-song");
                m_ws->unregister_resource("/fpp-stream/register");
                // Player control endpoints
                m_ws->unregister_resource("/fpp-stream/queue-song");
                m_ws->unregister_resource("/fpp-stream/stop-now");
                m_ws->unregister_resource("/fpp-stream/stop-gracefully");
                m_ws->unregister_resource("/fpp-stream/restart-item");
                m_ws->unregister_resource("/fpp-stream/next-item");
                m_ws->unregister_resource("/fpp-stream/prev-item");
                m_ws->unregister_resource("/fpp-stream/start-playlist");
                m_ws->unregister_resource("/fpp-stream/start-playlist-at");
                m_ws->unregister_resource("/fpp-stream/pause");
                m_ws->unregister_resource("/fpp-stream/resume");
                m_ws->unregister_resource("/fpp-stream/adjust-stop-time");
            }
        }
    
    void registerApis(httpserver::webserver *m_ws) override {
        if (m_ws) {
            m_ws->register_resource("/fpp-stream-status", this, true);
            m_ws->register_resource("/fpp-stream-timing", this, true);
            m_ws->register_resource("/fpp-stream-scan", this, true);
            m_ws->register_resource("/fpp-stream/playlists", this, true);
            m_ws->register_resource("/fpp-stream/playlist", this, true);
            m_ws->register_resource("/fpp-stream/play-song", this, true);
            m_ws->register_resource("/fpp-stream/register", this, true);
            // Player control endpoints
            m_ws->register_resource("/fpp-stream/queue-song", this, true);
            m_ws->register_resource("/fpp-stream/stop-now", this, true);
            m_ws->register_resource("/fpp-stream/stop-gracefully", this, true);
            m_ws->register_resource("/fpp-stream/restart-item", this, true);
            m_ws->register_resource("/fpp-stream/next-item", this, true);
            m_ws->register_resource("/fpp-stream/prev-item", this, true);
            m_ws->register_resource("/fpp-stream/start-playlist", this, true);
            m_ws->register_resource("/fpp-stream/start-playlist-at", this, true);
            m_ws->register_resource("/fpp-stream/pause", this, true);
            m_ws->register_resource("/fpp-stream/resume", this, true);
            m_ws->register_resource("/fpp-stream/adjust-stop-time", this, true);
            LogInfo(VB_PLUGIN, "FPP Stream Plugin: Registered all endpoints including player control\n");
        }
    }
    
    virtual HTTP_RESPONSE_CONST std::shared_ptr<httpserver::http_response> render_GET(const httpserver::http_request &req) override {
        Json::Value result;
        std::string path = std::string(req.get_path());

        // Handle /fpp-stream/playlists (list all playlists)
        if (path == "/fpp-stream/playlists") {
            result["plugin"] = "fpp-stream";
            result["version"] = "0.1.0";
            result["playlists"] = listPlaylists();
        }
        // Handle /fpp-stream/playlist/{name} (get specific playlist)
        else if (path.find("/fpp-stream/playlist/") == 0 && path.length() > 21) {
            std::string playlistName = path.substr(21); // Skip "/fpp-stream/playlist/" (21 chars)
            // URL decode if needed (for now assume no encoding)
            if (!getPlaylistContents(playlistName, result)) {
                return jsonError("Playlist not found", "PLAYLIST_NOT_FOUND", 404);
            }
        }
        // Handle legacy endpoints
        else if (path == "/fpp-stream-status") {
            // Basic status endpoint with file monitoring metrics
            result["plugin"] = "fpp-stream";
            result["version"] = "0.1.0";
            result["status"] = "ok";
            result["metrics"] = Json::Value(Json::objectValue);
            result["metrics"]["total_file_events"] = totalFileEvents.load();
            result["metrics"]["file_created_events"] = fileCreatedEvents.load();
            result["metrics"]["file_modified_events"] = fileModifiedEvents.load();
            result["metrics"]["file_deleted_events"] = fileDeletedEvents.load();
            result["metrics"]["sync_success_count"] = syncSuccessCount.load();
            result["metrics"]["sync_fail_count"] = syncFailCount.load();
            {
                std::lock_guard<std::mutex> lock(monitoredFilesMutex);
                result["metrics"]["files_being_monitored"] = (int)monitoredFiles.size();
            }

            // Queue sizes (current utilization)
            result["queues"] = Json::Value(Json::objectValue);
            {
                std::lock_guard<std::mutex> lock(filesToSyncMutex);
                result["queues"]["files_to_sync"] = (int)filesToSync.size();
            }
            {
                std::lock_guard<std::mutex> lock(filesToMonitorMutex);
                result["queues"]["files_to_monitor"] = (int)filesToMonitor.size();
            }
            {
                std::lock_guard<std::mutex> lock(filesToRemoveMutex);
                result["queues"]["files_to_remove"] = (int)filesToRemove.size();
            }
            {
                std::lock_guard<std::mutex> lock(filesToDeleteFromBackendMutex);
                result["queues"]["files_to_delete"] = (int)filesToDeleteFromBackend.size();
            }

            // Configuration section - shows current configuration values
            result["config"] = Json::Value(Json::objectValue);
            result["config"]["deferred_monitor_interval_ms"] = configDeferredMonitorIntervalMs_;
            result["config"]["file_sync_interval_ms"] = configFileSyncIntervalMs_;
            result["config"]["media_sync_throttle_ms"] = configMediaSyncThrottleMs_;
            result["config"]["max_queue_size"] = (Json::UInt64)configMaxQueueSize_;
            result["config"]["read_buffer_size"] = (Json::UInt64)configReadBufferSize_;
            result["config"]["curl_timeout_s"] = (Json::Int64)configCurlTimeout_;
            result["config"]["curl_connect_timeout_s"] = (Json::Int64)configCurlConnectTimeout_;
            result["config"]["max_sync_retries"] = configMaxSyncRetries_;
            result["config"]["music_dir"] = musicDir_;
            result["config"]["backend_url"] = backendUrl_;
            result["config"]["backend_registered"] = backendRegistered_;
        } else if (path == "/fpp-stream-scan") {
            // Manual trigger for directory scan
            std::string musicDir = FPP_DIR_MUSIC("");
            LogInfo(VB_PLUGIN, "FPP Stream Plugin: Manual directory scan triggered via API\n");
            ScanResult scan = scanAndMonitorMusicDirectory(musicDir);
            result["plugin"] = "fpp-stream";
            result["version"] = "0.1.0";
            result["status"] = scan.success ? "ok" : "error";
            result["total_files"] = scan.totalFiles;
            result["new_files"] = scan.newFiles;
            result["deleted_files"] = scan.deletedFiles;
            result["total_monitored"] = scan.totalMonitored;
        } else if (path == "/fpp-stream-timing") {
            // Timing/sync data endpoint
            Json::Value status;
            Player::INSTANCE.GetCurrentStatus(status);

            // Extract timing information
            result["plugin"] = "fpp-stream";
            result["version"] = "0.1.0";

            // Current playback state
            if (status.isMember("current_sequence")) {
                result["current_sequence"] = status["current_sequence"];
            }
            if (status.isMember("current_song")) {
                result["current_song"] = status["current_song"];
            }
            if (status.isMember("media_filename")) {
                result["media_filename"] = status["media_filename"];
            }
            if (status.isMember("sequence_filename")) {
                result["sequence_filename"] = status["sequence_filename"];
            }

            // Timing data
            if (status.isMember("seconds_played")) {
                result["seconds_elapsed"] = status["seconds_played"];
            }
            if (status.isMember("seconds_remaining")) {
                result["seconds_remaining"] = status["seconds_remaining"];
            }
            if (status.isMember("time_elapsed")) {
                result["time_elapsed"] = status["time_elapsed"];
            }
            if (status.isMember("time_remaining")) {
                result["time_remaining"] = status["time_remaining"];
            }

            // Playback status - Get from FPP status since Player::GetCurrentStatus doesn't include it
            // Use the FPPStatus global to get current playback state
            int playbackStatus = 0;  // 0=idle, 1=playing, 2=paused
            std::string statusName = "idle";

            // Try to get status from FPP status fields
            if (status.isMember("status")) {
                playbackStatus = status["status"].asInt();
            } else {
                // Fallback: infer from FPP state
                playbackStatus = Player::INSTANCE.GetStatus();
            }

            // Map status code to name
            switch(playbackStatus) {
                case 1:
                    statusName = "playing";
                    break;
                case 2:
                    statusName = "paused";
                    break;
                default:
                    statusName = "idle";
                    break;
            }

            result["status"] = playbackStatus;
            result["status_name"] = statusName;

            // Playlist info
            if (status.isMember("playlist")) {
                result["playlist_name"] = status["playlist"];
            }
            if (status.isMember("current_playlist")) {
                result["current_playlist"] = status["current_playlist"];
            }
            
            // Add timestamp
            result["timestamp"] = (Json::UInt64)std::time(nullptr);
        } else {
            // Unknown endpoint
            return jsonError("Unknown endpoint", "UNKNOWN_ENDPOINT", 404);
        }

        return jsonResponse(result);
    }

    virtual HTTP_RESPONSE_CONST std::shared_ptr<httpserver::http_response> render_POST(const httpserver::http_request &req) override {
        Json::Value result;
        std::string path = std::string(req.get_path());
        
        // Handle /fpp-stream/register (backend registration)
        if (path == "/fpp-stream/register") {
            // Parse JSON request body
            std::string content = std::string(req.get_content());
            if (content.size() > MAX_REQUEST_BODY_SIZE) {
                return jsonError("Request body too large", "BODY_TOO_LARGE", 413);
            }
            Json::Value request;

            if (!LoadJsonFromString(content, request)) {
                return jsonError("Invalid JSON in request body", "INVALID_JSON");
            }

            // Validate required field
            if (!request.isMember("backend_url")) {
                return jsonError("Missing required field: backend_url", "MISSING_FIELD");
            }

            // Validate backend URL
            std::string url = request["backend_url"].asString();

            // Reject empty URLs
            if (url.empty()) {
                return jsonError("backend_url cannot be empty", "INVALID_URL");
            }

            // Validate URL protocol - only allow http:// and https://
            // This prevents XSS attacks via javascript:, file:, data: protocols
            if (url.find("http://") != 0 && url.find("https://") != 0) {
                return jsonError("backend_url must use http:// or https:// protocol", "INVALID_PROTOCOL");
            }

            // Rate limit registration changes
            auto now = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                now - lastRegistrationTime_).count();
            if (backendRegistered_ && elapsed < MIN_REGISTRATION_INTERVAL_SEC) {
                return jsonError("Registration rate limited, try again later", "RATE_LIMITED", 429);
            }

            // Update backend URL and mark as registered
            backendUrl_ = url;
            backendRegistered_ = true;
            lastRegistrationTime_ = std::chrono::steady_clock::now();
            LogInfo(VB_PLUGIN, "FPP Stream Plugin: Backend registered with URL: %s\n", backendUrl_.c_str());
            
            // Log queue size after registration
            {
                std::lock_guard<std::mutex> lock(filesToSyncMutex);
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: After backend registration, %d file(s) queued for sync\n", (int)filesToSync.size());
            }
            
            result["plugin"] = "fpp-stream";
            result["version"] = "0.1.0";
            result["status"] = "registered";
            result["backend_url"] = backendUrl_;
            return jsonResponse(result);
        }
        // Handle /fpp-stream/play-song
        else if (path == "/fpp-stream/play-song") {
            // Parse JSON request body
            std::string content = std::string(req.get_content());
            if (content.size() > MAX_REQUEST_BODY_SIZE) {
                return jsonError("Request body too large", "BODY_TOO_LARGE", 413);
            }
            Json::Value request;

            if (!LoadJsonFromString(content, request)) {
                return jsonError("Invalid JSON in request body", "INVALID_JSON");
            }

            // Validate required fields
            if (!request.isMember("playlist") || !request.isMember("index")) {
                return jsonError("Missing required fields: playlist and index", "MISSING_FIELDS");
            }

            std::string playlistName = request["playlist"].asString();
            int songIndex = request["index"].asInt();

            // Validate playlist file exists
            std::string playlistFile = FPP_DIR_PLAYLIST("/" + playlistName + ".json");
            struct stat fileStat;
            if (stat(playlistFile.c_str(), &fileStat) != 0) {
                return jsonError("Playlist not found: " + playlistName, "PLAYLIST_NOT_FOUND", 404);
            }

            // Insert song into FPP playlist
            try {
                Player::INSTANCE.InsertPlaylistImmediate(playlistName, songIndex, songIndex);

                result["plugin"] = "fpp-stream";
                result["version"] = "0.1.0";
                result["status"] = "ok";
                result["message"] = "Song inserted successfully";
                result["playlist"] = playlistName;
                result["index"] = songIndex;

                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Inserted song at index %d from playlist '%s'\n", songIndex, playlistName.c_str());
            } catch (...) {
                return jsonError("Error inserting song into playlist", "INSERT_FAILED", 500);
            }
        }
        // Handle /fpp-stream/queue-song (queue song to play after current)
        else if (path == "/fpp-stream/queue-song") {
            std::string content = std::string(req.get_content());
            if (content.size() > MAX_REQUEST_BODY_SIZE) {
                return jsonError("Request body too large", "BODY_TOO_LARGE", 413);
            }
            Json::Value request;

            if (!LoadJsonFromString(content, request)) {
                return jsonError("Invalid JSON in request body", "INVALID_JSON");
            }

            if (!request.isMember("playlist") || !request.isMember("index")) {
                return jsonError("Missing required fields: playlist and index", "MISSING_FIELDS");
            }

            std::string playlistName = request["playlist"].asString();
            int songIndex = request["index"].asInt();

            std::string playlistFile = FPP_DIR_PLAYLIST("/" + playlistName + ".json");
            struct stat fileStat;
            if (stat(playlistFile.c_str(), &fileStat) != 0) {
                return jsonError("Playlist not found: " + playlistName, "PLAYLIST_NOT_FOUND", 404);
            }

            try {
                Player::INSTANCE.InsertPlaylistAsNext(playlistName, songIndex, songIndex);

                result["plugin"] = "fpp-stream";
                result["version"] = "0.1.0";
                result["status"] = "queued";
                result["message"] = "Song queued to play after current";
                result["playlist"] = playlistName;
                result["index"] = songIndex;

                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Queued song at index %d from playlist '%s'\n", songIndex, playlistName.c_str());
            } catch (...) {
                return jsonError("Error queuing song", "QUEUE_FAILED", 500);
            }
        }
        // Handle /fpp-stream/stop-now
        else if (path == "/fpp-stream/stop-now") {
            try {
                Player::INSTANCE.StopNow(1);
                result["plugin"] = "fpp-stream";
                result["version"] = "0.1.0";
                result["status"] = "stopped";
                result["message"] = "Playback stopped immediately";
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Stop now executed\n");
            } catch (...) {
                return jsonError("Error stopping playback", "STOP_FAILED", 500);
            }
        }
        // Handle /fpp-stream/stop-gracefully
        else if (path == "/fpp-stream/stop-gracefully") {
            std::string content = std::string(req.get_content());
            Json::Value request;
            bool afterLoop = false;

            if (!content.empty() && LoadJsonFromString(content, request)) {
                if (request.isMember("afterLoop")) {
                    afterLoop = request["afterLoop"].asBool();
                }
            }

            try {
                Player::INSTANCE.StopGracefully(1, afterLoop);
                result["plugin"] = "fpp-stream";
                result["version"] = "0.1.0";
                result["status"] = "stopping";
                result["message"] = afterLoop ? "Will stop after current loop" : "Stopping gracefully";
                result["afterLoop"] = afterLoop;
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Stop gracefully executed (afterLoop=%d)\n", afterLoop);
            } catch (...) {
                return jsonError("Error stopping playback", "STOP_FAILED", 500);
            }
        }
        // Handle /fpp-stream/restart-item
        else if (path == "/fpp-stream/restart-item") {
            try {
                Player::INSTANCE.RestartItem();
                result["plugin"] = "fpp-stream";
                result["version"] = "0.1.0";
                result["status"] = "restarted";
                result["message"] = "Current item restarted";
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Restart item executed\n");
            } catch (...) {
                return jsonError("Error restarting item", "RESTART_FAILED", 500);
            }
        }
        // Handle /fpp-stream/next-item
        else if (path == "/fpp-stream/next-item") {
            try {
                Player::INSTANCE.NextItem();
                result["plugin"] = "fpp-stream";
                result["version"] = "0.1.0";
                result["status"] = "ok";
                result["message"] = "Skipped to next item";
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Next item executed\n");
            } catch (...) {
                return jsonError("Error skipping to next item", "NEXT_FAILED", 500);
            }
        }
        // Handle /fpp-stream/prev-item
        else if (path == "/fpp-stream/prev-item") {
            try {
                Player::INSTANCE.PrevItem();
                result["plugin"] = "fpp-stream";
                result["version"] = "0.1.0";
                result["status"] = "ok";
                result["message"] = "Went to previous item";
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Previous item executed\n");
            } catch (...) {
                return jsonError("Error going to previous item", "PREV_FAILED", 500);
            }
        }
        // Handle /fpp-stream/start-playlist
        else if (path == "/fpp-stream/start-playlist") {
            std::string content = std::string(req.get_content());
            if (content.size() > MAX_REQUEST_BODY_SIZE) {
                return jsonError("Request body too large", "BODY_TOO_LARGE", 413);
            }
            Json::Value request;

            if (!LoadJsonFromString(content, request)) {
                return jsonError("Invalid JSON in request body", "INVALID_JSON");
            }

            if (!request.isMember("playlist")) {
                return jsonError("Missing required field: playlist", "MISSING_FIELDS");
            }

            std::string playlistName = request["playlist"].asString();
            bool repeat = request.get("repeat", false).asBool();

            std::string playlistFile = FPP_DIR_PLAYLIST("/" + playlistName + ".json");
            struct stat fileStat;
            if (stat(playlistFile.c_str(), &fileStat) != 0) {
                return jsonError("Playlist not found: " + playlistName, "PLAYLIST_NOT_FOUND", 404);
            }

            try {
                Player::INSTANCE.StartPlaylist(playlistName, repeat);
                result["plugin"] = "fpp-stream";
                result["version"] = "0.1.0";
                result["status"] = "started";
                result["message"] = "Playlist started";
                result["playlist"] = playlistName;
                result["repeat"] = repeat;
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Started playlist '%s' (repeat=%d)\n", playlistName.c_str(), repeat);
            } catch (...) {
                return jsonError("Error starting playlist", "START_FAILED", 500);
            }
        }
        // Handle /fpp-stream/start-playlist-at
        else if (path == "/fpp-stream/start-playlist-at") {
            std::string content = std::string(req.get_content());
            if (content.size() > MAX_REQUEST_BODY_SIZE) {
                return jsonError("Request body too large", "BODY_TOO_LARGE", 413);
            }
            Json::Value request;

            if (!LoadJsonFromString(content, request)) {
                return jsonError("Invalid JSON in request body", "INVALID_JSON");
            }

            if (!request.isMember("playlist") || !request.isMember("index")) {
                return jsonError("Missing required fields: playlist and index", "MISSING_FIELDS");
            }

            std::string playlistName = request["playlist"].asString();
            int index = request["index"].asInt();
            bool repeat = request.get("repeat", false).asBool();

            std::string playlistFile = FPP_DIR_PLAYLIST("/" + playlistName + ".json");
            struct stat fileStat;
            if (stat(playlistFile.c_str(), &fileStat) != 0) {
                return jsonError("Playlist not found: " + playlistName, "PLAYLIST_NOT_FOUND", 404);
            }

            try {
                Player::INSTANCE.StartPlaylist(playlistName, repeat, index);
                result["plugin"] = "fpp-stream";
                result["version"] = "0.1.0";
                result["status"] = "started";
                result["message"] = "Playlist started at index";
                result["playlist"] = playlistName;
                result["index"] = index;
                result["repeat"] = repeat;
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Started playlist '%s' at index %d (repeat=%d)\n", playlistName.c_str(), index, repeat);
            } catch (...) {
                return jsonError("Error starting playlist", "START_FAILED", 500);
            }
        }
        // Handle /fpp-stream/pause
        else if (path == "/fpp-stream/pause") {
            try {
                Player::INSTANCE.Pause();
                result["plugin"] = "fpp-stream";
                result["version"] = "0.1.0";
                result["status"] = "paused";
                result["message"] = "Playback paused";
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Pause executed\n");
            } catch (...) {
                return jsonError("Error pausing playback", "PAUSE_FAILED", 500);
            }
        }
        // Handle /fpp-stream/resume
        else if (path == "/fpp-stream/resume") {
            try {
                Player::INSTANCE.Resume();
                result["plugin"] = "fpp-stream";
                result["version"] = "0.1.0";
                result["status"] = "resumed";
                result["message"] = "Playback resumed";
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Resume executed\n");
            } catch (...) {
                return jsonError("Error resuming playback", "RESUME_FAILED", 500);
            }
        }
        // Handle /fpp-stream/adjust-stop-time
        else if (path == "/fpp-stream/adjust-stop-time") {
            std::string content = std::string(req.get_content());
            if (content.size() > MAX_REQUEST_BODY_SIZE) {
                return jsonError("Request body too large", "BODY_TOO_LARGE", 413);
            }
            Json::Value request;

            if (!LoadJsonFromString(content, request)) {
                return jsonError("Invalid JSON in request body", "INVALID_JSON");
            }

            if (!request.isMember("seconds")) {
                return jsonError("Missing required field: seconds", "MISSING_FIELDS");
            }

            int seconds = request["seconds"].asInt();

            try {
                Player::INSTANCE.AdjustPlaylistStopTime(seconds);
                result["plugin"] = "fpp-stream";
                result["version"] = "0.1.0";
                result["status"] = "adjusted";
                result["message"] = "Stop time adjusted";
                result["seconds"] = seconds;
                LogInfo(VB_PLUGIN, "FPP Stream Plugin: Adjusted stop time by %d seconds\n", seconds);
            } catch (...) {
                return jsonError("Error adjusting stop time", "ADJUST_FAILED", 500);
            }
        } else {
            // Unknown endpoint
            return jsonError("Unknown endpoint", "UNKNOWN_ENDPOINT", 404);
        }

        return jsonResponse(result);
    }

    // Handle unsupported HTTP methods (DELETE, PUT, PATCH, etc.)
    virtual HTTP_RESPONSE_CONST std::shared_ptr<httpserver::http_response> render_DELETE(const httpserver::http_request &req) override {
        return jsonError("Method not allowed", "METHOD_NOT_ALLOWED", 405);
    }

    virtual HTTP_RESPONSE_CONST std::shared_ptr<httpserver::http_response> render_PUT(const httpserver::http_request &req) override {
        return jsonError("Method not allowed", "METHOD_NOT_ALLOWED", 405);
    }

    virtual HTTP_RESPONSE_CONST std::shared_ptr<httpserver::http_response> render_PATCH(const httpserver::http_request &req) override {
        return jsonError("Method not allowed", "METHOD_NOT_ALLOWED", 405);
    }
};

extern "C" {
    FPPPlugins::Plugin* createPlugin() {
        return new FPPStreamPlugin();
    }
}

