# Fase 4 Odin 60 — coleta automática de A/B no aparelho

Base: amaral.31 (fase3-odin-60). Motivo: o roteiro manual da amaral.31
(baseline, `fblarge`, flags das fases 1/2 uma por vez, baseline repetida)
exigia trocar `LARECOMP_AB` entre sessões e anotar glitch por flag. Agora o
app roda a sequência sozinho: o jogador aperta um botão e joga a rota.

## Como usar (3 passos)

1. Tela inicial > Arquivos > Desempenho > **Coleta automática A/B (7 min)** >
   Iniciar. Condições de sempre: framegen desligado, modo 40/45, Turnip 19.2,
   sistema da AYN em 120 Hz, aparelho sem estar quente de outra sessão.
2. Entrar no jogo e jogar o mesmo trecho denso o tempo todo (7 min). A linha
   no canto mostra a janela atual (`janela 7/26 narrowbar B (on), 9 s` no log;
   na tela, o rótulo da janela). Olhar terreno/água/cabelo nas janelas B e
   anotar qualquer glitch com o nome da flag da janela.
3. No fim, compartilhar o arquivo de coleta único que o app grava junto ao
   log — `AAAA-MM-DD_HHMM_amaralNN_coleta-ab.txt`, no padrão de
   `coletas-odin/` — e subir para `docs/logs/coletas-odin/`. Nada sai do
   aparelho sozinho; quem envia é o jogador. Para parar antes: tela inicial >
   Desempenho > Parar a coleta (o relatório sai com as janelas concluídas).

## A sequência (26 janelas, 420 s de jogo)

- Baseline 30 s (nenhuma flag forçada; o padrão do app).
- Para cada flag, A/B/A de 15 s: `fblarge`, `narrowbar`, `bind1`, `gprobe`,
  `postint`, `tilesplit`, `storedc`, `sgsrcas`. No B a flag liga; nos A e em
  todas as outras janelas as oito ficam forçadas desligadas (o `LARECOMP_AB`
  do ambiente é ignorado durante a coleta), para cada lado medir só a sua flag.
- Baseline final 30 s (desconta térmica comparando com a primeira).
- Os primeiros 2 s de cada janela são aquecimento: marcados no log e fora do
  resumo, para a transição da troca não contaminar o lado.
- Sombras ficam fora (trocar a resolução realoca o alvo): sessão separada,
  registro manual, como no roteiro.

## Portão dos 120 Hz

Antes de gravar, depois dos 5 s de jogo fora dos menus, a coleta registra a
taxa real da tela e o modo de taxa. No modo 40/45 com a tela abaixo de 90 Hz
ela **aborta** com o motivo na tela e no log (`[collect] ABORT ...`): com
60 Hz o pacing trava em 30 e qualquer A/B coletado assim fica contaminado
(baseline da amaral.30). Nesse caso, mandar esse log — é a evidência de que
a escalada da fase 3 não pegou.

## O arquivo de coleta

Resumo por janela, do quadro real marcado com a sua janela: quadros reais/s,
1% low, GPU média/p50, CPU main e render média/p95, contadores por quadro
(draws, passes, binds, cópias de feedback, uploads) e o delta dos contadores
`[fase1-diag]` na janela (snapshot cumulativo nas fronteiras, incluindo
`fb_large`). O mesmo resumo vai para o log e para o relatório de desempenho;
os marcadores `[collect] window N/26 START/END <flag> <lado>` ficam no log
para cruzar com qualquer glitch anotado.

## Implementação

- `runtime/diag.c`: máquina de estados sobre a medição existente (janelas em
  agenda absoluta, sem deriva contra o fim da gravação), portão, marcação de
  janela/lado/aquecimento por quadro real, resumo e arquivo. `RF_MAX`/`FMAX`
  subiram para caber 420 s.
- `runtime/nvn/vulkan/exec.c`: `vk_ab` consulta a sequência antes do
  `LARECOMP_AB` do ambiente; `AB()` pergunta sempre enquanto a coleta grava
  (uma leitura volátil, como `g_diag_armed`). Contadores `[fase1-diag]` como
  totais cumulativos (`vk_fase1_counters`) para snapshot por janela.
- UI: botão iniciar/parar na tela inicial (Arquivos > Desempenho), janela
  atual na linha discreta do canto, pt-BR. Desligado por padrão; sem coleta
  pedida, comportamento normal intacto.
- Teste host: `test_collect` em `tools/diag_tests/test_diag.c` roda a
  sequência inteira no relógio falso (26 janelas, lados forçados, arquivo
  com resumo). Suíte do diag verde. APK compila no CI/NDK, como nas fases
  anteriores; sem release nesta fase.

## Limites

- A rota é do jogador: se ele parar, abrir menu ou mudar de área no meio de
  uma janela, aquela janela mede isso (quadros fora de gameplay ficam fora do
  resumo, mas janela curta de jogo aparece com poucos quadros).
- 15 s por lado com 2 s de aquecimento: lados de ~13 s úteis. Diferença
  menor que o ruído térmico/clock entre janelas vizinhas não se prova numa
  coleta só; o A/B/A e as baselines das pontas são o controle.
- O portão só aborta no modo 40/45; em outros modos registra a taxa e segue.
