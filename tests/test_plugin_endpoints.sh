#!/bin/bash
# FPP Stream Plugin Integration Tests
# These tests run inside the FPP Docker container and test the plugin's HTTP endpoints

set -e

# Test configuration
FPP_HOST="${FPP_HOST:-localhost}"
FPP_PORT="${FPP_PORT:-32322}"
BASE_URL="http://${FPP_HOST}:${FPP_PORT}"

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# Counters
TESTS_PASSED=0
TESTS_FAILED=0
TESTS_SKIPPED=0

# Test helper functions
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

print_skip() {
    echo -e "${YELLOW}SKIP:${NC} $1"
    ((TESTS_SKIPPED++))
}

# Test: Check FPP API is accessible
test_fpp_accessible() {
    print_test "FPP API is accessible at ${BASE_URL}"

    # Try to connect to fppd API - any response (even 404) means it's accessible
    # We use fpp-stream-status since that's our plugin endpoint
    HTTP_CODE=$(curl -s -o /dev/null -w "%{http_code}" --connect-timeout 5 "${BASE_URL}/fpp-stream-status" 2>/dev/null)

    if [ -n "$HTTP_CODE" ] && [ "$HTTP_CODE" != "000" ]; then
        print_pass "FPP API is accessible (HTTP $HTTP_CODE)"
        return 0
    else
        print_fail "FPP API is not accessible at ${BASE_URL}"
        return 1
    fi
}

# Test: Status endpoint returns correct structure
test_status_endpoint() {
    print_test "/fpp-stream-status returns valid JSON with expected fields"

    RESPONSE=$(curl -s "${BASE_URL}/fpp-stream-status")

    # Check for required fields
    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        if echo "$RESPONSE" | jq -e '.version' > /dev/null 2>&1; then
            if echo "$RESPONSE" | jq -e '.status == "ok"' > /dev/null 2>&1; then
                if echo "$RESPONSE" | jq -e '.metrics.total_file_events >= 0' > /dev/null 2>&1; then
                    print_pass "Status endpoint returns valid response"
                    return 0
                fi
            fi
        fi
    fi

    print_fail "Status endpoint missing required fields. Response: $RESPONSE"
    return 1
}

# Test: Status endpoint metrics structure
test_status_metrics() {
    print_test "/fpp-stream-status contains file event metrics"

    RESPONSE=$(curl -s "${BASE_URL}/fpp-stream-status")

    # Check for all metric fields
    REQUIRED_METRICS=("total_file_events" "file_created_events" "file_modified_events" "file_deleted_events" "files_being_monitored")

    for metric in "${REQUIRED_METRICS[@]}"; do
        if ! echo "$RESPONSE" | jq -e ".metrics.${metric}" > /dev/null 2>&1; then
            print_fail "Missing metric: ${metric}"
            return 1
        fi
    done

    print_pass "All file event metrics present"
    return 0
}

# Test: Timing endpoint returns player status
test_timing_endpoint() {
    print_test "/fpp-stream-timing returns timing data"

    RESPONSE=$(curl -s "${BASE_URL}/fpp-stream-timing")

    # Check for required fields
    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        if echo "$RESPONSE" | jq -e '.version' > /dev/null 2>&1; then
            if echo "$RESPONSE" | jq -e '.timestamp' > /dev/null 2>&1; then
                print_pass "Timing endpoint returns valid response"
                return 0
            fi
        fi
    fi

    print_fail "Timing endpoint missing required fields. Response: $RESPONSE"
    return 1
}

# Test: Scan endpoint triggers directory scan
test_scan_endpoint() {
    print_test "/fpp-stream-scan triggers directory scan"

    RESPONSE=$(curl -s "${BASE_URL}/fpp-stream-scan")

    # Check for success response with scan statistics
    if echo "$RESPONSE" | jq -e '.status == "ok"' > /dev/null 2>&1; then
        # Verify scan statistics are present (total_files, new_files, deleted_files, total_monitored)
        if echo "$RESPONSE" | jq -e 'has("total_files") and has("new_files") and has("deleted_files") and has("total_monitored")' > /dev/null 2>&1; then
            print_pass "Scan endpoint triggered successfully"
            return 0
        fi
    fi

    print_fail "Scan endpoint failed. Response: $RESPONSE"
    return 1
}

