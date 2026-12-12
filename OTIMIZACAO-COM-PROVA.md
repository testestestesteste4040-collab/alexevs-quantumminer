# QuantumMiner e AlexeVS — melhorias com prova (11/12/2026)

Regra deste documento: entra só o que tem **demonstração matemática** ou **medição reproduzível**. Os itens marcados "a medir" ainda não têm prova.

## 0. O que NÃO melhora o minerador (física honesta)
- **Computação quântica:** o melhor algoritmo conhecido para a busca de nonce é o de Grover. Ele reduz N tentativas para ~√N, mas exige um computador quântico tolerante a falhas com milhões de qubits físicos, que não existe em 2026. Nenhuma "teoria quântica" acelera a RandomX numa CPU clássica. **Não usar "quântico" como argumento de desempenho.**
- **A RandomX foi projetada contra atalhos:** o programa muda a cada hash, depende de memória (dataset de 2 GiB e scratchpad de 2 MiB) e usa AES e ponto flutuante. Ganhos reais vêm de usar bem o hardware, não de matemática que "pula" o cálculo. Pular o cálculo seria quebrar a função de hash.
- **Meta de "+10% sobre o XMRig":** sem prova. O XMRig já usa JIT, páginas grandes, afinidade de threads e ajustes de MSR. Para empatar, o QuantumMiner precisa medir lado a lado no mesmo aparelho (ver 6).

## 1. Correção comprovada: os hashes batem com o padrão oficial
- Vetores oficiais da RandomX v2.0.1 (`src/tests/tests.cpp`), chave `"test key 000"` e entrada `"This is a test"`:
  - v1 = `639183aa…0b4e3f`
  - v2 = `22ec6b86…4cdb6f`
- **4/4 OK** (v1 e v2, interpretado e JIT) em Linux x86_64, Windows x86_64 (Wine) e Linux ARM64 (qemu, inclusive o JIT ARM64).
- Conclusão provada: a base da RandomX usada pelo QuantumMiner calcula certo.
- **Atenção:** o Monero usa o algoritmo **v1**. A pool e o Stratum precisam usar v1 (sem `RANDOMX_FLAG_V2`), senão todas as shares serão inválidas.

## 2. Medição: o JIT vale 8×
VPS com AMD EPYC 7552, 1 vCPU, modo light, RandomX v1, 1 thread, 3 rodadas:

| Rodada | JIT (H/s) | Interpretado (H/s) |
|---|---|---|
| 1 | 14,35 | 1,60 |
| 2 | 14,87 | 1,56 |
| 3 | 13,92 | 2,09 |
| **Média** | **14,38** | **1,75** → **JIT ≈ 8,2×** |

- O hash final foi idêntico nas 3 rodadas, o que prova determinismo.
- A variação entre rodadas vem do vizinho no VPS compartilhado. Antes, a mesma CPU deu 22–24 H/s.
- **Regra para o app Android:** o JIT ARM64 tem que estar ligado. O app nunca deve cair para o modo interpretado sem avisar.

## 3. Prova: divisão do dataset entre threads (corrige o "possível desalinhamento" da JNI)
- Para T itens e n threads, a thread i fica com o intervalo `[⌊T·i/n⌋, ⌊T·(i+1)/n⌋)`.
- **Cobertura total:** a soma dos tamanhos é telescópica, Σ(⌊T(i+1)/n⌋ − ⌊Ti/n⌋) = ⌊T·n/n⌋ − ⌊0⌋ = T.
- **Sem sobreposição:** a sequência ⌊T·i/n⌋ é não decrescente, e cada intervalo começa onde o anterior termina.
- **Equilíbrio:** cada tamanho é ⌊T/n⌋ ou ⌈T/n⌉, pois a diferença de pisos consecutivos fica entre ⌊T/n⌋ e ⌈T/n⌉.
- Implementado em `desktop/src/qminer_cli.cpp` com aritmética de 64 bits (T·i não estoura). **Aplicar a mesma fórmula no `miner_jni.cpp`.**

