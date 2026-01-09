#!/bin/bash

# fpp-stream-plugin uninstall script

BASEDIR=$(dirname $0)
cd $BASEDIR
cd ..

# Clean up built files
make clean

echo "FPP Stream Plugin uninstalled"
