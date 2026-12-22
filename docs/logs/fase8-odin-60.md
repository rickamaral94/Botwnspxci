# Fase 8 Odin 60 — custo por draw e passes fixos (amaral.36)

Base: amaral.35 (fase7-odin-60, versionCode 76). Esta fase não liga nada
por padrão: ela instrumenta onde estão os ms fixos, põe duas otimizações
novas atrás de flag e mede tudo com a câmera fixa que a fase 7 provou
(ruído de 0,00–0,04 ms entre repetições). O que virar padrão depois
depende dos números desta coleta.

## Por que custo por draw agora

A coleta de escala da amaral.35 (câmera fixa, ~3100 draws, 163 passes,
2334 binds, ~15 MB de uploads por quadro) fechou as alavancas de escala:
sombras 75/50 sem ganho (−0,13/−0,15 ms), resolução 80% −2,46 ms e o
piso útil (70% pior que 80%). Base limpa de 21,96 ms de GPU; com 80%
caem para 19,50 ms e ainda faltam ~2,8 ms nesta cena (~4 ms em cena
densa) para os 16,67 ms dos 60 nativos. Abaixo de 80% o que resta é
custo que não escala com pixel: draws, passes, binds, uploads e a CPU
de gravação (render ~13,8 ms). É esse custo fixo que esta fase ataca —
primeiro medindo, depois otimizando atrás de flag.

## Instrumentação nova (sempre ligada, só contadores)

No vetor `[fase1-diag]` de cada janela da coleta, quatorze contadores
novos ao fim da lista:

- `set_hits`/`set_miss`: o cache de descriptor sets (4096 slots, por
  submissão) acertando ou escrevendo um set novo pelo driver.
- `desc_probe_hits`: hits que só a sondagem do `descprobe` achou.
- `cb_dedupe_hits`/`cb_dedupe_kb`: cópias de constant buffer evitadas
  pelo `cbdedupe` e o volume delas.
- `pass_empty`/`pass_1draw`/`pass_le4draw`: tamanhos dos passes — quanto
  do quadro são passes minúsculos pagando begin/end e store/load de tile.
- `cpu_draw_us`/`cpu_sets_us`/`cpu_vtx_us`/`cpu_tex_us`/`cpu_pre_us`/
  `cpu_submit_us`: tempo de CPU da thread de renderização por categoria
  (os `prof_*` que já existiam atrás de `LARECOMP_VK_PROF`), cronometrados
  só enquanto a coleta de draws grava. As proporções entre categorias
  comparam; a soma superestima a média de CPU render pelas próprias
  leituras de relógio, e o arquivo da coleta avisa isso.

A linha "per frame" de cada janela também passou a mostrar pipe_binds,
flushes, dispatches, submit e gpu_wait médios e os uploads quebrados por
fonte (cb/vertex/index/gmem/cbwin/texture/other) — já eram somados, só
não eram impressos.

## As flags novas (desligadas por padrão)

- **`descprobe`** (`LARECOMP_DESC_PROBE=1`): o cache de descriptor sets é
  direto-mapped; uma colisão expulsa o set vivo e o próximo draw igual
  paga uma escrita de set inteira pelo driver. Com a flag, a busca sonda
  até 4 slots (como o `gprobe` faz para guest copies) e escreve num slot
  livre quando há um, sem expulsar ninguém. Só lê slots da submissão
  atual; um set achado além da casa é desta submissão.
- **`cbdedupe`** (`LARECOMP_CB_DEDUPE=1`): constant buffers de jogo com
  conteúdo idêntico compartilham uma cópia snapshot dentro da submissão,
  chaveados pelo próprio conteúdo (hash + memcmp, até 2048 bytes, tabela
  de 512 com sondagem de 4). Muitos draws ligam as mesmas constantes de
  endereços guest diferentes, e cada cópia nova também faz o descriptor
  set ser novo. Chaveado por conteúdo, uma escrita do guest não deixa a
  cópia velha: conteúdo novo cai noutro slot.
- **`bind1`** é da fase 1 e só foi medido em rota (amaral.33, sem ganho
  conclusivo); entra nesta coleta para ter o número de câmera fixa.

Batching de draws consecutivos e fusão de passes ficaram fora de
propósito: o filtro de estado redundante já corta os binds repetidos, e
fundir draws/passes muda semântica (ordem, feedback, tile) sem a
instrumentação acima dizer primeiro onde o ms fixo está. Se `pass_1draw`
e `pass_le4draw` dominarem os 163 passes, a fusão vira a fase seguinte
com alvo medido; se `set_miss` dominar, é descritor; se `cpu_sets_us`
dominar, é gravação.

## A coleta de draws (12 janelas, 180 s)

Tela inicial > Arquivos > Desempenho > **Coleta de custo por draw: draws
+ passes (3 min)** > Iniciar. Condições: framegen desligado, modo 40/45,
Turnip 19.2, sistema da AYN em 120 Hz, câmera totalmente parada numa
cena densa, aparelho sem estar quente de outra sessão.

Sequência, janelas de 15 s (2 s de aquecimento fora do resumo):

