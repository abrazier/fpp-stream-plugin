#!/bin/bash
# Run FPP Stream Plugin integration tests
# This script runs from the host and executes tests against the running FPP container

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(dirname "$(dirname "$SCRIPT_DIR")")"

# Default values
FPP_CONTAINER="fpp-stream-fpp"
FPP_HOST="localhost"
FPP_PORT="32322"
BACKEND_HOST="backend"
BACKEND_PORT="8080"
RUN_LIFECYCLE=false

# Test flags
RUN_SECURITY=false
RUN_EDGE_CASES=false
RUN_ERROR_HANDLING=false
RUN_MULTISYNC=false
RUN_NETWORK_FAILURES=false

# Parse arguments
while [[ $# -gt 0 ]]; do
    case $1 in
        --container)
            FPP_CONTAINER="$2"
            shift 2
            ;;
        --host)
            FPP_HOST="$2"
            shift 2
            ;;
        --port)
            FPP_PORT="$2"
            shift 2
            ;;
        --lifecycle)
            RUN_LIFECYCLE=true
            shift
            ;;
        --security)
            RUN_SECURITY=true
            shift
            ;;
        --edge-cases)
            RUN_EDGE_CASES=true
            shift
            ;;
        --error-handling)
            RUN_ERROR_HANDLING=true
            shift
            ;;
        --multisync)
            RUN_MULTISYNC=true
            shift
            ;;
        --network-failures)
            RUN_NETWORK_FAILURES=true
            shift
            ;;
        --all)
            RUN_LIFECYCLE=true
            RUN_SECURITY=true
            RUN_EDGE_CASES=true
            RUN_ERROR_HANDLING=true
            RUN_MULTISYNC=true
            RUN_NETWORK_FAILURES=true
            shift
            ;;
        --help)
            echo "Usage: $0 [OPTIONS]"
            echo ""
            echo "Options:"
            echo "  --container NAME   Docker container name (default: fpp-stream-fpp)"
            echo "  --host HOST        FPP host (default: localhost)"
            echo "  --port PORT        FPP port (default: 32322)"
            echo "  --lifecycle        Run file sync lifecycle tests"
            echo "  --security         Run security tests"
            echo "  --edge-cases       Run edge case tests"
            echo "  --error-handling   Run error handling tests"
            echo "  --multisync        Run MultiSync timing tests"
            echo "  --network-failures Run network failure tests"
            echo "  --all              Run all tests"
            echo "  --help             Show this help message"
            exit 0
            ;;
        *)
            echo "Unknown option: $1"
            exit 1
            ;;
    esac
done

echo "========================================"
echo "FPP Stream Plugin Test Runner"
echo "========================================"
echo ""
echo "Container: ${FPP_CONTAINER}"
echo "Host: ${FPP_HOST}:${FPP_PORT}"
echo ""

# Check if container is running
if ! docker ps --format '{{.Names}}' | grep -q "^${FPP_CONTAINER}$"; then
    echo "Error: Container '${FPP_CONTAINER}' is not running."
    echo ""
    echo "Start the development environment with:"
    echo "  docker-compose up -d"
    exit 1
fi

# Check if jq is available (needed for tests)
if ! docker exec "${FPP_CONTAINER}" which jq > /dev/null 2>&1; then
    echo "Installing jq in container..."
    docker exec "${FPP_CONTAINER}" apt-get update -qq
    docker exec "${FPP_CONTAINER}" apt-get install -qq -y jq > /dev/null
fi

# Copy test script into container
echo "Copying test script to container..."
docker cp "${SCRIPT_DIR}/test_plugin_endpoints.sh" "${FPP_CONTAINER}:/tmp/test_plugin_endpoints.sh"
docker exec "${FPP_CONTAINER}" chmod +x /tmp/test_plugin_endpoints.sh

# Run endpoint tests inside container
# Inside the container, fppd API is on localhost:32322 (not Apache on port 80)
echo "Running endpoint tests..."
echo ""

docker exec -e FPP_HOST="127.0.0.1" -e FPP_PORT="32322" "${FPP_CONTAINER}" /tmp/test_plugin_endpoints.sh
ENDPOINT_EXIT_CODE=$?

LIFECYCLE_EXIT_CODE=0
SECURITY_EXIT_CODE=0
EDGE_CASES_EXIT_CODE=0
ERROR_HANDLING_EXIT_CODE=0
MULTISYNC_EXIT_CODE=0
NETWORK_FAILURES_EXIT_CODE=0

# Run lifecycle tests if requested
if [ "$RUN_LIFECYCLE" = true ]; then
    echo ""
    echo "Running file sync lifecycle tests..."
    echo ""

    # Copy lifecycle test script
    docker cp "${SCRIPT_DIR}/test_file_sync_lifecycle.sh" "${FPP_CONTAINER}:/tmp/test_file_sync_lifecycle.sh"
    docker exec "${FPP_CONTAINER}" chmod +x /tmp/test_file_sync_lifecycle.sh

    # Inside the container, fppd API is on localhost:32322
    docker exec \
        -e FPP_HOST="127.0.0.1" \
        -e FPP_PORT="32322" \
        -e BACKEND_HOST="backend" \
        -e BACKEND_PORT="8080" \
        "${FPP_CONTAINER}" /tmp/test_file_sync_lifecycle.sh
    LIFECYCLE_EXIT_CODE=$?

    docker exec "${FPP_CONTAINER}" rm -f /tmp/test_file_sync_lifecycle.sh 2>/dev/null || true
