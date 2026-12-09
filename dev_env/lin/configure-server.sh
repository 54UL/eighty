#!/bin/bash
# Configure (but don't build) the headless server.
# Useful when you only want to regenerate the CMake cache.
#
# Usage:
#   ./dev_env/lin/configure-server.sh               # Debug configure
#   ./dev_env/lin/configure-server.sh --release      # Release configure
#   ./dev_env/lin/configure-server.sh --clean        # Wipe and reconfigure
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
exec "$SCRIPT_DIR/build.sh" --server --configure-only "$@"
