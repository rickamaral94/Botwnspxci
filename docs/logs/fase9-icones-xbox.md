# Fase 9 — ícones de controle Xbox (descoberta)

Pedido do Ricardo (22/12/2026): o jogo é de Switch, o controle é Xbox; onde o prompt desenha A, o botão físico
é B, X vira Y e vice-versa. Opção para habilitar ou não, só visual — a entrada já é posicional e não muda.

## O que entrou (amaral.37)

- Setting `pad_icons` (`switch`/`xbox`, padrão Switch, persistido no ini) e opção **Controles > Ícones de
  controle: Switch/Xbox** no menu, com tradução pt-BR.
- `texpatch_generation()` segue o setting: alternar o estilo re-sobe as texturas de prompt identificadas.
- Descoberta: com Xbox escolhido (ou `LARECOMP_TEXPATCH_LOG=1`), o upload loga cada textura candidata de UI
  uma vez por hash de conteúdo — `[texpatch] hash=... WxH fmt (nome) levels flags bytes swizzle label` —
  2D, sem MSAA, fora de render target/display, 64..2048, uma camada, teto de 1024 linhas. Só hashes e
  metadados; nenhum dado do jogo sai do aparelho.

## Por que descoberta antes do redesenho

Os prompts vêm de texturas do jogo e `runtime/nvn/texpatch.c` era um stub vazio ("BOTW: none yet"). Sem o dump
(não recebido) não dá para adivinhar qual atlas contém os glifos nem onde cada botão fica nele. O log de uma
sessão que mostre os prompts (título, menus, HUD) identifica o atlas por hash/dimensões/formato/label; com isso
a próxima build reconhece a textura em `texpatch_identify` e redesenha os rótulos em `texpatch_apply`
(A↔B, X↔Y, L/R/ZL/ZR→LB/RB/LT/RT, +/−→Menu/View), atrás da mesma opção.

## Teste no Odin

1. Atualizar para a amaral.37 pelo Obtainium.
2. Menu > Controles > Ícones de controle: **Xbox**.
3. Jogar alguns minutos passando por telas com prompts (título, pausa, inventário, HUD).
4. Subir o log da sessão (o arquivo de log do app) para `docs/logs/coletas-odin/` ou mandar no chat.
   As linhas `[texpatch]` são a descoberta; os ícones ainda não mudam nesta build.

## Validação

`tools/test_pad_icons.py` (novo, no `run_host_tests.sh`): geração segue o setting, `identify` segue -1.
APK/menu não compilam localmente sem Java/NDK; compilação e assinatura são do workflow de release.
