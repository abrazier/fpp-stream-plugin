#!/bin/bash
# Test FPP Player Control Endpoints
# These endpoints require FPP to be running with a playlist

HOST="${FPP_HOST:-localhost}"
PORT="${FPP_PORT:-32322}"
BASE_URL="http://${HOST}:${PORT}"

PASS=0
FAIL=0

# Create test playlist if it doesn't exist
setup_test_playlist() {
    PLAYLIST_DIR="/home/fpp/media/playlists"
    if [ -d "$PLAYLIST_DIR" ]; then
        if [ ! -f "${PLAYLIST_DIR}/Christmas.json" ]; then
            echo "Creating test playlist 'Christmas'..."
            cat > "${PLAYLIST_DIR}/Christmas.json" << 'PLAYLIST_EOF'
{
  "name": "Christmas",
  "version": 3,
  "repeat": 0,
  "loopCount": 0,
  "empty": 0,
  "desc": "Test playlist for CI",
  "random": 0,
  "leadIn": [],
  "mainPlaylist": [
    {
      "type": "media",
      "enabled": 1,
      "playOnce": 0,
      "mediaName": "test.mp3",
      "videoOut": "--Default--"
    }
  ],
  "leadOut": [],
  "playlistInfo": {
    "total_duration": 180,
    "total_items": 1
  }
}
PLAYLIST_EOF
            echo "Test playlist created."
        fi
    fi
}

# Run setup
setup_test_playlist

test_endpoint() {
    local method="$1"
    local endpoint="$2"
    local data="$3"
    local expected_status="$4"
    local description="$5"

    if [ "$method" = "POST" ]; then
        response=$(curl -s -w "%{http_code}" -X POST \
            -H "Content-Type: application/json" \
            -d "$data" \
            "${BASE_URL}${endpoint}" 2>/dev/null)
    else
        response=$(curl -s -w "%{http_code}" "${BASE_URL}${endpoint}" 2>/dev/null)
    fi

    http_code="${response: -3}"
    body="${response%???}"

    if [ "$http_code" = "$expected_status" ]; then
        echo "✅ PASS: $description (HTTP $http_code)"
        ((PASS++))
    else
        echo "❌ FAIL: $description"
        echo "   Expected: HTTP $expected_status, Got: HTTP $http_code"
        echo "   Response: $body"
        ((FAIL++))
    fi
}

echo "=== FPP Player Control Endpoint Tests ==="
echo ""

# Test queue-song endpoint (requires valid playlist)
test_endpoint "POST" "/fpp-stream/queue-song" \
    '{"playlist":"Christmas","index":0}' \
    "200" \
    "POST /fpp-stream/queue-song with valid playlist"

test_endpoint "POST" "/fpp-stream/queue-song" \
    '{"playlist":"NonExistent","index":0}' \
    "404" \
    "POST /fpp-stream/queue-song with invalid playlist returns 404"

test_endpoint "POST" "/fpp-stream/queue-song" \
    '{}' \
    "400" \
    "POST /fpp-stream/queue-song with missing fields returns 400"

# Test stop-now endpoint
test_endpoint "POST" "/fpp-stream/stop-now" \
    '{}' \
    "200" \
    "POST /fpp-stream/stop-now"

# Test stop-gracefully endpoint
test_endpoint "POST" "/fpp-stream/stop-gracefully" \
    '{}' \
    "200" \
    "POST /fpp-stream/stop-gracefully"

test_endpoint "POST" "/fpp-stream/stop-gracefully" \
    '{"afterLoop":true}' \
    "200" \
    "POST /fpp-stream/stop-gracefully with afterLoop"

# Test restart-item endpoint
test_endpoint "POST" "/fpp-stream/restart-item" \
    '{}' \
    "200" \
    "POST /fpp-stream/restart-item"

# Test next-item endpoint
test_endpoint "POST" "/fpp-stream/next-item" \
    '{}' \
    "200" \
    "POST /fpp-stream/next-item"

# Test prev-item endpoint
test_endpoint "POST" "/fpp-stream/prev-item" \
    '{}' \
    "200" \
    "POST /fpp-stream/prev-item"

# Test start-playlist endpoint
test_endpoint "POST" "/fpp-stream/start-playlist" \
    '{"playlist":"Christmas"}' \
    "200" \
    "POST /fpp-stream/start-playlist with valid playlist"

test_endpoint "POST" "/fpp-stream/start-playlist" \
    '{"playlist":"Christmas","repeat":true}' \
    "200" \
    "POST /fpp-stream/start-playlist with repeat"

test_endpoint "POST" "/fpp-stream/start-playlist" \
    '{}' \
    "400" \
    "POST /fpp-stream/start-playlist missing playlist returns 400"

# Test start-playlist-at endpoint
test_endpoint "POST" "/fpp-stream/start-playlist-at" \
    '{"playlist":"Christmas","index":0}' \
    "200" \
    "POST /fpp-stream/start-playlist-at"

# Test pause endpoint
test_endpoint "POST" "/fpp-stream/pause" \
    '{}' \
    "200" \
    "POST /fpp-stream/pause"

# Test resume endpoint
test_endpoint "POST" "/fpp-stream/resume" \
    '{}' \
    "200" \
    "POST /fpp-stream/resume"

# Test adjust-stop-time endpoint
test_endpoint "POST" "/fpp-stream/adjust-stop-time" \
    '{"seconds":60}' \
    "200" \
    "POST /fpp-stream/adjust-stop-time"

test_endpoint "POST" "/fpp-stream/adjust-stop-time" \
    '{}' \
    "400" \
    "POST /fpp-stream/adjust-stop-time missing seconds returns 400"

echo ""
echo "=== Results: $PASS passed, $FAIL failed ==="

if [ $FAIL -gt 0 ]; then
    exit 1
fi
exit 0
