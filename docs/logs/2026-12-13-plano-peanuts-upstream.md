# 2026-12-13 — Peanuts Native e upstream 0.7.0: mapa, protótipo e plano de testes no Odin

## O que foi avaliado

- **Responsável:** Claude, a pedido de Amaral. Avaliação no host; nenhum teste no aparelho nesta rodada.
- **Aparelho alvo:** AYN Odin 2 Portal (QCS8550, Adreno 740), Android da AYN.
- **Jogo:** BOTW 1.8.2, modo Recompilado, controle.
- **Driver de referência:** turnip_amaral v5.9.19.1 (ELF sha256 `409218094d6c680d9d4ee706bac21ac77d0b2911a7657e4cf2ee5636dd25c6d7`, build-id `bf956f6e9604a40d46bfa8762e3ead1a6aea6550`).
- **Configuração de referência:** 1× (1600x900), geração de quadros 2x, limite de 30.
- **Base:** `v0.6.4-amaral.25` (`1b5a894`). **Esta rodada:** merge do upstream 0.7.0-beta (`009b1af`, versionCode 64, `0.7.0-amaral.26`) e protótipo `LARECOMP_FB_LOOP` (`bea6622`).
- **Fontes comparadas:**
  - `igawa6/peanuts-native`, clone raso, `dm/gfx/vk_android/` e `peanuts-docs/reference/rendering.md`. Licença na raiz MIT, com partes GPL (`dm/third_party/ryujinx`, `lsfg`). Usamos só ideias e nenhum código.
  - Código do Turnip no Mesa main: `tu_cmd_buffer.cc`, `tu_pipeline.cc`, `tu_shader.cc`, `freedreno_devices.py`, `vk_graphics_state.c`, `vk_pipeline.c`. O Mesa main não é a base exata da v5.9.19.1; as conclusões abaixo valem para o comportamento do main.

## Comparação de partida

| | Peanuts Native (AYN Thor) | Nós (Odin 2 Portal) |
| --- | --- | --- |
| GPU | Adreno 740, Turnip 27.0.0-R2 | Adreno 740, turnip_amaral v5.9.19.1 |
| Jogo e modo | BOTW 1.9.0, código reescrito (parecido com o nosso modo Nativo) | BOTW 1.8.2, Recompilado |
| Resolução | 1280x720 (modo portátil) | 1600x900 (modo dock) |
| Draws por quadro | ~3.850 (área aberta) | ~3.000–5.000 |
| GPU por quadro | **14,2 ms** (mediana, área aberta, limite de 60) | **24–31 ms** por quadro real (Amaral.15 e Amaral.18) |
| Passes do G-buffer | um passe; os decalques ficam no passe | **~55 por quadro**, quebrados pelas leituras no lugar dos decalques (Amaral.14 no Odin) |

As cenas, as versões do jogo, a resolução e o método de medição são diferentes, então a diferença de ~10 ms é só uma pista.
A Amaral.22 mostrou que 28% menos pixels pouparam só 2 ms. Então a resolução não explica a diferença. As quebras do
G-buffer são a diferença estrutural mais visível entre os dois.

## Mapa: técnicas do Peanuts contra o nosso código

| Técnica do Peanuts | O que mediram | Situação no nosso código | Parecer |
| --- | --- | --- | --- |
| Decalques que leem o próprio alvo ficam no passe, com o feedback loop anunciado (`VK_EXT_attachment_feedback_loop_layout` + `_dynamic_state`) | Thor, Santuário da Ressurreição: GPU 13,9 ms sem o anúncio e 14,0 ms com ele, mesma imagem. Os decalques nunca quebravam o passe deles. | Cada leitura no lugar de um alvo que o passe já escreveu encerra o passe (`resolve_feedback`, `prof_dirty[0]`), ~55 vezes por quadro. Na Amaral.6, com o agente do Turnip, decidimos não usar a extensão ("provavelmente mais lento que as cópias"). Naquela época ainda fazíamos cópias e não quebras. | **Protótipo nesta rodada** (`LARECOMP_FB_LOOP`), A/B no Odin |
| Envio do quadro em partes (a primeira após 150 draws) | Thor, campo: 47,6 → 52,7 FPS | Já veio do upstream (`LARECOMP_VK_FIRST_PART`, desligado) | **A/B no Odin**, já está na build |
| Compute antes do passe (as partículas não dividem o passe) | Mac: 28 → 8 encoders de compute, GPU 7,69 → 6,70 ms | `dispatch_compute` encerra o passe (`exec.c:9451` nesta build). Quantas vezes isso acontece por quadro no Odin ainda não foi medido. | **Medir primeiro**: teste 1 |
| Filtro do cube map como passe em camadas, a cada 10 quadros | Mac: 284 → 173 passes, pico de p95 removido | Nada parecido | Depende do teste 1 (passes por quadro); depois |
| `robustBufferAccess` desligado | — | Ligado (`device.c`, "guest shaders index cbufs freely") | **Descartado.** No Turnip, o v1 não entra na chave do shader (`tu_shader.cc` só olha `ROBUST_BUFFER_ACCESS_2`), então o shader compilado é o mesmo. O risco de leituras fora do limite fica sem ganho em troca. |
| Push descriptors | Driver da Qualcomm no Thor: sem eles, +45% de CPU no replay | Não temos | Depois: só economiza CPU, e o Odin está limitado pela GPU (CPU de render 10–15 ms contra GPU 24 ms) |
| Checagem de attachments, invalidação de descritores na liberação de textura | CPU 12,01 → 11,77 ms e 11,83 → 11,33 ms | — | Depois (CPU) |
| Clock da GPU que acompanha a taxa de quadros | — | O upstream trouxe o clock mínimo da GPU (`gpu_floor`, desligado) | **A/B no Odin** (opção Automático), já está na build |
| Clears dobrados no loadOp | — | Já fazemos | — |
| Pipelines de compute preparados antes | — | Já vieram do upstream | — |

