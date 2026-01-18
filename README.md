# FPP Stream Plugin

A synchronized audio streaming plugin for [Falcon Player (FPP)](https://falconchristmas.com/) that enables mobile devices and web browsers to stream audio perfectly in sync with your light show.

**Author:** Aaron Brazier
**Repository:** https://github.com/abrazier/fpp-stream-plugin
**License:** MIT

## Features

- **Real-time Timing Sync**: Uses FPP's MultiSync system to push timing updates with 250ms throttle for minimal latency
- **Automatic File Monitoring**: Inotify-based real-time detection with fallback periodic scanning
- **File Synchronization**: Automatic sync of audio files to backend with SHA256 checksum verification
- **Retry Logic**: Configurable exponential backoff for failed sync operations
- **Queue-based Processing**: Thread-safe deferred processing to prevent blocking
- **Web & Mobile Support**: RESTful API for web browsers and mobile apps
- **Playlist Management**: Query and control FPP playlists via API
- **Security**: Path traversal prevention, URL protocol validation, HTTP method enforcement

## Requirements

- **FPP 9.0 or later**
- **libcurl** - HTTP client for file uploads and timing sync
- **libjsoncpp** - JSON parsing/generation
- **libhttpserver** - HTTP request routing
- **OpenSSL** (optional) - SHA256 checksum calculation
- **Linux inotify** (optional) - Real-time directory monitoring

## Installation

### Via FPP Plugin Manager (Recommended)

1. Open FPP web interface
2. Go to **Content Setup** → **Plugin Manager**
3. Find "FPP Stream Plugin" and click **Install**
4. Restart FPPD when prompted

### Manual Installation

```bash
cd /home/fpp/media/plugins
git clone https://github.com/abrazier/fpp-stream-plugin.git
cd fpp-stream-plugin
make SRCDIR=/opt/fpp/src
```

Then restart FPPD.

## Configuration

### Basic Setup

1. Install the plugin (see above)
2. Register your backend server via the `/api/plugin-apis/fpp-stream/register` endpoint
3. Audio files placed in FPP's music directory will automatically sync to the backend
4. Check the **Status** page in FPP web UI to verify the connection

### Environment Variables

All settings have sensible defaults but can be customized via environment variables:

| Variable | Default | Description |
|----------|---------|-------------|
| `FPP_STREAM_BACKEND_URL` | - | Override backend URL |
| `FPP_STREAM_DEFERRED_MONITOR_INTERVAL_MS` | 100 | Deferred processing interval |
| `FPP_STREAM_FILE_SYNC_INTERVAL_MS` | 5000 | File sync check interval |
| `FPP_STREAM_MAX_QUEUE_SIZE` | 1000 | Maximum files in sync queue |
| `FPP_STREAM_READ_BUFFER_SIZE` | 16384 | File read buffer size (bytes) |
| `FPP_STREAM_CURL_TIMEOUT` | 30 | HTTP request timeout (seconds) |
| `FPP_STREAM_CURL_CONNECT_TIMEOUT` | 10 | Connection timeout (seconds) |
| `FPP_STREAM_MAX_SYNC_RETRIES` | 3 | Max retry attempts for sync |
| `FPP_STREAM_MEDIA_SYNC_THROTTLE_MS` | 250 | Timing update throttle |

## API Endpoints

The plugin exposes these HTTP endpoints under `/api/plugin-apis/`:

| Endpoint | Method | Description |
|----------|--------|-------------|
| `/fpp-stream-status` | GET | Get plugin status, metrics, and configuration |
| `/fpp-stream-timing` | GET | Get current playback timing data |
| `/fpp-stream-scan` | GET | Manually trigger directory scan |
| `/fpp-stream/playlists` | GET | List all available playlists |
| `/fpp-stream/playlist/{name}` | GET | Get specific playlist contents |
| `/fpp-stream/register` | POST | Register backend server URL |
| `/fpp-stream/play-song` | POST | Insert song into current playlist |

### Example: Register Backend

```bash
curl -X POST http://fpp-host/api/plugin-apis/fpp-stream/register \
  -H "Content-Type: application/json" \
  -d '{"backend_url": "http://your-backend:8000"}'
```

### Example: Get Status

```bash
curl http://fpp-host/api/plugin-apis/fpp-stream-status
```

Response:
```json
{
  "status": "ok",
  "backend_registered": true,
  "backend_url": "http://your-backend:8000",
  "metrics": {
    "files_synced": 42,
    "files_deleted": 3,
    "sync_errors": 0,
    "timing_updates": 1250
  }
}
```

### Backend API Integration

The plugin communicates with your backend using these endpoints:

| Backend Endpoint | Method | Purpose |
|------------------|--------|---------|
| `/api/v1/files/sync` | POST | Upload audio file (multipart/form-data) |
| `/api/v1/files/{filename}` | DELETE | Notify file deletion |
| `/api/v1/playback/sync` | POST | Send timing/playback events |

## Web Interface

### Status Page

Access via **FPP Web UI** → **Status** → **FPP Stream Plugin**

Displays:
- Backend connection status
- File event metrics (synced, deleted, errors)
- Current playback timing
- Configuration parameters

### About Page

Access via **FPP Web UI** → **Help** → **FPP Stream - About**

Provides feature overview and configuration instructions.

## Testing

The plugin includes a comprehensive test suite with 54+ automated checks.

### Running Tests

```bash
# Run endpoint tests (default)
./tests/run_tests.sh

# Run specific test suites
./tests/run_tests.sh --security      # Security validation tests
./tests/run_tests.sh --edge-cases    # Edge case handling tests
./tests/run_tests.sh --error-handling # Error handling tests
./tests/run_tests.sh --lifecycle     # File sync lifecycle tests

# Run all tests
./tests/run_tests.sh --all
```

### Test Coverage

| Category | Tests | Coverage |
|----------|-------|----------|
| HTTP Endpoints | 14 | 100% |
| File Sync Lifecycle | 5 | 100% |
| Security | 9 | 100% |
| Edge Cases | 10 | 83% |
| Error Handling | 10 | 83% |
| CI Validation | 6 | 100% |

## Security Features

- **Path Traversal Prevention**: Validates file paths, rejects `..` sequences
- **Music Directory Containment**: Files must be within FPP's music directory
- **Backend URL Validation**: Only accepts `http://` and `https://` protocols
- **HTTP Method Enforcement**: DELETE, PUT, PATCH methods return 405
- **HTML Escaping**: PHP status page uses `htmlspecialchars()` for XSS prevention
- **Input Validation**: JSON payloads validated with proper error responses

## Building from Source

```bash
make SRCDIR=/opt/fpp/src
```

This produces `libfpp-stream.so` which FPP loads automatically.

### Build Requirements

- g++ with C++17 support
- FPP source tree (for headers)
- libcurl-dev, libjsoncpp-dev, libhttpserver-dev

## Architecture

```
fpp-stream-plugin/
├── src/
│   └── FPPStreamPlugin.cpp    # Main plugin (C++)
├── tests/                      # Test suite (shell scripts)
│   ├── run_tests.sh
│   ├── test_plugin_endpoints.sh
│   ├── test_file_sync_lifecycle.sh
│   ├── test_security.sh
│   ├── test_edge_cases.sh
│   └── test_error_handling.sh
├── scripts/
│   ├── fpp_install.sh         # Installation script
│   └── fpp_uninstall.sh       # Uninstallation script
├── status.php                  # Web UI status page
├── about.php                   # Web UI about page
├── menu.inc                    # FPP menu integration
├── callbacks.sh                # Plugin callbacks
├── pluginInfo.json            # Plugin metadata
├── Makefile
└── README.md
```

## Troubleshooting

### Backend Not Registering

1. Verify the backend URL is correct and accessible from the FPP device
2. Check that the URL uses `http://` or `https://` protocol
3. Look at FPP logs for connection errors

### Files Not Syncing

1. Ensure audio files are in FPP's music directory
2. Check the status page for sync error counts
3. Verify backend is responding to `/api/v1/files/sync` endpoint

### Timing Not Updating

1. Confirm MultiSync is enabled in FPP
2. Check that playback is active
3. Verify backend is receiving POST requests to `/api/v1/playback/sync`

## Contributing

Issues and pull requests welcome at [GitHub](https://github.com/abrazier/fpp-stream-plugin).

Please see [ISSUES_REPORT.md](ISSUES_REPORT.md) for known issues and test coverage details.

## License

MIT License - See LICENSE file for details.
