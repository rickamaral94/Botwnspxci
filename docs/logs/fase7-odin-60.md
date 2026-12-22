# Fase 7 Odin 60 — sombras e resolução (amaral.35)

Base: amaral.34 (fase6-odin-60, versionCode 75). Esta fase não liga nada por
padrão: ela prepara a medição que diz quanto custam as sombras e a resolução
interna, e uma forma opt-in de a resolução dinâmica mirar 60. O que virar
padrão depois depende dos números desta coleta.

## Por que sombras e resolução agora

A coleta focada da amaral.34 (120 Hz, 8/8 janelas, 39,78 quadros reais/s,
GPU média de 20,82 ms na rota) fechou a pergunta da fase 6: ajustando por
draws/quadro, `narrowbar` deu −0,21 ms e `storedc` +0,31 ms — sem efeito
medível, nenhum dos dois liga por padrão. O ajuste daquela coleta,
GPU ≈ 9,06 ms + 3,55 ms por 1000 draws, diz o tamanho do problema: com
~4000 draws a GPU fica em ~23 ms, e para os 16,67 ms dos 60 nativos faltam
~6,6 ms. Flags de barreira/store não entregam isso; as alavancas de vários
ms que restam são de escala — mapa de sombras menor e cena interna menor —
e as duas realocam alvos, por isso ficaram fora das coletas em rota (fase 4:
"sombras: manual"). Com a câmera parada, a realocação vira só uma
travadinha no começo de cada janela, que o aquecimento descarta.

## A coleta de escala (12 janelas, 180 s)

Tela inicial > Arquivos > Desempenho > **Coleta de escala: sombras +
resolução (3 min)** > Iniciar. Condições: framegen desligado, modo 40/45,
Turnip 19.2, sistema da AYN em 120 Hz, aparelho sem estar quente de outra
sessão.

Sequência, janelas de 15 s (2 s de aquecimento fora do resumo, 13 s úteis):

1. base (sombras 100, resolução interna 100% de Igual à tela)
2. sombras 75
3. sombras 50
4. resolução 90%
5. resolução 80%
6. resolução 70%
7. resolução 70%
8. resolução 80%
9. resolução 90%
10. sombras 50
11. sombras 75
12. base

O bloco reverso faz cada condição ocupar duas janelas com a mesma posição
média na sequência (5,5 de 12), cancelando em primeira ordem a deriva linear
de cena, clocks e calor — o mesmo desenho da coleta focada. As flags das
coletas anteriores (`fblarge`, `narrowbar`, `bind1`, `gprobe`, `postint`,
`tilesplit`, `storedc`, `sgsrcas`) ficam forçadas desligadas durante a
coleta, o `LARECOMP_AB` do ambiente é ignorado e nenhum padrão muda fora
dela. O portão dos 120 Hz é o mesmo da fase 4: em 40/45 com a tela abaixo
de 90 Hz, aborta com o motivo no log.

Como cada condição é aplicada:

- **Sombras** por `g_settings.shadow_scale` (o mesmo caminho do menu
  Video > Shadow resolution; `rs_stale` realoca as cascatas ao mudar). As
  sombras são forçadas ligadas durante a coleta — uma janela base com elas
  desligadas não mediria nada — e o valor original volta no fim. Se
  `LARECOMP_SHADOW_SCALE` estiver no ambiente, ele fica por cima do
  `g_settings` e as janelas de sombra rodariam todas no valor do ambiente:
  o arquivo da coleta avisa isso no cabeçalho, em vez de mentir no resumo.
- **Resolução** por um override novo em `runtime/nvn/output_scale.c`
  (`output_scale_set_scene_share_override`): uma fração forçada do tamanho
  da cena em Igual à tela (90% é 90% da janela base em qualquer tela — as
  opções 75/50/25% do menu são fração da tela e podem travar em Igual à
  tela numa tela mais alta). O override fica por cima de Internal
  resolution, do Dynamic (cujo fator fica congelado enquanto ele vale) e de
  `LARECOMP_SCALE`; a imagem final/HUD não muda. Limpar o override é a
  restauração — a configuração de resolução em si nunca é tocada.
