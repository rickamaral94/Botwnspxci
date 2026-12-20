# Fase 2 Odin — 60 nativos (branch fase2-odin-60)

Base: fase1-odin-60 (amaral.29, versionCode 70). Driver de referência dos
A/B: **Turnip 19.2 (pré-release publicada no Amaral-Adreno-Tools)**. Nada
aqui muda o padrão, exceto a opção nova de menu (100% = como antes): cada
item é flag/A-B, off por padrão. Pronta para virar amaral.30 quando o
Ricardo pedir o bump e disparar o workflow de release.

## Itens

1. **Pós na resolução interna** — o FXAA do present rodava na imagem
   final 1920x1080 (~0,55 ms nas coletas do Odin) embora a cena seja
   1600x900. Com `LARECOMP_POST_INTERNAL=1` ou `LARECOMP_AB=<n>:postint`,
   o `scene_upscale` aplica o FXAA na cena no tamanho dela, antes do
   SGSR/FSR, e o present pula o FXAA daquele quadro. O HUD não recebe AA
   (texto mais nítido). SMAA mantém o caminho antigo.
2. **Sombras escaláveis** — menu Video > Shadow resolution
   (100/75/50/25%, padrão 100) ou `LARECOMP_SHADOW_SCALE=<percent>`. As
   cascatas do sol (depth quadrado em array, 896x896x3) entram no grupo
   `RS_SHADOW` e são alocadas menores; amostragem normalizada e viewport
   do passe escalado, então só a borda da sombra amolece. Trocar no menu
   realoca na hora.
3. **Bytes/px do G-buffer** — sem FP16 evitável: os formatos são do jogo,
   mapeados 1:1, e rebaixar mudaria a semântica guest. O buraco restante
   é imagem de cor sem a flag COMPRESSIBLE que vira attachment: MUTABLE
   sem lista de formatos, sem UBWC no Turnip. Agora contado e logado
   (`rt_mutable_nolist` e `rt_view_fallbacks` na linha `[fase1-diag]`);
   `LARECOMP_RT_FIXED_ALL=1` também fixa essas, só Turnip + Adreno 7xx.
   Se o contador der zero no Odin, o item está encerrado. Fusão
   same-pixel via local-read: o fb_loop já mediu sem ganho no Odin e fica
   desligado; input attachment em dynamic rendering fica para depois dos
   números (precisa de usage novo + índices + checagens same-pixel).
4. **Split ciente de tile** — o passe do G-buffer (~3250 draws) era
   cortado a cada 3 ms de tradução, cada corte guardando e recarregando
   os tiles. Com `LARECOMP_TILE_SPLIT=1` ou `LARECOMP_AB=<n>:tilesplit`,
   passe MRT+depth sem feedback ganha um intervalo a mais para chegar na
   própria fronteira (mesma política do Mali), só Turnip + Adreno 7xx.
   Contadores `tile_defer`/`tile_mrt_splits` no `[fase1-diag]`. O custo
   trocado é a GPU começar mais tarde no passe; o A/B decide.
5. **Store DONT_CARE com prova intra-lista** — varredura da lista de
   comandos: o attachment é desvinculado, nada que possa lê-lo roda (sem
   draw/dispatch/cópia/downsample/resolve), ele é revinculado e limpo por
   inteiro antes de qualquer draw. Aí o que o passe guarda nunca é lido.
   `LARECOMP_STORE_DONTCARE=1` ou `LARECOMP_AB=<n>:storedc`, gate Turnip
   + Adreno 7xx, off por padrão. Excluídos: write-back, apresentado,
   multisample, view de nível/camada e passes com alias. Split dentro do
   passe é suprimido (o passe reaberto carregaria os tiles descartados).
   Limitação conhecida: o scissor do clear não é rastreado — clear com
   scissor parcial tornaria a prova errada, por isso o A/B olha a imagem.
   Contadores `store_dc=aplicados/candidatos` no `[fase1-diag]`. Teste
   host da prova: `tools/test_store_dontcare.py`.

Fora: push constants para CB pequeno — sem os contadores da fase 1 no
aparelho (motivo dos binds), não há evidência de que o CB pequeno domine;
fica preparado no plano, decide depois da coleta.

## Testes no host

`tools/run_host_tests.sh`: 6 passaram (diag, exec_caches, queue_thread,
lrz_track, fullscreen_narrow, gamebuild_hot) mais os novos
store_dontcare e mali_tile_split; as mesmas 3 falhas pré-existentes de
ambiente da fase 1 (lsfg_extract, tex_hash/ThreadSanitizer, romfs_build
sem o commit no clone). O APK compila no NDK/CI, não aqui.

## Protocolo no Portal

1. Build da branch, Turnip 19.2 pré-release, framegen desligado, taxa
   40/45 conferindo 120 Hz no log. Teto real primeiro: "Medir
   desempenho (60 s)" em área densa, mesma rota/save/driver. Anotar
   reais/s, GPU média+p50, CPU main/render média+p95, 1% low e a linha
   `[fase1-diag]` (agora com rt_mutable_nolist, tile_* e store_dc).
2. Um A/B por vez, A/B/A na mesma sessão, 300 quadros por trecho:
   `postint`, `tilesplit`, `storedc` e as flags da fase 1 (`gprobe`,
   `bind1`, `narrowbar`). Shadow resolution pelo menu: 100 → 50 → 100 na
   mesma cena. `LARECOMP_RT_FIXED_ALL=1` é de sessão (a imagem já nasce
   assim): comparar sessões com o contador zerado e
   `rt_view_fallbacks=0`.
