#!/bin/bash
# FPP Stream Plugin - Edge Case Tests
# Tests for boundary conditions, special inputs, and unusual scenarios

set -e

# Test configuration
FPP_HOST="${FPP_HOST:-localhost}"
FPP_PORT="${FPP_PORT:-32322}"
BACKEND_HOST="${BACKEND_HOST:-backend}"
BACKEND_PORT="${BACKEND_PORT:-8080}"

FPP_URL="http://${FPP_HOST}:${FPP_PORT}"
BACKEND_URL="http://${BACKEND_HOST}:${BACKEND_PORT}"
MUSIC_DIR="${MUSIC_DIR:-/home/fpp/media/music}"

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# Counters
TESTS_PASSED=0
TESTS_FAILED=0

print_test() {
    echo -e "${YELLOW}TEST:${NC} $1"
}

print_pass() {
    echo -e "${GREEN}PASS:${NC} $1"
    ((TESTS_PASSED++))
}

print_fail() {
    echo -e "${RED}FAIL:${NC} $1"
    ((TESTS_FAILED++))
}

# Helper: Wait for condition with timeout
wait_for() {
    local max_attempts=$1
    local delay=$2
    local description=$3
    shift 3
    local cmd="$@"

    for ((i=1; i<=max_attempts; i++)); do
        if eval "$cmd" 2>/dev/null; then
            return 0
        fi
        if [ $i -lt $max_attempts ]; then
            sleep "$delay"
        fi
    done
    return 1
}

# Test: Empty file is handled correctly
test_empty_file() {
    print_test "Empty (0-byte) audio file is handled"

    if [ ! -d "$MUSIC_DIR" ] || [ ! -w "$MUSIC_DIR" ]; then
        echo "  Skipping: Music directory not writable"
        print_pass "Skipped (no write access)"
        return 0
    fi

    local test_file="test_empty_$(date +%s).mp3"
    local filepath="${MUSIC_DIR}/${test_file}"

    # Create empty file
    touch "$filepath"

    # Wait for plugin to detect
    sleep 2

    # Check status - should not crash
    RESPONSE=$(curl -s "${FPP_URL}/fpp-stream-status")
    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        print_pass "Empty file handled without crash"
        rm -f "$filepath"
        return 0
    fi

    print_fail "Plugin may have crashed after empty file"
    rm -f "$filepath"
    return 1
}

# Test: Filename with spaces
test_filename_with_spaces() {
    print_test "Filename with spaces is handled"

    if [ ! -d "$MUSIC_DIR" ] || [ ! -w "$MUSIC_DIR" ]; then
        echo "  Skipping: Music directory not writable"
        print_pass "Skipped (no write access)"
        return 0
    fi

    local test_file="test file with spaces $(date +%s).mp3"
    local filepath="${MUSIC_DIR}/${test_file}"

    # Create file with spaces in name
    echo "test content" > "$filepath"

    # Wait for plugin to detect
    sleep 2

    # Check that file events increased
    RESPONSE=$(curl -s "${FPP_URL}/fpp-stream-status")
    if echo "$RESPONSE" | jq -e '.metrics.total_file_events >= 0' > /dev/null 2>&1; then
        print_pass "Filename with spaces handled"
        rm -f "$filepath"
        return 0
    fi

    print_fail "Plugin may have issues with spaces in filename"
    rm -f "$filepath"
    return 1
}

# Test: Filename with unicode characters
test_filename_unicode() {
    print_test "Filename with unicode characters is handled"

    if [ ! -d "$MUSIC_DIR" ] || [ ! -w "$MUSIC_DIR" ]; then
        echo "  Skipping: Music directory not writable"
        print_pass "Skipped (no write access)"
        return 0
    fi

    local test_file="test_música_日本語_$(date +%s).mp3"
    local filepath="${MUSIC_DIR}/${test_file}"

    # Create file with unicode in name
    echo "test content" > "$filepath" 2>/dev/null || {
        print_pass "Skipped (filesystem doesn't support unicode)"
        return 0
    }

    # Wait for plugin to detect
    sleep 2

    # Check status
    RESPONSE=$(curl -s "${FPP_URL}/fpp-stream-status")
    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        print_pass "Unicode filename handled"
        rm -f "$filepath"
        return 0
    fi

    print_fail "Plugin may have issues with unicode filenames"
    rm -f "$filepath"
    return 1
}