- Os valores originais (escala de sombras, sombras ligadas/desligadas) são
  guardados na primeira janela e restaurados ao terminar, ao parar antes
  ou ao ser substituída por outra coleta. Nada é salvo no ini: se o
  processo morrer no meio, as configurações do jogador ficam como estavam.

## O resumo por condição

Além da linha por janela de sempre (quadros reais/s, 1% low, GPU
média/p50, CPU main/render, draws/passes por quadro, hitches e piores
quadros), cada condição é agrupada das suas duas janelas contra a base:
quadros/s, 1% low, GPU média bruta, **GPU ajustada por draws/quadro**, GPU
p50, CPU main/render, draws/passes médios e hitches acima de 33,3/50 ms,
com delta contra a base em cada número principal. O arquivo único sai como
`AAAA-MM-DD_HHMM_amaral35_coleta-escala.txt`, junto ao log.

O ajuste: mesmo com a câmera parada a cena respira (animação, partículas,
tamanhos dinâmicos do próprio jogo), então uma condição cujas janelas
desenharam mais pareceria mais lenta à toa — a lição da amaral.34. A
inclinação (ms por 1000 draws) vem dos quadros da própria coleta,
descontada a média de cada condição (regressão com efeito fixo por
condição: só a variação dentro de cada condição identifica a inclinação,
então as diferenças de GPU entre condições não entortam a conta), e cada
condição é precificada nos draws médios da base:
`ajustada = GPU média − inclinação × (draws médios − draws da base)/1000`.

Limites do método, para ler o resultado sem exagero:

- Um termo linear único de draws para todas as condições; draws são só um
  proxy do peso da cena — passes, vértices e overdraw não entram.
- Com a câmera realmente parada, a dispersão de draws pode ser estreita
  demais para identificar a inclinação; nesse caso o resumo diz isso e a
  coluna ajustada repete a bruta (inclinação fora de 0–20 ms/1000 draws
  também é tratada como não identificada).
- O ajuste corrige deriva de cena entre janelas, não calor/clocks: é o
  bloco ida-e-volta que cuida disso, e só em primeira ordem.
- Uma coleta é uma cena só. Se draws/passes agrupados divergirem muito
  entre condições, ou um hitch isolado dominar o 1% low, repetir antes de
  decidir o padrão.

## Dynamic mirando 60 (opt-in, desligado por padrão)

O Dynamic mira o orçamento do modo de fps atual: em 40/45, 22,2 ms — ele
segura os 40, não persegue os 60. A forma opt-in de mirar 60 é
`LARECOMP_DYN_BUDGET_MS=<ms>` (sugerido: `15.5`): com ela, o Dynamic
decide só pelo tempo de GPU contra esse orçamento (o tempo de quadro sai
da conta — em 40/45 ele fica em ~25 ms pelo ritmo, e derrubaria a escala
por mais leve que a GPU estivesse), desce um passo de 0,05 quando a GPU
média passa do orçamento (0,10 quando passa de 1,3×) e só volta a subir
com a GPU abaixo de 85% do orçamento nas janelas boas de sempre (a faixa
de 63% do caminho normal seria 9,8 ms num orçamento de 15,5 — folga que a
cena nunca mostra, e o fator só cairia). O trabalho da geração de quadros,
quando ligada, continua saindo do orçamento. Valor fora de 5–50 ms ou não
numérico é ignorado, e sem a variável o comportamento é exatamente o de
antes — quem já usa Dynamic não sente nada.

Para ligar no Odin: Arquivos > "Variáveis do driver" (o campo
`driver_env`, aplicado na abertura do app) com
`LARECOMP_DYN_BUDGET_MS=15.5`, Internal resolution em Dynamic, e reiniciar
o app. É env documentado, não preset de menu, de propósito: sem a coleta
de escala dizer quanto cada passo de resolução compra, um preset
"Dynamic 60" no menu seria promessa sem número. Se a coleta mostrar que
80–90% fecham boa parte dos ~6,6 ms, o preset vira a fase seguinte com o
orçamento já medido. Limite conhecido: o piso do Dynamic continua 50% da
cena; se nem nele a GPU couber no orçamento, ele fica no piso.

## Roteiro de teste para o Ricardo

