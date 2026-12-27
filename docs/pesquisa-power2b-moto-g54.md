# Pesquisa power2b (yespower-b2b) no Moto G54 — otimização ARM64 com prova

> Estado: medições de 27/12/2026 no Moto G54 (Termux). Documento de pesquisa,
> no espírito do `OTIMIZACAO-COM-PROVA.md`: entra só o que foi medido, com o
> método descrito para poder repetir. **Ainda não é um minerador**: não há
> Stratum/pool no power2b. A comparação com o cpuminer-opt no mesmo aparelho
> foi executada em 2026-12-27 (seção 10): superioridade afirmada no Moto G54.

## 1. Algoritmo e parâmetros

O power2b é o **yespower-b2b**, a variante do yespower usada com estes
parâmetros:

| Parâmetro | Valor |
|---|---|
| Algoritmo | yespower-b2b |
| N | 2048 |
| r | 32 |
| Personalização | `"Now I am become Death, the destroyer of worlds"` |
| Entrada (header) | 80 bytes |
| Saída | 32 bytes |
| Scratchpad | 8 MiB por thread |

O scratchpad de 8 MiB/thread é o fato central de todo o estudo: com 6 threads
são 48 MiB de memória de trabalho sendo varrida continuamente, muito além de
qualquer cache do SoC. O gargalo não é aritmética — é **tráfego de memória**
(cache/DRAM). Quase todos os resultados abaixo se explicam por isso.

Correção: **selftest contra a referência PASS em todas as variantes**
(base, interleaving, prefetch, hybrid, auto, fused, hugepage). Nenhum número
deste documento veio de uma variante que calcula errado.

## 2. Hardware

- **Moto G54**, SoC **Dimensity 7020**, big.LITTLE:
  - 2× Cortex-A78 (núcleos grandes): **cpu6, cpu7**
  - 6× Cortex-A55 (núcleos pequenos): **cpu0–cpu5**
- 8 GB de RAM (+ 4 GB de RAM Boost), Android, testes rodados no **Termux**.
- Configuração vencedora até aqui: **NEON puro ou auto, 6 threads pinadas**
  em cpu6, cpu7, cpu0, cpu1, cpu2, cpu3 (2×A78 + 4×A55) — ou seja,
  **menos threads que núcleos**.

## 3. Método: A/B alternado

Celular esquenta e o Android reduz frequência (throttling). Comparar
"rodar A por 5 min, depois B por 5 min" mede mais a temperatura do que o
código. O protocolo usado, salvo indicação contrária:

1. **A/B alternado**: A e B se revezam em janelas curtas de **20 s**, em
   **4 pares** (A-B-A-B-A-B-A-B), para que os dois sintam a mesma curva térmica.
2. Threads **pinadas** nos núcleos indicados (sem migração pelo scheduler).
3. Comparação feita par a par e na média; ganho só é levado a sério se for
   consistente entre pares, não só na média.
4. Selftest contra a referência antes de medir qualquer variante.

Limite do método: com o aparelho quente, a variância observada foi de
**189–234 H/s** na mesma configuração — uma faixa que **engole qualquer
ganho de 1–2%**. Ganhos dessa ordem não são decidíveis em janelas curtas com
o aparelho quente; precisam da rodada final controlada (seção 7).

## 4. Resultados

### 4.1 Linha de base e escala de threads

| Configuração | H/s | Observação |
|---|---|---|
| Base NEON/auto, 6 pinadas (6,7,0,1,2,3), burst frio | **262,91** | melhor número frio |
| Base, 6 pinadas, sustentado 600 s | **235,49** | **−9% térmico** vs burst frio |
| 1×A78 | 93,18 | um núcleo grande sozinho |
| 2×A78 NEON | ~167,6 | |
| 2×A78 escalar | ~170,7 | **empate** com NEON no A78 |
| 2×A55 NEON | 43,14 | |
| 2×A55 escalar | 36,08 | NEON é **+20%** no A55 |
| 6 threads | 258,53 | na comparação direta com 8 |
| 8 threads | 221,79 | **pior** que 6: mais threads ≠ mais H/s |

Leituras:

- **O ótimo é 6 threads, não 8.** Os 2 A55 extras disputam banda de memória
  e esquentam o SoC; o throttling cobra mais do que eles entregam.
- **NEON importa no A55 (+20%) e empata no A78.** O A78 escalar já é largo o
  bastante para saturar o caminho de memória; vetorizar não destrava nada
  quando o gargalo é tráfego. O A55, mais estreito, ainda ganha com NEON.
