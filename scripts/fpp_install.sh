#!/bin/bash

# fpp-stream-plugin install script
# This script is called by FPP when installing the plugin

BASEDIR=$(dirname $0)
cd $BASEDIR
cd ..

# Build the plugin (fresh clone has no artifacts, skip clean)
make "SRCDIR=${SRCDIR}"

# Set restart flag so FPP picks up the new plugin
. ${FPPDIR}/scripts/common
setSetting restartFlag 1

echo "FPP Stream Plugin installed successfully"