3. Olhar: água, cabelo, terreno e decalques, pernas do Link, menu/UI,
   texto do HUD (postint), bordas de sombra (shadow_scale) e qualquer
   artefato de tile (tilesplit/storedc).
4. Coletar os logs em `docs/logs/coletas-odin/` como nas coletas
   anteriores. É essa coleta que decide: push constants, input
   attachment, e quais flags viram padrão.

## Itens 6 e 7 (mesma branch, pedidos depois)

6. **Upscaler temporal / espacial** — temporal estilo DLSS/FSR2 não é
   viável com o que existe: não há motion vectors por objeto (o flow do
   LSFG vive dentro dos shaders do Lossless e o jogo não escreve velocity
   buffer), e acumulação sem reprojeção vira ghosting. Jitter de câmera
   sem vetores não resolve. O que faltava no espacial era sharpening
   depois do SGSR 1 (o FSR 1 tem EASU+RCAS, o SGSR 1 não tinha RCAS):
   `LARECOMP_SGSR_RCAS=1` ou `LARECOMP_AB=<n>:sgsrcas` adiciona o RCAS
   reusando shader e slots, na cena e no present. Custo estimado: um
   passe fullscreen a 1080p, na casa do FXAA medido (~0,55 ms) ou menos.
   HUD continua fora (postint) e a máscara do framegen segue separando o
   texto da interpolação. Para um temporal de verdade faltaria: velocity
   buffer gerado pelo tradutor (reprojeção por objeto a partir das
   matrizes dos draws) ou flow óptico próprio exposto - projeto à parte.
7. **Pack de texturas HD estilo PCSX2/Dolphin** — o que já existia era
   mod de arquivos do jogo (BCML) e edição de texturas conhecidas na
   subida (texpatch, prompts de botão), não troca por hash. Protótipo
   atrás de `LARECOMP_TEXPACK=<pasta>`: textura amostrada 2D é logada por
   hash de conteúdo na primeira subida (`[texpack] hash=...`), e um
   `<hash>.rgba` na pasta (u32 largura, u32 altura, RGBA8;
   `tools/texpack_convert.py` gera de um PNG) é subido no lugar, numa
   imagem recriada no tamanho da troca. Sem render targets, depth, arrays
   ou multisample; um nível só por ora (sem mips gerados, minificação
   pode cintilar). Orçamento prático no Portal (12 GB): RGBA8 2048 com
   um nível = 16 MB por textura, 4096 = 64 MB - pack de dezenas de
   texturas 2K cabe, 4K em tudo não. Priorizar terreno, Link e NPCs
   próximos; o resto fica no original. Pack derivado do jogo não vai
   para o repo: só o mecanismo e a ferramenta local.

Protocolo dos itens 6/7: A/B `sgsrcas` como os outros; texpack com um
pack pequeno (5-10 texturas 2K), conferir no log as linhas `[texpack]`,
memória e stutter na primeira subida de cada troca.

## Item 8 (cópias de feedback, depois do baseline da amaral.30)

Baseline no Portal (60 s, framegen desligado, nenhuma flag da fase 1/2):
GPU 25,76 ms/quadro contra 21,7–23,4 ms nas coletas anteriores, com
~23 cópias de feedback/quadro custando ~3,4 ms. A origem é o
`LARECOMP_FEEDBACK_SNAP_LARGE`, que entrou na amaral.28 com o merge do
upstream 0.8.2 (commit `107ddaa`, port do TOTK, "Turnip feedback
snap") ligado por padrão em todo Turnip: draw grande (≥256
vértices/índices) que escreve profundidade e amostra um alvo de cor que
também escreve lê uma cópia fresca do alvo inteiro (`fresh` em
`resolve_feedback`, sem reuso de snapshot), até 8 draws/quadro — com
2–3 alvos por draw, as ~23 cópias. Nenhuma evidência no BOTW foi
registrada para ele; no Odin (Adreno 740) o caminho que ele substitui,
ler o alvo no lugar com quebra de passe, é o provado desde a Amaral.8
e as coletas da amaral.27 têm `fbcopy 0`.

Mudança (working tree, sem commit): o padrão do SNAP_LARGE passa a ser
Turnip **exceto** Adreno 7xx (`feedback_snap_large_on` em
`runtime/nvn/vulkan/exec.c`), onde esses draws voltam a ler no lugar.
Outras GPUs Turnip mantêm as cópias até haver medição. Volta atrás:
`LARECOMP_FEEDBACK_SNAP_LARGE=1` restaura o comportamento da
amaral.30; `LARECOMP_AB=<n>:fblarge` alterna na mesma sessão (trechos
ímpares com cópias, pares no lugar). Contadores novos na linha
`[fase1-diag]`: `fb_large=<cópias>/<draws>` do intervalo, para separar
a parcela do SNAP_LARGE do `fbcopy` total. Teste host novo:
`tools/test_feedback_snap_large.py` (14 configurações do gate),
registrado no `run_host_tests.sh`.

Protocolo: na mesma rota do baseline, `LARECOMP_AB=300:fblarge` com
framegen desligado; esperar `fbcopy`/`fb_large` ~23/quadro nos trechos
ímpares e ~0 nos pares, e a GPU dos pares ~3,4 ms abaixo. Olhar
terreno/decalques (faixas, chão escuro), água, cabelo e oclusão: se
algo quebrar só nos trechos pares, o SNAP_LARGE estava corrigindo algo
real no 740 e o recorte sai (env=1 volta na hora). Sem A/B no aparelho
ainda: ganho esperado é o do baseline, não medido nesta mudança.
