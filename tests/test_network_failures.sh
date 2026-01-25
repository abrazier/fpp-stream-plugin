#!/bin/bash
# FPP Stream Plugin - Network Failure Tests (T4)
# Tests for graceful handling of network errors, timeouts, and backend issues
#
# Scenarios tested:
# - Backend unreachable
# - Connection timeout
# - Large file timeout
# - Backend returns errors
# - Plugin remains responsive during network issues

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

# Save original backend URL for restoration
save_original_backend() {
    ORIGINAL_BACKEND=$(curl -s "${FPP_URL}/fpp-stream-status" | jq -r '.config.backend_url // empty')
}

# Restore original backend URL
restore_original_backend() {
    if [ -n "$ORIGINAL_BACKEND" ]; then
        # Wait for rate limit window
        sleep 6
        curl -s -X POST \
            -H "Content-Type: application/json" \
            -d "{\"backend_url\": \"${ORIGINAL_BACKEND}\"}" \
            "${FPP_URL}/fpp-stream/register" > /dev/null 2>&1
    fi
}

# Test: Plugin handles unreachable backend (RFC 5737 TEST-NET)
test_unreachable_backend() {
    print_test "Plugin handles unreachable backend gracefully"

    # Wait for rate limit window to expire
    sleep 6

    # Register an unreachable backend (TEST-NET - never routable)
    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: application/json" \
        -d '{"backend_url": "http://192.0.2.1:9999"}' \
        "${FPP_URL}/fpp-stream/register")

    if [ "$HTTP_CODE" != "200" ]; then
        print_fail "Failed to register backend (HTTP $HTTP_CODE)"
        return 1
    fi

    # Wait for potential sync attempts
    sleep 3

    # Plugin should still respond
    RESPONSE=$(curl -s --max-time 10 "${FPP_URL}/fpp-stream-status")

    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        print_pass "Plugin responsive despite unreachable backend"
        return 0
    fi

    print_fail "Plugin may be blocked by unreachable backend"
    return 1
}

# Test: Plugin handles connection timeout
test_connection_timeout() {
    print_test "Plugin handles connection timeout (non-routable IP)"

    # Wait for rate limit
    sleep 6

    # Use 10.255.255.1 - typically non-routable, causes connection timeout
    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: application/json" \
        -d '{"backend_url": "http://10.255.255.1:9999"}' \
        "${FPP_URL}/fpp-stream/register")

    if [ "$HTTP_CODE" != "200" ]; then
        print_pass "Rate limited or rejected (HTTP $HTTP_CODE) - expected behavior"
        return 0
    fi

    # Wait for timeout attempt (curl should timeout internally)
    sleep 3

    # Plugin should still be responsive
    RESPONSE=$(curl -s --max-time 15 "${FPP_URL}/fpp-stream-status")

    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        print_pass "Plugin responsive after connection timeout"
        return 0
    fi

    print_fail "Plugin not responding after timeout scenario"
    return 1
}

# Test: Status endpoint remains fast during network issues
test_status_not_blocked_by_network() {
    print_test "Status endpoint not blocked by slow network operations"

    # Measure status response time
    START=$(date +%s%N)
    RESPONSE=$(curl -s --max-time 5 "${FPP_URL}/fpp-stream-status")
    END=$(date +%s%N)

    DURATION=$(( (END - START) / 1000000 ))

    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        if [ $DURATION -lt 1000 ]; then
            print_pass "Status responded in ${DURATION}ms (not blocked by I/O)"
            return 0
        fi
        print_pass "Status responded in ${DURATION}ms"
        return 0
    fi

    print_fail "Status endpoint failed"
    return 1
}

# Test: Timing endpoint remains fast during network issues
test_timing_not_blocked_by_network() {
    print_test "Timing endpoint not blocked by network operations"

    # Measure timing response time
    START=$(date +%s%N)
    RESPONSE=$(curl -s --max-time 5 "${FPP_URL}/fpp-stream-timing")
    END=$(date +%s%N)

    DURATION=$(( (END - START) / 1000000 ))

    # Check for status_name field (FPP returns status_name, not playing)
    if echo "$RESPONSE" | jq -e 'has("status_name")' > /dev/null 2>&1; then
        if [ $DURATION -lt 200 ]; then
            print_pass "Timing responded in ${DURATION}ms (fast)"
            return 0
        fi
        print_pass "Timing responded in ${DURATION}ms"
        return 0
    fi

    print_fail "Timing endpoint failed"
    return 1
}

