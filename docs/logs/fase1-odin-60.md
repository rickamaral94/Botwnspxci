# Fase 1 Odin — 60 nativos (branch fase1-odin-60)

Base: amaral.28 (`60ddb01`). Driver de referência dos A/B: **Turnip 19.2
(pré-release publicada no Amaral-Adreno-Tools)**. Nada aqui muda o padrão:
cada item novo é flag/A-B, off por padrão, exceto contadores e o dedupe.

## Itens

0. **Contadores** — linha `[fase1-diag]` no log de stats: motivo dos binds
   (layout/sets/offs_v/offs_f/offs_both/ndyn/first), `bind_partial`,
   `narrow_barriers`, colisões do guest_copy (+ MB recopiados, `active_full`,
   `probe_hits`) e anexos por passe (color/depth/load/clear/store).
1. **guest_copy com sondagem linear** — `LARECOMP_GCOPY_PROBE=1` ou
   `LARECOMP_AB=<n>:gprobe`. Correções sempre ligadas: `tracked` zerado na
   invalidação (segunda escrita na mesma submissão invalida de novo) e cópia
   sem rastreio não entra no cache quando a lista de invalidação enche.
2. **copy_dedupe 8 entradas/slot** (sempre) e **bind parcial por set** —
   `LARECOMP_BIND_ONE=1` ou `LARECOMP_AB=<n>:bind1`, mesmo layout só.
3. **Barreira de início de passe estreita no destino** —
   `LARECOMP_NARROW_BARRIER=1` ou `LARECOMP_AB=<n>:narrowbar`; gate
   Turnip + Adreno 7xx + synchronization2 + dynamic rendering. Origem
   continua ALL_COMMANDS/MEMORY_WRITE; conteúdo/layout/load-store intactos.
4. **Store DONT_CARE: não implementado.** Condicionado ao contador do
   item 0 mostrar volume de anexos load/store no aparelho.

Fora: LRZ e layouts ótimos (ganho ~0, já medido/arquivado); modo Nativo
(medido mais lento que o recompilado).

## Protocolo no Portal

1. Teto real primeiro: framegen desligado, taxa 40/45 conferindo 120 Hz
   no log, "Medir desempenho (60 s)" em área densa, mesma rota/save/driver
   (Turnip 19.2 pré-release). Registrar reais/s, GPU média+p50, CPU
   main/render média+p95, 1% low e a linha `[fase1-diag]`.
2. Um A/B por vez, A/B/A na mesma sessão:
   `LARECOMP_AB=300:gprobe`, depois `300:bind1`, depois `300:narrowbar`.
   Olhar água, cabelo, terreno, pernas do Link, menu/UI e sombras.
3. Coletar os logs da sessão (com `[fase1-diag]` e `[guest-copy-diag]`)
   em `docs/logs/coletas-odin/` como nas coletas anteriores.

## Fase 2 (depois dos números)

Bytes/px do G-buffer, splits cientes de tile, pós em resolução interna,
sombras escaláveis, push constants se os contadores mandarem, e o item 4
se o volume de anexos justificar.
