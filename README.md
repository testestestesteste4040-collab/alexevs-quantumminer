# AlexeVS QuantumMiner

Minerador RandomX (Monero) do ecossistema AlexeVS. Repositório privado.

- `desktop/`: versão desktop 2.3.x (CLI `qminer_cli.cpp` e GUI `qminer_gui.cpp`), C++ com RandomX (tevador) em `desktop/third_party/RandomX`. Alvos: Linux x86_64, Linux ARM64 (`aarch64-linux.cmake`) e Windows (`mingw-w64-x86_64.cmake`).
- `build-vps.sh`: script de build usado no VPS.
- `HANDOFF-QUANTUMMINER.md`: estado do projeto e versão Android (o código Android 2.2.5 ainda está só no celular).
- `OTIMIZACAO-COM-PROVA.md`: medições de desempenho.
- `docs/pesquisa-power2b-moto-g54.md`: pesquisa power2b (yespower-b2b) no Moto G54 — A/B alternado, fused por cluster e plano da rodada final.
- `docs/otimizacao-quantum-2026-12-27.md`: otimizações RX/0 e minotaurX com prova, toggles e próxima rodada de teste no Moto G54 (pausa de 120 s entre testes).

Status: mineração em pool e lucro **não comprovados**. Sem binários neste repositório.

Créditos e licenças: veja CREDITOS.md. Pendências: PENDENCIAS.md. Estado: **beta** (2.4.0); a versão estável só sai depois de validação com a ZPool (ver PENDENCIAS.md).

## Taxa de desenvolvimento (0,5%)
- 0,5% do tempo de mineração: a cada 100 min, 30 s mineram para a carteira do desenvolvedor, na **mesma pool** que o usuário escolheu (30 s / 6000 s).
- É aberta: aparece na tela do GUI, cada troca é registrada no log (`[taxa de desenvolvimento 0,5%] ...`) e as shares da taxa não entram na contagem do usuário.
- As carteiras entram **na compilação** (nada fica escondido no binário além disso). Sem carteira configurada, a taxa fica desativada e a tela diz "desativada":
  ```
  cmake -S desktop -B build -DCMAKE_CXX_FLAGS='-DQMINER_DEV_WALLET_XMR="<endereço Monero>" -DQMINER_DEV_WALLET_MINOTAURX="<endereço da moeda de pagamento>" -DQMINER_DEV_PASS_MINOTAURX="c=DGB"'
  ```
- Vale para o `qminer-gui` (RandomX e MinotaurX). O CLI `qminer` é só benchmark/autoteste e não minera.
- O código é aberto: quem não aceitar a taxa pode compilar sem as carteiras.

## Assistente de configuração e instalação
`bash wizard/qminer-wizard.sh --dir <pasta com qminer-gui/cpuminer-opt>` pergunta o algoritmo, a pool, a carteira, o nome/senha e as threads, valida tudo, grava `~/.qminer-gui.json` (permissão 600), instala os binários em `~/.local/share/qminer` (Termux: `~/qminer`), cria o launcher `qminer-start` e roda o autoteste. Opções: `--prefix`, `--servico` (cria, sem habilitar, um serviço systemd de usuário) e `--sim` (aceita os padrões; exige `QMINER_CARTEIRA`). Não inicia a mineração: ela só começa pelo botão "Iniciar" do GUI.