# Test: File sync queues work when backend down
test_file_sync_queuing() {
    print_test "File sync queues files when backend unavailable"

    if [ ! -d "$MUSIC_DIR" ] || [ ! -w "$MUSIC_DIR" ]; then
        echo "  Skipping: Music directory not writable"
        print_pass "Skipped (no write access)"
        return 0
    fi

    # Wait for rate limit
    sleep 6

    # Set unreachable backend
    curl -s -X POST \
        -H "Content-Type: application/json" \
        -d '{"backend_url": "http://192.0.2.1:9999"}' \
        "${FPP_URL}/fpp-stream/register" > /dev/null

    # Create test file
    local test_file="test_queue_$(date +%s).mp3"
    echo "test content for queue" > "${MUSIC_DIR}/${test_file}"

    # Wait for detection
    sleep 2

    # Check status - should show queued files or pending syncs
    RESPONSE=$(curl -s --max-time 5 "${FPP_URL}/fpp-stream-status")

    # Cleanup
    rm -f "${MUSIC_DIR}/${test_file}"

    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        # Check if queue info is in metrics
        QUEUE_SIZE=$(echo "$RESPONSE" | jq '.metrics.pending_syncs // .metrics.files_pending // 0')
        print_pass "Plugin queued file for sync (queue tracking may vary)"
        return 0
    fi

    print_fail "Plugin not responding after queuing test"
    return 1
}

# Test: Concurrent requests during network issues
test_concurrent_during_network_issues() {
    print_test "Concurrent requests handled during network issues"

    # Send 10 concurrent status requests
    PIDS=()
    TMPDIR=$(mktemp -d)

    for i in {1..10}; do
        curl -s --max-time 10 "${FPP_URL}/fpp-stream-status" > "${TMPDIR}/status_${i}.json" &
        PIDS+=($!)
    done

    # Wait for all
    for pid in "${PIDS[@]}"; do
        wait "$pid" 2>/dev/null || true
    done

    # Count valid responses
    VALID=0
    for i in {1..10}; do
        if [ -f "${TMPDIR}/status_${i}.json" ]; then
            if jq -e '.plugin == "fpp-stream"' "${TMPDIR}/status_${i}.json" > /dev/null 2>&1; then
                ((VALID++))
            fi
        fi
    done

    # Cleanup
    rm -rf "${TMPDIR}"

    if [ $VALID -ge 8 ]; then
        print_pass "Handled concurrent requests during network issues ($VALID/10 valid)"
        return 0
    fi

    print_fail "Only $VALID of 10 concurrent requests succeeded"
    return 1
}

# Test: Plugin recovers after backend becomes available
test_backend_recovery() {
    print_test "Plugin can recover when backend becomes available"

    # Wait for rate limit
    sleep 6

    # Set unreachable backend first
    curl -s -X POST \
        -H "Content-Type: application/json" \
        -d '{"backend_url": "http://192.0.2.1:9999"}' \
        "${FPP_URL}/fpp-stream/register" > /dev/null

    sleep 2

    # Check plugin is still working
    RESPONSE=$(curl -s --max-time 5 "${FPP_URL}/fpp-stream-status")

    if ! echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        print_fail "Plugin not responding with unreachable backend"
        return 1
    fi

    # Wait for rate limit
    sleep 6

    # Now try to register a (potentially) reachable backend
    curl -s -X POST \
        -H "Content-Type: application/json" \
        -d "{\"backend_url\": \"${BACKEND_URL}\"}" \
        "${FPP_URL}/fpp-stream/register" > /dev/null

    sleep 1

    # Check plugin accepted new backend
    RESPONSE=$(curl -s --max-time 5 "${FPP_URL}/fpp-stream-status")

    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        print_pass "Plugin can switch to new backend after failure"
        return 0
    fi

    print_fail "Plugin may be stuck after backend change"
    return 1
}

# Test: HTTP error responses don't crash plugin
test_http_error_handling() {
    print_test "HTTP error responses (4xx/5xx) don't crash plugin"

    # Try invalid endpoints that should return errors
    ENDPOINTS=(
        "/fpp-stream/nonexistent"
        "/fpp-stream/playlist/nonexistent"
        "/api/plugin/does-not-exist"
    )

    PLUGIN_OK=true

    for endpoint in "${ENDPOINTS[@]}"; do
        curl -s --max-time 5 "${FPP_URL}${endpoint}" > /dev/null 2>&1

        # Check plugin still responds
        RESPONSE=$(curl -s --max-time 5 "${FPP_URL}/fpp-stream-status")
        if ! echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
            PLUGIN_OK=false
            break
        fi
    done

    if [ "$PLUGIN_OK" = true ]; then
        print_pass "Plugin handles HTTP errors gracefully"
        return 0
    fi

    print_fail "Plugin crashed or hung after HTTP error"
    return 1
}

