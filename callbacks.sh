#!/bin/bash
# FPP Stream Plugin - C++ Plugin Callbacks
# This script tells FPP the plugin type when queried

for var in "$@"; do
    case $var in
        -l|--list)
            echo "c++"
            exit 0
            ;;
    esac
done

# Default output when called without flags
echo "c++"