fi

# Run security tests if requested
if [ "$RUN_SECURITY" = true ]; then
    echo ""
    echo "Running security tests..."
    echo ""

    docker cp "${SCRIPT_DIR}/test_security.sh" "${FPP_CONTAINER}:/tmp/test_security.sh"
    docker exec "${FPP_CONTAINER}" chmod +x /tmp/test_security.sh

    docker exec \
        -e FPP_HOST="127.0.0.1" \
        -e FPP_PORT="32322" \
        -e BACKEND_HOST="backend" \
        -e BACKEND_PORT="8080" \
        -e MUSIC_DIR="/home/fpp/media/music" \
        "${FPP_CONTAINER}" /tmp/test_security.sh
    SECURITY_EXIT_CODE=$?

    docker exec "${FPP_CONTAINER}" rm -f /tmp/test_security.sh 2>/dev/null || true
fi

# Run edge case tests if requested
if [ "$RUN_EDGE_CASES" = true ]; then
    echo ""
    echo "Running edge case tests..."
    echo ""

    docker cp "${SCRIPT_DIR}/test_edge_cases.sh" "${FPP_CONTAINER}:/tmp/test_edge_cases.sh"
    docker exec "${FPP_CONTAINER}" chmod +x /tmp/test_edge_cases.sh

    docker exec \
        -e FPP_HOST="127.0.0.1" \
        -e FPP_PORT="32322" \
        -e BACKEND_HOST="backend" \
        -e BACKEND_PORT="8080" \
        -e MUSIC_DIR="/home/fpp/media/music" \
        "${FPP_CONTAINER}" /tmp/test_edge_cases.sh
    EDGE_CASES_EXIT_CODE=$?

    docker exec "${FPP_CONTAINER}" rm -f /tmp/test_edge_cases.sh 2>/dev/null || true
fi

# Run error handling tests if requested
if [ "$RUN_ERROR_HANDLING" = true ]; then
    echo ""
    echo "Running error handling tests..."
    echo ""

    docker cp "${SCRIPT_DIR}/test_error_handling.sh" "${FPP_CONTAINER}:/tmp/test_error_handling.sh"
    docker exec "${FPP_CONTAINER}" chmod +x /tmp/test_error_handling.sh

    docker exec \
        -e FPP_HOST="127.0.0.1" \
        -e FPP_PORT="32322" \
        -e BACKEND_HOST="backend" \
        -e BACKEND_PORT="8080" \
        -e MUSIC_DIR="/home/fpp/media/music" \
        "${FPP_CONTAINER}" /tmp/test_error_handling.sh
    ERROR_HANDLING_EXIT_CODE=$?

    docker exec "${FPP_CONTAINER}" rm -f /tmp/test_error_handling.sh 2>/dev/null || true
fi

# Run MultiSync tests if requested
if [ "$RUN_MULTISYNC" = true ]; then
    echo ""
    echo "Running MultiSync timing tests..."
    echo ""

    docker cp "${SCRIPT_DIR}/test_multisync.sh" "${FPP_CONTAINER}:/tmp/test_multisync.sh"
    docker exec "${FPP_CONTAINER}" chmod +x /tmp/test_multisync.sh

    docker exec \
        -e FPP_HOST="127.0.0.1" \
        -e FPP_PORT="32322" \
        -e BACKEND_HOST="backend" \
        -e BACKEND_PORT="8080" \
        "${FPP_CONTAINER}" /tmp/test_multisync.sh
    MULTISYNC_EXIT_CODE=$?

    docker exec "${FPP_CONTAINER}" rm -f /tmp/test_multisync.sh 2>/dev/null || true
fi

# Run network failure tests if requested
if [ "$RUN_NETWORK_FAILURES" = true ]; then
    echo ""
    echo "Running network failure tests..."
    echo ""

    docker cp "${SCRIPT_DIR}/test_network_failures.sh" "${FPP_CONTAINER}:/tmp/test_network_failures.sh"
    docker exec "${FPP_CONTAINER}" chmod +x /tmp/test_network_failures.sh

    docker exec \
        -e FPP_HOST="127.0.0.1" \
        -e FPP_PORT="32322" \
        -e BACKEND_HOST="backend" \
        -e BACKEND_PORT="8080" \
        -e MUSIC_DIR="/home/fpp/media/music" \
        "${FPP_CONTAINER}" /tmp/test_network_failures.sh
    NETWORK_FAILURES_EXIT_CODE=$?

    docker exec "${FPP_CONTAINER}" rm -f /tmp/test_network_failures.sh 2>/dev/null || true
fi

# Cleanup
docker exec "${FPP_CONTAINER}" rm -f /tmp/test_plugin_endpoints.sh /tmp/response.json /tmp/status.json 2>/dev/null || true

# Exit with failure if any tests failed
if [ $ENDPOINT_EXIT_CODE -ne 0 ] || [ $LIFECYCLE_EXIT_CODE -ne 0 ] || \
   [ $SECURITY_EXIT_CODE -ne 0 ] || [ $EDGE_CASES_EXIT_CODE -ne 0 ] || \
   [ $ERROR_HANDLING_EXIT_CODE -ne 0 ] || [ $MULTISYNC_EXIT_CODE -ne 0 ] || \
   [ $NETWORK_FAILURES_EXIT_CODE -ne 0 ]; then
    exit 1
fi

exit 0
