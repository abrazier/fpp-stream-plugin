# FPP Stream Plugin

A plugin for [Falcon Player (FPP)](https://falconchristmas.com/) that enables synchronized audio streaming for your light show.

## Features

- **Real-time Sync**: Uses FPP's MultiSync system to push timing updates with minimal latency
- **Automatic File Sync**: Monitors your music folder and syncs audio files to the streaming backend
- **Web & Mobile Support**: Works with web browsers and mobile apps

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

1. Set up the streaming backend server
2. The backend will register itself with FPP via the `/api/plugin/fpp-stream/register` endpoint
3. Audio files will automatically sync to the backend
4. Check the **Status** page in FPP to verify the connection

## API Endpoints

The plugin exposes these HTTP endpoints:

| Endpoint | Method | Description |
|----------|--------|-------------|
| `/api/plugin/fpp-stream-status` | GET | Get plugin status |
| `/api/plugin/fpp-stream-timing` | GET | Get current timing data |
| `/api/plugin/fpp-stream/register` | POST | Register backend URL |
| `/api/plugin/fpp-stream-scan` | POST | Trigger file scan |

## Requirements

- FPP 9.0 or later
- libcurl (for HTTP requests)
- A compatible streaming backend

## Building from Source

```bash
make SRCDIR=/opt/fpp/src
```

## License

MIT License - See LICENSE file for details.

## Contributing

Issues and pull requests welcome at [GitHub](https://github.com/abrazier/fpp-stream-plugin).