# Test: Playlists endpoint returns array
test_playlists_endpoint() {
    print_test "/fpp-stream/playlists returns playlist list"

    RESPONSE=$(curl -s "${BASE_URL}/fpp-stream/playlists")

    # Check for required fields
    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        if echo "$RESPONSE" | jq -e '.playlists | type == "array"' > /dev/null 2>&1; then
            print_pass "Playlists endpoint returns valid response"
            return 0
        fi
    fi

    print_fail "Playlists endpoint missing required fields. Response: $RESPONSE"
    return 1
}

# Test: Playlist not found returns 404
test_playlist_not_found() {
    print_test "/fpp-stream/playlist/{name} returns 404 for non-existent playlist"

    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" "${BASE_URL}/fpp-stream/playlist/nonexistent_playlist_abc123")
    RESPONSE=$(cat /tmp/response.json)

    if [ "$HTTP_CODE" = "404" ]; then
        if echo "$RESPONSE" | jq -e '.error_code == "PLAYLIST_NOT_FOUND"' > /dev/null 2>&1; then
            print_pass "Playlist not found returns 404 with correct error code"
            return 0
        fi
    fi

    print_fail "Expected 404 for non-existent playlist, got HTTP $HTTP_CODE. Response: $RESPONSE"
    return 1
}

# Test: Register endpoint validates input
test_register_missing_url() {
    print_test "/fpp-stream/register returns 400 for missing backend_url"

    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: application/json" \
        -d '{}' \
        "${BASE_URL}/fpp-stream/register")
    RESPONSE=$(cat /tmp/response.json)

    if [ "$HTTP_CODE" = "400" ]; then
        if echo "$RESPONSE" | jq -e '.error_code == "MISSING_FIELD"' > /dev/null 2>&1; then
            print_pass "Register endpoint validates required fields"
            return 0
        fi
    fi

    print_fail "Expected 400 for missing backend_url, got HTTP $HTTP_CODE. Response: $RESPONSE"
    return 1
}

# Test: Register endpoint accepts valid registration
test_register_valid() {
    print_test "/fpp-stream/register accepts valid backend URL"

    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: application/json" \
        -d '{"backend_url": "http://test-backend:8080"}' \
        "${BASE_URL}/fpp-stream/register")
    RESPONSE=$(cat /tmp/response.json)

    if [ "$HTTP_CODE" = "200" ]; then
        if echo "$RESPONSE" | jq -e '.status == "registered"' > /dev/null 2>&1; then
            if echo "$RESPONSE" | jq -e '.backend_url == "http://test-backend:8080"' > /dev/null 2>&1; then
                print_pass "Register endpoint accepts valid registration"
                return 0
            fi
        fi
    fi

    print_fail "Expected 200 for valid registration, got HTTP $HTTP_CODE. Response: $RESPONSE"
    return 1
}

# Test: Register endpoint rejects invalid JSON
test_register_invalid_json() {
    print_test "/fpp-stream/register returns 400 for invalid JSON"

    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: application/json" \
        -d 'not valid json' \
        "${BASE_URL}/fpp-stream/register")
    RESPONSE=$(cat /tmp/response.json)

    if [ "$HTTP_CODE" = "400" ]; then
        if echo "$RESPONSE" | jq -e '.error_code == "INVALID_JSON"' > /dev/null 2>&1; then
            print_pass "Register endpoint rejects invalid JSON"
            return 0
        fi
    fi

    print_fail "Expected 400 for invalid JSON, got HTTP $HTTP_CODE. Response: $RESPONSE"
    return 1
}