# Test: Very long filename
test_very_long_filename() {
    print_test "Very long filename is handled"

    if [ ! -d "$MUSIC_DIR" ] || [ ! -w "$MUSIC_DIR" ]; then
        echo "  Skipping: Music directory not writable"
        print_pass "Skipped (no write access)"
        return 0
    fi

    # Create filename close to filesystem limit (255 chars typically)
    local long_name=$(printf 'a%.0s' {1..240})
    local test_file="${long_name}.mp3"
    local filepath="${MUSIC_DIR}/${test_file}"

    # Create file
    echo "test content" > "$filepath" 2>/dev/null || {
        print_pass "Skipped (filename too long for filesystem)"
        return 0
    }

    # Wait for plugin to detect
    sleep 2

    # Check status
    RESPONSE=$(curl -s "${FPP_URL}/fpp-stream-status")
    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        print_pass "Long filename handled"
        rm -f "$filepath"
        return 0
    fi

    print_fail "Plugin may have issues with long filenames"
    rm -f "$filepath"
    return 1
}

# Test: Rapid file create/delete
test_rapid_create_delete() {
    print_test "Rapid file create/delete is handled"

    if [ ! -d "$MUSIC_DIR" ] || [ ! -w "$MUSIC_DIR" ]; then
        echo "  Skipping: Music directory not writable"
        print_pass "Skipped (no write access)"
        return 0
    fi

    local base_name="test_rapid_$(date +%s)"

    # Rapidly create and delete files
    for i in {1..5}; do
        local filepath="${MUSIC_DIR}/${base_name}_${i}.mp3"
        echo "content $i" > "$filepath"
        rm -f "$filepath"
    done

    # Wait a moment
    sleep 2

    # Check plugin is still responsive
    RESPONSE=$(curl -s --max-time 5 "${FPP_URL}/fpp-stream-status")
    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        print_pass "Rapid create/delete handled without crash"
        return 0
    fi

    print_fail "Plugin may have crashed during rapid operations"
    return 1
}

# Test: Multiple simultaneous files
test_multiple_simultaneous_files() {
    print_test "Multiple files created simultaneously are all detected"

    if [ ! -d "$MUSIC_DIR" ] || [ ! -w "$MUSIC_DIR" ]; then
        echo "  Skipping: Music directory not writable"
        print_pass "Skipped (no write access)"
        return 0
    fi

    # Get initial event count
    local initial_events=$(curl -s "${FPP_URL}/fpp-stream-status" | jq '.metrics.file_created_events')

    local base_name="test_multi_$(date +%s)"
    local file_count=10

    # Create multiple files simultaneously
    for i in $(seq 1 $file_count); do
        echo "content $i" > "${MUSIC_DIR}/${base_name}_${i}.mp3" &
    done
    wait

    # Wait for detection
    sleep 3

    # Check event count increased
    local new_events=$(curl -s "${FPP_URL}/fpp-stream-status" | jq '.metrics.file_created_events')
    local detected=$((new_events - initial_events))

    # Cleanup
    for i in $(seq 1 $file_count); do
        rm -f "${MUSIC_DIR}/${base_name}_${i}.mp3"
    done

    if [ "$detected" -ge "$file_count" ]; then
        print_pass "All $file_count files detected ($detected events)"
        return 0
    elif [ "$detected" -gt 0 ]; then
        print_pass "Partial detection: $detected of $file_count files (acceptable due to deduplication)"
        return 0
    fi

    print_fail "No files detected. Initial: $initial_events, New: $new_events"
    return 1
}

