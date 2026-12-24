# Fase 12 — performance: local tile read (input attachments) medido, amaral.40

Escolha: fusão de passes/local tile read antes de cbwin em anel. O cbwin atual corta 94% do upload
mas espera a GPU 4,72 ms (amaral.39, 23/12) e piora o p99; anel exige redesenhar a janela e a
sincronização, risco alto. O mecanismo de input attachment já existia atrás de
LARECOMP_FEEDBACK_INPUT_ATT (rpcompat.c, glsl_input_att.h), nunca medido no Odin: draws que leem um
alvo de cor que o próprio passe escreve leem via subpassLoad no mesmo passe, com barreira BY_REGION,
em vez de quebrar o passe e reler da memória — ataca os ~125 passes de 1 draw, o idle entre
submissões (~1 ms) e parte do G-buffer (~7,8 ms) numa GPU tile-based.

O que entrou, tudo desligado por padrão, nenhum default alterado:
- Coleta de custo por draw estendida: 16 janelas de 15 s (base/descprobe/cbdedupe/bind1/efeitos
  off/todas/inputatt/inputatt+narrowbar, ida e volta), câmera fixa, gate 120 Hz no 40/45.
- vk_feedback_input_att() respeita a janela da coleta (diag_collect_ab("inatt")); fora dela, só o
  env LARECOMP_FEEDBACK_INPUT_ATT, como antes.
- Botão/textos atualizados para 4 min. Bump amaral.40, versionCode 81.

Sem promessa de ganho: só o log do Odin diz. Se inputatt não converter, próximo é cbwin em anel.
