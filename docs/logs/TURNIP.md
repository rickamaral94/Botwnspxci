# Turnip — evidências para o Amaral Adreno Tools

Para pedir ajuste ou análise do driver ao agente Turnip, use a [campainha](CAMPAINHA-TURNIP.md).

Use este tópico para relacionar cada atualização do Turnip aos resultados no BOTW. Referencie o registro completo da rodada. A qualificação do driver segue o [registro em hardware](https://github.com/rickamaral94/Amaral-Adreno-Tools/blob/main/docs/tests/README.md) e a [política de evidência](https://github.com/rickamaral94/Amaral-Adreno-Tools/blob/main/docs/EVIDENCE-POLICY.md) do Amaral Adreno Tools.

## Evidência disponível

| Observação | O que ainda precisa ser isolado |
| --- | --- |
| **31/10, Odin 2, BOTW 1.8.2:** com LRZ ligado e 1×, o Amaral v5.7.13.1 registrou 28,0 FPS reais e o Turnip 26.2 R4 registrou 15,7. No R4, apareceram amostras em `ioctl`. | Mesa e patchset diferem. As amostras indicam onde investigar. Medir CPU e tempo de parede de gravação, submit e espera de fence, com GPU por passe na mesma janela. [Relatório BOTW](../AVALIACAO-TURNIP-2026-10-31.md) · [Auditoria Turnip](https://github.com/rickamaral94/Amaral-Adreno-Tools/blob/f080c4f9670bd258a8d755a23157c523fa465b50/docs/audits/2026-10-31-botwrecomp-turnip.md) |
| **LRZ:** na v5.7.13.1, ligado a 1× registrou 14,9 ms de GPU por quadro real. Desligado, em resolução dinâmica de ~0,55×, registrou 16,5 ms. | Alternar LRZ com resolução fixa e o mesmo ELF. Conferir profundidade, stencil, grama e decalques. |
| **04/11, v5.8.17.1:** 37,56 FPS reais a 1×, p95 de 32,26 ms e espera média de GPU da thread principal de 9,38 ms. A captura a 0,75× registrou 40,08 FPS com trajeto, cache e calor diferentes. Os intervalos de timestamps se sobrepõem. | Separar custo por passe da GPU, tradução no app, sincronização e submissão. Registrar draws, binds, uploads e passes na mesma janela. Usar a união de intervalos e tempos por passe quando disponíveis. [Análise dos logs](https://github.com/rickamaral94/Botwnspxci/blob/827a0db95821426f53b41b4ab1a5044bd2b95414/docs/BOTW-TOTK-60FPS-TRANSFER.md) |
| **Bind de pipeline:** a auditoria simbolizada encontrou um `memcpy` de 10.096 bytes em `tu_CmdBindPipeline`. O patch `0009-tu-program-state-pointer.patch` já integra a série Standard da 5.8.17.1. | A estimativa de ~0,4 ms por quadro segue preliminar. Para atribuir ganho ao patch, comparar duas builds do mesmo Mesa com apenas o `0009` alternado. Medir CPU por bind, binds por quadro real, p95/p99 e correção visual. [PR #39](https://github.com/rickamaral94/Amaral-Adreno-Tools/pull/39) · [Relato de hardware da 5.8.17.1](https://github.com/rickamaral94/Amaral-Adreno-Tools/blob/main/docs/tests/2026-10-31-v5.8.17.1-owner-smoke.md) |

## Comparação para a próxima atualização

1. **A** = Standard v5.8.17.1, Mesa `fd8ef2befafd01190e33f12dbfd109b924c8ebc3`. **B** = próxima candidata Standard. Confirmar o driver efetivamente carregado e anotar SHA-256 do ZIP e ELF, build-id, Mesa SHA e hash do patchset de ambos.
2. Fixar APK, BOTW 1.8.2 em modo Recompilado, save, rota de 60 s no Grande Platô, resolução 1×, framegen off, opções efetivas de heap, LRZ e in-place, modo de energia e cache aquecido separadamente para cada driver. Marcar início e fim da rota. Conferir imagem nos mesmos pontos.
3. Fazer cinco ou mais rodadas por variante em ordem balanceada AB/BA, com limite térmico definido previamente. Registrar FPS reais, 1% low, p95/p99, stutter, CPU main/render, espera de submit e fence, GPU por passe, memória, clocks e temperatura. Marcar métricas ausentes como `indisponível`. Registrar defeitos visuais, crashes e `device lost`.
4. Se houver diferença repetível, isolar uma variável em build de laboratório. Normalizar CPU por binds na mesma janela. Separar tempo de CPU e de parede no submit. Para defeitos de imagem, conferir também o caminho de cópia do app e buscar reprodução Vulkan válida.
5. Referenciar o commit do BOTW no ensaio do Amaral Adreno Tools e anotar aqui o link de volta quando houver um patch candidato. Manter capturas brutas com Amaral.

| Rodada | APK / aparelho / cena | Drivers e hashes | Métricas e estabilidade | Conclusão e link no Amaral Adreno Tools |
| --- | --- | --- | --- | --- |
| Próxima candidata | Odin 2 Portal Pro / Adreno 740 / Grande Platô | Referência v5.8.17.1; candidata a identificar | Pendente de coleta | Pendente de comparação |

## Candidata 5.9.19.2: dados do port pedidos pelo agente do Turnip (19/12)

- **Pedido:** PR #3, comentário `7877012993`. A candidata usa o mesmo Mesa da 5.9.19.1 (`8e0f6be`) com os patches 0011–0015 do Turnip do ARMSX2. Ainda não foi publicada; Amaral tem o ZIP local.
- **Fontes:** código em `0.7.1-amaral.27` (`db8241f`) e logs do Odin com o driver padrão (`409218094d…`): `817b1b11`, `fddf4be6`, `9365a5cd`.
- **Command buffers:**
  - anel de 16 submissões (`exec.c`, `SUBS`); cada uma tem um pool próprio, com um buffer principal e um de upload alocados uma vez;
  - quando a submissão volta, o pool é resetado inteiro (`vkResetCommandPool`, flags 0, sem RELEASE) e os buffers são gravados de novo, com `ONE_TIME_SUBMIT`;
  - ~10–12 submissões por quadro real;
  - o quadro tem ~3.500–4.000 draws, ~2.860–3.360 binds de descriptor set (~2.070–2.580 só com offsets novos) e ~26–30 dispatches;
  - não medimos os draws nem os bytes do maior buffer. O teto é o quadro inteiro, e o envio em partes (`LARECOMP_VK_FIRST_PART`) vem desligado.
- **`vkCmdBindPipeline` de gráficos:** ~435–460 por quadro real (`pipe_binds`), mais alguns da apresentação, do upscale e da geração de quadros.
- **`gl_FragDepth`:**
  - o tradutor escreve `gl_FragDepth` sem `layout(depth_*)`, então o SPIR-V só tem `DepthReplacing`, sem DepthGreater/Less/Unchanged;
  - só dois FS aparecem nos logs: `c93c917911a2356d` e `2be2b4c654bc45c0`. São triângulos de tela cheia em passes de 800x450 com teste de profundidade, de ~1 a 3 por quadro real;
  - o G-buffer e os decalques não escrevem: o LRZ continua válido em 125.407 dos 125.489 draws com escrita de profundidade do G-buffer;
  - o modo sysmem desses passes neste APK não foi medido. No trace da Amaral.14, o G-buffer era sysmem.
- **Orçamento de memória:**
  - o VMA é criado sem `VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT`, e `VK_EXT_memory_budget` não é habilitado;
  - `vmaGetHeapBudgets` roda uma vez a cada 2 s, na linha de estatística;
  - não há `vmaSetCurrentFrameIndex`.
- **Parecer:**
  - o 0011 se aplica ao padrão de reset e regravação, mas não sabemos se algum buffer passa de 4 MiB;
  - o 0013/0014 pode poupar CPU do driver nas ~450 trocas por quadro;
  - o 0012 não tem efeito;
  - o 0015 não se aplica sem `layout(depth_*)`. Mesmo com ele, só valeria para dois passes de 800x450.
  - Na rota de teste o jogo fica no teto de 30 reais, com a GPU em ~24 de 33 ms. O A/B 5.9.19.1 × 5.9.19.2 deve olhar a CPU da thread de render, não o FPS.
- **Próximo passo:** se Amaral rodar a candidata, fazer duas sessões de "Medir desempenho (60 s)" na mesma cena, uma com cada driver, registrando o ELF de cada uma.
- **Leitura do agente do Turnip (19/12, PR #3):** no BOTW, a 5.9.19.2 deve ficar dentro do ruído.
  - 0011: provavelmente não se aplica. Abaixo de 4 MiB por stream o Turnip já guardava o último BO, e a estimativa é de ~1–2 MiB por quadro, espalhados por 10–12 buffers.
  - 0013/0014: menos de ~0,2 ms dos ~15 ms de CPU, abaixo do que o A/B separa.
  - 0012 e 0015: não se aplicam.
  - **Próximo passo (substitui o anterior):** sem A/B de desempenho. Se Amaral instalar a 5.9.19.2, basta uma volta curta na rota de sempre para checar regressão (imagem, travamento, device lost), registrando o sha256 e o build-id do ELF.
- **Checagem no Odin (19/12, logs `d7dcd701` e `41720894`):** a 5.9.19.2 carregou com ELF sha256 `b0f4028b02e9d59bf4861c297ee1d27489c181619c4106ae13fb13ce4796cf08`, build-id `11fb57d50d48606b5ccfc7c78c837f97ed857e12`.
  - Em jogo, ~1 min no total: 29,9 fps.
  - Nenhum `VK_ERROR`, device lost ou mensagem de validação.
  - Sem regressão de estabilidade. A imagem depende do relato de Amaral.
  - Detalhes em [Amaral.27](2026-12-14-amaral27.md).
- **Imagem (20/12, relato de Amaral):** ficou igual à da 5.9.19.1. **A 5.9.19.2 (`b0f4028b…` / `11fb57d5…`) passa a ser o driver de referência no Odin.** As medições anteriores a 19/12 são da 5.9.19.1 (`40921809…`).