## 4. Física do celular: calor e eficiência (por que menos threads pode render mais por watt)
- A potência dinâmica do CMOS é P ≈ C·V²·f. Quando o chip esquenta, o Android reduz a frequência f, e a tensão V cai junto. Assim a potência cai mais rápido que o desempenho, e **hashes por joule melhoram com frequência menor**.
- No Moto G54 (2×A78 + 6×A55), a hipótese a medir é: menos threads, só nos núcleos A78, dão mais H/J e não estrangulam. Ter 8 threads aquecidas pode dar menos H/s, por throttling.
- **Controle térmico com prova de estabilidade:** histerese já configurada no Mining Manager (pausa em 40 °C, volta em 38 °C).
  - Com faixa morta Δ = 2 °C e aquecimento máximo de r °C/s, o intervalo mínimo entre trocas é Δ/r.
  - Isso impede o liga-desliga rápido, que é provável com um único limiar.
  - Próximo passo: um controlador PI que ajusta o número de threads pela temperatura, mantendo a histerese como trava.

## 5. Estatística da mineração (para prometer só o que é certo)
- As shares chegam como um processo de Poisson com taxa λ = H / D (H = hashrate em H/s, D = dificuldade da share).
- Tempo médio por share: **D / H**. Probabilidade de nenhuma share em t segundos: **e^(−H·t/D)**.
- Exemplo com o valor medido (14 H/s) e D = 10.000: **≈ 714 s (12 min) por share**. Em 1 hora, P(nenhuma share) = e^(−5,04) ≈ 0,6%.
- Receita esperada por dia ≈ (H / hashrate da rede) × blocos por dia × recompensa por bloco, menos a taxa da pool. O hashrate da rede e o preço mudam: **buscar os valores na hora**, nunca fixar no código.
- **Lucro = receita − energia.** Energia = P(W) × horas × preço do kWh. Só declarar lucro com H, P e a receita recebida medidos (regra 15 do handoff).

## 6. Pool: qual modelo de pagamento cabe sem capital
- **PPS:** a pool paga cada share na hora e absorve a variância. Precisa de reserva da ordem de k·σ da receita (k = 3 para ~99,9%). Sem capital, quebra numa sequência de azar. **Não recomendado no começo.**
- **PPLNS:** paga proporcional às últimas N shares quando sai um bloco. O pagamento esperado de longo prazo é igual à fração de trabalho do minerador, e a pool não precisa de reserva. **Recomendado para começar.**
- Com hashrate pequeno, a pool própria pode levar meses para achar um bloco. O tempo esperado entre blocos é (hashrate da rede / hashrate da pool) × 2 min. Calcular com os dados atuais antes de prometer algo a mineradores.

## 7. Monitor (Cloudflare): alarme falso controlado
- Se uma checagem falha à toa com probabilidade p, exigir **2 falhas seguidas** baixa o alarme falso para p² (com p = 2%, cai de 2% para 0,04% por janela).
- O custo é atrasar o alerta em +30 min (no studio, +2 h). **APLICADO em 11/12** no Worker alexevs-monitor, com o KV "alexevs-monitor-estado": alerta único na 2ª falha seguida e aviso "voltou" na recuperação. Simulação de 8 rodadas OK; ao vivo, 8/8 checagens OK e KV respondendo.

## 8. Próximas medições (todas grátis)
1. No G54, quando o APK sair: benchmark light com 1, 2 e 4 threads e com JIT. Medir H/s, temperatura e consumo (`dumpsys battery`). Calcular H/J.
2. Comparar com o XMRig 6.27 no mesmo aparelho e nas mesmas condições: `xmrig --bench=1M` contra `qminer --bench` em modo light.
3. Em PC com ≥ 4 GiB livres: modo fast contra light (o ganho esperado é grande, mas **medir**).
4. Fazer a JNI rodar os vetores oficiais no app (botão "Autoteste") antes de qualquer benchmark.
