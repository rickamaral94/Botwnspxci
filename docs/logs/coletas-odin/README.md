# Coletas brutas do Odin 2 Portal

Estes são os logs do app que Amaral enviou nas rodadas de 13/12 a 24/12/2026, sem edição. Ficam aqui para que este e outros projetos (ports Android de jogos com Turnip no Adreno 740, por exemplo) possam reler as medições e comparar com as suas.

- **Aparelho:** AYN Odin 2 Portal (QCS8550, Adreno 740), Android 13 da AYN, tela de 120 Hz.
- **Jogo:** BOTW 1.8.2 no modo Recompilado, com controle.
- **Configuração comum:**
  - 1x interno: cena de 1600x900, saída de 1920x1080, SGSR1;
  - FXAA;
  - LRZ ligado.
- **Drivers:** os Turnip do Amaral Adreno Tools, identificados pelo sha256 do ELF carregado:

| Driver | sha256 | build-id |
|---|---|---|
| v5.9.19.1 | `409218094d6c680d9d4ee706bac21ac77d0b2911a7657e4cf2ee5636dd25c6d7` | `bf956f6e9604a40d46bfa8762e3ead1a6aea6550` |
| v5.9.19.1_lab-lrzslots | `842ffc56…` | lab, arquivado |
| v5.9.19.2 | `b0f4028b02e9d59bf4861c297ee1d27489c181619c4106ae13fb13ce4796cf08` | `11fb57d50d48606b5ccfc7c78c837f97ed857e12` |

## Como ler

- **Nome do arquivo:** `AAAA-MM-DD_HHMM_<build>_<id>[-anterior].txt`, com a hora local de início.
  - O `id` é o mesmo que os registros em `docs/logs/*.md` citam.
  - `-anterior` é o `botwrecomp-log-previous.txt`: o log da sessão anterior à que enviou o arquivo.
- **`INDICE.csv`:** uma linha por coleta, gerada pelo próprio conteúdo dos logs com `python3 tools/coletas_indice.py`. Rode de novo ao acrescentar logs.
- **O relatório de medição** fica entre `===== performance diagnosis` e `===== end of the diagnosis`. Ele separa os quadros reais (os que o jogo desenhou) dos apresentados (os da tela, com os gerados).
  - "per real frame GPU" é o tempo de GPU ocupada por quadro real.
  - "GPU per pass kind" divide esse tempo por tipo de passe.
  - Até a Amaral.27, a GPU ociosa entre submissões era somada ao último passe de cada submissão. A linha `1 color 1920x1080 fmt 0x25` com 1 draw é esse artefato; a correção é o `cd3af72` e vale a partir da Amaral.28.
- **Taxa de quadros:** a linha `[diag] run:` escrevia "frame rate auto" também para "40 / 45", 20 e 120 fps; o erro foi corrigido depois da Amaral.28.
  - Para estas coletas, a taxa certa está nas linhas `[vk] Frame rate 40 / 45` e `[pace] frame rate set to`.
  - O `INDICE.csv` já lê as duas linhas.
- **Taxa da tela no início (`tela_inicio_hz`):** sai da primeira linha `[pace] display vsync`. Todas as coletas de 13/12 e 14/12 começam com a tela a 120 Hz (8,333 ms). Todas a partir de 19/12 começam a 60 Hz (16,667 ms), mesmo quando o jogo pede 120. Na `b35db973` (.32) a tela passa a 120 Hz 35 s depois; a coluna mostra só o início. Algo no sistema do Odin mudou entre 14/12 e 19/12 (taxa da tela nas configurações ou o modo de jogo da AYN).
- **Coletas A/B com a rota em movimento:** a GPU por quadro acompanha os draws por quadro da cena (≈ 3,5 ms por 1000 draws no Odin, `2026-12-22-odin-amaral34.md`). Compare janelas só depois de descontar os draws; as linhas `per frame: draws` de cada janela trazem o número.
- **Dados pessoais e arquivos do jogo:** os logs foram conferidos antes de entrar no repositório. Não há chaves, e-mails, endereços de rede nem arquivos do jogo; os caminhos são os do app (`/data/user/0/com.botwrecomp.android`, `Android/data/com.botwrecomp.android`).

## As coletas

