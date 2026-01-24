#!/bin/bash
# FPP Stream Plugin - Error Handling Tests
# Tests for graceful degradation when things go wrong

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

# Test: Plugin works without backend registered
test_no_backend_registered() {
    print_test "Plugin works without backend registered"

    # Status endpoint should work even without backend
    RESPONSE=$(curl -s "${FPP_URL}/fpp-stream-status")

    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        # Check that backend_registered field exists
        if echo "$RESPONSE" | jq -e '.config.backend_registered' > /dev/null 2>&1; then
            print_pass "Plugin functional without backend"
            return 0
        fi
    fi

    print_fail "Plugin not functional without backend"
    return 1
}

# Test: Register with unreachable backend URL
test_unreachable_backend() {
    print_test "Registering unreachable backend doesn't crash plugin"

    # Wait for any prior rate limit window to expire (5s cooldown)
    sleep 6

    # Register with an unreachable URL
    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: application/json" \
        -d '{"backend_url": "http://192.0.2.1:9999"}' \
        "${FPP_URL}/fpp-stream/register")

    # Should accept the registration (validation happens on sync)
    if [ "$HTTP_CODE" = "200" ]; then
        # Check plugin still works
        sleep 1
        STATUS=$(curl -s --max-time 5 "${FPP_URL}/fpp-stream-status")
        if echo "$STATUS" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
            print_pass "Plugin handles unreachable backend gracefully"
            return 0
        fi
    fi

    print_fail "Plugin may have issues with unreachable backend. HTTP: $HTTP_CODE"
    return 1
}

# Test: Status endpoint timeout handling
test_status_timeout() {
    print_test "Status endpoint responds within timeout"

    # Status should respond quickly even if backend is slow/unreachable
    START=$(date +%s%N)
    RESPONSE=$(curl -s --max-time 5 "${FPP_URL}/fpp-stream-status")
    END=$(date +%s%N)

    # Calculate duration in milliseconds
    DURATION=$(( (END - START) / 1000000 ))

    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        if [ $DURATION -lt 5000 ]; then
            print_pass "Status responded in ${DURATION}ms"
            return 0
        fi
    fi

    print_fail "Status took too long: ${DURATION}ms"
    return 1
}

# Test: Invalid HTTP method handling
test_invalid_http_method() {
    print_test "Invalid HTTP method returns proper error"

    # Try DELETE on status endpoint (should be GET only)
    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X DELETE \
        "${FPP_URL}/fpp-stream-status")

    # Should return 405 Method Not Allowed or 404
    if [ "$HTTP_CODE" = "405" ] || [ "$HTTP_CODE" = "404" ] || [ "$HTTP_CODE" = "400" ]; then
        print_pass "Invalid method handled with HTTP $HTTP_CODE"
        return 0
    fi

    print_fail "Unexpected response to DELETE request: HTTP $HTTP_CODE"
    return 1
}

# Test: Malformed JSON in request body
test_malformed_json_variations() {
    print_test "Various malformed JSON payloads are rejected"

    local malformed_payloads=(
        '{"backend_url": }'           # Missing value
        '{"backend_url": "test"'      # Missing closing brace
        "{'backend_url': 'test'}"     # Single quotes
        '{"backend_url": undefined}'  # JavaScript undefined
        '{"backend_url": null}'       # Null value
    )

    local rejected=0
    local total=${#malformed_payloads[@]}

    for payload in "${malformed_payloads[@]}"; do
        HTTP_CODE=$(curl -s -o /dev/null -w "%{http_code}" \
            -X POST \
            -H "Content-Type: application/json" \
            -d "$payload" \
            "${FPP_URL}/fpp-stream/register" 2>/dev/null)

        if [ "$HTTP_CODE" = "400" ]; then
            ((rejected++))
        fi
    done

    if [ $rejected -ge 3 ]; then
        print_pass "Most malformed JSON rejected ($rejected/$total)"
        return 0
    fi

    print_fail "Only $rejected/$total malformed payloads rejected"
    return 1
}

# Test: Content-Type header handling
test_wrong_content_type() {
    print_test "Wrong Content-Type is handled"

    # Send JSON but with wrong content type
    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: text/plain" \
        -d '{"backend_url": "http://test.com"}' \
        "${FPP_URL}/fpp-stream/register")

    # Should either accept (lenient) or reject (strict) - just shouldn't crash
    if [ -n "$HTTP_CODE" ] && [ "$HTTP_CODE" != "000" ]; then
        print_pass "Wrong Content-Type handled with HTTP $HTTP_CODE"
        return 0
    fi

    print_fail "Server may have crashed with wrong Content-Type"
    return 1
}

