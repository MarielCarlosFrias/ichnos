# ADR 0001: Modular Architecture and Error Handling

- **Status:** Accepted
- **Date:** 2026-12-13

## Context
Ichnos must expose the same core operations through GUI, CLI, and an MCP JSON-RPC server without duplicating logic. The project uses C++20, must compile cleanly with `-Wall -Wextra -Wpedantic -Wconversion`, and must never let exceptions cross module boundaries.

## Decision
1. **Dependency Direction:** `ichnos-core` is pure C++20 with zero Qt Widgets or UI dependencies. All other modules (`ichnos-svg`, `ichnos-geom`, `ichnos-trace`, `ichnos-render`, `ichnos-cli`, `ichnos-mcp`, `ichnos-gui`) depend inward on `ichnos-core`.
2. **Error Handling (`Expected<T, Error>`):** Because `std::expected` is a C++23 standard library feature and we target C++20, `ichnos-core` provides `ichnos::Expected<T, Error>` (with `Unexpected<E>` and `Error{ErrorCode, std::string}`). All module-boundary APIs return `Expected<T, Error>` and are marked `[[nodiscard]]`.
3. **Strong Types:** Object identifiers (`ObjectId`) and document dimensions use explicit strong types rather than raw integers.

## Consequences
- Zero external dependencies are required for `ichnos-core` and `ichnos-svg`, keeping builds fast and fuzzing straightforward.
- Every caller is forced by `[[nodiscard]]` to handle errors explicitly.
