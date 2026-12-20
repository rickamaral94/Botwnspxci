# Fase 3 Odin 60 — cópias de feedback e tela em 60 Hz

Base: amaral.30 (fase2-odin-60). Evidência: coleta
`coletas-odin/2026-12-20_0309_amaral30_b007b74c.txt` — baseline 60 s, framegen
desligado, taxa 40/45, tela em 60 Hz, 29,83 reais/s, GPU 25,76 ms/quadro real
(amaral.27: 21,7–23,4), CPU main 13,95/p95 18,17, render 14,60/p95 19,77,
Turnip 19.2, sem térmica. Nenhuma flag de fase 1/2 testada nessa coleta.

## 1. Cópias de feedback (~3,4 ms de GPU)

Causa: as 23 cópias/quadro são 100% do `FEEDBACK_SNAP_LARGE` (upstream
`107ddaa`, port do TOTK, mergeado na amaral.28 ligado em todo Turnip sem
evidência no BOTW). Draw grande (≥256 vértices/índices) escrevendo depth e
amostrando alvo de cor que ele mesmo escreve copia o alvo inteiro (todos os
níveis/camadas), até 8 draws/quadro × 2–3 alvos do G-buffer. Nas coletas da
amaral.27, `fbcopy 0` com leitura in-place — o caminho validado no Odin desde
a Amaral.8 para os decalques de terreno que leem albedo/normais que escrevem.

Corte: padrão passa a ser Turnip exceto Adreno 7xx (`feedback_snap_large_on`);
no 740 volta o in-place. Rollback `LARECOMP_FEEDBACK_SNAP_LARGE=1` (= amaral.30),
`=0` força in-place; A/B na sessão `LARECOMP_AB=300:fblarge` (ímpar cópias, par
in-place). Contador `fb_large=<cópias>/<draws>` na linha `[fase1-diag]`.
Esperado: recuperar ~3,4 ms (25,76 → ~22,4), a confirmar no aparelho.
Risco: se o fix do TOTK mascarava corrupção rara de tile também no BOTW/740,
ela volta nos trechos in-place — olhar terreno/decalques (faixas, chão
escuro), água, cabelo, oclusão no A/B; env=1 volta na hora.
Detalhe e protocolo: item 8 de `fase2-odin-60.md`.
Teste host: `tools/test_feedback_snap_large.py` (14 configurações, verde).

## 2. Tela presa em 60 Hz

Causa: o único pedido era `ANativeWindow_setFrameRateWithChangeStrategy(120,
DEFAULT, ALWAYS)` — um voto que a plataforma pode ignorar (troca não-seamless,
política do OEM). Não havia `preferredDisplayModeId` em lugar nenhum. Nos logs,
a subida 60→120 pelo voto nunca foi demonstrada no Odin: em 13–14/12 a tela já
entrava a ~119,5 Hz; desde 19/12 entra a ~59,8 e o voto é ignorado. Com 60 Hz,
`between_for` trava 40/45 em 30 — os 29,83 são pacing, não GPU. Ricardo confirmou em 20/12 que no sistema da AYN a tela estava configurada em
120 Hz — ou seja, quem derruba para 60 é o app, não a configuração do aparelho.
Hipóteses no app, em ordem: (1) pedido anterior grudado na janela — framegen
30×2 pede 60 (`vk_set_frame_rate(60)`) e ao desligar pede 0, mas a tela fica
nos 60 e o voto de 120 seguinte é ignorado; (2) o voto inicial com want=0
(modos 30/60) via `setFrameRate(0, DEFAULT, ALWAYS)` interpretado pela AYN como
60; (3) o voto de 120 em si, fraco demais para troca não-seamless. Não há
`preferredRefreshRate`/`preferredDisplayModeId` nem hint de SDL derrubando —
o único mecanismo era o voto. A escalada ataca as três: nomeia o modo.

Correção: escalada com atraso em `android_frame_rate` (device.c) — se 2 s após
pedir ≥90 Hz a tela seguir >10 Hz abaixo, o Java
(`setPreferredDisplayRate`) nomeia o modo de mesma resolução física com refresh
≥ pedido−2 via `preferredDisplayModeId` + `preferredRefreshRate`, uma vez por
(janela, pedido); limpa ao sair do modo; janela nova re-arma. Aparelho onde o
voto funciona nunca toca nos atributos. Kill-switch
`LARECOMP_NO_PREFERRED_MODE=1`. Risco: flash preto na troca pesada; se o teto
da AYN for duro, nem isso sobe e o log novo prova (aí é configuração do
sistema, não código).

## Protocolo no Portal

Turnip 19.2, framegen desligado, taxa 40/45, mesma rota/save da baseline.
Esperar no log: `the window asks for 120 fps content (0)` → ~2 s depois
`screen still 60 Hz after asking 120: preferredDisplayModeId` + linha do Java
com o modo → `Frame rate 40 / 45: 40 fps on a 120 Hz screen`. Medir 60 s em
área densa; depois `LARECOMP_AB=300:fblarge` e os A/B pendentes da fase 1/2
(gprobe, bind1, narrowbar, postint, tilesplit, storedc, sgsrcas; sombras 50%
separado). Registrar reais/s, GPU média/p50, CPU main/render média/p95, 1% low
e as linhas `[fase1-diag]`/`[guest-copy-diag]`.
