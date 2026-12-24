# Edição final — amaral.42 (versionCode 83)

Limpeza sobre a amaral.41 (fase12 + snapshot fase13): sai o montarel de medição que já mediu
sem ganho, fica só o que as coletas no Odin justificaram. Nenhum default de jogo muda em
relação à amaral.41 com os toggles desligados; package e assinatura intactos. Saves e
settings compatíveis: as chaves `cb_window` e `pad_icons` que restarem no ini caem no
`bind_settings_load`, que ignora chave desconhecida — e não são mais regravadas.

## Fica (com a medição que justifica)

- **fblarge desligado em Adreno 7xx** (`feedback_snap_large_on`, exec.c): ligado, as cópias
  SNAP_LARGE custavam ~4–5 ms de GPU por quadro na cena medida; em place é o caminho provado.
- **Leitura da taxa real do painel (120 Hz)** via Java `Display.getMode` (`vk_display_hz`,
  device.c): sem ela o SDL preso em 60 Hz derrubava o 40/45 para 30.
- **Preset de resolução interna 80%** (RES_Q80, opção no menu, não default): −2,46 ms de GPU
  na coleta de escala da amaral.35, o piso útil medido.
- **Sombras escaláveis** (100/75/50/25%, `shadow_scale`): opção do jogador, sem custo quando
  em 100%.
- **Medir desempenho 60 s** (diag core, `diag_request`) e **Medir e comparar 120 s**
  (`diag_request_ab`): o diagnóstico geral continua; só as coletas roteirizadas saem.
- **Código do cbwin** (janela de constant buffers, shader + patch por draw): default só no
  Mali copy mode, como antes das fases 10–13; `LARECOMP_CB_WINDOW=1/0` continua forçando.
  No Odin/Turnip ele mediu **+2,58 ms de GPU** (amaral.41), por isso sem setting/menu.
- **Input attachments** atrás de `LARECOMP_FEEDBACK_INPUT_ATT` (rpcompat.c): medido
  −0,1 ms (amaral.40), sem ganho — env apenas, desligado por padrão.
- **Flags env antigas** no exec.c (narrowbar/storedc/bind1 e as demais via `LARECOMP_AB` /
  envs próprias): hot path intocado; só o forçamento por janela de coleta saiu, então
  `AB()` volta a ser só o env A/B.

## Sai

- **Os 4 modos de coleta A/B** (automática 7 min, focada narrowbar+storedc, escala
  sombras+resolução, custo por draw): `diag_request_collect*`, a maquinaria inteira em
  diag.c (janelas, gate 120 Hz, snapshots `[fase1-diag]`, relatório/arquivo de coleta),
  botões no launcher, linha no menu, strings i18n e os hooks `diag_collect_ab`/`g_collect_*`
  em exec.c/rpcompat.c. O CSV de quadros reais perde a coluna `window`.
- **descprobe e cbdedupe** (blocos da fase8 em exec.c): sem ganho na coleta de draws.
  Junto vão os contadores `f8_*` (cache de descritores, hits das flags, tamanhos de passe,
  CPU por categoria da coleta), `vk_fase1_counters`/`cum_f1` e a instrumentação de CPU por
  categoria acoplada à coleta (`g_collect_draw_active`); `LARECOMP_VK_PROF` segue valendo
  sozinho. A linha `[fase1-diag]` do log continua, com os contadores de intervalo de sempre.
- **pad_icons** (setting/menu Controles > Ícones de controle) e a **descoberta de glifos**:
  logs `[texpatch]` (textures.c) e `[texpatch-use]` (exec.c), `texpatch_use_candidate` e o
  stub inteiro `runtime/nvn/texpatch.c/.h` (identify sempre −1: nenhum atlas foi
  identificado nas amaral.37–.39), com os campos `tp`/`tp_gen` do TexBackend e o
  `bind_prompt_host` morto. Os rótulos de botão do menu pela família do controle ficam.
- **cb_window setting/menu** (Vídeo > Janela de constant buffers) e a captura de sessão da
  fase13 (`cbwin_capture_session`, chamada no boot): `cbwin_wanted` volta a env + default
  Mali (`cb_window_decide(env, placed, copy_mode, mali)`).
- **Override de escala da coleta** (`output_scale_set_scene_share_override`): sem a coleta
  de escala, era código morto sobre o preset 80%/Dynamic.
- **Testes obsoletos**: `test_pad_icons.py` apagado; `test_cb_window.py` reescrito para a
  decisão env+Mali; testes de coleta fora do `test_diag.c`; trecho do override fora do
  `test_output_scale.c`; stubs de texpatch fora do `test_rt_load_upload.c`.

## Medições que fecharam cada item (Odin, câmera fixa salvo indicação)

| Item | Resultado | Destino |
| --- | --- | --- |
| cbwin no Turnip | +2,58 ms GPU (corta ~94% do upload, mas espera a GPU) | código fica, sem setting; default Mali |
| inputatt | −0,1 ms | env apenas |
| descprobe / cbdedupe / bind1 | sem ganho | descprobe/cbdedupe saem; bind1 segue env |
| narrowbar / storedc | sem efeito ajustado por draws | seguem env, coleta sai |
| resolução interna 80% | −2,46 ms GPU | preset fica |
| fblarge ligado | +4–5 ms GPU | desligado em Adreno 7xx fica |

## Verificação no host

- `test_diag` (diag suite, ASan/UBSan): **all passed** (percentis, accounting, sampler,
  report, A/B, quadros reais/CSV sem a coluna window).
- `tools/run_host_tests.sh`: 10 passaram (diag, exec_caches, store_dontcare,
  mali_tile_split, feedback_snap_large, cb_window, queue_thread, lrz_track,
  fullscreen_narrow, gamebuild_hot); 3 falhas de ambiente pré-existentes e sem relação com
  esta limpeza (lsfg_extract: submodule mbedtls ausente; tex_hash: TSan memory mapping;
  romfs_build: commit c6046ab ausente nesta cópia) e os skips de sempre (sem headers
  Vulkan/glslang no host).
- `test_output_scale` compilado e rodado à mão: PASS. Syntax check (clang) de diag.c,
  settings.c e output_scale.c limpo; exec.c/textures.c/launcher.mm/menu.mm sem headers
  SDL/Vulkan no host — balanceamento de chaves idêntico ao estado anterior e greps sem
  referência residual a coleta/descprobe/cbdedupe/texpatch/pad_icons/cb_window.

## Risco / próximo passo

Sem build de APK nesta rodada (sem workflow): a primeira compilação completa é o CI da
release. Os pontos que só ela valida são os arquivos .mm e o exec.c/textures.c inteiros.
No aparelho, conferir: menu sem os toggles removidos, Medir desempenho gravando os 60 s,
e o ini antigo com `cb_window = 1` abrindo sem o cbwin ligar no Odin (uploads cb de volta
aos ~15 MB/quadro no CSV do diag).