1. Atualizar para a amaral.35 pelo Obtainium (mesma assinatura).
2. Framegen desligado, modo 40/45 fps, sistema da AYN em 120 Hz, aparelho
   frio. Não precisa mexer em sombras nem em resolução interna — a coleta
   alterna e restaura sozinha (mas anota o que estava, para conferir no
   fim que voltou).
3. Escolher uma cena densa e estável, de preferência a mesma região das
   coletas anteriores, com sombras do sol visíveis e bastante geometria:
   parar o Link num ponto alto olhando para uma vila/área povoada serve;
   o importante é a GPU estar pesada (~20 ms+) na base. Evitar água
   agitada, chuva forte e NPCs andando na frente da câmera, que fazem os
   draws variarem entre janelas.
4. Arquivos > Desempenho > **Coleta de escala: sombras + resolução
   (3 min)** > Iniciar, entrar no jogo e, quando a linha no canto mostrar
   a janela 1/12, **não tocar em nada por 3 minutos**: sem mover
   personagem nem câmera, sem menus. Travadinhas no começo de cada janela
   são a realocação esperada.
5. No fim, conferir que sombras/resolução voltaram ao que estavam e subir
   o arquivo `..._amaral35_coleta-escala.txt` (junto ao log) — é ele que
   decide os padrões. Se algo der errado no meio, parar a coleta pelo
   mesmo lugar e subir o arquivo parcial mesmo assim, dizendo em que
   janela parou.
6. Opcional, depois da coleta: testar o Dynamic mirando 60 com
   `LARECOMP_DYN_BUDGET_MS=15.5` nas Variáveis do driver + Dynamic, na
   mesma cena, e anotar em que % ele estabiliza (Video > Internal
   resolution mostra) e se a imagem aguenta.

## Implementação e validação local

- `runtime/diag.c`/`diag.h`: terceiro modo da máquina de coleta existente
  (escala), aplicação/restauração das condições, resumo agrupado com o
  ajuste por draws; os modos completa e focada não mudam de comportamento.
- `runtime/nvn/output_scale.c`/`.h`: override de fração da cena e
  orçamento opt-in do Dynamic.
- UI: botão em Arquivos > Desempenho, pt-BR, mesma linha de janela no
  canto e mesmo parar-antes das outras coletas.
- Testes host: `test_collect_scale` e `test_collect_scale_stop` em
  `tools/diag_tests/test_diag.c` rodam a sequência inteira no relógio
  falso (ordem ida e volta, flags forçadas desligadas, restauração ao fim
  e ao parar no meio, e o ajuste recuperando a inclinação injetada de
  3,55 ms/1000 draws e os efeitos injetados por condição); suíte do diag
  verde com ASan/UBSan em 22/12/2026. `tools/test_output_scale.c` cobre o
  override (fração de Igual à tela por cima de Dynamic/2x, restauração ao
  limpar) e o orçamento do Dynamic (sem orçamento segura Igual à tela em
  40/45 com 14 ms de GPU; com 15,5 ms e 20 ms de GPU desce; com 10 ms
  volta a subir), compilado com clang. Os testes python da fase 6
  (`test_exec_caches`, `test_store_dontcare`, `test_feedback_snap_large`)
  também rodaram; `test_queue_thread` pula sem headers Vulkan.
- APK não compila localmente sem Java/NDK: a compilação e a assinatura são
  do workflow de release, como nas fases anteriores.
- Bump para amaral.35/versionCode 76 no snapshot.

## Limites e decisão

- Nada liga por padrão nesta fase. Critério sugerido depois da coleta:
  só vira padrão o que comprar GPU de verdade no agrupado ajustado, sem
  piora de 1% low explicada pela própria condição e sem perda visual que
  o Ricardo reprove olhando a cena (sombras 50 e resolução 70% são as
  candidatas a reprovar no olho mesmo ganhando ms).
- Sombras e resolução não foram combinadas nesta coleta (cada condição
  mexe numa coisa só): se as duas comprarem bem separadas, a combinação
  precisa de uma confirmação própria antes de virar padrão — os ganhos
  podem não somar, como narrowbar+storedc não somaram.
- Mesmo somando o melhor cenário plausível, pode não fechar os ~6,6 ms;
  fusão de passes/leitura local no G-buffer continua na fila como a frente
  estrutural.
