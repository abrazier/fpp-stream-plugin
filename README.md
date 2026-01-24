# FPP Stream Plugin

A plugin for [Falcon Player (FPP)](https://falconchristmas.com/) that enables synchronized audio streaming for your Christmas light show.

## Features

- **Real-time Sync**: Uses FPP's MultiSync system to push timing updates with minimal latency (250ms updates, 4x/sec)
- **Automatic File Sync**: Monitors your music folder and syncs audio files to the streaming backend with SHA256 checksums
- **Web & Mobile Support**: Works with web browsers and mobile apps via backend integration
- **REST API**: HTTP endpoints for backend registration, status monitoring, and playlist management

## Requirements

- FPP 9.0 or later
- libcurl (for HTTP requests)
- libjsoncpp (for JSON parsing)
- libhttpserver (for HTTP API)
- OpenSSL (for SHA256 checksums)
- A compatible streaming backend server

## Installation

### Via FPP Plugin Manager (Recommended)

1. Open FPP web interface
2. Go to **Content Setup** → **Plugin Manager**
3. Find "FPP Stream Plugin" and click **Install**
4. Restart FPPD when prompted

### Manual Installation

```bash
cd /home/fpp/media/plugins
git clone https://github.com/RunOnYourOwn/fpp-stream-plugin.git
cd fpp-stream-plugin
make SRCDIR=/opt/fpp/src
```

Then restart FPPD:

```bash
sudo systemctl restart fppd
```

## Configuration

1. Set up your streaming backend server
2. The backend will register itself with FPP by POSTing to `/api/plugin/fpp-stream/register`:
   ```json
   {
     "url": "http://backend:8080",
     "http_method": "POST"
   }
   ```
3. Audio files will automatically sync to the backend when uploaded to `/home/fpp/media/music/`
4. Check the **Status** page in FPP web UI to verify the connection

## API Endpoints

The plugin exposes these HTTP endpoints:

| Endpoint | Method | Description |
|----------|--------|-------------|
| `/api/plugin/fpp-stream-status` | GET | Get plugin status, metrics, and configuration |
| `/api/plugin/fpp-stream-timing` | GET | Get current playback timing data |
| `/api/plugin/fpp-stream/register` | POST | Register backend URL |
| `/api/plugin/fpp-stream-scan` | POST | Trigger manual file scan |
| `/api/plugin/fpp-stream/playlists` | GET | List all FPP playlists |
| `/api/plugin/fpp-stream/playlist/{name}` | GET | Get playlist details with songs |
| `/api/plugin/fpp-stream/play-song` | POST | Play specific song |

### Example: Check Plugin Status

```bash
curl http://localhost:32322/api/plugin/fpp-stream-status
```

### Example: Get Current Timing Data

```bash
curl http://localhost:32322/api/plugin/fpp-stream-timing
```

## Building from Source

```bash
make SRCDIR=/opt/fpp/src
```

Output: `libfpp-stream-plugin.so`

## Configuration via Environment Variables

Override defaults by setting environment variables before starting FPPD:

```bash
# Timer intervals (milliseconds)
export FPP_STREAM_DEFERRED_MONITOR_INTERVAL_MS=100  # Default: 100
export FPP_STREAM_FILE_SYNC_INTERVAL_MS=5000        # Default: 5000

# Network timeouts (seconds)
export FPP_STREAM_CURL_TIMEOUT=30                   # Default: 30
export FPP_STREAM_CURL_CONNECT_TIMEOUT=10           # Default: 10

# Retry configuration
export FPP_STREAM_MAX_SYNC_RETRIES=3                # Default: 3
```

See [CLAUDE.md](CLAUDE.md) for complete configuration reference.

## How It Works

1. **File Monitoring**: The plugin uses inotify to watch `/home/fpp/media/music/` for new audio files
2. **File Sync**: When a new file is detected, it calculates a SHA256 checksum and uploads it to the registered backend
3. **Timing Data**: During playback, FPP's MultiSync system pushes timing updates to the plugin, which forwards them to the backend via HTTP POST
4. **Mobile/Web Sync**: The backend streams audio to connected devices using the timing data to ensure frame-perfect synchronization

## Troubleshooting

### Check Plugin Status

```bash
curl -s http://localhost:32322/api/plugin/fpp-stream-status | jq .
```

### View Logs

```bash
tail -f /home/fpp/media/logs/fppd.log | grep "FPP Stream"
```

### Common Issues

**Backend not registered**:
- Ensure your backend server is running and can reach FPP
- Backend must POST to `/api/plugin/fpp-stream/register`

**Files not syncing**:
- Check backend is registered in status endpoint
- Verify files are in `/home/fpp/media/music/`
- Check FPP logs for errors

**Web UI Status Page**:

Visit http://localhost:8080/plugin.php?plugin=fpp-stream&page=status.php to see:
- Backend registration status
- Sync metrics (files synced, errors, bytes transferred)
- Queue sizes
- inotify status

## Development

### Running Tests

```bash
# Run all tests
./tests/run_tests.sh

# Run specific test suites
./tests/run_tests.sh --security
./tests/run_tests.sh --edge-cases
./tests/run_tests.sh --error-handling
```

### Architecture Documentation

See [CLAUDE.md](CLAUDE.md) for detailed architecture documentation, including:
- Deferred processing pattern
- File sync workflow
- Known issues and performance considerations
- Key functions reference
- Debugging tips

## License

MIT License - See LICENSE file for details.

## Contributing

Issues and pull requests welcome at [GitHub](https://github.com/RunOnYourOwn/fpp-stream-plugin).

Before making major changes, please open an issue to discuss your proposed changes.

## Support

- **Issues**: https://github.com/RunOnYourOwn/fpp-stream-plugin/issues
- **FPP Documentation**: https://falconchristmas.com/
- **FPP Forums**: https://www.falconchristmas.com/forum/

## Author

Aaron Brazier
