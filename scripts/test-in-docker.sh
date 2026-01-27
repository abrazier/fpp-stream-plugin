#!/bin/bash
# Build, reload, and test plugin in FPP Docker container
# Usage: ./scripts/test-in-docker.sh

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PLUGIN_DIR="$(dirname "$SCRIPT_DIR")"
REPO_DIR="$(dirname "$PLUGIN_DIR")"

echo "=== FPP Stream Plugin Docker Test ==="
echo ""

# Check if FPP container is running
if ! docker ps --format '{{.Names}}' | grep -q '^fpp$'; then
    echo "Error: FPP container is not running"
    echo "Start it with: cd $REPO_DIR && docker compose up -d fpp"
    exit 1
fi

# Step 1: Build
echo "Step 1: Building plugin..."
docker exec fpp bash -c "cd /home/fpp/media/plugins/fpp-stream-plugin && make clean && make 2>&1"
if [ $? -ne 0 ]; then
    echo "❌ Build failed!"
    exit 1
fi
echo "✅ Build successful"
echo ""

# Step 2: Restart FPP daemon to load plugin
echo "Step 2: Restarting FPP daemon to load plugin..."
docker exec fpp bash -c "sudo systemctl restart fppd"
echo "Waiting for FPP to start..."
sleep 5

# Wait for FPP API to be ready
for i in {1..30}; do
    if curl -s http://localhost/api/system/status > /dev/null 2>&1; then
        echo "✅ FPP is ready"
        break
    fi
    if [ $i -eq 30 ]; then
        echo "❌ FPP failed to start"
        exit 1
    fi
    sleep 1
done
echo ""

# Step 3: Run tests
echo "Step 3: Running plugin endpoint tests..."
echo ""

# Run the tests against localhost (Docker exposes port 32322)
export FPP_HOST=localhost
export FPP_PORT=32322
"$PLUGIN_DIR/tests/test_player_control_endpoints.sh"

echo ""
echo "=== Test Complete ==="