1. base
2. descprobe
3. cbdedupe
4. bind1
5. efeitos desligados (Video > Effects: bloom, profundidade de campo,
   oclusão ambiente, luzes locais e raios de luz)
6. as três flags juntas
7. as três flags juntas
8. efeitos desligados
9. bind1
10. cbdedupe
11. descprobe
12. base

Mesmo desenho ida/volta das fases 6–7: cada condição ocupa duas janelas
com a mesma posição média, cancelando deriva linear de cena, clocks e
calor. As flags antigas (`fblarge`, `narrowbar`, `gprobe`, `postint`,
`tilesplit`, `storedc`, `sgsrcas`) ficam forçadas desligadas, o
`LARECOMP_AB` do ambiente é ignorado, os toggles de efeitos voltam ao que
eram no fim/parada e nada é salvo no ini. Portão dos 120 Hz igual ao das
outras coletas. O resumo agrupa cada condição contra a base com GPU bruta
e ajustada por draws (o método da fase 7), e o arquivo sai como
`..._amaral36_coleta-draws.txt`.

A condição "efeitos desligados" responde quanto os efeitos de pós
custam de verdade nesta cena — se for vários ms, desligar um efeito
específico vira decisão informada; se for troco, sai da fila. Cascata/
distância de sombra por draw não entrou: não há um ajuste existente para
alternar sem código novo no caminho das sombras, e a fase 7 já mostrou
que o custo das sombras não está na área do mapa.

## Preset de resolução interna 80%

Vídeo > Resolução interna ganhou a opção **80%** entre 75% e Igual à
tela (`resolution = 80%` no ini). Numa tela 1080p ela renderiza a cena
em 1536×864 — exatamente o tamanho que a coleta da amaral.35 mediu em
−2,46 ms — com o HUD em resolução cheia e upscale SGSR no fim. É opção,
não padrão: quem julga se o amolecimento compensa é o Ricardo olhando a
cena, e o padrão só muda com esse julgamento mais os números.

## Implementação e validação local

- `runtime/diag.c`/`diag.h`: quarto modo da máquina de coleta (draws),
  condições com máscara de flags + efeitos, aplicação/restauração dos
  toggles, resumo agrupado reaproveitando o ajuste por draws da escala,
  linha "per frame" completa. Os modos completa, focada e escala não
  mudam de comportamento, e as flags novas ficam forçadas desligadas
  neles para não vazarem por padrão ou ambiente.
- `runtime/nvn/vulkan/exec.c`: contadores novos no
  `vk_fase1_counters` (vetor de 26 para 40, `fb_large` ao fim), tamanhos
  de passe classificados no fim de cada passe, `descprobe` no cache de
  descriptor sets, `cbdedupe` no snapshot de constant buffers e os
  tempos por categoria cronometrados enquanto a coleta de draws grava
  (fora dela, `LARECOMP_VK_PROF` decide como antes).
- `runtime/settings.h`/`settings.c`, `runtime/nvn/output_scale.c`,
  `runtime/ui/menu.mm`, `runtime/nvn/vulkan/device.c`: o preset 80%
  (enum, ini, fração da tela, menu e rótulo do contexto).
- UI: botão em Arquivos > Desempenho, pt-BR, mesma linha de janela e
  mesmo parar-antes das outras coletas.
- Testes host: `test_collect_draw` em `tools/diag_tests/test_diag.c`
  roda a sequência inteira no relógio falso (ordem ida/volta, flags
  forçadas, efeitos desligados só na janela deles e restaurados ao fim,
  arquivo `_coleta-draws.txt`, 12 janelas e 6 condições no resumo);
  suíte do diag verde com ASan/UBSan em 22/12/2026 (o LeakSanitizer
  falha ao sair neste ambiente; com `detect_leaks=0` sai limpa).
  `tools/test_output_scale.c` ganhou o caso 80% (1872×864 de uma cena
  Igual à tela de 2340×1080, imagem final intacta), compilado com clang.
  Os testes python (`test_exec_caches`, `test_store_dontcare`,
  `test_feedback_snap_large`) também rodaram verdes.
- APK não compila localmente sem Java/NDK: a compilação e a assinatura
  são do workflow de release, como nas fases anteriores. `exec.c` e
  `launcher.mm`/`menu.mm` não foram compilados localmente (sem headers
  Vulkan/Java); a sintaxe de `diag.c` foi conferida com clang.
- Bump para amaral.36/versionCode 77 no snapshot.

## Limites e decisão

- Nada liga por padrão nesta fase, e nenhum ganho é prometido sem o
  número do Odin. Critério sugerido depois da coleta: só vira padrão a
  flag que comprar GPU ou CPU de render de verdade no agrupado ajustado,
  sem piora de 1% low explicada pela própria condição. `descprobe` e
  `cbdedupe` também precisam mostrar hits nos contadores — flag que não
  acerta nada não vira padrão por delta dentro do ruído.
- Os tempos por categoria incluem o custo de cronometrar; servem para
  ordenar onde o ms fixo está, não como orçamento absoluto.
- Se as três flags juntas não somarem os deltas separados, vale o
  número do conjunto, como narrowbar+storedc ensinaram.
