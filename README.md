# AlexeVS QuantumMiner

Minerador RandomX (Monero) do ecossistema AlexeVS. Repositório privado.

- `desktop/`: versão desktop 2.3.x (CLI `qminer_cli.cpp` e GUI `qminer_gui.cpp`), C++ com RandomX (tevador) em `desktop/third_party/RandomX`. Alvos: Linux x86_64, Linux ARM64 (`aarch64-linux.cmake`) e Windows (`mingw-w64-x86_64.cmake`).
- `build-vps.sh`: script de build usado no VPS.
- `HANDOFF-QUANTUMMINER.md`: estado do projeto e versão Android (o código Android 2.2.5 ainda está só no celular).
- `OTIMIZACAO-COM-PROVA.md`: medições de desempenho.

Status: mineração em pool e lucro **não comprovados**. Sem binários neste repositório.

Créditos e licenças: veja CREDITOS.md. Pendências: PENDENCIAS.md. Estado: **beta** (2.4.0); a versão estável só sai depois de validação com a ZPool (ver PENDENCIAS.md).
