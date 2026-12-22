# Fase 6 Odin 60 — coleta focada narrowbar/storedc (amaral.34)

Base: amaral.33 (fase5-odin-60, versionCode 74). Esta fase não liga nenhuma
flag por padrão; ela só prepara a medição que decide se `narrowbar` e
`storedc` merecem virar padrão.

## Leitura do log da amaral.33

Log `coletas-odin/2026-12-21_2221_amaral33_3870a0fd.txt` (commit `5e7ba22`):
coleta automática completa, portão em 120 Hz, 26/26 janelas em 420 s,
framegen desligado em 40/45, **39,63 quadros reais/s** e GPU média de
**23,23 ms/quadro**. Os 40 nativos estão de pé; para 60 nativos ainda
faltam ~6,6 ms de GPU sobre essa média (orçamento de 16,67 ms).

Deltas de GPU de cada B contra a média dos dois A vizinhos:

| Flag | Delta GPU | Leitura |
|---|---:|---|
| `fblarge` | +3,95 ms | 24 cópias/quadro; confirma manter desligado no Adreno 740 |
| `narrowbar` | −1,38 ms | promissor, mas 1% low 27,3 contra 38,6/38,3 nos A |
| `bind1` | −0,25 ms | sem ganho de CPU que se sustente |
| `gprobe` | +1,93 ms | pior nessa rota |
| `postint` | +0,37 ms | sem ganho |
| `tilesplit` | +0,49 ms | sem ganho |
| `storedc` | −0,83 ms | promissor |
| `sgsrcas` | +3,04 ms | pior nessa rota |

A cena variou entre janelas (draws/quadro diferentes entre lados), então
`narrowbar` e `storedc` são promissores, não provados. A queda do 1% low no
B do `narrowbar`, com a média de GPU melhor, pode ser um hitch da rota; o
resumo antigo não registrava os piores quadros para separar isso.

## A coleta focada (8 janelas, 240 s)

Tela inicial > Arquivos > Desempenho > **Coleta A/B focada: narrowbar +
storedc (4 min)** > Iniciar. Condições: framegen desligado, modo 40/45,
Turnip 19.2, sistema da AYN em 120 Hz, aparelho sem estar quente de outra
sessão, mesma rota densa o tempo todo, sem menus.

Sequência, janelas de 30 s (2 s de aquecimento fora do resumo, 28 s úteis
contra 13 s na coleta completa):

1. desligado
2. `narrowbar`
3. `storedc`
4. `narrowbar+storedc`
5. `narrowbar+storedc`
6. `storedc`
7. `narrowbar`
8. desligado

O bloco reverso faz cada condição ocupar duas janelas com a mesma posição
média na sequência (4,5 de 8), cancelando em primeira ordem a deriva linear
de cena, clocks e calor entre condições. As outras flags da coleta completa
(`fblarge`, `bind1`, `gprobe`, `postint`, `tilesplit`, `sgsrcas`) ficam
forçadas desligadas durante a coleta focada, o `LARECOMP_AB` do ambiente é
ignorado, e nenhum padrão muda fora dela. O portão dos 120 Hz é o mesmo da
fase 4: em 40/45 com a tela abaixo de 90 Hz, aborta com o motivo no log.

## O resumo novo

Além da linha por janela de sempre (quadros reais/s, 1% low, GPU média/p50,
CPU main/render, draws/passes/binds/uploads por quadro e delta
`[fase1-diag]`), cada janela ganha:

- `hitches`: p95/p99/máximo do tempo de quadro, contagem acima de 33,3 ms e
  de 50 ms, e os cinco piores quadros com instante na gravação (`t+`), tempo
  de quadro, GPU, CPU main/render, draws, passes, espera de GPU e uploads —
  para separar cena pesada de GPU de stall de CPU/espera.
- O CSV de quadros reais ganha as colunas `window` e `t_ms`.

No fim, a coleta focada agrupa as duas janelas de cada condição
(desligado, `narrowbar`, `storedc`, ambos) com delta de quadros/s, 1% low e
GPU média contra o desligado, e draws/passes médios para julgar se a cena
foi comparável. O arquivo único sai como
`AAAA-MM-DD_HHMM_amaral34_coleta-focada.txt`, junto ao log.

## Implementação e validação local

- `runtime/diag.c`/`diag.h`: segundo modo da máquina de coleta existente
  (máscara de condição por janela), resumo com hitches/piores quadros e
  agrupamento por condição; `RfRow` ganha `t_ms`.
- UI: botão na tela inicial (Arquivos > Desempenho), pt-BR, mesma linha de
  janela no canto e mesmo parar-antes da coleta completa.
- Teste host: `test_collect_focus` em `tools/diag_tests/test_diag.c` roda a
  sequência inteira no relógio falso (ordem ida e volta, outras flags
  forçadas desligadas, hitch injetado na linha de piores quadros, 8 janelas,
  4 condições agrupadas, arquivo focado). Suíte do diag verde com
  ASan/UBSan em 21/12/2026.
- Bump para amaral.34/versionCode 75 no snapshot; mesma assinatura no
  workflow de release, como nas fases anteriores.

## Limites e decisão

- Uma coleta focada ainda é uma rota só: se os draws/passes agrupados
  divergirem muito entre condições, ou se um hitch isolado dominar o 1%
  low de uma condição, repetir a rota antes de decidir.
- Critério sugerido para ligar por padrão: ganho de GPU repetido nas duas
  janelas da condição e no agrupado, sem piora de 1% low explicada pela
  própria flag e sem glitch visual anotado na rota. O combinado precisa
  confirmar que os ganhos somam (ou pelo menos não se anulam).
- Mesmo confirmando os dois, o corte esperado (~2,2 ms somando os deltas da
  amaral.33) não fecha os ~6,6 ms para 60 nativos; fusão de passes/leitura
  local no G-buffer continua sendo a frente principal depois desta medição.
