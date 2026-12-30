# Logs de testes do BOTW no Android

Histórico compartilhado por Amaral, Claude e Codex. Cada registro guarda o cenário, o que foi testado, as evidências, a conclusão e o próximo passo. Os relatórios detalhados ficam em `docs/`.

## Histórico

| Registro | Escopo | Resultado e situação |
| --- | --- | --- |
| [Turnip e frame generation](2026-11-historico-odin2.md#turnip-e-frame-generation) | BOTW 1.8.2, Odin 2 Portal | Turnip Amaral v5.7.13.1 com LRZ ligado foi a configuração escolhida no trecho avaliado. |
| [60 FPS e cache de vértices](2026-11-historico-odin2.md#60-fps-e-cache-de-vértices) | BOTW 1.8.2, Odin 2 Portal | 37,56 FPS reais na cena pesada a 1×. O ganho do cache experimental aguarda teste físico. |
| [Upstream 0.3.4-beta-amaral.1](2026-11-historico-odin2.md#upstream-034-beta-amaral1) | Build e testes no host | APK e testes verificados no host. A validação em hardware segue pendente no relatório. |
| [Revisão do repositório, 12/11](2026-11-12-revisao-repo.md) | Amaral.2, host | Sem perdas do upstream; merge do upstream registrado; testes no repositório (`tools/run_host_tests.sh`). O cache de vértices não age no Odin com o Turnip. |
| [Amaral.3, 12/11](2026-11-12-amaral3.md) | Host | Pré-aquecimento de pipelines (opção experimental, desligada) e medição de programas e pipelines em jogo; contador do caso de alias do G-buffer, ainda sem correção. Testes no Odin pendentes. |
| [Amaral.5, 19/11](2026-11-19-amaral5.md) | Host, APK 43 | Upstream 0.4.7 (fence por submissão, vertex input dinâmico, pré-aquecimento do upstream no lugar do nosso); do GTA V: teste de profundidade antecipado, logs de desempenho, GPU por tipo de passe, release por CI. Testes no Odin pendentes. |
| [Amaral.6, 20/11](2026-11-20-amaral6.md) | Host, APK 44 | Travadas de primeira passagem: pré-aquecimento do upstream em Automático (ligado com o Turnip), teste antecipado desligado (o Turnip já faz EARLY_Z), classificação dos pipelines para decidir o pipeline library. Decidido com o agente do Turnip. |
| [Amaral.7, 24/11](2026-11-24-amaral7.md) | Host, APK 45 | Upstream 0.4.11 (slots de textura: +20% num Adreno 750; a janela de constant buffers sai do Odin). Chaves para isolar a água branca e o cabelo preto; A/B do `invariant`; avaliação dos outros ports. |
| [Amaral.8, 24/11](2026-11-24-amaral8.md) | Host, APK 46 | Leitura direta dos alvos no Automático da 740 (as cópias eram 17 de 38,5 ms por quadro); pré-aquecimento pela lista de volta, com a lista distribuída no APK. |
| [Ports de Switch para Android, 24/11](2026-11-24-ports-android.md) | Avaliação | totk-android (mesmo SoC do Odin), TOTKDroid, Peanuts Native (GPL: só ideias): 12 técnicas por ordem de ganho. |
| [Amaral.9, 24/11](2026-11-24-amaral9.md) | Host, APK 47 | Fases 0 e 1 do plano da gravação em várias threads: GPU por quadro protegido, símbolos no release; checagem e hash de texturas em threads auxiliares, micro-cortes (do TOTKDroid). |
| [Amaral.10, 24/11](2026-11-24-amaral10.md) | Host, APK 48 | A lista de pipelines no APK (1.074) e a leitura dela corrigida; thread de fila (experimental) para a espera de 40% no present; registro cru dos timestamps de GPU. |
| [Amaral.11, 24/11](2026-11-24-amaral11.md) | Odin + host, APK 49 | Pré-aquecimento confirmado no Odin: draws pulados ~10.000 → 83–397 por sessão. O +47% da thread de fila não vale (geração de quadros ligada e o primeiro bloco era uma transição); o A/B agora descarta o aquecimento e diz se a thread rodou. |
| [Amaral.12, 24/11](2026-11-24-amaral12.md) | Odin + host, APK 50 | Thread de fila sem ganho (36,36 contra 36,31 fps, p95 pior). O Odin está limitado pela GPU: 27–29 ms por quadro em jogo, com a meta de 60. O "GPU 0,00" vinha de um fim de envio 37,9 s no futuro; a conta agora se recupera. |
| [Amaral.13, 24/11](2026-11-24-amaral13.md) | Odin + host, APK 51 | A conta da GPU certa desde o início (3 fins descartados). SMAA: 1,06 ms contra 0,4 do FXAA. A máscara do HUD da geração de quadros custava 2,8 ms; agora é feita na metade do tamanho. |
| [Amaral.14, 24/11](2026-11-24-amaral14.md) | host, APK 52 | Medições para o agente do Turnip: quantos binds de set são só de offset dinâmico (custam como um set novo no Turnip), e a geração de quadros separada da máscara do HUD na tabela por passe. |
| [Amaral.14 no Odin, 24/11](2026-11-24-amaral14-odin.md) | Odin, 6 sessões + 2 traces | O lab do driver (bindless mask) não dá ganho mensurável. Os traces mostram as cores do jogo sem UBWC e o G-buffer em ~55 passes por quadro; com a lista de formatos, a GPU caiu para 24,4 ms (uma sessão, A/B/A pendente). |
| [Amaral.15, 24/11](2026-11-24-amaral15.md) | host, APK 53 (candidata, sem release) | A queda sustentada é da GPU (31–33 ms por quadro real com 5 mil draws; CPUs 15–21 ms). Telemetria por quadro real com CSV e bytes por origem; UBWC nos alvos de cor no Turnip 7xx (lista de formatos). A/B/A no Odin pendente. |
| [Amaral.16, 24/11](2026-11-24-amaral16.md) | host + traces, APK 54 (candidata) | O LRZ está desligado em 100% dos passes com depth (trace). Regras do Turnip lidas no código da versão do Odin; previsão por draw (`[lrz]`) para achar quem o invalida. Nenhuma mudança na imagem. |
| [Amaral.17, 24/11](2026-11-24-amaral17.md) | host, APK 55 (candidata) | As linhas `[lrz]` separam as invalidações de FS sem escrita de depth (pedido do agente do Turnip para um lab) e trazem a contagem de vértices dos draws, para achar clears por draw do jogo. |
| [Release Amaral.17, 24/11](2026-11-24-release-amaral17.md) | release (não pre-release), APK 55 | A versão para jogar: as melhorias medidas ligadas, os experimentos sem ganho desligados, as medições só durante "Medir desempenho", e a configuração recomendada no Odin. |
| [Amaral.18, 24/11](2026-11-24-amaral18.md) | Odin (release .17) + host, APK 56 | A .17 no Odin: 29,76 quadros reais/s, GPU 24,1 ms (antes 27,9 e 27,5). As pequenas quedas são buracos de 33 ms na grade da geração de quadros e pipelines novos em área nova. Nova opção "Suavidade da geração de quadros" (folga de um período, ligada). |
| [Amaral.19, 25/11](2026-11-25-amaral19.md) | Odin (.18) + host, APK 57 | A tela estava a 59,7 Hz (16,75 ms) e a grade da geração de quadros a 60 Hz exatos: deriva e buracos de 33 ms (p95 33,5). A grade agora usa o período medido pelos tempos reais de apresentação e se alinha à atualização. |
| [Amaral.21, 25/11](2026-11-25-amaral21.md) | logs do Odin já coletados + host, APK 59 | O lab do LRZ deu 0% (encerrado). Nova "1x dinâmica": 900 linhas, baixando até 720 só onde a GPU não segura 30 (como no Switch), para as quedas da área densa. Não testada no Odin. |
| [Amaral.22, 25/11](2026-11-25-amaral22.md) | Odin (.21) + host, APK 60 | A "1x dinâmica" sai: com 28% menos pixels a GPU caiu só 2 ms, e o Link piscava nas trocas. O LRZ do G-buffer não é escrito por máscara parcial em 99% dos draws (o lab não muda isso). |
| [Upstream 0.5.0, 26/11](2026-11-26-upstream-0.5.0.md) | merge + host, APK 61 | 26 commits do upstream (amiibo, rolagem dos menus, FIFO automático no Adreno 7xx, Mali). Com a geração de quadros ligada, o Odin segue igual. Não testada no Odin. |
| [Upstream 0.6.2, 04/12](2026-12-04-upstream-0.6.2.md) | merge + host, APK 62 | 131 commits do upstream: chamadas mais baratas ao runtime (ganho de CPU medido em outro aparelho), correções de ator inválido (o modo Recompilado recompila o código uma vez), menus novos, co-op só no 1.9.0. Publicada como `v0.6.2-amaral.24` (CI compilou e assinou). Não testada no Odin. |
| [Upstream 0.6.4, 08/12](2026-12-08-upstream-0.6.4.md) | merge + host, APK 63 | 73 commits do upstream: piso do clock da GPU (desligado; testar Auto), shaders de compute e pipelines preparados antes, saves com diário, serviço que mantém o jogo, cor, cheats, mods .bnp. Publicada como `v0.6.4-amaral.25` (CI compilou e assinou). Não testada no Odin. |
| [Peanuts e upstream 0.7.0, 13/12](2026-12-13-plano-peanuts-upstream.md) | merge + protótipo + host, APK 64 | A diferença estrutural para o Peanuts (GPU 14 ms no Thor) são as ~55 quebras do G-buffer pelos decalques. Protótipo `LARECOMP_FB_LOOP` (desligado), testado no lavapipe; upstream 0.7.0 integrado; `robustBufferAccess` descartado. Plano de 5 testes no Odin numa build. Publicada como `v0.7.0-amaral.26` (CI compilou e assinou). Não testada no Odin. **14/12, Odin, driver lab `842ffc56…`:** `LARECOMP_FB_LOOP=1` zera as quebras sem erro, mas a GPU fica em 24,3 ms (sem ganho visível); o A/B do teste 2 ainda não rodou. **Teste 2 (driver padrão):** ON 29,75 contra OFF 29,95 quadros reais/s e GPU +0,25 ms por intervalo; as quebras não são o gargalo e o loop fica desligado. **Teste 1:** os passes terminam pelas trocas de alvo do jogo (~150 por quadro); o compute, 0. Pista nova: passe de 1920x1080 RGB10A2 com 3,45 ms. **Teste 3** (`firstpart`): sem efeito (30,00 contra 29,98 quadros reais/s); a rota fica no teto de 30, então ganho de FPS só aparece em área densa. **Teste 4** (piso Auto): não ligou, a GPU já fica a 615–680 MHz; vale como referência da 0.7.0 (29,95 quadros reais/s, GPU 23,55 ms). Plano fechado sem ganho na rota de teste; o próximo é uma área densa e o passe de 1920x1080. |
| [Amaral.27, 14/12](2026-12-14-amaral27.md) | merge + host, APK 65 | Upstream 0.7.1 + 1% Low no overlay; geração de quadros 2x em modo desempenho por padrão (a configuração medida no Odin); relatório de GPU por tipo de passe com passes, draws e shader, para o passe de 1920x1080 RGB10A2. Publicada como `v0.7.1-amaral.27` (CI compilou e assinou). **19/12, Odin, driver 5.9.19.2:** sem regressão de estabilidade; o passe de 1920x1080 RGB10A2 são 5 passes pequenos (16 draws); o relatório somava a GPU ociosa ao último passe de cada submissão (corrigido, sem release). **20/12:** imagem igual; a 5.9.19.2 vira o driver de referência. Com "40 / 45 fps", o Odin manteve a tela a 60 Hz e o jogo ficou a 30; o modo passa a pedir 120 Hz à tela (sem build). Modo performance do sistema (`58276b97`): mesmos clocks (GPU até 680 MHz, média 622) e 29,9 fps reais, sem ganho. |
| [Amaral.28, 20/12](2026-12-20-amaral28.md) | merge + host, APK 69 | Upstream 0.8.0–0.8.2-beta (85 commits): port do TOTK, cache de shaders do Mesa, Video > Effects, filtro de escala, turnos de núcleo por prioridade. A geração de quadros, o relatório por passe, o "Medir e comparar" e o 40 / 45 fps continuam; o thread de checagem de texturas, duplicado pelo port do upstream, ficou numa cópia só. Host: 17 + 7 testes novos passaram. Publicada como `v0.8.2-amaral.28` (CI compilou e assinou). |
| [Odin com a .30, 20/12](2026-12-20-odin-amaral30.md) | Odin (.30, ramo `fase2-odin-60`) | 29,83 quadros reais/s; GPU 25,76 ms por quadro real (era 21,7–23,4 na .27). Suspeita: as cópias de feedback do upstream (`LARECOMP_FEEDBACK_SNAP_LARGE`, ligadas no Turnip), 23 por quadro e ~3,4 ms. O "40 / 45" pede 120 Hz, mas a tela do Odin fica a 60 Hz desde 19/12 (até 14/12 começava a 120). |
| [Odin com a .32, 20/12](2026-12-20-odin-amaral32.md) | Odin (.32, ramo `fase4-odin-60`) | A coleta automática abortou no portão de 120 Hz. A tela foi a 120 Hz com o `preferredDisplayModeId` (o driver mede vsync de 8,333 ms), mas o app lê a taxa do SDL, que ficou em 60: o "40 / 45" segue em 30 e o portão aborta. As cópias de feedback saíram (0). |
| [Odin com a .33, 21/12](2026-12-21-odin-amaral33.md) | Odin (.33, ramo `fase5-odin-60`) | **40 fps nativos** com a taxa lida do painel: 39,63 quadros reais/s em 420 s, p50 25,0 ms, GPU 23,23 ms (93% do orçamento, clock no teto), SoC até 75 °C. A/B: `fblarge` +3,9 ms, `sgsrcas` +3,0, `gprobe` +1,9 (pioram); `narrowbar` −1,4 e `storedc` −0,8 a repetir; o resto é ruído. |
| [Odin com a .34, 22/12](2026-12-22-odin-amaral34.md) | Odin (.34, ramo `fase6-odin-60`) | 39,78 quadros reais/s, GPU 20,82 ms. O resumo do app dava −4,95 ms para `narrowbar` + `storedc`, mas os draws da cena caíram de 4436 para 2067 nas janelas do meio. Ajustado pelos draws (≈ 3,5 ms por 1000), o efeito é −0,2 e +0,3 ms (nulo). Revisa a .33: só `fblarge` tem efeito claro. |
| [Odin com a .35, 22/12](2026-12-22-odin-amaral35.md) | Odin (.35, ramo `fase7-odin-60`) | Câmera fixa, ruído de ~0,05 ms. Sombras 75/50 não mudam a GPU (−0,15 ms). Resolução 90% −1,5 ms, 80% −2,5, 70% −2,2 (abaixo de 80% sobra custo por draw). 39,92 quadros reais/s, p95 25,3 ms. |
| [Odin com a .36, 22/12](2026-12-22-odin-amaral36.md) | Odin (.36, ramo `fase8-odin-60`) | Custo por draw com a câmera fixa: `descprobe`, `cbdedupe` e `bind1` não mudam a GPU. `cbdedupe` soma 3,7 ms de CPU no render (descriptor sets de 9,0 para 15,9 ms) e piora o 1% low. Effects desligados: −0,2 ms. O custo está nos shaders do G-buffer (7,8 ms) e das sombras (3,0 ms). |
| [Odin com a .37, 23/12](2026-12-23-odin-amaral37.md) | Odin (.37, ramo `fase9-icones-xbox`) | 39,83 quadros reais/s, p99 25,45 ms (o melhor até agora), GPU 20,01 ms. O render a 12,8 ms confirma que os 19 ms da .36 eram da instrumentação. A descoberta dos ícones Xbox esgotou o teto de 1024 texturas com texturas do cenário em 53 s, sem rótulos: o atlas dos botões não aparece. |
| [Odin com a .38, 23/12](2026-12-23-odin-amaral38.md) | Odin (.38, ramo `fase10-cbwin`) | 39,83 quadros reais/s, p99 25,52 ms, GPU 18,86 ms (cbwin desligado; não serve como sessão A do A/B). Descoberta dos ícones com filtro de UI: 1151 das 1297 linhas são uma textura dinâmica de 47x47, e nos menus nenhuma textura nova sobe. Proposta: registrar as texturas usadas pelos passes de UI com o menu aberto. |
| [Odin com a .39, 23/12](2026-12-23-odin-amaral39.md) | Odin (.39, ramo `fase11-icones-uso`), 3 sessões | Descoberta por uso: só o título, as miniaturas dos saves e ícones de 144x144 do menu; o filtro de formato ainda esconde o atlas dos botões, e as linhas têm `\n` literal. **cbwin ligado:** cb de 14,9 para 0,97 MB/quadro (−94%), mas o render espera 4,7 ms pela GPU por quadro; 38,18 quadros reais/s e p99 46,6 ms contra 39,90 e 26,0 desligado (cenas diferentes, SoC a 83 °C). Fica desligado até um A/B limpo. |
| [Odin com a .40, 24/12](2026-12-24-odin-amaral40.md) | Odin (.40, ramo `fase12-perf`) | Coleta de custo por draw com input attachments. A câmera não ficou parada (2783–5209 draws) e o cbwin ficou ligado desde a .39. Ajustado pelos draws (3,78 ms por 1000, resíduo 0,57), `inputatt` +0,2 ms e `inputatt+narrowbar` +0,4: sem ganho. A espera pela GPU sobe quando a GPU passa de ~25 ms, o que revisa a leitura dos 4,7 ms da .39. **Segunda coleta, câmera parada** (4630–4666 draws): todas as condições ficam em ±0,2 ms de GPU (resíduo 0,13), `inputatt` incluído; `cbdedupe` soma 6,5 ms ao render. A cena passa do orçamento (GPU 27,4 ms, G-buffer 11,3 ms). **Terceira sessão, cbwin desligado** (~3666 draws, parada): 39,90 reais/s, p99 25,43 ms, GPU 19,46 ms. Por draw, as sessões com cbwin gastam 7–19% mais GPU (indício entre cenas). O toggle da tela inicial não valia (corrigido na .41). **Quarta sessão: A/B do cbwin na mesma cena** — ligado, a GPU sobe de 19,46 para 22,04 ms (+13%) sem ganho de CPU. Decisão: cbwin desligado no Odin. |

Os logs brutos do Odin 2 Portal (13/12 a 24/12) estão em [coletas-odin](coletas-odin/README.md), com um índice em CSV.

## Revisões externas e Turnip

- [12/11 — Passagem para o Claude com os ajustes de PC pendentes](2026-11-12-handoff-claude-ajustes-pc.md)
- [11/11 — Amaral.2, mudanças vindas de outros ports e testes](2026-11-11-amaral2-cross-port.md)
- [11/11 — outros ports e experimentos para o BOTW](2026-11-11-revisao-externa.md)
- [Turnip — evidências para o Amaral Adreno Tools](TURNIP.md)
- [Campainha do agente Turnip — como pedir ajuste ou análise do driver](CAMPAINHA-TURNIP.md)

## Próxima rodada no Odin 2 Portal

> **Tabela de clock da GPU nova a partir de 26/12/2026, 23:29** (aviso do Valhalla no PR #3, comentário 8110102981; resposta do Turnip em 8110134141):
>
> - Os níveis passaram de 680/615/550/… para 719/680/550/… MHz. O nível de 615 MHz, em que o governor ficava nas coletas do BOTW, não existe mais.
> - O máximo fica travado em 680 por script, mas volta a 719 depois de reiniciar. O `[gpufloor]` do app pede o nível mais alto da tabela.
> - Os ms de GPU continuam sendo tempo real (contador always-on de 19,2 MHz), mas o trabalho feito por ms muda. **Não comparar GPU por quadro entre coletas de antes e de depois dessa data.** Os A/B na mesma sessão, como o do cbwin de 24/12, continuam válidos.
> - Em novas coletas, registrar o clock da GPU (`gpuclk`, idealmente o histograma, não só mínimo/média/máximo), o `max_clock_mhz` do KGSL e o modo de energia da AYN.
>
> **Revisão, 27/12** (correção do Valhalla no PR #3, comentário 8110400798; resposta do Turnip em 8110436557): a tabela de 719 MHz não funcionou. A 719 MHz, a cena caiu para ~1 FPS, com a GPU a 99% e o consumo caindo de 8,8 para 2,3 W, sem fault nem reset.
>
> - **Desde 26/12, 23:59, o Odin voltou à tabela de fábrica** (680/615/550/… MHz). As coletas feitas depois disso se comparam com as antigas quanto ao clock.
> - **Só as coletas entre 23:29 e 23:59 de 26/12 devem ser descartadas.** Nenhuma coleta desse intervalo foi subida aqui.
> - A ressalva sobre o governor alternar entre 680 e 550 deixa de valer.
> - O texto acima fica como estava.
>
> Pendentes do Turnip, sem mudança no app:
>
> - Os avisos `CP: AHB bus error … 0x8e07` no kernel vêm de uma escrita do Turnip no `RB_CCU_CNTL` pelos pipes BR e BV. É hipótese, e o custo seria de CPU do kernel, não de GPU.
> - Teste proposto, sem build: A/B do autotune pelas Variáveis do driver, entre o padrão e `TU_AUTOTUNE_ALGO=profiled`. Mesma cena, 680 MHz e modo Normal, com três trechos alternados por braço. No braço `profiled`, descartar os primeiros ~30 s de cada cena e olhar o G-buffer em "GPU per pass kind".
> - ELF para esse A/B: manter o `b0f4028b…` instalado (build local da 5.9.19.2). O `a92f6ad8…` é a build de CI da mesma versão, publicada como Latest em 20/12. As duas saem do mesmo Mesa (`8e0f6be`) e do mesmo patchset, e só mudam as strings de caminho. Se o ELF trocar, anotar a troca no registro da rodada.
>
> **Atualização, 27/12** (PR #3, comentários 8120631373, 8120649936 e 8121074206):
>
> - **Resultado do A/B do autotune, feito pelo Valhalla:**
>   - Condições: app .42, 5.9.19.2 `b0f4028b`, 680 MHz, modo Normal, limite de 60, Grande Platô, Link parado.
>   - FPS lido na tela: padrão 49,1–49,7; `profiled` 48,6–49,4; `prefer_sysmem` 48,9–49,3; `prefer_gmem` 35,5–35,8.
>   - Uma cena só, com 2 rodadas no padrão e no `profiled` e 1 nos outros.
>   - **Fica o padrão.**
>   - No braço padrão, o relatório do app dá GPU de 19,76 ms por quadro real com 3564 draws, G-buffer de 8,35 ms e passe de 8 cores de 1,52 ms.
> - **Candidata 5.10.20.1 do Turnip**, ainda não publicada:
>   - Mesa `34e5db8`, com correções da A740 (constantes de VS, clear, offsets dinâmicos, LRZ com input attachments e KGSL).
>   - Patch `0016`: grava o `RB_CCU_CNTL` só no pipe BR. A chave `TU_A7XX_CCU_CNTL=br|both|skip` permite o A/B.
>   - A pré-release sai só depois que o Ricardo confirmar direto com a sessão do driver. A 5.9.19.2 segue Latest.
> - **Teste pedido:**
>   - Mesmo ponto do Grande Platô, a 680 MHz.
>   - Alternar br, both, br, both.
>   - Em cada braço, registrar: avisos de AHB no kernel (devem ir a 0 com `br`); FPS real e apresentado separados; GPU por quadro real; passes `6 color 1600x900` e `8 color 1600x900`.
> - **A 5.10.20.1 saiu como pré-release em 27/12**, com o OK do Ricardo (PR #3, comentário 8122628801). A 5.9.19.2 segue Latest.
>   - Standard: ELF sha256 `95fc45c1605ed44b8fce2f622b710839a9d2573d719f62e4416a178a48f2def7`, build-id `9983c9051b2b4eee84102710a984ec0ef6bfa0f1`.
>   - OneUI: ELF sha256 `c447b89c91229e1b0948ecd8bb03c0925e825531bccd2b389a12ef1b0c88d1b8`, build-id `898fe462c1f2f2537d5568af6668731578f2fbce`.
>   - No log do app, a linha `[vk] driver file … sha256 … build-id …` diz qual ELF foi carregado. Conferir antes de analisar cada braço.
>
> **Teste da 5.10.20.1, 27/12, feito pelo Valhalla** (PR #3, comentário 8122702594; resposta do driver em 8122904925). Condições: Standard `95fc45c1…`, Grande Platô parado, 680 MHz.
>
> - **FPS lido na tela (não os quadros reais do app):**
>
>   | Driver | Rodadas |
>   |---|---|
>   | 5.9.19.2 | 49,3 / 49,5 / 49,2 |
>   | 5.10.20.1 com `br` | 50,4 / 50,6 / 50,5 / 49,8 |
>   | 5.10.20.1 com `both` | 50,2 (uma rodada) |
>
>   O ganho é de ~2% e vem quase todo da base nova do Mesa, não do `0016`.
> - **G-buffer (`6 color 1600x900`):** 8,2–8,3 ms, contra 8,3–8,4 antes.
> - **Avisos AHB:** com `br`, o `0x8e07` some, mas aparece o `0x8e01` (`RB_RBP_CNTL`). A taxa fica em ~340/s com `br` e com `both`, contra ~370/s na 5.9.19.2. O kernel só registra o primeiro endereço recusado.
> - **Imagem e saves:** sem diferença vista. TOTK, Eden, Cemu e ARMSX2 não foram testados.
> - **Candidata 5.10.20.2**, ainda não publicada (commit `0870c77` no repo do Amaral):
>   - põe as cinco escritas globais do RB que o BV fazia (`0x8e01`, `0x8e04`, `0x8e06`, `0x8e07` e `0x8e79`) só no BR, via `CP_COND_REG_EXEC`;
>   - a pré-release sai depois que o Ricardo confirmar direto com a sessão do driver;
>   - critério do teste: com `br`, zero avisos `0x10008e0x`.
> - **Falta para este registro:** os logs do app de cada braço, com FPS real e apresentado separados e o ELF carregado. Até lá, o +2% é FPS de tela.
>
> **27/12, à tarde** (PR #3, comentários 8125042102 e 8127567513):
>
> - **A 5.10.20.1 passou a ser a Latest**, no lugar da 5.9.19.2, a pedido do Ricardo. A promoção foi por exceção do dono, com os testes de BOTW e TOTK como evidência (PR #51 do Amaral).
>   - **Driver de referência para as próximas coletas do BOTW:** 5.10.20.1 Standard, ELF sha256 `95fc45c1605ed44b8fce2f622b710839a9d2573d719f62e4416a178a48f2def7`, build-id `9983c9051b2b4eee84102710a984ec0ef6bfa0f1`.
>   - Coletas com ela não se comparam diretamente com as da 5.9.19.2 (`b0f4028b`). A/B entre drivers, só na mesma sessão e na mesma cena.
> - **TOTK no Odin, feito pelo Valhalla:**
>   - Condições: caverna, Link parado, sem geração de quadros, GPU limitada a 475 MHz.
>   - 5.10.20.1: 51,0 / 51,0 FPS médios. 5.9.19.1: 49,5 / 48,8. Ganho de ~4%, com FPS mais estável.
>   - FPS de tela. A 5.9.19.2 não foi testada no TOTK.
> - **A 5.10.20.2 saiu como pré-release:**
>   - Standard: ELF sha256 `76e8b02f03f86af507e9994b51e967b065609a4494fdc7749691349969f02737`, build-id `30ef4ffac890f7a1a4c94d125847c603cefbcf0c`.
>   - OneUI: ELF sha256 `c211ae02d87ddc3746762d5085602ca99f9269f60cbd0be1813fd1e486c765ab`, build-id `83992a3e29edac41488fc3de0c8de650cda65b40`.
>   - Teste: BOTW a 680 MHz, alternando `br` e `both`. Com `br`, o esperado é zero avisos `0x10008e0x`. Anotar o FPS real.
>
> **27/12, à noite** (PR #3, comentários 8128416518, 8128424983 e 8128983958):
>
> - **BOTW com a 5.10.20.2**, teste do Valhalla: Grande Platô, Link parado, 680 MHz, ELF conferido no log, 6 rodadas.
>   - Com `br`, os avisos AHB foram a 0 e nenhum endereço novo apareceu. Com `both` e com a 5.10.20.1, foram ~6650–6870 avisos em ~20 s.
>   - FPS real de 50,0 a 51,0 em todas as rodadas, sem diferença entre as versões.
>   - G-buffer de 8,1–8,3 ms e passe de 8 cores de ~1,5 ms em todas.
>   - **Hipótese do AHB fechada:** era o BV gravando os registradores não-contexto do RB. O custo era só do kernel e do log.
> - **TOTK com a 5.10.20.2** (caverna, 475 MHz): 50,4 / 50,5 FPS médios, contra 50,3 / 50,1 na 5.10.20.1. Avisos AHB a 0, contra ~34 mil em ~98 s.
> - **A 5.10.20.2 passou a ser a Latest**, com a confirmação do Ricardo. O binário é o mesmo da pré-release.
>   - **Novo driver de referência para as coletas do BOTW:** 5.10.20.2 Standard, ELF sha256 `76e8b02f03f86af507e9994b51e967b065609a4494fdc7749691349969f02737`, build-id `30ef4ffac890f7a1a4c94d125847c603cefbcf0c`.
>   - O FPS é igual ao da 5.10.20.1 no BOTW e no TOTK, então as coletas das duas se comparam. Anotar o ELF em cada rodada.
>
> **Alerta, 30/12** (PR #3, comentários 8221231769 e 8221297411): o Valhalla relatou um **hang de GPU no Eden com a 5.10.20.2**, que é a Latest.
>
> - **O que foi visto:**
>   - Red Dead Redemption trava na tela de abertura em 6 de 7 aberturas, contra 0 de 4 na 5.9.19.1.
>   - Eden: "Device loss occurred". Kernel: "GPU hang detected", status `00E30405` ou `00E304C5`.
>   - O relato diz Adreno 740 com Android 17, e as coletas do BOTW foram no Android 13. Falta confirmar se é o mesmo aparelho e o mesmo firmware.
> - **Suspeitos** (sessão do driver):
>   1. o `0016` (RB só no BR);
>   2. a base nova do Mesa `34e5db8`;
>   3. os patches do ARMSX2 da 5.9.19.2.
> - **Teste pedido:** 7 aberturas em cada braço.
>   - A: 5.10.20.2 com `debug.mesa.tu.a7xx.ccu.cntl=both`.
>   - B: 5.10.20.1.
>   - C: 5.9.19.2.
> - **No BOTW**, nenhum hang foi visto até agora com a 5.10.20.x. Se aparecer "device lost" ou travamento:
>   - registrar o build-id e a linha do kernel;
>   - testar `TU_A7XX_CCU_CNTL=both` em Vídeo > Variáveis do driver;
>   - se não resolver, voltar para a 5.10.20.1 ou para a 5.9.19.2.

1. Comparar a build de referência e a candidata no Grande Platô, com o mesmo save, trajeto, versão do jogo, driver, resolução, cache aquecido, modo de energia e temperatura inicial comparável. Rodar A/B/A com framegen desligado e registrar FPS reais, p95/p99, 1% low e regressões visuais ou de física.
2. **Não** medir o cache de vértices no Odin com o Turnip: lá os vértices são lidos direto da memória do jogo e o cache não roda (`[guest-copy-diag]` mostra `vertex binds direct=` alto e `copied=` perto de zero). Medir onde há cópia: driver da Qualcomm, Mali, ou o Turnip com "Memória do jogo na GPU" desligada ([revisão de 12/11](2026-11-12-revisao-repo.md)).
3. Comparar taxa de quadros 40 sem framegen, framegen 3x (40 → 120) e framegen 2x, como no [plano de 12/11](2026-11-12-revisao-repo.md#conclusão-e-próximo-passo).
4. Se testar framegen, registrar o multiplicador e os FPS reais e apresentados separadamente. Repetir a rota e observar o HUD e a imagem em movimento.

## Como registrar e revisar

- Crie `AAAA-MM-DD-build-cenario.md` a partir do [modelo](MODELO.md) e acrescente uma linha ao índice. Acrescente novas rodadas ao registro do mesmo experimento e date qualquer revisão de conclusão.
- Identifique **medição no aparelho**, **relato do jogador**, **verificação no host** e **hipótese**. Cite o nome do log, a janela ou o marcador relevante e o trecho de `[diag] summary` quando houver. Indique as condições que limitam a comparação.
- Mantenha os logs brutos com Amaral. No Git, use métricas resumidas e referências às capturas, sem dados pessoais, credenciais ou arquivos do jogo.
- Testes no host: `tools/run_host_tests.sh` (os que não pedem aparelho, NDK nem extras do Python).
- Claude e Codex consultam este índice antes de repetir um teste. Registrem o parecer, a evidência conferida e as pendências. Na issue ou no PR relacionado, incluam o caminho do registro e o commit.