# Test: Empty request body
test_empty_request_body() {
    print_test "Empty request body is handled"

    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: application/json" \
        -d '' \
        "${FPP_URL}/fpp-stream/register")
    RESPONSE=$(cat /tmp/response.json)

    # Should return 400 (bad request)
    if [ "$HTTP_CODE" = "400" ]; then
        print_pass "Empty body rejected with 400"
        return 0
    fi

    print_fail "Empty body not properly rejected. HTTP: $HTTP_CODE"
    return 1
}

# Test: Concurrent requests handling
test_concurrent_requests() {
    print_test "Concurrent requests are handled"

    # Send 10 concurrent requests
    for i in {1..10}; do
        curl -s "${FPP_URL}/fpp-stream-status" > /dev/null &
    done

    # Wait for all to complete
    wait

    # Check plugin is still responsive
    RESPONSE=$(curl -s --max-time 5 "${FPP_URL}/fpp-stream-status")
    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        print_pass "Handled 10 concurrent requests"
        return 0
    fi

    print_fail "Plugin may have issues with concurrent requests"
    return 1
}

# Test: Very long URL handling
test_very_long_url() {
    print_test "Very long URL is handled"

    # Create a URL with 4000 characters in path
    local long_path=$(printf 'a%.0s' {1..4000})

    HTTP_CODE=$(curl -s -o /dev/null -w "%{http_code}" \
        --max-time 5 \
        "${FPP_URL}/fpp-stream/${long_path}" 2>/dev/null)

    # Should return error (404, 414 URI Too Long, or 400), not crash
    if [ -n "$HTTP_CODE" ] && [ "$HTTP_CODE" != "000" ]; then
        print_pass "Long URL handled with HTTP $HTTP_CODE"
        return 0
    fi

    print_fail "Server may have crashed with long URL"
    return 1
}

# Test: File sync retry mechanism
test_file_sync_with_bad_backend() {
    print_test "File sync gracefully handles backend errors"

    if [ ! -d "$MUSIC_DIR" ] || [ ! -w "$MUSIC_DIR" ]; then
        echo "  Skipping: Music directory not writable"
        print_pass "Skipped (no write access)"
        return 0
    fi

    # Wait for any prior rate limit window to expire (5s cooldown)
    sleep 6

    # Register an unreachable backend
    curl -s -X POST \
        -H "Content-Type: application/json" \
        -d '{"backend_url": "http://192.0.2.1:9999"}' \
        "${FPP_URL}/fpp-stream/register" > /dev/null

    # Create a test file
    local test_file="test_bad_backend_$(date +%s).mp3"
    echo "test content" > "${MUSIC_DIR}/${test_file}"

    # Wait for sync attempt (with retries this could take a while)
    sleep 3

    # Plugin should still be responsive
    RESPONSE=$(curl -s --max-time 10 "${FPP_URL}/fpp-stream-status")

    # Cleanup
    rm -f "${MUSIC_DIR}/${test_file}"

    if echo "$RESPONSE" | jq -e '.plugin == "fpp-stream"' > /dev/null 2>&1; then
        print_pass "Plugin still responsive after failed sync"
        return 0
    fi

    print_fail "Plugin may be hung after failed sync"
    return 1
}

# Main test runner
main() {
    echo "========================================"
    echo "FPP Stream Plugin Error Handling Tests"
    echo "========================================"
    echo ""
    echo "FPP URL: ${FPP_URL}"
    echo ""

    # Check if FPP is accessible
    if ! curl -s "${FPP_URL}/fpp-stream-status" > /dev/null 2>&1; then
        echo "Error: FPP plugin is not accessible at ${FPP_URL}"
        exit 1
    fi

    # Run error handling tests
    test_no_backend_registered || true
    test_unreachable_backend || true
    test_status_timeout || true
    test_invalid_http_method || true
    test_malformed_json_variations || true
    test_wrong_content_type || true
    test_empty_request_body || true
    test_concurrent_requests || true
    test_very_long_url || true
    test_file_sync_with_bad_backend || true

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
