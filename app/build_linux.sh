#!/usr/bin/env bash
# Builds eden-node for Linux (the Eden VPS) and packages it in dist/EdenNodeLab/.
#
#   bash app/build_linux.sh            # build + smoke test
#   sudo bash app/build_linux.sh --install   # also install the 24/7 systemd service (eden-node.service)
#
# Needs g++ with C++17 (Ubuntu: apt install -y build-essential). No Python, no CMake.
set -euo pipefail
APP="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(dirname "$APP")"
DIST="$ROOT/dist/EdenNodeLab"
OBJ="$ROOT/build/app-linux"
CXX="${CXX:-g++}"
mkdir -p "$OBJ" "$DIST"

command -v "$CXX" >/dev/null || { echo "g++ not found: sudo apt install -y build-essential"; exit 1; }
[ -f "$APP/data/describe.json" ] || { echo "app/data/describe.json missing (it is committed with the repo; re-pull)"; exit 1; }

echo "==> [1/4] engine"
SOURCES="json tasks standard eden_core eden_grow eden_memory eden_chem eden_dna eden_myelin race capi"
OBJS=""
for s in $SOURCES; do
  src="$ROOT/core/$s.cpp"; o="$OBJ/$s.o"; OBJS="$OBJS $o"
  if [ ! -f "$o" ] || [ "$src" -nt "$o" ]; then
    "$CXX" -std=c++17 -O2 -DNB_BUILD -I"$ROOT/core" -c "$src" -o "$o" &
  fi
done
wait

echo "==> [2/4] eden-node"
"$CXX" -std=c++17 -O2 -DNB_BUILD -I"$ROOT/core" "$APP/src/eden_node_app.cpp" $OBJS -pthread -o "$DIST/eden-node"

echo "==> [3/4] package"
rm -rf "$DIST/gui"; cp -r "$ROOT/python/nodebud/gui" "$DIST/gui"
mkdir -p "$DIST/data" "$DIST/results/live"
cp "$APP"/data/* "$DIST/data/"
cp "$APP/assets/eden_node.ico" "$DIST/data/" 2>/dev/null || true
for f in validation.json REPORT.md; do [ -f "$ROOT/results/$f" ] && cp "$ROOT/results/$f" "$DIST/results/"; done
cp "$APP/README.md" "$APP/AGENTS.md" "$DIST/"

echo "==> [4/4] smoke test"
"$DIST/eden-node" race --task recite --cap 50 --lessons 3000 | head -c 400; echo

if [ "${1:-}" = "--install" ]; then
  [ "$(id -u)" = "0" ] || { echo "--install needs sudo/root"; exit 1; }
  ENV_FILE=/etc/eden-node.env
  if [ ! -f "$ENV_FILE" ]; then
    TOKEN="$(head -c 24 /dev/urandom | od -An -tx1 | tr -d ' \n')"
    printf 'EDEN_NODE_TOKEN=%s\nEDEN_NODE_HOST=0.0.0.0\nEDEN_NODE_PORT=8765\n' "$TOKEN" > "$ENV_FILE"
    chmod 600 "$ENV_FILE"
    echo "    created $ENV_FILE with a fresh access token"
  fi
  sed "s#__DIST__#$DIST#g" "$APP/deploy/eden-node.service" > /etc/systemd/system/eden-node.service
  systemctl daemon-reload
  systemctl enable eden-node.service >/dev/null
  systemctl restart eden-node.service
  sleep 1
  systemctl --no-pager --lines=5 status eden-node.service || true
  . "$ENV_FILE"
  IP="$(hostname -I 2>/dev/null | awk '{print $1}')"
  echo
  echo "Eden Node Lab is running 24/7 as eden-node.service"
  echo "  Open in a browser:  http://${IP:-YOUR_SERVER_IP}:${EDEN_NODE_PORT}/?token=${EDEN_NODE_TOKEN}"
  echo "  Agents (on the VPS): curl -s -H 'Authorization: Bearer ${EDEN_NODE_TOKEN}' http://127.0.0.1:${EDEN_NODE_PORT}/api/agent/report"
  echo "  Results journal:     $DIST/results/live/report.md"
  echo "  If ufw is on:        sudo ufw allow ${EDEN_NODE_PORT}/tcp"
fi
echo "Done: $DIST/eden-node"