# Test: Play-song endpoint validates input
test_play_song_missing_fields() {
    print_test "/fpp-stream/play-song returns 400 for missing fields"

    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: application/json" \
        -d '{"playlist": "test"}' \
        "${BASE_URL}/fpp-stream/play-song")
    RESPONSE=$(cat /tmp/response.json)

    if [ "$HTTP_CODE" = "400" ]; then
        if echo "$RESPONSE" | jq -e '.error_code == "MISSING_FIELDS"' > /dev/null 2>&1; then
            print_pass "Play-song endpoint validates required fields"
            return 0
        fi
    fi

    print_fail "Expected 400 for missing fields, got HTTP $HTTP_CODE. Response: $RESPONSE"
    return 1
}

# Test: Play-song endpoint rejects non-existent playlist
test_play_song_playlist_not_found() {
    print_test "/fpp-stream/play-song returns 404 for non-existent playlist"

    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: application/json" \
        -d '{"playlist": "nonexistent_abc123", "index": 0}' \
        "${BASE_URL}/fpp-stream/play-song")
    RESPONSE=$(cat /tmp/response.json)

    if [ "$HTTP_CODE" = "404" ]; then
        if echo "$RESPONSE" | jq -e '.error_code == "PLAYLIST_NOT_FOUND"' > /dev/null 2>&1; then
            print_pass "Play-song returns 404 for non-existent playlist"
            return 0
        fi
    fi

    print_fail "Expected 404 for non-existent playlist, got HTTP $HTTP_CODE. Response: $RESPONSE"
    return 1
}

# Test: Playlist endpoint returns correct playlist name (regression for off-by-one)
test_playlist_name_correct() {
    print_test "/fpp-stream/playlist/{name} returns correct playlist_name field"

    # Create a temporary test playlist
    PLAYLIST_DIR="/home/fpp/media/playlists"
    TEST_PLAYLIST_NAME="test_path_check_$(date +%s)"
    TEST_PLAYLIST_FILE="${PLAYLIST_DIR}/${TEST_PLAYLIST_NAME}.json"

    # Create a minimal playlist JSON
    if [ -d "$PLAYLIST_DIR" ] && [ -w "$PLAYLIST_DIR" ]; then
        echo '{"name":"test","mainPlaylist":[],"playlistInfo":{"total_duration":0}}' > "$TEST_PLAYLIST_FILE"
    else
        print_skip "Cannot write to playlist directory"
        return 0
    fi

    # Query the playlist and verify the name field
    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        "${BASE_URL}/fpp-stream/playlist/${TEST_PLAYLIST_NAME}")
    RESPONSE=$(cat /tmp/response.json)

    # Cleanup
    rm -f "$TEST_PLAYLIST_FILE" 2>/dev/null || true

    if [ "$HTTP_CODE" = "200" ]; then
        # Verify playlist_name does NOT have a leading "/"
        RETURNED_NAME=$(echo "$RESPONSE" | jq -r '.playlist_name' 2>/dev/null)
        if [ "$RETURNED_NAME" = "$TEST_PLAYLIST_NAME" ]; then
            print_pass "Playlist name returned correctly (no leading /)"
            return 0
        else
            print_fail "Playlist name mismatch: expected '$TEST_PLAYLIST_NAME', got '$RETURNED_NAME'"
            return 1
        fi
    fi

    print_fail "Expected 200 for test playlist, got HTTP $HTTP_CODE. Response: $RESPONSE"
    return 1
}

# Test: Status endpoint returns queue health data
test_status_queues() {
    print_test "/fpp-stream-status contains queue health data"

    RESPONSE=$(curl -s "${BASE_URL}/fpp-stream-status")

    REQUIRED_QUEUES=("files_to_sync" "files_to_monitor" "files_to_remove" "files_to_delete")

    for queue in "${REQUIRED_QUEUES[@]}"; do
        if ! echo "$RESPONSE" | jq -e ".queues.${queue} >= 0" > /dev/null 2>&1; then
            print_fail "Missing queue metric: ${queue}"
            return 1
        fi
    done

    print_pass "All queue health metrics present"
    return 0
}

