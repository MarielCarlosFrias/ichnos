# Contributing to Ichnos

Thank you for contributing to **Ichnos**!

## Engineering Standards
- **Language:** C++20, compiled cleanly with `-Wall -Wextra -Wpedantic -Wconversion -Werror`.
- **Formatting:** Follow `.clang-format` (Google style, 4-space indent, 100-column limit).
- **Commits:** Use [Conventional Commits](https://www.conventionalcommits.org/) (e.g., `feat(core): ...`, `fix(svg): ...`, `docs(adr): ...`).
- **Offline & Privacy:** Never introduce network calls, telemetry, or external resource loading at runtime.
- **Testing:** Every new feature or bug fix must include unit tests and pass under ASan + UBSan:
  ```bash
  cmake --preset asan-ubsan
  cmake --build --preset asan-ubsan
  ctest --preset asan-ubsan
  ```
