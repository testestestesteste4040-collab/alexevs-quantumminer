# Pendências do QuantumMiner (13/12/2026), do mais fácil ao mais complexo

Feito:
- [x] APK 2.3.2 (WebView + libalexevs_qminer.so, NDK 27), publicado em alexevs-downloads (teste).
- [x] Benchmark MinotaurX x RandomX (BENCH-ALGORITMOS.md).
- [x] 2.4.0 desktop: algoritmo "minotaurx" no GUI via motor externo cpuminer-opt (GPLv2), testado com motor simulado. Pacote Linux x86_64 em beta.

Falta:
1. [ ] Rodar o APK num celular real e reportar (autoteste, 1 thread).
2. [ ] Domínio downloads.alexevs.lat: conferir o Custom Domain no serviço Render alexevs-downloads.
3. [ ] Medir XMRig 6.25 no mesmo servidor (o --bench não imprimiu offline) e comparar com o qminer.
4. [ ] Teste real do MinotaurX na ZPool (carteira própria, 10+ min) e conferir shares aceitas/pagamento.
5. [ ] Preço e dificuldade para comparar lucro RandomX x MinotaurX em BTC (hosts de preço não liberados).
6. [x] Controle de temperatura/bateria no minotaurx: feito no Android (2.5.0, pausa SIGSTOP/SIGCONT, cpuminer-opt ARM64 embutido; sem teste em pool real). Windows continua pendente.
7. [ ] Build do cpuminer-opt para ARM64 (Termux/APK) e CI para o pacote.
8. [ ] Minerador web em /web (WASM + proxy WebSocket->Stratum, só com consentimento explícito do visitante).
9. [ ] Engine próprio de MinotaurX/yespower otimizado: só vale com medição que supere o cpuminer-opt (hoje empata).
