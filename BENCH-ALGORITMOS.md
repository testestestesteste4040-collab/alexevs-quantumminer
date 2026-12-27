# Benchmark de algoritmos de CPU (13/12/2026)

Máquina: container cloud, Intel Xeon @ 2,30 GHz, 4 vCPU, 16 GB RAM. VM compartilhada: os números variam ±5%. Offline, sem pool.

| Engine | Algoritmo | Threads | H/s medido |
|---|---|---|---|
| cpuminer-opt (HEAD, -O3 -march=native) | minotaurx | 1 | ~1.065 |
| cpuminer-opt | minotaurx | 4 | ~3.850 |
| qminer 2.3.0 (PoC base) | RandomX v1 light | 4 | 139 |
| qminer 2.3.0 | RandomX v1 fast (JIT, hugepages) | 4 | ~1.836 (rajada de 1,6 s; dataset já pronto) |

- XMRig 6.25 compilado, mas `--bench` e `--stress` não imprimiram nada offline: sem medida de XMRig.
- **MinotaurX NÃO usa RandomX.** É uma cadeia de hashes Minotaur com yespower 1.0 (N=2048, r=8) no último nó (`algo/x16/minotaur.c`).
- ZPool (13/12/2026), minotaurx: estimate_current 0,00012698 BTC/MH/dia, taxa 1%, 3.852 mineradores, 5 MH/s na pool.
  3.850 H/s = 0,00385 MH/s -> ~4,9e-7 BTC/dia (estimativa da pool, não pagamento real).
- RandomX (XMR): faltam dificuldade da rede e preço; sem esses dados não há comparação em BTC.

## power2b (Moto G54)

Medições do yespower-b2b em ARM64 móvel (A/B alternado, térmica, fused por
cluster): ver [docs/pesquisa-power2b-moto-g54.md](docs/pesquisa-power2b-moto-g54.md).
