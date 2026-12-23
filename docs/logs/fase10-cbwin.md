# Fase 10 — cbwin em sessão separada (amaral.38)

Branch `fase10-cbwin` sobre `fase9-icones-xbox` (amaral.37, ícones). amaral.38, versionCode 79.

## Por quê

A coleta de custo por draw da amaral.36 (câmera fixa, ~3770 draws) mostrou descprobe, cbdedupe e
bind1 sem ganho de GPU — cbdedupe ainda soma 3,7 ms de CPU no render e derruba o 1% low — e Effects
desligados tirando só 0,21 ms. O achado foi nos uploads: **15.264 KB/quadro, dos quais 15.198 KB
(99,6%) são constant buffers**, cbwin 0. O jogo liga um constant buffer de 64 KB e reescreve 16
bytes antes de quase todo draw; hoje o buffer inteiro sobe de novo a cada draw no heap placed do
Turnip.

O cbwin (janela de patch por draw) já existia completo em `runtime/nvn/vulkan/exec.c`, mas o padrão
só ligava no Mali copy-mode; no Odin/Turnip ficava desligado, salvo `LARECOMP_CB_WINDOW=1`.

## O que entrou

- Setting `cb_window` (`runtime/settings.h/.c`, ini `cb_window = 0/1`), **desligado por padrão**.
- Menu Vídeo > **Janela de constant buffers** (`runtime/ui/menu.mm`, pt-BR em `i18n_pt.inc`),
  avisando que vale ao reiniciar o jogo (Sair -> Voltar ao início, depois Jogar).
- `cbwin_wanted()` captura o setting uma vez por sessão (`cbwin_session`, zerado nos resets de
  reboot/heap), porque a tradução do shader depende dele (`MW_TF_CB_WINDOW`): alternar no meio da
  sessão misturaria shaders traduzidos com e sem a janela.
- `LARECOMP_CB_WINDOW=1/0` mantém prioridade sobre o menu. Sem env e sem setting, o padrão antigo
  (Mali copy-mode) não muda. A decisão é a função pura `cb_window_decide` em `settings.h`.
- Defaults de descprobe/cbdedupe/bind1 seguem desligados e Effects ligados, como medido.
- A instrumentação já separava uploads por fonte (`UP_CBWIN`, `up_cbwin_kb` no CSV, `cbwin` na
  linha de uploads do resumo), então a comparação entre sessões sai no log sem mudança nova.

## Teste

`tools/test_cb_window.py` (no `run_host_tests.sh`): env vence o setting, setting liga no heap
placed, padrão antigo preservado no Mali, nunca liga sem caminho de heap. Testes de host vizinhos
verdes. APK/menu.mm compilam no workflow, como nas fases anteriores. Nenhum ganho prometido sem o
número do Odin: submit era 0,27 ms e gpu_wait ~0 na coleta, então quanto dos 15,2 MB vira ms é o
que o teste abaixo mede.

## Correção da descoberta de ícones (log amaral.37)

O log da amaral.37 (23/12, commit `ec95010`) mostrou 39,83 quadros reais/s e render de 12,8 ms,
confirmando que os 19 ms da .36 eram da instrumentação. Mas a descoberta `[texpatch]` esgotou o
teto de 1024 texturas em menos de um minuto, só com cenário (256x256, 512x512, formatos
comprimidos), antes dos menus: o atlas dos botões, se subiu, ficou misturado ou de fora.

Correção nesta build, em `runtime/nvn/vulkan/textures.c`: a descoberta só registra texturas com
cara de UI — formatos com alfa sem compressão (família RGBA8/BGRA8), um único nível de mip,
32–4096 px —, teto de 4096 e número do frame em cada linha, para casar o upload com a hora em que
título, pausa e inventário foram abertos. Cenário BC/ASTC ou com mipmaps não entra mais.

Roteiro dos ícones nesta build: Controles > Ícones de controle: **Xbox**; abrir título, pausa e
inventário logo no início da sessão, anotando a ordem; subir o log da sessão. Os ícones ainda não
mudam; as linhas `[texpatch]` com frame são a descoberta.

## Roteiro A/B (sessões separadas, mesma cena)

1. Atualizar pelo Obtainium (amaral.38), framegen desligado, modo 40/45.
2. Sessão A (sem cbwin): Janela de constant buffers desligada; reiniciar o jogo; parar numa cena
   densa, câmera totalmente parada; rodar a coleta de custo por draw (3 min) ou deixar o log da
   sessão. Anotar uploads cb/cbwin por quadro, GPU média e CPU render.
3. Sessão B (com cbwin): ligar a opção, Sair -> Voltar ao início, Jogar; mesma cena, mesma câmera,
   mesma coleta.
4. Subir os dois logs. Comparação: cbwin KB/quadro deve sair de 0 e o cb cair; o que importa é
   GPU e CPU render entre as sessões.