| Arquivo | Build e driver | O que foi medido | Resultado principal | Análise |
|---|---|---|---|---|
| `2026-12-13_2125_amaral26_4ce833e3` | .26, lab-lrzslots | 120 s, A/B da fila de submissões; geração 2x, 60 | 29,99 reais/s; tela p50 16,72 ms; GPU 24,32 ms | `2026-12-13-plano-peanuts-upstream.md`, `TURNIP.md` |
| `2026-12-13_2125_amaral26_eaa8b37e-anterior` | .26, lab-lrzslots | sessão anterior (curta) | — | idem |
| `2026-12-13_2142_amaral26_6b39bc3d` | .26, 5.9.19.1 | 120 s, teste 2: A/B do laço de feedback (`fbloop`) | ON 29,75 vs OFF 29,95 reais/s; GPU +0,25 ms com ON | `2026-12-13-plano-peanuts-upstream.md` |
| `2026-12-13_2147_amaral26_817b1b11` | .26, 5.9.19.1 | 60 s, teste 1: fins de passe | ~97% dos fins são trocas de alvo do jogo | idem |
| `2026-12-13_2157_amaral26_fddf4be6` | .26, 5.9.19.1 | 120 s, teste 3: A/B `firstpart` | sem efeito | idem |
| `2026-12-14_1342_amaral26_9365a5cd` | .26, 5.9.19.1 | 60 s, teste 4: piso de GPU Auto | o piso nunca entrou; 30 reais / 60 apresentados; GPU 23,57 ms | idem |
| `2026-12-19_2054_amaral27_d7dcd701-anterior` | .27, 5.9.19.2 | sessão anterior | — | `2026-12-14-amaral27.md` |
| `2026-12-19_2057_amaral27_098d8ccc-anterior` | .27, 5.9.19.2 | 60 s, geração 2x, 60 (a maior parte em menu) | 29,79 reais/s; relatório por passe | `2026-12-14-amaral27.md`, `TURNIP.md` |
| `2026-12-19_2146_amaral27_60f6faf7` | .27, 5.9.19.2 | 60 s, geração desligada, "40 / 45" (aplicou 30) | 29,96 reais/s; GPU 21,68 ms | `2026-12-14-amaral27.md` |
| `2026-12-19_2151_amaral27_1786f237-anterior` | .27, 5.9.19.2 | sessão anterior, "40 / 45" (aplicou 30) | — | idem |
| `2026-12-19_2152_amaral27_b37ec47f` | .27, 5.9.19.2 | 60 s, geração desligada, "40 / 45" (aplicou 30: tela em 60 Hz) | 29,89 reais/s; GPU 21,78 ms | idem |
| `2026-12-19_2206_amaral27_58276b97` | .27, 5.9.19.2 | 120 s no modo performance do sistema, A/B da fila | 29,88 reais/s; GPU 23,38 ms, 615–680 MHz | idem |
| `2026-12-19_2304_amaral28_fd3ef1be-anterior` | .28, 5.9.19.2 | sessão anterior: reimportação do pacote e recompilação do código (642 s), "40 / 45" | a janela pede 120, a tela fica a 60 Hz | `2026-12-20-odin-amaral30.md` |
| `2026-12-20_0309_amaral30_b007b74c` | .30, 5.9.19.2 | 60 s, geração desligada, "40 / 45" (aplicou 30: tela em 60 Hz) | 29,83 reais/s; GPU 25,76 ms; 23,3 cópias de feedback por quadro | `2026-12-20-odin-amaral30.md` |
| `2026-12-20_2209_amaral32_b35db973` | .32, 5.9.19.2 | coleta automática A/B de 420 s, "40 / 45" (abortada no portão de 120 Hz) | a tela foi a 120 Hz (vsync 8,333 ms), mas o app leu 60 e ficou em 30; 29,97 reais/s; 0 cópias de feedback | `2026-12-20-odin-amaral32.md` |
| `2026-12-21_2221_amaral33_3870a0fd` | .33, 5.9.19.2 | coleta automática A/B completa, 420 s, "40 / 45" | **40 fps nativos**: 39,63 reais/s, p50 25,0 ms; GPU 23,23 ms; A/B por opção no log | `2026-12-21-odin-amaral33.md` |
| `2026-12-22_0637_amaral34_dd0017df` | .34, 5.9.19.2 | coleta focada de 240 s: narrowbar, storedc e os dois, ida e volta | 39,78 reais/s, GPU 20,82 ms; com o ajuste pelos draws da cena, nenhuma das duas opções tem efeito | `2026-12-22-odin-amaral34.md` |
| `2026-12-22_1803_amaral35_6c71f7d6` | .35, 5.9.19.2 | coleta de escala com a câmera fixa, 180 s: sombras 75/50, resolução 90/80/70%, ida e volta | sombras −0,15 ms; resolução 90% −1,5, 80% −2,5, 70% −2,2; p95 25,3 ms | `2026-12-22-odin-amaral35.md` |
| `2026-12-22_2215_amaral36_48e22394` | .36, 5.9.19.2 | coleta de custo por draw com a câmera fixa, 180 s: descprobe, cbdedupe, bind1, Effects, todas, ida e volta | nenhuma tira GPU; cbdedupe +3,7 ms de CPU no render; Effects −0,2 ms | `2026-12-22-odin-amaral36.md` |
| `2026-12-23_0549_amaral37_45a9e172` | .37, 5.9.19.2 | 60 s com ícones "Xbox" (descoberta `[texpatch]`) | 39,83 reais/s, p99 25,45 ms, GPU 20,01 ms, render 12,8 ms; descoberta esgotou o teto de 1024 texturas em 53 s | `2026-12-23-odin-amaral37.md` |
| `2026-12-23_0635_amaral38_db3770e3` | .38, 5.9.19.2 | 60 s com ícones "Xbox" (descoberta com filtro de UI), cbwin desligado, 15 s em menus | 39,83 reais/s, p99 25,52 ms, GPU 18,86 ms; 1151 das 1297 linhas são uma textura dinâmica de 47x47; nenhum upload novo nos menus | `2026-12-23-odin-amaral38.md` |
| `2026-12-23_2140_amaral39_c8043a7c` | .39, 5.9.19.2 | 60 s quase todo em menus, descoberta `[texpatch-use]` | 39,40 reais/s; 22 texturas usadas na saída (título, saves, 14 de 144x144 na abertura do menu); atlas dos botões ausente | `2026-12-23-odin-amaral39.md` |
| `2026-12-23_2143_amaral39_97a61d32` | .39, 5.9.19.2 | 60 s de jogo, cbwin desligado | 39,90 reais/s, p99 25,98 ms, GPU 21,03 ms, cb 14,9 MB/quadro, espera pela GPU 0,05 ms | idem |
| `2026-12-23_2146_amaral39_aad8eab4` | .39, 5.9.19.2 | 60 s de jogo, **cbwin ligado** | 38,18 reais/s, p99 46,56 ms; cb 0,97 MB/quadro (−94%), espera pela GPU 4,72 ms; SoC até 83 °C | idem |
| `2026-12-24_0621_amaral40_9d0cbeb8` | .40, 5.9.19.2 | coleta de custo por draw com 16 janelas (inputatt, inputatt+narrowbar), cbwin ligado, câmera não fixa (draws 2783–5209) | 36,96 reais/s; ajustado pelos draws, inputatt +0,2 ms e inputatt+narrowbar +0,4 (sem ganho); a espera pela GPU acompanha a carga da GPU | `2026-12-24-odin-amaral40.md` |
| `2026-12-24_0641_amaral40_0bdd03cc` | .40, 5.9.19.2 | a mesma coleta, câmera parada (4630–4666 draws), cbwin ligado, ícones desligados | 35,82 reais/s, GPU 27,36 ms; todas as condições ±0,2 ms (resíduo 0,13); cbdedupe +6,5 ms no render | `2026-12-24-odin-amaral40.md` |
| `2026-12-24_0758_amaral40_f2dec297` | .40, 5.9.19.2 | medição de 60 s, cbwin desligado, câmera parada (~3666 draws), ícones desligados | 39,90 reais/s, p99 25,43 ms, GPU 19,46 ms; a sessão mais estável no Odin | `2026-12-24-odin-amaral40.md` |
| `2026-12-24_0808_amaral40_06a79508` | .40, 5.9.19.2 | medição de 60 s, cbwin **ligado**, a mesma cena parada da anterior (~3575 draws) | A/B do cbwin: GPU 22,04 contra 19,46 ms (+2,58 ms, +13%), render igual, 39,90 reais/s nos dois | `2026-12-24-odin-amaral40.md` |

O `41720894` (19/12, 20:57) não entrou porque é o começo do mesmo arquivo do `098d8ccc` (conferido byte a byte). O `3095c295` também ficou de fora: é idêntico ao `b37ec47f`.
