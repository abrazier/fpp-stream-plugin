#!/bin/bash
# FPP Stream Plugin - File Sync Lifecycle Integration Tests
# Tests the full lifecycle: file creation -> sync -> deletion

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

# Wait for condition with timeout
wait_for() {
    local max_attempts=$1
    local delay=$2
    local description=$3
    shift 3
    local cmd="$@"

    for ((i=1; i<=max_attempts; i++)); do
        if eval "$cmd" 2>/dev/null; then
            if [ $i -gt 1 ]; then
                echo "  Success after ${i} attempts"
            fi
            return 0
        fi
        if [ $i -lt $max_attempts ]; then
            echo "  Polling attempt $i/$max_attempts for: $description"
            sleep "$delay"
        fi
    done

    echo "  Timeout after ${max_attempts} attempts waiting for: $description"
    return 1
}

# Generate test audio file (valid MP3 header)
generate_test_audio() {
    local filename=$1
    local filepath="${MUSIC_DIR}/${filename}"

    # Create a minimal valid MP3-like file (just needs MP3 extension for FPP)
    # This is test data with some content
    echo -n "TEST_AUDIO_CONTENT_$(date +%s)_${RANDOM}" > "$filepath"

    echo "$filepath"
}

# Calculate SHA256 checksum
calculate_checksum() {
    local filepath=$1
    sha256sum "$filepath" | cut -d' ' -f1
}

# Test: Register backend with plugin
test_register_backend() {
    print_test "Register backend with FPP plugin"

    # Wait for any prior rate limit window to expire (5s cooldown)
    sleep 6

    HTTP_CODE=$(curl -s -o /tmp/response.json -w "%{http_code}" \
        -X POST \
        -H "Content-Type: application/json" \
        -d "{\"backend_url\": \"${BACKEND_URL}\"}" \
        "${FPP_URL}/fpp-stream/register")

    if [ "$HTTP_CODE" = "200" ]; then
        if cat /tmp/response.json | jq -e '.status == "registered"' > /dev/null 2>&1; then
            print_pass "Backend registered successfully"
            return 0
        fi
    fi

    print_fail "Failed to register backend. HTTP: $HTTP_CODE, Response: $(cat /tmp/response.json)"
    return 1
}

# Test: File creation triggers sync
test_file_creation_triggers_sync() {
    print_test "File creation in music dir triggers sync to backend"

    # Generate unique filename
    local test_file="test_sync_$(date +%s)_${RANDOM}.mp3"
    local filepath="${MUSIC_DIR}/${test_file}"

    # Create test file
    echo "TEST_AUDIO_CONTENT" > "$filepath"
    local checksum=$(calculate_checksum "$filepath")

    echo "  Created test file: ${test_file}"
    echo "  Checksum: ${checksum}"

    # Poll for file to be synced (plugin runs sync every 5 seconds)
    # Retry up to 6 times with 3 second delay = max 18 seconds
    if wait_for 6 3 "file sync to backend" \
        "curl -s '${BACKEND_URL}/api/v1/files/${test_file}/status' | jq -e '.exists == true' > /dev/null 2>&1"; then
        print_pass "File synced to backend: ${test_file}"
        # Cleanup: delete the test file
        rm -f "$filepath"
        return 0
    fi

    # Get final status for error message
    HTTP_CODE=$(curl -s -o /tmp/status.json -w "%{http_code}" \
        "${BACKEND_URL}/api/v1/files/${test_file}/status")
    print_fail "File not synced to backend. HTTP: $HTTP_CODE, Response: $(cat /tmp/status.json)"
    # Cleanup
    rm -f "$filepath"
    return 1
}

