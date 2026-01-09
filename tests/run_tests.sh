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
BACKEND_PORT="8000"
RUN_LIFECYCLE=false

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
        --all)
            RUN_LIFECYCLE=true
            shift
            ;;
        --help)
            echo "Usage: $0 [OPTIONS]"
            echo ""
            echo "Options:"
            echo "  --container NAME   Docker container name (default: fpp-stream-fpp)"
            echo "  --host HOST        FPP host (default: localhost)"
            echo "  --port PORT        FPP port (default: 32322)"
            echo "  --lifecycle        Also run file sync lifecycle tests (slower)"
            echo "  --all              Run all tests including lifecycle tests"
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
        -e BACKEND_PORT="8000" \
        "${FPP_CONTAINER}" /tmp/test_file_sync_lifecycle.sh
    LIFECYCLE_EXIT_CODE=$?

    docker exec "${FPP_CONTAINER}" rm -f /tmp/test_file_sync_lifecycle.sh 2>/dev/null || true
fi

# Cleanup
docker exec "${FPP_CONTAINER}" rm -f /tmp/test_plugin_endpoints.sh /tmp/response.json /tmp/status.json 2>/dev/null || true

# Exit with failure if any tests failed
if [ $ENDPOINT_EXIT_CODE -ne 0 ] || [ $LIFECYCLE_EXIT_CODE -ne 0 ]; then
    exit 1
fi

exit 0
