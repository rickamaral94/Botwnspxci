# Fase 11 — descoberta dos glifos por uso (amaral.39)

Branch `fase11-icones-uso` sobre `fase10-cbwin` (amaral.38). amaral.39, versionCode 80.

## Evidência (log amaral.38, commit c28e332)

Sessão de 23/12/2026 06:35 (`2026-12-23_0635_amaral38_db3770e3.txt`): 39,83 quadros reais/s,
cbwin desligado. A descoberta por upload gerou 1297 linhas `[texpatch]`, das quais **1151 são
uma textura dinâmica 47x47** repetida; o restante (256x256, 64x64, 128x128, 256x144, 144x144)
sobe cedo, com cenário/HUD. Nos menus nenhuma textura nova sobe: o atlas de glifos já está
residente antes de título/pausa/inventário abrirem, então descoberta por upload não o acha.

## Como Cherry/Peanuts fazem (pesquisa a pedido de Ricardo)

Cherry Native (`skoghostz/cherry-native`) é fork de Peanuts Native (Switch 1) + Banana Native
(Switch 2); a técnica vem do Peanuts (`igawa6/peanuts-native`, GPL — só a ideia, nenhum código
copiado). Lá, "Xbox button label swap" (`DM_XBOX_LABELS`) não mexe em textura: os prompts são
desenhados com a fonte NinDev-HardKey (U+E0E0..E0E3 = A, B, X, Y) e, quando o jogo abre um
arquivo de fontes (`Font/*.bfarc.zs`), o host serve em memória uma cópia com os desenhos de
A↔B e X↔Y trocados na própria fonte (CharStrings/hmtx, mesmo tamanho, checksums refeitos).
Nenhum asset é distribuído; o patch é sobre os arquivos do próprio jogador.

Aqui o jogo lê o RomFS como imagem crua (IStorage + overlay de mods), sem abertura arquivo a
arquivo para interceptar, e não sabemos ainda qual arquivo do BOTW guarda a fonte dos prompts
nem se ela é vetorial (bfarc/BFTTF) ou bitmap. Por isso esta build descobre **por uso**: qual
textura é amostrada pelos draws de HUD/menu, com hash e dimensões. Com o atlas identificado, a
próxima build escolhe entre trocar as células dos glifos no upload (`texpatch_apply`) ou
patchear a fonte no overlay, no espírito do Peanuts.

## O que entrou

- `texpatch_use_candidate()` (`runtime/nvn/texpatch.c/.h`): predicado puro — formato alfa sem
  compressão (família RGBA8/BGRA8), 1 nível, 32–4096 px, uma camada; fora dinâmica, gpu_owned,
  apresentada/escalável e a 47x47 que inundou a amaral.38.
- Amostragem em `texture_info` (`runtime/nvn/vulkan/exec.c`): com Ícones de controle em Xbox
  (ou `LARECOMP_TEXPATCH_LOG=1`), textura candidata amostrada por draw de fragmento cujo alvo é
  a imagem apresentada ou grupo RS_OUT (HUD, título, pausa, inventário) é logada uma vez por
  textura+hash como `[texpatch-use] frame hash WxH fmt levels flags target label`, teto 512.
  Só hashes e metadados; nenhum dado do jogo sai do aparelho.
- A descoberta por upload da amaral.38 continua como estava.

## Teste

`tools/test_pad_icons.py` estendido: candidata UI entra; dinâmica, gpu_owned, apresentada,
47x47 e formato comprimido ficam fora. Testes vizinhos verdes. APK/exec.c compilam no workflow.

## Roteiro

1. Atualizar pelo Obtainium (amaral.39).
2. Controles > Ícones de controle: **Xbox**.
3. Abrir título, pausa e inventário logo no início, anotando a ordem, e jogar alguns minutos
   com HUD.
4. Subir o log da sessão. As linhas `[texpatch-use]` com frame são a descoberta; os ícones
   ainda não mudam nesta build.