# Test: Status endpoint returns sync success/fail counters
test_status_sync_counters() {
    print_test "/fpp-stream-status contains sync success/fail counters"

    RESPONSE=$(curl -s "${BASE_URL}/fpp-stream-status")

    if ! echo "$RESPONSE" | jq -e '.metrics.sync_success_count >= 0' > /dev/null 2>&1; then
        print_fail "Missing metric: sync_success_count"
        return 1
    fi

    if ! echo "$RESPONSE" | jq -e '.metrics.sync_fail_count >= 0' > /dev/null 2>&1; then
        print_fail "Missing metric: sync_fail_count"
        return 1
    fi

    print_pass "Sync success/fail counters present"
    return 0
}

# Test: Status endpoint config includes all expected fields
test_status_config_complete() {
    print_test "/fpp-stream-status config contains all expected fields"

    RESPONSE=$(curl -s "${BASE_URL}/fpp-stream-status")

    REQUIRED_CONFIG=(
        "deferred_monitor_interval_ms"
        "file_sync_interval_ms"
        "media_sync_throttle_ms"
        "max_queue_size"
        "read_buffer_size"
        "curl_timeout_s"
        "curl_connect_timeout_s"
        "max_sync_retries"
        "music_dir"
        "backend_url"
        "backend_registered"
    )

    for field in "${REQUIRED_CONFIG[@]}"; do
        if ! echo "$RESPONSE" | jq -e ".config | has(\"${field}\")" > /dev/null 2>&1; then
            print_fail "Missing config field: ${field}"
            return 1
        fi
    done

    print_pass "All config fields present (${#REQUIRED_CONFIG[@]} fields)"
    return 0
}

# Test: Unknown endpoint returns 404
test_unknown_get_endpoint() {
    print_test "Unknown GET endpoint returns 404"

    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" "${BASE_URL}/fpp-stream-unknown")

    if [ "$HTTP_CODE" = "404" ]; then
        print_pass "Unknown GET endpoint returns 404"
        return 0
    fi

    print_fail "Expected 404 for unknown endpoint, got HTTP $HTTP_CODE"
    return 1
}

# Test: Unknown POST endpoint returns 404
test_unknown_post_endpoint() {
    print_test "Unknown POST endpoint returns 404"

    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: application/json" \
        -d '{}' \
        "${BASE_URL}/fpp-stream-unknown")

    if [ "$HTTP_CODE" = "404" ]; then
        print_pass "Unknown POST endpoint returns 404"
        return 0
    fi

    print_fail "Expected 404 for unknown endpoint, got HTTP $HTTP_CODE"
    return 1
}

# Main test runner
main() {
    echo "========================================"
    echo "FPP Stream Plugin Integration Tests"
    echo "========================================"
    echo ""
    echo "Target: ${BASE_URL}"
    echo ""

    # Check if FPP is accessible first
    if ! test_fpp_accessible; then
        echo ""
        echo "FPP is not accessible. Skipping remaining tests."
        echo ""
        echo "========================================"
        echo "Results: 0 passed, 1 failed, 0 skipped"
        echo "========================================"
        exit 1
    fi

    # Run all tests
    test_status_endpoint || true
    test_status_metrics || true
    test_status_queues || true
    test_status_sync_counters || true
    test_status_config_complete || true
    test_timing_endpoint || true
    test_scan_endpoint || true
    test_playlists_endpoint || true
    test_playlist_not_found || true
    test_playlist_name_correct || true
    test_register_missing_url || true
    test_register_valid || true
    test_register_invalid_json || true
    test_play_song_missing_fields || true
    test_play_song_playlist_not_found || true
    test_unknown_get_endpoint || true
    test_unknown_post_endpoint || true

    # Print summary
    echo ""
    echo "========================================"
    TOTAL=$((TESTS_PASSED + TESTS_FAILED + TESTS_SKIPPED))
    echo "Results: ${TESTS_PASSED} passed, ${TESTS_FAILED} failed, ${TESTS_SKIPPED} skipped (${TOTAL} total)"
    echo "========================================"

    # Exit with failure if any tests failed
    if [ $TESTS_FAILED -gt 0 ]; then
        exit 1
    fi

    exit 0
}

# Run tests
main "$@"
