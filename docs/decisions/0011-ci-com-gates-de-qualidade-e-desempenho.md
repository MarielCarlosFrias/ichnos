# 0011 - CI com gates de qualidade e desempenho

- Status: aceito
- Data: 2026-12-14
- Fonte: Etapa C (docs/PLAN.md), derivado de docs/audit/AUDIT.md e docs/audit/BENCHMARK.md

## Contexto

Nao ha CI ativa (docs/ci.yml e apenas modelo) e nao ha regressao automatica de qualidade:
uma mudanca no pipeline pode piorar IoU/aumentar nos sem falhar em nada.

## Decisao

CI (GitHub Actions) executa: build dos 4 presets, testes Release/ASan+UBSan/TSan, cppcheck,
clang-tidy, clang-format --check, benchmark comparativo (Ichnos vs. baseline de nos/IoU por caso)
e gate de tempo (alerta de regressao > 10 %).

## Consequencias

Regressao de qualidade ou desempenho quebra o build; baseline versionado em
docs/audit/phases/.

## Atualizacao (2026-12-19)

Implementado em `.github/workflows/ci.yml` (build + ctest nos presets debug,
asan-ubsan e release no Linux; build release no Windows e macOS) e
`.github/workflows/release.yml` (artefatos `.AppImage`, `.deb`, `.zip`/`.exe` e
`.dmg` publicados em GitHub Releases para tags `v*`).
