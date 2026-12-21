# Fase 5 — a taxa real do painel (amaral.33)

## Evidência

Log `2026-12-20_2209_amaral32_b35db973.txt` (coleta abortada no portão):
o `preferredDisplayModeId` da fase 3 funcionou — `[pace] display vsync
8.333 ms` às 22:09:54 e nunca voltou a 16,667 ms até o fim do log. A tela
ficou em 120 Hz. Quem ficou em 60 foi a leitura: `vk_display_hz` e
`vk_between_fps` liam `SDL_GetCurrentDisplayMode`, cujo modo não acompanha a
troca por `preferredDisplayModeId` no Odin 2 Portal. Resultado: 40/45 caiu
para 30 (`30 fps on a 60 Hz screen` às 22:10:18) e o portão da coleta
abortou às 22:10:35 numa tela de 120 Hz. Nenhuma flag foi medida; as cópias
de feedback seguiram zeradas (`fbcopy 0`).

## Correção

- Java: `currentRefreshRate()` lê `Display.getMode().getRefreshRate()`, que
  acompanha a troca de modo. `setPreferredDisplayRate` reaplica os atributos
  mesmo com o mesmo mode id (antes morria no teste de igualdade) e registra
  `reapplied` no log.
- `plat_display_hz()` (platform/android.c) expõe a taxa real ao nativo.
- `vk_display_hz()` passa a devolver a taxa real do painel, com SDL só como
  reserva quando o Java não responde; divergência entre os dois é registrada
  uma vez por par (`screen 120 Hz (SDL mode says 60 Hz; ...)`).
  `vk_between_fps`, o portão da coleta e o benchmark herdam a correção.
- Escalação reaplicável: se o painel cair de volta abaixo do pedido (nova
  superfície, override do sistema), o modo é renomeado após 2 s abaixo, no
  máximo 3 vezes por (janela, pedido), 5 s de intervalo — sem loop.
  Kill-switch `LARECOMP_NO_PREFERRED_MODE=1` mantido.

## Próximo passo

Repetir a coleta automática A/B da amaral.32 na amaral.33: o portão deve
registrar `screen 120 Hz` e o 40/45 deve pacer a 40. Só então os deltas das
flags existem.
