# Créditos e licenças

O AlexeVS QuantumMiner é construído sobre o trabalho de outras pessoas. Nenhum código abaixo foi escrito por nós; os direitos autorais e as licenças originais continuam valendo.

## Usado no código do QuantumMiner (RandomX)
- **RandomX** — Copyright (c) 2018-2019, tevador; (c) 2014-2019, The Monero Project. Licença BSD-3-Clause. https://github.com/tevador/RandomX (cópia em `desktop/third_party/RandomX`, com sua licença).
- **nlohmann/json** — Copyright (c) 2013-2023 Niels Lohmann. Licença MIT. https://github.com/nlohmann/json (`desktop/third_party/nlohmann`).

## Motor MinotaurX (distribuído junto, sem alterações no código)
- **cpuminer-opt** — mantido por Jay D Dee (JayDDee), licença GPLv2. https://github.com/JayDDee/cpuminer-opt. É um fork do cpuminer-multi e, mais atrás, do cpuminer. O arquivo AUTHORS dele cita, entre outros: Jeff Garzik, ArtForz, pooler, BlueDragon747, 1gh, Neisklar, prettyhatemachine, LucasJones, tpruvot, elmad, djm34, palmd, ig0tik3d, Wolf0 e Optiminer. A lista completa e a licença estão no repositório original.
- **yespower** (usado no último nó do MinotaurX) — Copyright 2009 Colin Percival; 2012-2018 Alexander Peslyak (Solar Designer). BSD simplificada.
- **MinotaurX / Minotaur** — algoritmo da comunidade LitecoinCash, adotado pela Avian Network (AVN) para mineração por CPU. O QuantumMiner não reimplementa o algoritmo: usa a implementação do cpuminer-opt.
- Como o cpuminer-opt é GPLv2, o pacote que o inclui traz a licença (`licencas/`) e o link do código-fonte; o código-fonte exato está no repositório do cpuminer-opt (compilado sem alterações, com `-O3 -march=haswell -maes -msha`).

## Comparação e referência (sem uso de código no produto)
- **XMRig** (GPLv3) — usado apenas como referência de desempenho nos testes.
- **ZPool** — pool usada nos testes de MinotaurX; não é afiliada ao projeto.

Se você é autor de algum componente e a atribuição estiver incompleta ou errada, abra uma issue no repositório que corrigimos.

## cpuminer-opt (motor MinotaurX do APK)
O APK 2.5.0 inclui o `cpuminer-opt` v26.1 (Jay D Dee), licença **GPLv2**: https://github.com/JayDDee/cpuminer-opt (código-fonte e licença no repositório original).
Compilado para Android arm64 por `android/build-cpuminer-android.sh` (único ajuste: o algoritmo m7m foi removido por exigir GMP; libcurl estática sem SSL).
O `cpuminer-opt` roda como processo separado do `qminer-gui`; o código do QuantumMiner não é derivado dele.
