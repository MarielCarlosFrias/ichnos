#!/usr/bin/env bash
set -euo pipefail

# Optional offline model fetcher for Ichnos.
# Run manually by the user; Ichnos itself never accesses the network at runtime.

MODELS_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/Ichnos/Ichnos/models"
mkdir -p "${MODELS_DIR}"

echo "Target models directory: ${MODELS_DIR}"

download_if_missing() {
    local name="$1"
    local url="$2"
    local dest="${MODELS_DIR}/${name}"
    if [[ -f "${dest}" ]]; then
        echo "[skip] ${name} already exists"
        return
    fi
    echo "[download] ${name} from ${url}"
    curl -fL --progress-bar "${url}" -o "${dest}.tmp"
    mv "${dest}.tmp" "${dest}"
    sha256sum "${dest}"
}

download_if_missing "u2netp.onnx" \
    "https://huggingface.co/danielgatis/rembg/resolve/main/u2netp.onnx"

echo "Done. Open Ichnos -> AI (Optional) -> Manage Offline Models to inspect installed models."