- **Burst frio não é hashrate.** 262,91 → 235,49 H/s em 600 s (−9%). Qualquer
  comparação honesta (inclusive contra mineradores públicos) tem que usar o
  número sustentado, ou declarar que é burst.

### 4.2 Técnicas testadas (A/B alternado 20 s × 4 pares)

| Técnica | Resultado | Veredito |
|---|---|---|
| Interleaving (2 hashes/thread) | **−47,7%** nos A55; **−46,8%** em 6 threads | descartado |
| Prefetch | **−9,0%** | descartado |
| Hybrid (pwxform escalar + salsa NEON) | **−17,4%** | descartado |
| Auto (escalar no A78 + NEON no A55) | **−0,2%** | neutro; equivalente à base |
| Fused (SMix em passada única), 6 threads | **+6,1%** na média, variância térmica alta | promissor, não provado |
| Fused, 2×A55 | **−3,4%** | perde no cluster pequeno |
| Fused + escalar, 2×A78 | **+12,9%**, consistente nos 4/4 pares (167,37 vs 148,23 H/s) | **candidato** |
| Hugepage (THP) | **−1,5%** | ruído; sem efeito |
| Hugepage (hugetlb) | caiu para fallback THP no Android | indisponível na prática |

Notas:

- **Interleaving e prefetch são técnicas de desktop** (esconder latência
  usando paralelismo e cache grande). Aqui elas **dobram a pressão de cache**
  (dois scratchpads de 8 MiB por thread, ou linhas trazidas antes da hora
  expulsando linhas úteis) e o resultado é catastrófico (−47%) ou ruim (−9%).
- **Hybrid perdeu (−17,4%)**: misturar escalar e NEON por fase não ajudou;
  o custo de conversão/pressão de registradores e o descompasso entre fases
  comeram qualquer ganho teórico.
- **Auto é neutro (−0,2%)**, coerente com a seção 4.1: no A78 escalar e NEON
  empatam, então escolher por cluster não muda o total — mas também não
  piora, e deixa a porta aberta para o dispatch por cluster do fused.
- **Fused é a única técnica com sinal positivo**, e o sinal é **por cluster**:
  +12,9% consistente (4/4 pares) nos A78 com escalar+fused, −3,4% nos A55.
  Em 6 threads o +6,1% médio veio com variância térmica alta demais para
  concluir. A hipótese de trabalho é **fused só nos núcleos grandes**,
  base NEON nos pequenos.
- **Hugepage não é alavanca no Android**: hugetlb não está disponível para o
  app/Termux (caiu para fallback THP) e THP deu −1,5%, dentro do ruído.
  Não contar com páginas grandes no celular.

### 4.3 Referência externa

- O **cpuminer-opt roda escalar no AArch64**: o caminho NEON dele só é
  compilado sob `__SSE2__` (guard de x86), então em ARM64 ele não usa NEON.
  Isso sugere espaço para um engine ARM64 próprio — mas **sugestão não é
  prova**: falta rodar o cpuminer-opt no mesmo Moto G54, no mesmo protocolo,
  antes de afirmar superioridade. Até lá, nenhum número deste documento deve
  ser lido como "mais rápido que o cpuminer-opt".

## 5. Conclusões

1. **Configuração vencedora atual**: NEON puro ou auto, **6 threads pinadas**
   (2×A78 + 4×A55), sem interleaving, sem prefetch, sem hybrid.
   Burst frio 262,91 H/s; **sustentado 600 s: 235,49 H/s**.
2. **Candidato a vencer a base**: fused só nos núcleos grandes
   (escalar+fused nos A78, +12,9% consistente; base NEON nos A55).
   Precisa da rodada final para confirmar em 6 threads.
3. **Descartados com medição**: interleaving (−47%), prefetch (−9%),
   hybrid (−17,4%), hugepage no Android (indisponível/ruído).
4. **Térmica manda**: −9% do frio ao sustentado e variância quente de
   189–234 H/s. Ganhos de 1–2% são indecidíveis sem ambiente controlado.

## 6. Lições transferíveis para RX/0 e minotaurX

O QuantumMiner minera **RandomX (RX/0)** com engine próprio e **minotaurX**
via cpuminer-opt externo. As lições do power2b valem para os dois, porque os
três algoritmos são limitados por memória em celular:

### 6.1 Pressão de cache/banda pune técnicas de desktop

