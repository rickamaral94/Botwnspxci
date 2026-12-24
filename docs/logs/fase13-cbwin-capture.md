# Fase 13 — captura do cbwin no início do jogo (amaral.41)

## Evidência (24/12/2026, Odin, amaral.40)

- Coleta de custo por draw com câmera parada (`2026-12-24_0641_amaral40_0bdd03cc.txt`): uploads cb ~1,06 MB + cbwin ~73 KB/quadro, ou seja, janela de constant buffers ligada.
- Foto do menu Vídeo na tela inicial ("Antes de jogar") no mesmo dia: toggle "Janela de constant buffers" desligado. Ricardo afirmou ter desligado.
- Processo novo às 06:41, settings carregadas do ini. Sem o toggle, `cb_window_decide` no Odin (placed heap, sem copy mode, não Mali) só liga com setting ligado ou `LARECOMP_CB_WINDOW=1`.

## Causa

O launcher inicializa o dispositivo Vulkan (`launcher_run -> ui_window_init -> vk_exec_init -> cbwin_wanted()`) antes de o jogador poder tocar no toggle da tela inicial. A captura preguiçosa de `cbwin_session` congelava o valor do ini do processo anterior: desligar na tela inicial e apertar Jogar mantinha a janela ligada a sessão inteira (e ligar também só valia no próximo processo). O reset só acontecia no reboot in-place (`RT_ON_RESET`/`vk_exec_reset`), por isso "Sair -> Voltar ao início -> Jogar" a partir do jogo funcionava, mas o toggle da tela inicial não.

## Correção

- `cbwin_capture_session()` em `runtime/nvn/vulkan/exec.c`: recaptura env e setting, sobrescrevendo qualquer captura anterior, e loga `[cbwin] session capture at game start: setting %d, env %d`.
- `boot()` em `runtime/main.c` chama a captura depois de `settings_load()` e antes de `kernel_init()`, a cada início de jogo (inclui retorno à tela inicial e Jogar de novo).
- Chaves de cache de shader carregam `MW_TF_CB_WINDOW`, então programas aquecidos no launcher com o valor antigo não são reusados errados.
- Teste `tools/test_cb_window.py` estendido: decisão pura como antes + asserções de que a captura existe, sobrescreve `cbwin_session` do setting e é chamada no boot entre `settings_load()` e `kernel_init()`.
- Bump amaral.41 / versionCode 82. Nenhum default alterado; cbwin continua desligado por padrão.

## Próximo passo

A/B limpo do cbwin na cena de ~4.650 draws: sessão com toggle desligado na tela inicial (log deve mostrar `setting 0` e uploads cb ~15 MB, cbwin 0) contra a base de 27,67 ms com ele ligado. Se a base mudar, esse é o custo ou ganho real do cbwin.