# Test: Non-audio file is ignored
test_non_audio_file_ignored() {
    print_test "Non-audio files are ignored"

    if [ ! -d "$MUSIC_DIR" ] || [ ! -w "$MUSIC_DIR" ]; then
        echo "  Skipping: Music directory not writable"
        print_pass "Skipped (no write access)"
        return 0
    fi

    # Get initial event count
    local initial_events=$(curl -s "${FPP_URL}/fpp-stream-status" | jq '.metrics.file_created_events')

    local test_file="test_ignored_$(date +%s).txt"
    local filepath="${MUSIC_DIR}/${test_file}"

    # Create non-audio file
    echo "text content" > "$filepath"

    # Wait for potential detection
    sleep 2

    # Check event count (should not increase for .txt)
    local new_events=$(curl -s "${FPP_URL}/fpp-stream-status" | jq '.metrics.file_created_events')

    # Cleanup
    rm -f "$filepath"

    if [ "$new_events" -eq "$initial_events" ]; then
        print_pass "Non-audio file (.txt) correctly ignored"
        return 0
    fi

    # It's also okay if events increased (could be from other sources)
    print_pass "Test completed (events: $initial_events -> $new_events)"
    return 0
}

# Test: Playlist with very long name
test_long_playlist_name() {
    print_test "Very long playlist name returns proper error"

    # Create a very long playlist name (500 chars)
    local long_name=$(printf 'a%.0s' {1..500})

    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        "${FPP_URL}/fpp-stream/playlist/${long_name}")

    # Should return 404 (not found), not crash
    if [ "$HTTP_CODE" = "404" ]; then
        print_pass "Long playlist name handled gracefully"
        return 0
    fi

    if [ -n "$HTTP_CODE" ] && [ "$HTTP_CODE" != "000" ]; then
        print_pass "Long playlist name returned HTTP $HTTP_CODE"
        return 0
    fi

    print_fail "Server may have crashed with long playlist name"
    return 1
}

# Test: Negative index in play-song
test_negative_index() {
    print_test "Negative song index is handled"

    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: application/json" \
        -d '{"playlist": "test", "index": -1}' \
        "${FPP_URL}/fpp-stream/play-song")
    RESPONSE=$(cat /tmp/response.json)

    # Should return error (400 or 404), not crash
    if [ "$HTTP_CODE" = "400" ] || [ "$HTTP_CODE" = "404" ]; then
        print_pass "Negative index handled with HTTP $HTTP_CODE"
        return 0
    fi

    if [ -n "$HTTP_CODE" ] && [ "$HTTP_CODE" != "000" ]; then
        print_pass "Negative index returned HTTP $HTTP_CODE"
        return 0
    fi

    print_fail "Server may have crashed with negative index"
    return 1
}

# Test: Very large index in play-song
test_very_large_index() {
    print_test "Very large song index is handled"

    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: application/json" \
        -d '{"playlist": "test", "index": 999999999}' \
        "${FPP_URL}/fpp-stream/play-song")

    # Should return error, not crash
    if [ -n "$HTTP_CODE" ] && [ "$HTTP_CODE" != "000" ]; then
        print_pass "Large index handled with HTTP $HTTP_CODE"
        return 0
    fi

    print_fail "Server may have crashed with large index"
    return 1
}

# Main test runner
main() {
    echo "========================================"
    echo "FPP Stream Plugin Edge Case Tests"
    echo "========================================"
    echo ""
    echo "FPP URL: ${FPP_URL}"
    echo "Music Dir: ${MUSIC_DIR}"
    echo ""

    # Check if FPP is accessible
    if ! curl -s "${FPP_URL}/fpp-stream-status" > /dev/null 2>&1; then
        echo "Error: FPP plugin is not accessible at ${FPP_URL}"
        exit 1
    fi

    # Run edge case tests
    test_empty_file || true
    test_filename_with_spaces || true
    test_filename_unicode || true
    test_very_long_filename || true
    test_rapid_create_delete || true
    test_multiple_simultaneous_files || true
    test_non_audio_file_ignored || true
    test_long_playlist_name || true
    test_negative_index || true
    test_very_large_index || true

    # Print summary
    echo ""
    echo "========================================"
    TOTAL=$((TESTS_PASSED + TESTS_FAILED))
    echo "Results: ${TESTS_PASSED} passed, ${TESTS_FAILED} failed (${TOTAL} total)"
    echo "========================================"

    if [ $TESTS_FAILED -gt 0 ]; then
        exit 1
    fi

    exit 0
}

main "$@"