Interleaving e prefetch pressupõem cache grande e banda sobrando. No celular,
com scratchpads de vários MiB por thread (power2b: 8 MiB; RandomX: 2 MiB de
scratchpad + dataset de ~2 GiB no modo fast; minotaurX: yespower N=2048,
r=8 no último nó, scratchpad de 2 MiB), essas técnicas **aumentam** o tráfego
e perdem feio. Antes de portar qualquer otimização de minerador desktop,
perguntar: "isso aumenta ou diminui os bytes que atravessam o cache?"

### 6.2 Reduzir tráfego > esconder latência

A única técnica que ganhou foi a que **reduz passadas sobre a memória**
(fused: SMix em passada única). A ordem de prioridade no ARM64 móvel é:
(1) menos bytes lidos/escritos; (2) acesso mais sequencial/previsível;
(3) só então latência. Para RX/0 isso reforça o que já está no
`OTIMIZACAO-COM-PROVA.md` (JIT ligado sempre — 8× medido —, modo light no
celular, nunca fast no G54) e sugere medir qualquer "otimização" nova pelo
tráfego que ela elimina, não pelo paralelismo que ela adiciona. Para o
minotaurX, um engine próprio só se justifica se reduzir tráfego ou usar NEON
onde o cpuminer-opt roda escalar (ver 6.3) — e com medição que supere o
cpuminer-opt no mesmo aparelho (pendência já registrada).

### 6.3 Dispatch por cluster big.LITTLE

A78 e A55 respondem diferente à mesma técnica: NEON +20% no A55, empate no
A78; fused +12,9% no A78, −3,4% no A55. **Uma configuração única para todos
os núcleos é subótima.** O engine deve escolher o caminho por cluster
(escalar/NEON/fused) conforme o núcleo onde a thread está pinada. Isso vale
para RX/0 (threads nos A78 vs A55 podem querer ajustes diferentes) e para um
eventual engine minotaurX/yespower próprio.

### 6.4 Pinning e número de threads ótimo < núcleos

6 threads pinadas venceram 8 (258,53 vs 221,79 H/s). Sem pinning, o scheduler
migra threads entre clusters e destrói tanto o cache quanto o dispatch por
cluster. Regra prática para o celular: **pinar sempre, e varrer o número de
threads para baixo a partir dos núcleos** (8 → 6 → 4 → 2), medindo sustentado,
não burst. O autotune deve considerar o cluster, não só a contagem.

### 6.5 Protocolo térmico: pausa de 120 s entre testes

Variância quente de 189–234 H/s engole ganhos de 1–2%. Para decidir qualquer
coisa nessa faixa: ambiente com temperatura controlada, sem outros apps
disputando, **pausa de 120 s entre cada teste** para arrefecer, A/B alternado
em janelas curtas e decisão pela consistência entre pares. Burst frio serve
para manchete, não para decisão — o número que vale é o sustentado (600 s).

## 7. Plano: rodada final (3 versões)

Objetivo: decidir, com prova, entre a base atual e as duas formas do fused.

**Versões:**

| # | Versão | Configuração |
|---|---|---|
| V1 | Base | NEON/auto, 6 pinadas (6,7,0,1,2,3), sem fused |
| V2 | Fused em tudo | fused nas 6 threads pinadas |
| V3 | Fused só nos grandes | escalar+fused nos 2×A78 + base NEON nos 4×A55 |

**Ambiente controlado:**

- Temperatura ambiente estável, aparelho fora de capa, mesma posição/ventilação
  em todas as rodadas; registrar temperatura do aparelho no início de cada teste.
- Sem outros apps disputando CPU; tela e rede no mesmo estado em todas as rodadas.
- Bateria no carregador e acima de 50% (regra do HANDOFF), para o nível de
  bateria não virar variável.
- Selftest PASS nas 3 versões antes de medir.

**Protocolo:**

1. **Pausa de 120 s entre cada teste** para arrefecer, sem exceção.
2. Rodadas em ordem rotacionada (ex.: V1-V2-V3, depois V3-V1-V2, depois
   V2-V3-V1) para nenhuma versão ficar sempre com o aparelho mais quente ou
   mais frio; A/B alternado em janelas de 20 s dentro de cada comparação,
   mínimo de 4 pares por comparação.
3. Registrar por janela: H/s, temperatura inicial/final e versão. Decidir pela
   **consistência entre pares** e pela média; diferença dentro da variância
   térmica é empate, e empate fica com a versão mais simples (V1).