# Test: File deletion notifies backend
test_file_deletion_notifies_backend() {
    print_test "File deletion notifies backend"

    # Generate unique filename
    local test_file="test_delete_$(date +%s)_${RANDOM}.mp3"
    local filepath="${MUSIC_DIR}/${test_file}"

    # Create test file
    echo "TEST_AUDIO_CONTENT_FOR_DELETION" > "$filepath"

    echo "  Created test file: ${test_file}"

    # Poll for file to be synced
    if ! wait_for 6 3 "file sync to backend" \
        "curl -s '${BACKEND_URL}/api/v1/files/${test_file}/status' | jq -e '.exists == true' > /dev/null 2>&1"; then
        print_fail "File was not synced before deletion test"
        rm -f "$filepath"
        return 1
    fi

    echo "  File synced, now deleting..."

    # Delete the file
    rm -f "$filepath"

    # Poll for deletion notification
    if wait_for 6 3 "file deletion notification" \
        "curl -s '${BACKEND_URL}/api/v1/files/${test_file}/status' | jq -e '.exists == false' > /dev/null 2>&1"; then
        print_pass "File deletion notified to backend: ${test_file}"
        return 0
    fi

    # Get final status for error message
    HTTP_CODE=$(curl -s -o /tmp/status.json -w "%{http_code}" \
        "${BACKEND_URL}/api/v1/files/${test_file}/status")
    print_fail "File still exists in backend after deletion. HTTP: $HTTP_CODE, Response: $(cat /tmp/status.json)"
    return 1
}

# Test: Multiple files sync correctly
test_multiple_files_sync() {
    print_test "Multiple files sync correctly (deduplication)"

    local files=()
    local base_name="test_multi_$(date +%s)_${RANDOM}"

    # Create 3 test files
    for i in 1 2 3; do
        local test_file="${base_name}_${i}.mp3"
        local filepath="${MUSIC_DIR}/${test_file}"
        echo "TEST_AUDIO_${i}" > "$filepath"
        files+=("$test_file")
        echo "  Created: ${test_file}"
    done

    # Poll for all files to be synced
    # Check each file individually with retry
    local synced_count=0
    for test_file in "${files[@]}"; do
        if wait_for 6 3 "file ${test_file} sync" \
            "curl -s '${BACKEND_URL}/api/v1/files/${test_file}/status' | jq -e '.exists == true' > /dev/null 2>&1"; then
            ((synced_count++))
        fi
    done

    # Cleanup
    for test_file in "${files[@]}"; do
        rm -f "${MUSIC_DIR}/${test_file}"
    done

    if [ $synced_count -eq 3 ]; then
        print_pass "All 3 files synced correctly"
        return 0
    fi

    print_fail "Only ${synced_count}/3 files synced"
    return 1
}

# Test: Metrics are updated after file events
test_metrics_updated() {
    print_test "File event metrics are updated"

    # Get initial metrics
    local initial_events=$(curl -s "${FPP_URL}/fpp-stream-status" | jq '.metrics.total_file_events')

    # Create a test file
    local test_file="test_metrics_$(date +%s)_${RANDOM}.mp3"
    local filepath="${MUSIC_DIR}/${test_file}"
    echo "TEST_METRICS_CONTENT" > "$filepath"

    # Wait a moment for inotify to detect
    sleep 2

    # Get updated metrics
    local new_events=$(curl -s "${FPP_URL}/fpp-stream-status" | jq '.metrics.total_file_events')

    # Cleanup
    rm -f "$filepath"

    if [ "$new_events" -gt "$initial_events" ]; then
        print_pass "Metrics updated: ${initial_events} -> ${new_events}"
        return 0
    fi

    print_fail "Metrics not updated. Initial: ${initial_events}, New: ${new_events}"
    return 1
}

# Main test runner
main() {
    echo "========================================"
    echo "FPP Stream Plugin File Sync Lifecycle Tests"
    echo "========================================"
    echo ""
    echo "FPP URL: ${FPP_URL}"
    echo "Backend URL: ${BACKEND_URL}"
    echo "Music Dir: ${MUSIC_DIR}"
    echo ""

    # Check prerequisites
    if ! curl -s "${FPP_URL}/fpp-stream-status" > /dev/null 2>&1; then
        echo "Error: FPP plugin is not accessible at ${FPP_URL}"
        exit 1
    fi

    if ! curl -s "${BACKEND_URL}/health" > /dev/null 2>&1; then
        echo "Warning: Backend may not be accessible at ${BACKEND_URL}"
    fi

    # Run tests
    test_register_backend || true
    test_metrics_updated || true
    test_file_creation_triggers_sync || true
    test_file_deletion_notifies_backend || true
    test_multiple_files_sync || true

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
