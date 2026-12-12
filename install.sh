#!/usr/bin/env bash
# Install Monitor-Jumpscare into ~/.local/bin + ~/.local/share/jumpscare.
# Existing jumpscares and config are preserved.
set -euo pipefail

SRC_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
BIN_DIR="${HOME}/.local/bin"
DATA_DIR="${HOME}/.local/share/jumpscare"

mkdir -p "${BIN_DIR}" "${DATA_DIR}/jumpscares"

install -m 0755 "${SRC_DIR}/jumpscare" "${BIN_DIR}/jumpscare"
install -m 0644 "${SRC_DIR}/jumpscare_player.py" "${DATA_DIR}/jumpscare_player.py"
install -m 0644 "${SRC_DIR}/jumpscare_player.cpp" "${DATA_DIR}/jumpscare_player.cpp"
echo "Installed jumpscare command, players (source) -> ${DATA_DIR}"

for d in "${SRC_DIR}"/jumpscares/*/; do
    [[ -d "$d" ]] || continue
    name="$(basename "$d")"
    if [[ ! -e "${DATA_DIR}/jumpscares/${name}" ]]; then
        cp -r "$d" "${DATA_DIR}/jumpscares/${name}"
        echo "Installed bundled '${name}' jumpscare"
    fi
done

if [[ ! -e "${DATA_DIR}/config.json" ]]; then
    printf '{\n  "selected": "skeleton",\n  "min_interval": 60,\n  "max_interval": 300\n}\n' \
        > "${DATA_DIR}/config.json"
    echo "Wrote default config (60-300s random interval)"
fi

# Build the compiled layer-shell player when the toolchain is available.
# Without it the Python fallback player is used automatically.
if command -v g++ >/dev/null 2>&1 && pkg-config --exists Qt6Widgets Qt6Gui Qt6Core 2>/dev/null; then
    # shellcheck disable=SC2046  # word splitting of pkg-config flags is intended
    if g++ -O2 -std=c++17 -fPIC -o "${DATA_DIR}/jumpscare_player" \
            "${SRC_DIR}/jumpscare_player.cpp" \
            $(pkg-config --cflags --libs Qt6Widgets Qt6Gui Qt6Core) \
            -I/usr/include/LayerShellQt -lLayerShellQtInterface; then
        chmod 0755 "${DATA_DIR}/jumpscare_player"
        echo "Built compiled layer-shell player -> ${DATA_DIR}/jumpscare_player"
    else
        echo "WARNING: building the compiled player failed; the Python fallback will be used." >&2
    fi
else
    echo "NOTE: g++/Qt6 dev not found; skipping compiled player (Python fallback will be used)."
fi

echo
echo "Done. Try it:  jumpscare run"
echo "Then turn it on:  jumpscare on"
