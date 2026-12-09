#!/bin/bash
# Build the headless server.
#
# Usage:
#   ./dev_env/lin/build-server.sh                  # Debug build (configure if needed)
#   ./dev_env/lin/build-server.sh --release         # Release build
#   ./dev_env/lin/build-server.sh --clean           # Wipe build dir and reconfigure
#   ./dev_env/lin/build-server.sh --clean --release  # Clean release build
#
# This is a convenience wrapper around build.sh --server.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
exec "$SCRIPT_DIR/build.sh" --server "$@"