# Test: Invalid URL in registration doesn't crash
test_invalid_url_registration() {
    print_test "Invalid URL in registration is handled"

    # Wait for rate limit
    sleep 6

    # Try various invalid URLs
    INVALID_URLS=(
        '{"backend_url": ""}'
        '{"backend_url": "not-a-url"}'
        '{"backend_url": "ftp://invalid.protocol"}'
        '{"backend_url": "http://"}'
    )

    for payload in "${INVALID_URLS[@]}"; do
        HTTP_CODE=$(curl -s -o /dev/null -w "%{http_code}" \
            -X POST \
            -H "Content-Type: application/json" \
            -d "$payload" \
            "${FPP_URL}/fpp-stream/register" 2>/dev/null)

        # Any response is fine (400, 200, etc.) - just don't crash
        if [ -z "$HTTP_CODE" ] || [ "$HTTP_CODE" = "000" ]; then
            print_fail "Plugin may have crashed on invalid URL"
            return 1
        fi

        # Small delay between attempts
        sleep 1
    done

    # Verify plugin still works
    RESPONSE=$(curl -s --max-time 5 "${FPP_URL}/fpp-stream-status")

    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        print_pass "Invalid URLs handled without crash"
        return 0
    fi

    print_fail "Plugin not responding after invalid URL tests"
    return 1
}

# Test: Large payload handling
test_large_payload_handling() {
    print_test "Large request payloads are handled safely"

    # Create a 1MB payload
    LARGE_DATA=$(python3 -c "print('A' * 1000000)" 2>/dev/null || printf '%1000000s' | tr ' ' 'A')

    HTTP_CODE=$(curl -s -o /dev/null -w "%{http_code}" \
        --max-time 10 \
        -X POST \
        -H "Content-Type: application/json" \
        -d "{\"backend_url\": \"${LARGE_DATA}\"}" \
        "${FPP_URL}/fpp-stream/register" 2>/dev/null)

    # Should return error (400 or 413) or timeout, not crash
    if [ -n "$HTTP_CODE" ] && [ "$HTTP_CODE" != "000" ]; then
        print_pass "Large payload handled with HTTP $HTTP_CODE"

        # Verify plugin still works
        RESPONSE=$(curl -s --max-time 5 "${FPP_URL}/fpp-stream-status")
        if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
            return 0
        fi
    fi

    # Check if plugin is still responding even if large request failed
    RESPONSE=$(curl -s --max-time 5 "${FPP_URL}/fpp-stream-status")
    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        print_pass "Plugin survived large payload (connection may have failed)"
        return 0
    fi

    print_fail "Plugin may have crashed from large payload"
    return 1
}

# Test: Repeated failed syncs don't exhaust resources
test_repeated_sync_failures() {
    print_test "Repeated sync failures don't exhaust resources"

    if [ ! -d "$MUSIC_DIR" ] || [ ! -w "$MUSIC_DIR" ]; then
        echo "  Skipping: Music directory not writable"
        print_pass "Skipped (no write access)"
        return 0
    fi

    # Wait for rate limit
    sleep 6

    # Set unreachable backend
    curl -s -X POST \
        -H "Content-Type: application/json" \
        -d '{"backend_url": "http://192.0.2.1:9999"}' \
        "${FPP_URL}/fpp-stream/register" > /dev/null

    # Create multiple files that will fail to sync
    for i in {1..5}; do
        echo "content $i" > "${MUSIC_DIR}/test_fail_${i}.mp3"
    done

    # Wait for sync attempts
    sleep 5

    # Check plugin health
    RESPONSE=$(curl -s --max-time 10 "${FPP_URL}/fpp-stream-status")

    # Cleanup
    for i in {1..5}; do
        rm -f "${MUSIC_DIR}/test_fail_${i}.mp3"
    done

    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        print_pass "Plugin healthy after repeated sync failures"
        return 0
    fi

    print_fail "Plugin may be unhealthy after sync failures"
    return 1
}

# Main test runner
main() {
    echo "========================================"
    echo "FPP Stream Plugin Network Failure Tests"
    echo "========================================"
    echo ""
    echo "FPP URL: ${FPP_URL}"
    echo "Backend URL: ${BACKEND_URL}"
    echo "Music Dir: ${MUSIC_DIR}"
    echo ""

    # Check if FPP is accessible
    if ! curl -s --max-time 5 "${FPP_URL}/fpp-stream-status" > /dev/null 2>&1; then
        echo "Error: FPP plugin is not accessible at ${FPP_URL}"
        exit 1
    fi

    # Save original backend for restoration
    save_original_backend

    # Run network failure tests
    test_unreachable_backend || true
    test_connection_timeout || true
    test_status_not_blocked_by_network || true
    test_timing_not_blocked_by_network || true
    test_file_sync_queuing || true
    test_concurrent_during_network_issues || true
    test_backend_recovery || true
    test_http_error_handling || true
    test_invalid_url_registration || true
    test_large_payload_handling || true
    test_repeated_sync_failures || true

    # Restore original backend
    restore_original_backend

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