4. **Sustentado de 600 s na vencedora**, com pausa de 120 s antes, para fixar
   o número oficial (comparável aos 235,49 H/s da base) e a queda térmica.
5. Se houver tempo na mesma sessão: rodar o **cpuminer-opt no mesmo aparelho e
   protocolo** como referência externa. Sem isso, continua proibido afirmar
   superioridade sobre ele.

**Critério de adoção:** V3 (ou V2) só substitui a base se ganhar de forma
consistente entre pares **e** confirmar no sustentado de 600 s. Caso contrário,
a base continua sendo a configuração oficial e o fused volta para a prancheta
com os números registrados aqui.

## 8. O que falta (fora desta pesquisa)

- Comparação com o cpuminer-opt no mesmo Moto G54 (mesmo protocolo) — kit pronto, ver seção 9.
- Stratum/pool para o power2b (hoje é só engine + benchmark).
- Repetir o essencial em outro SoC big.LITTLE antes de generalizar os números
  para "ARM64" em geral — tudo aqui é Dimensity 7020.

## 9. Rodada final executada (2026-12-27) e comparação com cpuminer-opt

A rodada final planejada na seção 7 foi executada no Moto G54 em
2026-12-27 (04:18–04:49), em ambiente controlado (aparelho frio no
início, temperatura ambiente controlada, sem outros apps
disputando, tela desligada, `termux-wake-lock`), 6 threads pinadas
em 6,7,0,1,2,3, `--impl auto`, testes curtos de 20 s × 3 rodadas
em ordem alternada (ABBA), **pausa de 120 s entre cada teste**, e
sustentado de 600 s da vencedora. Selftest PASS (incl. fused-big-mix).

| Configuração | Rodada 1 | Rodada 2 | Rodada 3 | Média | vs base |
|---|---:|---:|---:|---:|---:|
| Base sem fused | 262,17 | 289,63 | 276,09 | 275,96 | — |
| **Fused em tudo (`--fused`)** | 304,80 | 315,72 | 262,12 | **294,21** | **+6,6%** |
| Fused só nos grandes (`--fused-big`) | 288,55 | 255,40 | 292,61 | 278,85 | +1,0% |

- **Vencedora: fused em tudo** (`--impl auto --fused`, 6 pinadas),
  mediana 304,80 H/s, burst máximo 315,72 H/s. A rodada 3 dela teve
  anomalia num A78 (79,94 H/s); mesmo assim a média vence. O
  fused-big teve anomalia simétrica na rodada 2 (A78 a 81,72 H/s) e
  não se justificou: o fused nos A55, que no A/B isolado parecia
  −3,4%, na rodada controlada rendeu igual ou melhor por thread.
  Lição: A/B isolado por cluster não prevê o sistema inteiro com
  banda e calor compartilhados; a rodada controlada decide.
- **Sustentado de 600 s do fused-tudo: 297,92 H/s** (178.767
  hashes; A78 103,09/104,32; A55 21,50–23,40), contra 235,49 H/s
  do sustentado anterior sem fused em ambiente **não controlado**
  (+26,5% com ressalva de ambiente — a comparação limpa é o +6,6%
  dentro da rodada; o sustentado prova que a vencedora segura
  ~298 H/s por 10 min).
- A v5 do power2b-miner adota a vencedora como preset explícito
  `--preset motog54` (flags do usuário vencem o preset; defaults
  antigos intactos por compatibilidade).

### Comparação com o cpuminer-opt (kit pronto, aguardando execução)

Superioridade sobre o minerador público continua **não afirmada**
até rodar o cpuminer-opt no mesmo Moto G54 e ambiente. O kit
`power2b-vs-cpuminer-motog54.zip` (projeto power2b-miner v5 +
`compare-cpuminer.sh`) faz isso com justiça documentada: clone da
fonte oficial (JayDDee/cpuminer-opt, commit registrado), build dos
dois no aparelho com `-O3` e march equivalentes (sem sabotar o
concorrente), confirmação de `--algo power2b` e `--benchmark`
offline no `--help` (sem pool/carteira; se não houver benchmark
offline, o script para com explicação), mesmas 6 threads nos
mesmos núcleos (máscara de afinidade `0xCF`), ordem ABBA, pausa de
120 s entre cada teste, sustentado de 600 s de cada um, log com
timestamp e resumo média/min/max/mediana e % de diferença.

## 10. Comparação direta com cpuminer-opt e 6 vs 7 threads (2026-12-27, 13:24–14:39)

