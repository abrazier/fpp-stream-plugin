#!/bin/bash
# Build plugin inside FPP Docker container
# Usage: ./scripts/build-in-docker.sh

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PLUGIN_DIR="$(dirname "$SCRIPT_DIR")"
REPO_DIR="$(dirname "$PLUGIN_DIR")"

echo "=== Building FPP Stream Plugin in Docker ==="

# Check if FPP container is running
if ! docker ps --format '{{.Names}}' | grep -q '^fpp$'; then
    echo "Error: FPP container is not running"
    echo "Start it with: cd $REPO_DIR && docker compose up -d fpp"
    exit 1
fi

# Build inside container
echo "Building plugin..."
docker exec fpp bash -c "cd /home/fpp/media/plugins/fpp-stream-plugin && make clean && make"

if [ $? -eq 0 ]; then
    echo "✅ Build successful!"
    echo ""
    echo "Plugin built at: /home/fpp/media/plugins/fpp-stream-plugin/libfpp-stream-plugin.so"
    echo ""
    echo "To load the plugin, restart FPP:"
    echo "  docker exec fpp bash -c 'sudo systemctl restart fppd'"
    echo ""
    echo "Or restart the whole container:"
    echo "  docker compose restart fpp"
else
    echo "❌ Build failed!"
    exit 1
fi