## Upstream 0.7.0-beta (55 commits): o que vale para o Odin

Merge `009b1af`. Oito arquivos tiveram conflito, e a resolução está na mensagem do commit.

| Commit | Mudança | Efeito no Odin |
| --- | --- | --- |
| `bc2b9ec` | Shaders e pipelines compilados com o FPCR do host, não com o flush-to-zero do jogo | Correção. O cache de pipelines muda de nome (`-fp0`), então **a primeira sessão compila tudo de novo**. |
| `a667465` | Um arquivo de cache de pipelines por driver | Trocar entre o Turnip e o driver do sistema deixa de apagar o cache do outro |
| `0f2faf1` | O intervalo de quadros não muda no meio de um evento (#678) | Ritmo das cenas |
| `87f0e21` | 32 janelas de memória aprendidas, não 16 | Já usávamos 48, mantido |
| `3710c19`, `6c04772`, `c72433a` | 120 FPS em telas de 120 Hz | Sem efeito prático: a GPU do Odin não segura nem 30 reais |
| `4d9065b` | Drivers 891.x da Qualcomm no Android 15 | — |
| `68dd1c8`, `956905e`, `ba77403`, mods, Mali/PanVK | Overlay, teclado, provedor de documentos, mods | Uso. Mali sem efeito. |

## O protótipo `LARECOMP_FB_LOOP` (`bea6622`)

- **O que faz:**
  - liga as duas extensões e deixa o estado do feedback loop dinâmico nos pipelines do jogo;
  - no ponto em que hoje o passe se encerra para a leitura no lugar, o draw anuncia o loop de cor (`vkCmdSetAttachmentFeedbackLoopEnableEXT`) e continua no passe;
  - os mesmos draws leem os mesmos alvos que antes, só que sem as quebras.
- **Comportamento do Turnip, lido no código do Mesa main:**
  - com o estado dinâmico, o pipeline sozinho não força nada (`feedback_loop_not_input_only` só vem dos flags do pipeline);
  - só o passe em que um draw liga o loop sai da memória de tile;
  - na Adreno 7xx (`has_coherent_ubwc_flag_caches`) o Turnip **não** acrescenta flush entre primitivas.
- **Risco visual:** é a barreira da quebra que hoje deixa as escritas dos draws anteriores visíveis para os decalques. O sintoma esperado é chão escuro ou blocos de 16 px (os do Peanuts nas estradas do Batman). Por isso o teste inclui olhar o chão.
- **Como ligar (campo "Variáveis do driver"):**
  - `LARECOMP_FB_LOOP=1`: ligado o tempo todo;
  - `LARECOMP_COMPARE=fbloop` + "Medir e comparar (120 s)": ligado e desligado em blocos de 10 s;
  - `LARECOMP_AB=<quadros>:fbloop`: alterna a cada N quadros.
- **Contadores:**
  - o log mostra `[vk-cap] attachment feedback loop: on/off (motivo)`;
  - a linha de estatística ganha `feedback loop N kept (N draws, N sets)`;
  - no relatório do "Medir e comparar", `inplace_breaks` por quadro vai a ~0 no lado ON.
- **Também nesta build:** `LARECOMP_COMPARE=firstpart` alterna o envio da primeira parte do quadro após 150 draws (`LARECOMP_VK_FIRST_PART`).

## Resposta do agente do Turnip e barreira dentro do passe (13/12, após a primeira versão do protótipo)

Perguntei antes de compilar. A resposta está no [PR #3, comentário 7665307566](https://github.com/rickamaral94/Botwnspxci/pull/3#issuecomment-7665307566), verificada na v5.9.19.1 (série sobre o main de 18/11/2026, sem mudanças nesses trechos):

1. **Sem barreira, o decalque pode ler dados velhos.** O estado dinâmico só marca `disable_gmem` (e `LATE_Z` para depth). Não emite flush nem invalidate. A spec também exige barreira.
   - O valor só marca sujo quando muda. Se `COLOR` sobra de um passe para o seguinte, esse passe não sai do GMEM.
   - Por isso é preciso chamar `(COLOR)` antes do decalque e `(0)` logo depois.
2. **A barreira que funciona:**
   - `VK_KHR_dynamic_rendering_local_read`, que a v5.9.19.1 expõe;
   - por região, `COLOR_ATTACHMENT_OUTPUT/COLOR_ATTACHMENT_WRITE → FRAGMENT_SHADER/SHADER_SAMPLED_READ`;
   - o Turnip emite `CCU_CLEAN_COLOR`, `CACHE_INVALIDATE` do UCHE inteiro e `SUBPASS_SLICE_FENCE`, sem WFI e sem `disable_gmem`;
   - só `INPUT_ATTACHMENT_READ` não basta: vira `CACHE_INVALIDATE_GMEM`.
3. **Custo de cada quebra em sysmem:**
   - o LOAD é grátis; o custo está no WFI da barreira cheia, no CCU clean, no invalidate, no setup do passe e no enchimento do pipeline;
   - teto estimado de **1–3 ms por quadro**, sem medição;
   - com o loop e a barreira, o clean e o invalidate continuam, e somem o WFI e o setup.
4. **Medição sugerida sem build nova:**
   - somar, no trace da Amaral.14, os intervalos de GPU entre o fim de um passe e o início do seguinte;
   - abaixo de ~0,5 ms por quadro, o compute vem primeiro; acima de ~1,5 ms, o loop vem primeiro;
   - o trace está com Amaral, fora do Git.

**Mudança no protótipo:**
- `LARECOMP_FB_LOOP=1` (e o `fbloop` do comparar) agora põe essa barreira antes de cada leitura que antes quebrava o passe. São os mesmos pontos, pela contabilidade dos snapshots. O estado volta a 0 logo após o draw.
- `LARECOMP_FB_LOOP=2` fica sem barreira, marcado no log como medição do teto (leituras velhas).
- Sem `dynamicRenderingLocalRead` no driver, o modo 1 não liga e o log diz por quê.
- Isso **substitui** o risco visual descrito acima para o modo 1. O risco segue valendo só para o modo 2.

## Testes feitos no host

| Teste | Resultado |
| --- | --- |
| `tools/run_host_tests.sh` após o merge 0.7.0 | 16 passaram |
| `tools/run_host_tests.sh` com o protótipo | **17 passaram** (16 + `fb_loop_vk`) |
| Novo `tools/test_fb_loop_vk`: lavapipe (Mesa 25.2.8, llvmpipe) + validation layer 1.3.275 | Passou: (1) quebra, (2) loop com layout GENERAL igual ao nosso, (3) loop com o bit de uso, (4) loop com um pipeline de estado estático no meio e o estado definido de novo. Imagem certa e zero mensagens de validação nos quatro. Sem o set antes do draw, a camada reporta `VUID-vkCmdDraw-None-08877`, então a checagem está ativa. Limite: o lavapipe desenha em ordem e sem tiles, então o teste confere os comandos, não o comportamento do Turnip. |
| Checagem diferencial de sintaxe do código Android (clang `-fsyntax-only -D__ANDROID__` com stubs), base contra merge contra protótipo | Só aparecem erros novos do ambiente de stubs: ponteiros do volk como protótipos e `pthread_setname_np`, da mesma classe de antes. Nenhum erro no código novo. |
| `test_fb_loop_vk` com o modo `loop_barrier`: headers Vulkan 1.4.371 e validation layer 1.4.363 (SDK da LunarG, só no host) | Passou: barreira dentro do passe com `SHADER_SAMPLED_READ` e local_read, com e sem pipeline estático no meio. Imagem certa e zero mensagens. Controle: sem o recurso local_read ligado, a mesma barreira é reportada (`VUID-vkCmdPipelineBarrier2-None-09553` e `-09586`), então a camada checa isso. |
| `tools/run_host_tests.sh` com a barreira | 17 passaram |
| Checagem diferencial de sintaxe com os headers 1.4.371, contra `33335a5` | Nenhum erro novo |
| Compilação do APK | Release `v0.7.0-amaral.26` (run 49085109973, commit `6e4d41d`; normal, não pre-release). O CI compilou e assinou. APK sha256 `c56789c832c50f0487810b41f25e1b95136e4f31b438170aaf764cfa4a33c91c`, símbolos `9fe94851630e79ea54f83b6fdb5f57ca9e1469cf768c7d804cf6f39bdfe3b257`. |

## Plano no Odin (uma build, os testes pelas variáveis)

Em todos: mesmo save no Grande Platô, mesma rota, 1×, geração de quadros como de costume (anote se estava ligada), modo de
energia padrão e o Odin frio no início. **Antes de medir, jogue uma sessão inteira para aquecer**: o cache de pipelines
muda de nome nesta build (`-fp0`), então a primeira sessão compila tudo de novo.

| # | Variáveis do driver | Botão | Pergunta que responde | Critério |
| --- | --- | --- | --- | --- |
| 0 | (nenhuma) | Medir desempenho (60 s) | A 0.7.0 manteve o desempenho da .25/.18? (referência: 29,76 quadros reais/s, GPU 24,1 ms) | Diferença de até ±1 ms de GPU e ±1 FPS real: segue |
| 1 | `LARECOMP_VK_PROF=1` | Medir desempenho (60 s) | Por que os passes terminam. Na linha `pass ends:`, `3434` são as quebras de alvo e as leituras no lugar, `9451` o compute e `6059` as cópias de feedback. | Se `9451` passar de ~10 por quadro, o compute antes do passe vira o próximo protótipo |
| 2 | `LARECOMP_COMPARE=fbloop` | Medir e comparar (120 s) | A GPU por quadro cai quando os decalques ficam no passe, com a barreira? Conferir no log `attachment feedback loop: on (...), a barrier inside the pass`. | ON pelo menos 1 ms mais rápido que OFF, com `inplace_breaks` ~0 no ON: segue para o 2b |
| 2b | `LARECOMP_FB_LOOP=1` | (jogar 2 min) | A imagem fica certa? Olhar o chão com decalques do Grande Platô (caminhos, marcas de terreno), perto e de longe, de dia. Tirar print. | Sem chão escuro nem blocos: vira Automático na Adreno 7xx na próxima build. Com artefato: levar print e log ao agente do Turnip. |
| 2c (opcional) | `LARECOMP_COMPARE=fbloop` + `LARECOMP_FB_LOOP=2` | Medir e comparar (120 s) | O teto sem barreira (imagem possivelmente errada, só medição) | Se 2c ganhar muito mais que 2, a barreira é o custo que sobra |
| 3 | `LARECOMP_COMPARE=firstpart` | Medir e comparar (120 s) | Começar a GPU mais cedo no quadro ajuda no Odin? | ON +1 FPS real ou mais, sem p95 pior: vira o padrão no Turnip |
| 4 | (menu do jogo, Tela > Clock mínimo da GPU: Auto) | Medir desempenho (60 s), comparar com o teste 0 | O piso de clock tira as quedas? | p95 melhor sem perder FPS médio nem esquentar mais |

Se houver tempo para só um teste, faça o **2 e o 2b**: eles respondem a maior diferença em relação ao Peanuts.

## Conclusão e próximo passo

- **Conclusão desta rodada (host):**
  - a maior diferença estrutural para o Peanuts é a quebra do G-buffer pelos decalques;
  - o protótipo que a remove está pronto, isolado atrás de variáveis e medível com o próprio "Medir e comparar";
  - o envio em partes e o piso de clock já estão na build e só faltam ser medidos no Odin;
  - `robustBufferAccess` não muda nada no Turnip e fica descartado;
  - push descriptors e as outras otimizações de CPU ficam para depois, porque o Odin está limitado pela GPU.
- **Hipóteses em aberto:**
  - se as quebras custam GPU de verdade no Odin: teste 2;
  - se os decalques ficam certos sem a barreira: teste 2b;
  - quanto o compute divide os passes: teste 1.
- **Próximo passo:** CI compila a `v0.7.0-amaral.26`. A release só sai com a aprovação de Amaral. Depois vêm os testes 0–4 no Odin, nesta ordem.
- **Atualização (13/12, depois da resposta do agente):** o modo 1 agora tem a barreira dentro do passe, então o risco visual principal deixa de ser esperado. O teste 2b continua como confirmação. Se o trace da Amaral.14 mostrar menos de ~0,5 ms por quadro entre passes, o teste 1 (compute) passa na frente.

## Primeira rodada no Odin (13/12, 21:25–21:28; logs `eaa8b37e` e `4ce833e3`)

- **Build:** `0.7.0-amaral.26` (versionCode 64), modo Recompilado, controle, 1×, LSFG 3.1P 2x (fluxo 0,50), taxa 60, tela a 120 Hz.
- **Driver carregado:** o **lab** `turnip_amaral_27.0.0-devel_v5.9.19.1_lab-lrzslots`, e não o padrão:
  - ELF sha256 `842ffc56faa977908fbd90689bb4f5a463988d1d38a7f9c7a9f5b102efe97570`;
  - build-id `d44e0d296a5bcd1f0f05510e36e5ef1adf59a15d`;
  - Mesa 27.0.0-devel (git-8e0f6be875), API 1.4.368.
  - É o mesmo lab da .19–.21, arquivado pelo agente na .22. O LRZ dele não muda nada no G-buffer (registro da .22).
- **Cache de pipelines:** `vk_pipelines-...-fp0.bin` com 20.679 KB, já aquecido. Em jogo: 94 pipelines novos e 253 draws pulados.

### `eaa8b37e` (anterior): `LARECOMP_COMPARE=fbloop`, sem dados

- O log confirma o modo: `attachment feedback loop: on (LARECOMP_COMPARE / LARECOMP_AB: in the ON blocks only), a barrier inside the pass`.
- A sessão termina no launcher (21:25:42), antes do jogo. A sessão seguinte começa com `the last run ended: exit self`. Não houve medição; o teste 2 continua pendente.

### `4ce833e3`: `LARECOMP_FB_LOOP=1` (teste 2b) com "Medir e comparar (120 s)"

- **Modo:** `attachment feedback loop: on (LARECOMP_FB_LOOP), a barrier inside the pass before each read`. O loop ficou ligado a sessão toda.
- **O A/B do relatório não mede o loop.** Sem `LARECOMP_COMPARE`, o comparar alternou o padrão, a thread de fila. Com a geração de quadros ligada, ela não roda (`ran in 0 of the ON side's 1500 real frames`). Então os dois lados têm a mesma configuração e servem como **piso de ruído**:
  - quadros reais/s: 30,00 contra 30,02;
  - GPU por intervalo: 12,43 contra 12,41 ms.
  - O método separa diferenças bem menores que o critério de 1 ms do teste 2.
- **FPS real e apresentado (120 s, 7.097 apresentações em jogo):**
  - reais: **29,99/s**; quadro real p50 33,33, p95 33,63, p99 35,73 ms;
  - apresentados: ~60/s; intervalo na tela p50 / p95 / p99 16,72 / 16,72 / 16,73 ms;
  - o máximo de 553 ms em quadro real e de 50 ms na tela vem de um pico só.
- **GPU e CPU por quadro real:**
  - GPU 24,31 ms (p50 24,65);
  - thread de render 15,63 ms;
  - thread principal 13,86 ms;
  - GPU a 615–680 MHz, SoC a 52–60 °C, status térmico 0.
- **As quebras sumiram:** `inplace_breaks` 0,00 por quadro, `fbcopy ... breaks 0` em todas as linhas, 0 draws pulados por erro e nenhum device lost.
  - `feedback loop N kept`: de 120 a 5.118 a cada 2 s (~2 a ~85 por quadro, conforme a cena); as barreiras são ~metade disso.
  - Na média, os mantidos ficam na ordem das ~1.134 quebras/s da Amaral.14. Os decalques estão de fato no passe.
- **Mas a GPU não caiu:**
  - aqui: 24,31 ms;
  - referência: 23,77 ms com o driver padrão (Amaral.17) e 24,12 ms com o lab (Amaral.18);
  - passes: ~182 por quadro aqui, contra ~170 na Amaral.22.
  - As builds, as rotas e o driver diferem, então isso não é A/B. Mas não aparece o ganho de 1–3 ms estimado pelo agente do Turnip.
- **Passes por tipo:** a tabela por tipo de passe atribui 27 ms a um só passe de 1920x1080 na janela típica e 0 na mais pesada. Com o loop, a atribuição por passe não é confiável e fica fora da conclusão.
- **Imagem:** sem relato ainda sobre o chão com decalques (o objetivo do 2b).

### Parecer da rodada

- O modo 1 funciona no Odin: sem quebras, sem erro e com o desempenho de sempre.
- **Não há evidência de ganho.** A comparação válida (teste 2) não rodou. O que existe aponta para as quebras custando pouco no Odin.
- **Hipótese em aberto:** as ~40 quebras por quadro custam menos de 1 ms. O teste 2 a verifica.
- **Próximo passo:**
  1. driver padrão v5.9.19.1;
  2. só `LARECOMP_COMPARE=fbloop`;
  3. "Medir e comparar (120 s)" até o relatório sair.
  - Se ON ≈ OFF (menos de 1 ms), o loop fica desligado e o próximo alvo passa a ser o teste 1 (compute e as outras razões de fim de passe).
  - O print do chão do 2b ainda decide se o modo é seguro.

### Relato de Amaral (14/12)

- **Imagem (2b):** com `LARECOMP_FB_LOOP=1`, o chão ficou normal. Não houve chão escuro nem blocos. A barreira dentro do passe basta no Turnip da Adreno 740, pelo menos nesse driver (lab `842ffc56…`). Não houve print.
- **Fluidez:** "sem variável senti o jogo mais fluido". É uma impressão, e a sessão sem variável não tem log nesta rodada. Os números da sessão com o loop não mostram travadas:
  - quadro real p95 / p99 de 33,63 / 35,73 ms;
  - na tela, p99 de 16,73 ms.
- Mesmo assim, o relato vai no sentido oposto ao esperado e não pode ser descartado.
- **Hipótese em aberto:** o loop com as barreiras piora o ritmo dos quadros. Seria um custo nas cenas com mais leituras no passe, até ~85 por quadro. O teste 2 a verifica: o relatório separa por lado o quadro real (p95/p99) e o intervalo na tela.
- **Decisão:** o critério do 2b ("vira Automático na Adreno 7xx") fica suspenso. O loop continua desligado por padrão até o teste 2 mostrar ganho de GPU sem p95 pior.

### Teste 2 no Odin (13/12, 21:42; log `6b39bc3d`)

- **Driver:** o **padrão** v5.9.19.1, ELF sha256 `409218094d6c680d9d4ee706bac21ac77d0b2911a7657e4cf2ee5636dd25c6d7`, build-id `bf956f6e9604a40d46bfa8762e3ead1a6aea6550`.
- **Configuração:** só `LARECOMP_COMPARE=fbloop`, "Medir e comparar (120 s)". O log confirma `attachment feedback loop: on (LARECOMP_COMPARE / LARECOMP_AB: in the ON blocks only), a barrier inside the pass`. Mesma build, 1×, LSFG 2x, taxa 60.
- **Durante a coleta:**
  - SoC a 74–76 °C nos primeiros segundos e depois 53–62 °C;
  - 14 s em menu (t+32–44 s), fora do A/B;
  - 116 pipelines novos e 344 draws pulados, mais que na sessão anterior.
- **A/B (os primeiros 10 s fora; quadros em jogo):**

| | ON (loop + barreira) | OFF (quebras) |
| --- | --- | --- |
| Quadros reais/s | 29,75 | **29,95** |
| GPU por intervalo, média / p95 | 13,28 / 26,73 ms | **13,03 / 25,68 ms** |
| Intervalo na tela p50 / p95 / p99 | 16,72 / 33,45 / 33,45 ms | 16,72 / 33,46 / 33,47 ms |
| Intervalo de apresentação p95 / p99 | 29,81 / 30,41 ms | 29,81 / 30,29 ms |
| CPU render / principal por intervalo | 8,06 / 7,25 ms | 8,10 / 7,15 ms |

- **Quebras e mantidos:**
  - no ON, `fbcopy ... breaks 0` e de 300 a 1.960 mantidos a cada 2 s;
  - no OFF, de 70 a 1.903 quebras a cada 2 s;
  - na sessão toda, `inplace_breaks` teve média de 10,26 por quadro, então ~20 por quadro no lado OFF;
  - nenhum erro Vulkan.
- **Sessão toda:**
  - quadros reais: 29,77/s, p95 35,28 e p99 40,35 ms;
  - GPU 24,91 ms por quadro real;
  - na tela, p95 de 33,45 ms nos dois lados.
  - Essas travadas não vêm do loop. A sessão anterior, com o lab e o loop sempre ligado, teve p95 de 16,72 ms na tela, mas com outro driver, outra cena e outro aquecimento.

### Parecer do teste 2

- **O critério não foi atingido.** O ON não é 1 ms mais rápido; é ~0,25 ms por intervalo mais lento (~0,5 ms por quadro real), com p95 de GPU 1 ms pior e 0,2 quadro real/s a menos.
  - A diferença é pequena e está perto da variação de cena entre blocos.
  - Vai no mesmo sentido da impressão de Amaral ("sem variável mais fluido").
- **Hipótese encerrada:**
  - As quebras do G-buffer custam pouco no Odin: ~20 por quadro aqui, não as ~55 estimadas.
  - Mantê-las no passe com a barreira não poupa GPU.
  - A diferença de ~10 ms para o Peanuts não vem daí.
- **Decisão:**
  - o feedback loop fica desligado, sem Automático;
  - o código fica atrás das variáveis, sem custo quando desligado;
  - não há pedido ao agente do Turnip, porque a imagem está certa e o custo é do próprio modo.
- **Próximo passo:**
  - **teste 1** (`LARECOMP_VK_PROF=1`, "Medir desempenho (60 s)"), para ver por que os ~190 passes por quadro terminam;
  - depois os testes 3 (`firstpart`) e 4 (piso do clock).
  - Começar com o Odin frio, porque esta coleta começou a 76 °C.

### Teste 1 no Odin (13/12, 21:47; log `817b1b11`)

- **Driver:** o padrão v5.9.19.1 (`409218094d6c680d9d4ee706bac21ac77d0b2911a7657e4cf2ee5636dd25c6d7` / `bf956f6e9604a40d46bfa8762e3ead1a6aea6550`).
- **Configuração:** só `LARECOMP_VK_PROF=1`, "Medir desempenho (60 s)", com o loop desligado (`LARECOMP_FB_LOOP not set`). Mesma build, 1×, LSFG 2x, taxa 60, SoC a 53–60 °C.
- **Resumo:**
  - quadros reais: 29,78/s, p95 37,17 e p99 42,45 ms;
  - apresentados: ~60/s; tela p50 / p95 / p99 de 16,71 / 16,72 / 33,43 ms;
  - GPU 23,53 ms por quadro real;
  - CPU de render 20,12 ms. O perfil por draw custa CPU, então esse número não vale como referência.
- **Por que os passes terminam:** `pass ends`, a cada 2 s em jogo estável, de t+42 a t+114 s:
  - a linha `3436` (`begin_pass`: troca de alvo e leitura no lugar) fica com 7.800–11.250, ~97%;
  - o fim do quadro (`0`) fica com 160–275;
  - o compute (`9451`) tem **0** em todas as linhas.
  - Os ~1.300–3.000 dispatches a cada 2 s caem entre passes que já terminaram.
- **Origem dos reinícios:** `restarts`, a cada 2 s.
  - `targets` (o jogo troca de alvo) fica em 7.700–9.500, ~150 por quadro;
  - `in-place` (leitura no lugar) fica em 59–2.562, de 1 a 43 por quadro conforme a cena;
  - `feedback` e `unbound` ficam em 0.
- **GPU por tipo de passe** (quadro típico amostrado, 32,2 ms com a geração de quadros):
  - G-buffer de 6 cores 1600x900: 7,61 ms;
  - **1 cor 1920x1080 fmt 0x3d (RGB10A2), sem profundidade: 3,45 ms**;
  - só profundidade (sombras): 3,33 ms;
  - 8 cores 1600x900: 2,54 ms;
  - LSFG: 2,10 ms;
  - 1 cor 1920x1080 fmt 0x25: 1,99 ms;
  - 1 cor 1600x900 fmt 0x3f: 1,90 ms;
  - o SGSR da cena: 0,61 ms.

### Parecer do teste 1

- **O critério não foi atingido.** O compute não termina passe nenhum, então o protótipo "compute antes do passe" fica descartado.
- Dos ~190 passes por quadro, ~150 vêm de o jogo trocar de alvo. O tradutor não pode juntá-los sem mudar o que o jogo desenha.
- Com o teste 2, as quebras por leitura no lugar também ficam fora. **A contagem de passes deixa de ser a pista principal.**
- **Pista nova:** o passe de 1 cor 1920x1080 RGB10A2 custa 3,45 ms. É estável nas três janelas (3,38–3,46 ms) e é o maior depois do G-buffer.
  - É um alvo na resolução de saída, e não na de 1×. Parece ser a composição final do jogo.
  - **Hipótese em aberto:** o custo vem do tamanho de saída ou do shader (pós-processo). Para separar, falta saber quantos draws ele tem e qual shader usa. Um trace de GPU de um quadro (como na Amaral.14) responde, ou uma linha nova no log com os draws desse passe.
- **Próximo passo:**
  - os testes 3 (`LARECOMP_COMPARE=firstpart`) e 4 (Clock mínimo da GPU em Auto), que já estão na build e não pedem build nova;
  - em paralelo, preparar no app a linha de draws e de programas desse passe.

### Teste 3 no Odin (13/12, 21:57; log `fddf4be6`)

- **Driver:** o padrão v5.9.19.1 (`409218094d6c680d9d4ee706bac21ac77d0b2911a7657e4cf2ee5636dd25c6d7` / `bf956f6e9604a40d46bfa8762e3ead1a6aea6550`).
- **Configuração:** só `LARECOMP_COMPARE=firstpart`, "Medir e comparar (120 s)". Mesma build, 1×, LSFG 2x, taxa 60, SoC a 49–61 °C.
- **O modo atuou:** o log registra `first part: submitted after 279 draws (LARECOMP_VK_FIRST_PART=150)`.
- **Sessão toda:**
  - quadros reais: 29,96/s, p95 33,57 e p99 35,25 ms;
  - apresentados: ~60/s, com tela p50 / p95 / p99 de 16,72 / 16,73 / 16,73 ms;
  - GPU 24,18 ms por quadro real.
- **A/B (os primeiros 10 s fora):**

| | ON (primeiro envio após 150 draws) | OFF |
| --- | --- | --- |
| Quadros reais/s | 30,00 | 29,98 |
| GPU por intervalo, média / p95 | 12,31 / 23,61 ms | 12,47 / 24,01 ms |
| Intervalo na tela p95 / máx. | 16,73 / 16,84 ms | 16,73 / 100,32 ms |
| CPU render / principal por intervalo | 7,65 / 7,17 ms | 7,83 / 7,15 ms |

### Parecer do teste 3

- **O critério (+1 quadro real/s) não foi atingido, e nesta rota não podia ser.** O jogo fica no teto de 30 reais (taxa 60 com geração 2x), com a GPU em ~24 de 33 ms.
- O ON poupa 0,16 ms de GPU por intervalo, uma diferença dentro do ruído entre blocos. O pico único de 100 ms no OFF não basta para atribuir estabilidade ao ON.
- **Sem efeito medível.** O envio em partes fica como está, sem virar padrão novo.
- **Limite do método:** nesta rota, os quatro A/B só podem mostrar folga de GPU, não FPS. Um ganho de FPS só aparece na área densa, onde os reais caem para 28,6–29,6/s (Amaral.21, `ab6c5f7d`).
- **Próximo passo:**
  - o teste 4 (Clock mínimo da GPU em Auto, sem variáveis, 60 s);
  - depois, repetir o que for candidato numa área densa, e não no Grande Platô;
  - a pista do passe de 1920x1080 RGB10A2 (teste 1) continua aberta.

### Teste 4 no Odin (14/12, 13:42; log `9365a5cd`)

- **Driver:** o padrão v5.9.19.1 (`409218094d6c680d9d4ee706bac21ac77d0b2911a7657e4cf2ee5636dd25c6d7` / `bf956f6e9604a40d46bfa8762e3ead1a6aea6550`).
- **Configuração:** Clock mínimo da GPU em Auto, "Medir desempenho (60 s)", com o Odin frio (SoC a 46–55 °C).
  - `LARECOMP_COMPARE=firstpart` ficou nas variáveis, mas fora do "Medir e comparar" ele não alterna nada (`g_diag_ab` = −1, comportamento padrão).
- **O piso não ligou nenhuma vez:**
  - `[gpufloor] mode auto, floor off` no início, e depois `floor 0` em todas as linhas de 10 s, com 0 beats;
  - o Auto só liga com 6 de 20 quadros atrasados (`gpu_floor.c`), e a sessão teve 14 atrasos em 60 s;
  - o clock ficou entre 615 e 680 MHz (média 656), e 680 MHz é o teto da A740 (Amaral.12).
- **Resumo:**
  - quadros reais: 29,95/s, p95 33,63 e p99 35,87 ms;
  - apresentados: ~60/s; tela p50 / p95 / p99 de 16,74 / 16,74 / 33,47 ms;
  - GPU 23,55 ms por quadro real;
  - CPU de render 14,84 ms e principal 13,69 ms;
  - ~3.875 draws e ~174 passes por quadro.

### Parecer do teste 4

- **Inconclusivo para o piso, porque ele não atuou.** Na rota de teste o jogo está no teto de 30 reais. Os atrasos são raros, e o clock já fica entre os dois degraus mais altos. O ganho máximo possível é 656 → 680 MHz (~3,6% da GPU, ~0,8 ms), e só onde o FPS cai.
- **Vale como o teste 0, com ressalva:** a 0.7.0 manteve o desempenho da .18.
  - 29,95 contra 29,76 quadros reais/s;
  - GPU 23,55 contra 23,77–24,12 ms;
  - dentro de ±1 FPS e ±1 ms.
  - A ressalva é o modo Auto, que aqui não atuou.

### Fechamento do plano (testes 1–4)

- **Nenhuma das quatro alavancas mudou o desempenho na rota de teste:** o feedback loop, o compute antes do passe, o envio antecipado e o piso de clock.
- A rota fica no teto de 30 quadros reais, com a GPU em ~24 dos 33 ms.
- O que resta para fps e fluidez:
  1. Medir numa área densa, onde os reais caem (Amaral.21: 28,6–29,6/s). É lá que uma folga de GPU vira FPS.
  2. O passe de 1 cor 1920x1080 RGB10A2 (3,45 ms, teste 1). Falta saber quantos draws ele tem e que programa usa.
  3. O "1% Low" do upstream (`83b27e7`), para ver na tela as travadas que a média esconde, como a impressão de fluidez do teste 2.
- **Próximo passo:** uma build que junte o upstream `main` (0.7.1 + 1% Low) com uma linha no log com os draws e programas do passe de 1920x1080. Depois, uma coleta numa área densa.

## Evidência para o Turnip, quando aplicável

Ainda não há coleta no aparelho. Se o teste 2b mostrar artefatos, registre aqui:

- o ELF carregado (a linha `[vk] driver file ...`);
- a variante;
- o print.

Depois disso, consulte o agente do Turnip sobre a coerência entre CCU e cache de textura em sysmem com o feedback loop
anunciado na Adreno 740, antes de propor mudança no Amaral Adreno Tools. Ver [TURNIP.md](TURNIP.md).

## Revisão

- 13/12, Claude. Conferi:
  - o código do Peanuts (`vka_dev.c`, `vka_draw.c`, `rendering.md`);
  - o código do Turnip no Mesa main (`tu_cmd_buffer.cc` 5670–5705 e 8885–8925, `tu_pipeline.cc` 3826–3870 e 4700–4712, `freedreno_devices.py` `a7xx_base`);
  - os registros Amaral.6, Amaral.14 no Odin e Amaral.22.
- **Parecer:** vale gastar uma build com os testes 0–4. Nenhuma mudança fica ligada por padrão antes do A/B no Odin.
- 13/12, Claude, revisão. Conferi a resposta do agente do Turnip (PR #3, `7665307566`) e implementei a barreira e o retorno a 0. Validei com a layer 1.4.363 (com o controle negativo) e repeti os testes do host. **Parecer mantido**, agora com o modo 1 correto pela spec.
- 14/12, Claude, primeira rodada no Odin (logs `eaa8b37e` e `4ce833e3`). Conferi:
  - a identidade do ELF (lab `842ffc56…`, não o padrão);
  - o modo do loop em cada sessão;
  - o relatório de 120 s (resumo, por quadro, A/B, passes por tipo);
  - as linhas de estatística a cada 2 s.
- **Parecer:** o modo 1 roda limpo e remove as quebras, mas o ganho de GPU não aparece (24,31 ms contra 23,8–24,1 ms nas referências). O teste 2 ficou sem dados, porque a sessão parou no launcher, e o A/B do relatório mediu a thread de fila. Até o teste 2 rodar, a estimativa de 1–3 ms por quadro fica sem confirmação.
- 14/12, Claude, relato de Amaral. Chão normal com o modo 1 (2b passou na imagem). A impressão é de mais fluidez sem a variável.
  - **Parecer:** o modo 1 é correto, mas não vira Automático. Sem ganho medido e com o relato contra ele, fica desligado até o teste 2.
- 14/12, Claude, teste 2 (log `6b39bc3d`, driver padrão `40921809…`). Conferi a identidade do ELF, o modo, o A/B de 120 s e as linhas de 2 s.
  - **Parecer:** o ON não ganha (GPU +0,25 ms por intervalo, 29,75 contra 29,95 quadros reais/s). A hipótese das quebras como gargalo fica encerrada, e o loop fica desligado. O próximo é o teste 1.
- 14/12, Claude, teste 1 (log `817b1b11`, driver padrão). Conferi o ELF, as linhas de 2 s (`pass ends`, `restarts`) e o relatório de 60 s.
  - **Parecer:** o compute não divide passes (0 na linha 9451), e o protótipo do compute fica descartado. Os passes vêm das trocas de alvo do jogo. A próxima pista de GPU é o passe de 1920x1080 RGB10A2 (3,45 ms).
- 14/12, Claude, teste 3 (log `fddf4be6`, driver padrão). Conferi o ELF, a linha `first part` e o A/B de 120 s.
  - **Parecer:** sem efeito (30,00 contra 29,98 quadros reais/s, GPU −0,16 ms por intervalo). A rota fica no teto de 30, então os próximos A/B de FPS precisam de uma área densa.
- 14/12, Claude, teste 4 (log `9365a5cd`, driver padrão). Conferi o ELF, as linhas `[gpufloor]`, a política do Auto (`gpu_floor.c`) e o relatório de 60 s.
  - **Parecer:** o piso não ligou (14 atrasos em 60 s, abaixo do gatilho de 6 em 20). A sessão vale como referência da 0.7.0 (29,95 quadros reais/s, GPU 23,55 ms).
  - O plano dos testes 1–4 fecha sem alavanca de ganho na rota de teste. A próxima busca é numa área densa e no passe de 1920x1080.