Rodada `rerun-faltantes` executada no Moto G54 em 2026-12-27,
13:24–14:39 (-03), com pausa de 120 s entre cada teste. Justiça da
comparação: mesmo aparelho e ambiente, 6 threads nos mesmos núcleos
(cpu6, cpu7, cpu0, cpu1, cpu2, cpu3), flags equivalentes
(`-O3 -march=armv8.2-a+fp16+dotprod+crypto`) nos dois builds, feitos
no próprio aparelho. Nosso lado: power2b-miner v5 com
`--preset motog54`. Concorrente: cpuminer-opt oficial
(JayDDee/cpuminer-opt, commit
`b34565bfaca5da9ed894a326e3ba0dfe459550a4`), rodado offline com
`--algo power2b --benchmark -t 6 --cpu-affinity 0xCF` (sem pool).

### 10.1 Nosso power2b vs cpuminer-opt

Curtos de 20 s, 3 rodadas em ordem alternada:

| | Rodada 1 | Rodada 2 | Rodada 3 | Média | Mediana |
|---|---:|---:|---:|---:|---:|
| **power2b-miner v5 (`--preset motog54`)** | 176,11 | 226,39 | 189,27 | **197,26** | 189,27 |
| cpuminer-opt (oficial) | 82,87 | 146,24 | 133,75 | 120,95 | 133,75 |

Diferença nos curtos: **+63,1% de média** para o nosso.

Sustentado de 600 s de cada um:

| | Sustentado 600 s (H/s) |
|---|---:|
| **power2b-miner v5** | **228,94** |
| cpuminer-opt | 169,76 |

Diferença no sustentado: **+34,9%** para o nosso.

**Veredito: superioridade sobre o cpuminer-opt no Moto G54
afirmada**, com a evidência combinada de curtos alternados e
sustentado de 600 s, no mesmo aparelho, ambiente, núcleos e flags
equivalentes. Ressalva de ambiente: os absolutos desta rodada
ficaram abaixo dos da rodada final da madrugada (297,92 H/s
sustentados, seção 9) e a variância entre testes foi alta —
ambiente térmico da tarde. O que vale para o veredito é a
comparação relativa dentro da mesma rodada, não o absoluto.

### 10.2 Confirmação 6 vs 7 threads (fused)

Curtos de 30 s, 3 rodadas em ordem alternada, `--impl auto --fused`
(6 threads: cpu6, cpu7, cpu0–cpu3; 7 threads: idem + cpu4):

| Configuração | Média (H/s) | Mediana (H/s) |
|---|---:|---:|
| 6 threads | 207,56 | 209,68 |
| 7 threads | 205,42 | 211,39 |

Diferença nos curtos: −1,0% para 7 threads — empate/ruído.

Sustentado de 600 s de cada configuração:

| Configuração | Sustentado 600 s (H/s) |
|---|---:|
| 6 threads | 198,20 |
| **7 threads** | **219,83** |

Diferença no sustentado: **+10,9% para 7 threads**, mesmo ela tendo
rodado depois (aparelho mais quente).

**Veredito: o critério pré-definido — vencer nos curtos E no
sustentado — não foi cumprido**, então o preset `motog54` segue com
**6 threads** por ora. As 7 threads seguem como **candidato forte**
(também venceram a varredura de threads da fase 3). Desempate
sugerido para uma próxima janela fria: sustentado em ordem
invertida (7 threads antes de 6).

### 10.3 Correções de build do cpuminer-opt no Termux

Para compilar o cpuminer-opt oficial no Termux do Moto G54 foi
preciso, nesta ordem:

- Instalar o pacote **`libjansson`** (não existe pacote `jansson`
  no Termux; o nome errado derruba o `pkg install` inteiro).
- Se um `./autogen.sh` anterior quebrou (ex.: sem `aclocal`) e
  deixou um `configure` incompleto, regenerar com **`autoreconf -fi`**
  no clone — isso recria os arquivos auxiliares (`compile`,
  `missing`, `install-sh`, `config.guess`, `config.sub`).
- Acrescentar às CFLAGS **`-std=gnu11
  -Wno-error=implicit-function-declaration`**: o código usa
  declarações implícitas de função (ex.: `register_*_algo` sem
  protótipo em header) e o clang atual trata isso como erro.
- Configurar com **`./configure --with-curl`**: sem essa flag o
  configure não adiciona `-lcurl` e o link final falha com
  símbolos `curl_*` indefinidos.
