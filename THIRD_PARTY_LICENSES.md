# Third-Party Licenses

Ichnos is licensed under the GNU General Public License v3.0 (GPL-3.0).
This file tracks all third-party libraries, fonts, and optional AI models used or recommended by Ichnos.

## Build & Runtime Libraries
- **C++20 Standard Library** (compiler runtime)
- **Qt 6** (planned for render/GUI in later phases) — LGPL-3.0 / GPL-3.0

## Optional AI Models (User-Downloaded, Offline Only)
- No AI models are bundled in the installer. Models imported by the user must be verified by SHA-256 hash before loading.
- **Recommended Models:**
  - **U²-Netp** (Background Removal) — Apache License 2.0 (`Apache-2.0`)
  - **Real-ESRGAN / Lightweight Logo Upscaler** — BSD 3-Clause License (`BSD-3-Clause`)
- **Optional Runtime:**
  - **ONNX Runtime** (dynamically loaded if installed on the host) — MIT License (`MIT`)
