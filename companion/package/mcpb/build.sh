#!/usr/bin/env bash
# Build the Claude Desktop extension for the HID-Fi agent: companion/target/hidfi-agent.mcpb
# (a zip: manifest.json + server/hidfi-agent-mcp). Double-click the file to install it in Claude
# Desktop. macOS only for now (the eyes are macOS); the board broker must be running.
set -euo pipefail
cd "$(dirname "$0")/../.."
cargo build --release -p hidfi-eyes --bin hidfi-agent-mcp
stage="target/mcpb-stage"
rm -rf "$stage" && mkdir -p "$stage/server"
cp package/mcpb/manifest.json "$stage/"
cp target/release/hidfi-agent-mcp "$stage/server/"
out="$PWD/target/hidfi-agent.mcpb"
rm -f "$out"
(cd "$stage" && zip -qr "$out" manifest.json server)
echo "built $out ($(du -h "$out" | cut -f1))"
