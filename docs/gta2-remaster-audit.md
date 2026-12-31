# Auditoria do GTA2 nativo para macOS

Data: 27 de novembro de 2026. Escopo: Fase 0 do pedido GTA 2 Remastered.

O GTA2 existente já executa código ARM64 e rasteriza por Metal. A auditoria
encontrou construtores e um destrutor ausentes no dispatch, recuperados do
executável original conforme as seções de correções abaixo. Os cenários Classic
validaram movimento, input de ataque, pausa e um ciclo de status save/load no
templo. Gamma também passou a armazenar
e aplicar a rampa real do jogo, com testes de pixels e da ABI. A apresentação ainda transfere
o framebuffer da GPU para a CPU e de volta à GPU. A prioridade é validar a
fidelidade do renderer existente antes de substituí-lo ou adicionar efeitos.
A Fase 1 não está validada.

O pedido recebido termina em “Separ”, no início da Fase 5. Os requisitos
posteriores a esse ponto não estavam disponíveis.

## Versões e critérios de evidência

| Componente | Versão examinada |
|---|---|
| Este repositório, baseline limpo | `5a28513c9e5eddbc058de0a6c84f390cb89eebda` |
| pcrecomp local, sem alterações | `1f2ec771184a0efee103cdc60a69d6eed1f970c1` |
| GTA2 Recompiled, código público | `f0dbee94e659631be99fa36f2472a33e11dae6b4` |
| winrecomp da referência | `dc5527f788d697cb4682aa1711c960c5be1d6f87` |
| Máquina de execução | Apple M4 Pro, ARM64, macOS 27.0.1 |
| Jogo local | freeware, timestamp PE `0x408EC2AC`, entrada `0x004D84F9` |

“Implementada e validada” significa observação nesta auditoria, no cenário
descrito; não significa cobertura integral do jogo. “Implementada, mas não
validada” significa implementação localizada no código, sem execução que a
comprove. “Implementada parcialmente” indica lacunas concretas. “Ausente”
indica ausência no caminho auditado. “Bloqueada” indica um impedimento para
a validação ou uso especificado.

A referência foi inspecionada estaticamente, incluindo seu runtime. Não foi
executada em outra plataforma nem instalada uma pilha Vulkan neste Mac.
Por isso suas funcionalidades não recebem validação de execução nesta matriz.

## Arquitetura e recompilação

O caminho macOS de `CMakeLists.txt` retorna antes dos targets Windows.
`src/engine`, `src/video/ddraw_shim.c`, `src/sound` e `src/remaster/present.c`
não são o runtime gráfico utilizado pelo GTA2 neste Mac.

O caminho ativo é:

```text
gta2.exe traduzido para C → gta2_dispatch → win32hle
                        → dmavideo.dll traduzida → DirectDraw
                        → d3ddll.dll traduzida → Direct3D 6
                                              → d3d_metal.m ou d3d_raster.c
                                              → framebuffer → screen.c / SDL
```

`src/macos/gta2_main.c` mapeia o PE do usuário e suas duas DLLs, resolve
imports, registra Miles e DirectPlay e entra no código recompilado. Os endereços
de imagem são `0x00400000`, `0x01000000` e `0x00E00000` respectivamente.
O dispatch mesclado tem 30.680 entradas no baseline. GTA2 usa registradores
locais e tracing; as opções rápidas de caches e x87 aplicadas ao target GTA1
não estão igualmente habilitadas no target GTA2.

O contrato de memória do pcrecomp reserva 4 GiB de espaço virtual a partir de
`0x100000000000`. Isso não equivale a 4 GiB de RAM residente: páginas são
comprometidas conforme necessário. O runtime mantém heap e ponteiros de 32 bits
do guest, convertidos pelo endereço base para ponteiros do host.

Os arquivos `work/*.lift_stats.json` registram zero erros de geração, mas o
lift do executável tem instruções não implementadas e regiões sem terminador; dmavideo
tem `fnstenv`/`fldenv` não implementados. Contagens não provam que essas regiões
são executadas. Zero erros de geração e zero imports pendentes não provam
cobertura das chamadas indiretas.

A referência mantém o jogo traduzido, mas substitui `Vid_*` e `gbh_*` por
implementações próprias. Usa winrecomp, SDL3 e Vulkan, com Bink traduzido.
O nosso projeto conserva mais código original das DLLs e usa SDL2/FFmpeg.
Trocar todo o runtime para copiar funcionalidades da referência seria uma
migração ampla, desnecessária para obter Metal e arriscada para GTA1/London.

## Renderização e recursos

### Metal existente

`pcrecomp/runtime/win32hle/d3d_metal.m` já contém dispositivo, command queue,
pipelines de render e compute, cache de pipelines por blending, estados de
depth e buffers de vértices compartilhados reciclados após conclusão da GPU.
Agrupa primitivas consecutivas com estado igual, preservando a ordem recebida.
Não há batching semântico separado de carros, pedestres ou tiles, atlas global
de assets do jogo ou instancing nesse backend.

As superfícies têm registros GPU com texturas BGRA8, depth opcional, texture
de cor e máscara de color key, gerações e estado de sincronização. Texturas
com conteúdo alterado podem receber novos recursos para preservar draws já
enfileirados. Isso é correto como estratégia de lifetime, mas precisa de
contadores para medir recriações e consumo durante animações.

O shader converte coordenadas de tela em clip space, inverte Y e usa
`w = 1/rhw` para interpolação em perspectiva. Implementa operações de cor e
alpha do estágio 0, color key, point/bilinear manual, alpha test, fog e specular.
Depth e blending ficam no pipeline Metal. Não há sampler hardware nesse
caminho de leitura manual, nem anisotropia ou mipmaps.

O suporte a depth do backend não autoriza ligar depth no GTA2: a interface
GBH original usa principalmente a ordem de pintura. Agrupar por textura
reordenando polígonos pode quebrar edifícios, sombras, sprites e transparências.
Os documentos GBH da referência descrevem os estados e layouts; as DLLs
originais traduzidas continuam sendo a referência comportamental local.

### Apresentação e gargalos

O backend faz renderização offscreen. `show_flip()` executa um kernel de pack
para um buffer compartilhado; `m_frame()` entrega pixels à CPU; `screen.c`
converte formatos quando necessário e chama `SDL_UpdateTexture`, seguido de
`SDL_RenderPresent`. O SDL escolheu Metal na execução observada.

Portanto há Metal nativo na rasterização e na apresentação SDL, mas não uma
entrega direta da textura renderizada ao drawable. Memória unificada não
elimina o pack, a conversão CPU e a nova atualização da textura. Há chamadas
`waitUntilCompleted` no flip, sync, liberação e alguns downloads; o desenho
assíncrono existente não garante ausência de stalls.

Correção posterior, medida com contadores (seção “Fase 1” abaixo): no GTA2
esse pack do flip nunca chegava a executar. O jogo mantém o back buffer
travado entre quadros, e cada lock baixava o quadro inteiro da GPU, com
espera, antes do flip; o quadro era então apresentado a partir da memória.
O parágrafo acima descreve o código do runtime, não o caminho que o GTA2
percorria.

O software usa rasterização por bounding box, interpolação em perspectiva,
conversão de formato e shading por pixel, com trabalho por bandas. É útil
como referência visual, não como caminho desejado para resoluções altas.
A amostra CPU coletada mostrou `dv_EndScene → d3d_raster_flush → run_band →
d3d_raster_triangle → shade/sample` dominando a thread principal.

`HLE_D3DFPS` mede cenas Direct3D, não frames efetivamente exibidos, ticks ou
latência. Seu contador de triângulos usa estado estático entre dispositivos;
na troca menu/cidade apareceu um valor impossível de milhões de triângulos
por cena. Descartar essa janela para contagens de geometria.

### Luz, sombras e gamma

As DLLs originais permanecem responsáveis pela iluminação e preparação das
primitivas. GBH já dispõe de ambient e luzes pontuais em CPU, antes do draw;
isso é distinto de uma nova implementação de iluminação remasterizada.
Sombras e sprites existentes devem manter ordem e alpha originais.

No baseline, `gamma_SetGammaControl()` retornava sucesso sem aplicar a rampa,
e `gamma_GetGammaControl()` sempre produzia identidade. Essa lacuna foi
corrigida por `gta2_gamma_hle.c` e um filtro de apresentação exclusivo do GTA2,
descrito abaixo. A validação cobre rampas e saída em Metal/software; fades e
todos os modos de escala ainda precisam de cenários específicos.
DirectMusic também aceita interfaces para passar a
verificação de versão, sem implementar o serviço completo. Essas respostas
permissivas não foram adicionadas nesta auditoria.

## Lógica, câmera e tempo

O intervalo original localizado em `sub_0045A460` é 33 ms no single player
normal, aproximadamente 30,30 ticks/s, com modo debug de 11 ms e intervalo de
rede próprio. O scheduler está em `sub_00462A30`; o tick passa por
`sub_00461930` e o desenho por `sub_00461960`. Não se deve aplicar a explicação
de 23,3 FPS de GTA1 ao GTA2.

A referência possui interpolação de posições de câmera e sprites entre ticks
de 33 ms, com restauração após desenhar e tratamento de saltos. Seus documentos
de engenharia reversa incluem hipóteses antigas sobre listas de sprites;
o código atual afirma que elas são reconstruídas no draw. É necessário medir
isso no nosso lift, além de RNG, efeitos colaterais, pausa, teleporte e rede.
Desligar o limitador ou reduzir o intervalo para 16/8 ms acelera a simulação.

`--res` local semeia o registro do Manager e troca o modo de vídeo. Não há
hooks GTA2 de projeção, culling e HUD em `patch_gen_gta2.py`, cujo mapa de hooks
está vazio. Aceitar 1920x1080 não prova widescreen correto: a câmera original
tem constantes 640/480 e escala horizontal. Também não prova UI independente.

O widescreen da referência altera `sub_0041E7A0` para todas as câmeras, incluindo
retângulos usados em testes de visibilidade da lógica. Sua documentação aponta
risco de mudar geração e descarte de tráfego/pedestres; o código atual não se
restringe à câmera de render. Além disso, a lista por camada tem capacidade
de 1.500 tiles e requer medição em ultrawide e zoom máximo. Essa adaptação
não pode ser importada diretamente sob a exigência de preservar comportamento.

## Áudio, input, saves e rede

Miles é respondido por `src/macos/gta_mss.c` e `gta_mixer.c`: áudio SDL,
samples, timers, streams WAV e decode IMA ADPCM. A execução inicializou saída
22.050 Hz, 16 bits, estéreo; carregou música, rádio e vocals. Isso valida
inicialização/carregamento, não qualidade auditiva, sincronismo ou ausência de
underruns. O modelo 3D oferece 16 samples, distância e pan aproximados; sem EAX.
Streams são decodificados inteiros em memória, relevante para RAM e cargas.
Bink por FFmpeg inicializou vídeo e áudio, sem avaliação audiovisual completa.

Input usa eventos SDL e interfaces Win32/DirectInput do runtime, além do
gamepad mapeado às teclas GTA2 em `gta_pad.c`. Há um handler antigo de erro de
DirectInput8 no arquivo, mas sua mera presença não prova uso: distinguir
registro ativo de código residual. O roteiro `GTA_KEYS` foi observado no log;
não substitui teste físico de teclado, controle, hotplug e remapeamento.

Saves do jogo continuam pelo filesystem do runtime e pelo código original.
O round trip no templo foi executado após a auditoria inicial, conforme a
seção de validação Classic abaixo. Não foi realizado ensaio de interrupção de escrita.
Na referência, `runtime/src/win32/kernel32.c` escreve substituições em arquivos
temporários, sincroniza e renomeia ao fechar, com roteamento para pasta de saves;
isso é uma melhoria concreta a adaptar com testes de falha e compatibilidade.

Nosso DirectPlay usa estrela TCP em `gta_net.c`; GTA2 registra seus shims,
mas não expõe `--join/--port` como o host GTA1. A sessão GTA2 entre dois peers
não foi validada. A referência tem `DirectPlayCreate` indisponível em
`runtime/src/win32/misc.c`; não constitui evidência de multiplayer funcional.

## Matriz comparativa

A matriz registra o estado após as correções e os cenários Classic descritos abaixo. A validação
local se limita aos cenários descritos; os problemas do baseline e os
resultados posteriores estão separados nas seções de evidências e correções.

| Funcionalidade | Nosso GTA2 macOS | GTA2 Recompiled | Evidência ou limite |
|---|---|---|---|
| Host ARM64 e mapeamento PE | Implementada e validada | Implementada, mas não validada | `file`, execução e imports locais; referência possui caminho Android |
| Cobertura da recompilação | Implementada parcialmente | Implementada, mas não validada | Construtores recuperados; instruções não suportadas e caminhos longos ainda exigem validação |
| Intro e menu | Implementada e validada | Implementada, mas não validada | Metal, Bink e menu alcançados; não cobre todas as opções |
| Entrada na cidade | Implementada e validada | Implementada, mas não validada | Acesso em Metal e software sem misses nos testes corrigidos; não comprova todas as missões |
| Renderer Metal | Implementada e validada | Ausente | Dispositivo M4 Pro e draw; paridade completa pendente |
| Renderer software selecionável | Implementada e validada | Ausente | `GTA2_SOFTWARE_D3D=1`, cidade capturada |
| DirectDraw e Direct3D 6 | Implementada parcialmente | Ausente | Local via HLE; referência substitui APIs por Vid/GBH nativos |
| Backend Vid e GBH próprio | Ausente | Implementada parcialmente | Referência ainda tem exports sem implementação completa |
| Buffers e cache de pipelines GPU | Implementada, mas não validada | Implementada, mas não validada | Implementações localizadas, sem stress de lifetime |
| Batching mantendo ordem | Implementada, mas não validada | Implementada, mas não validada | Estado consecutivo; sem prova de todas as transparências |
| Sprites, tiles e edifícios | Implementada e validada | Implementada, mas não validada | Metal × software no mesmo tick, em `classic-driving` (ver "Metal × software na cena de direção"): toda diferença é de um degrau de 565, nenhum objeto faltando ou fora de ordem |
| Veículos, pedestres e partículas | Implementada e validada (veículos e pedestres); partículas sem cena | Implementada, mas não validada | Trânsito, pedestres e o carro do jogador em `classic-driving`, Metal × software no mesmo tick; explosão e partículas ainda sem cena reproduzível |
| Blending, depth e color key | Implementada, mas não validada | Implementada, mas não validada | Shader/estados existem; depth original deve ser respeitado |
| Luzes e sombras originais | Implementada e validada (opcional: por pixel, sombras suaves) | Implementada, mas não validada | Luz do `d3ddll` conferida canal a canal; sombras de sprites identificadas (preto, alpha 0xA0) e suavizáveis; originais idênticas quando desligadas |
| Entrega direta GPU ao drawable | Implementada e validada | Implementada, mas não validada | Quadro copiado entre texturas na GPU e desenhado no frame Metal do SDL; shader bit-exato; sem o quadro de atraso do caminho antigo (uma espera curta por quadro); 0 MB/s pela memória na cidade |
| Instancing e atlas global de assets | Ausente | Ausente | Referência tem atlas de fonte, não atlas geral do jogo |
| Gamma real | Implementada e validada | Implementada, mas não validada | Rampa original, ABI e pixels testados; 1080p Metal/software. Em Metal aplicada na GPU (shader bit-exato); em software, CPU. Sempre antes da escala |
| 640x480 e 1080p | Implementada e validada | Implementada, mas não validada | Modo e frames locais; não implica projeção correta |
| 720p, 1440p e 4K | Implementada e validada | Implementada, mas não validada | Smoke de 45 s em cada, Metal direto: p50 33,0 ms, p99 ≤ 46 ms; 4K exigiu realocar a tabela de linhas do d3ddll (abaixo) |
| 5K e resolução personalizada irrestrita | Implementada e validada | Implementada parcialmente | O tamanho de `--res` (até 8192x8192) é oferecido na enumeração; 5120x2880 criou o dispositivo e passou com captura |
| Widescreen 16:9 correto | Implementada e validada (opcional) | Implementada parcialmente | `--widescreen` / F10: Hor+ com a altura de mundo do 4:3, HUD ancorado; desligado = original. Muda de propósito a área "visível" que a lógica usa |
| Ultrawide 21:9 e 32:9 validado | Implementada e validada | Implementada parcialmente | 2560x1080 (21:9) e 5120x1440 (32:9) com Hor+: sem faixas sem blocos, HUD nas bordas reais (inclusive o pager embaixo), pico de 260 blocos por camada (limite 1500); jogador idêntico em 779 ticks, `rand` diverge (mais geração), como esperado |
| Retina e janela redimensionável | Implementada e validada | Implementada, mas não validada | `window-modes`: 2x pixels por ponto em cada estado, janela 1280x720 e 800x600, apresentação direta mantida. Troca de monitor não testada (um display) |
| Borderless e windowed | Implementada e validada | Implementada, mas não validada | Fullscreen do macOS (Space própria, abaixo do notch) e volta à janela, duas vezes; ~600 ms de intervalo na animação |
| Fullscreen exclusivo | Ausente | Implementada, mas não validada | Não aplicável como no Windows: o macOS usa Spaces; trocar o modo do display não foi adotado |
| UI com escala independente | Implementada e validada (opcional) | Implementada parcialmente | `--ui-scale` 0,5..1,5 (ampliar só até caber na largura); HUD ancorado em x pela tabela do Hor+ e em y por posição; 1,0 idêntico com e sem Hor+ |
| Câmera manual GTA2 | Implementada e validada (distância, opcional) | Implementada, mas não validada | `--view`/F10: câmera mais afastada pela conta do próprio jogo; distância original idêntica; autoteste 0 diferenças. Sem câmera livre |
| 60 e 120 FPS interpolados | Implementada e validada (opcional) | Implementada, mas não validada | `--fps`/F10; lógica idêntica por tick; câmera, posições e rotação interpoladas |
| Controle de VSync e telemetria | Implementada parcialmente | Implementada, mas não validada | Local tem VSYNC SDL e diagnóstico por cena, sem percentis |
| FXAA, SMAA, CAS e Lanczos integrados | Implementada e validada (opcional) | Implementada parcialmente | FXAA e nitidez estilo CAS testados contra CPU; Lanczos (supersampling) testado contra CPU e no jogo; SMAA 1x (porte MIT do iryoku/smaa, texturas idênticas às publicadas) só no mundo, HUD intacto |
| Anisotropia 16x | Implementada e validada (opcional) | Ausente | `--aniso` 2..16 no shader, sem mipmaps; desligada, idêntico; só muda onde a textura é comprimida |
| MetalFX espacial e temporal | Implementada parcialmente | Ausente | Espacial (`--scaler metalfx`) validado ao ampliar; temporal depende de vetores de movimento e profundidade que o motor não fornece |
| Mods por pasta sem alterar originais | Implementada parcialmente | Implementada, mas não validada | Referência resolve diretórios de mods antes dos originais |
| Substituição HD por ID estável | Implementada e validada (tiles, sprites, fontes, deltas) | Ausente | Pack v1 por ID e hashes; identidade do jogo (PALX do estilo e índices de cada imagem); pack de identidade idêntico pixel a pixel com amostragem pontual. Deltas na paleta padrão e nos remaps exportados, conferidos contra os originais; buffers de trabalho originais |
| Minimap e mapa de distrito | Ausente | Implementada, mas não validada | Código dedicado de radar na referência |
| Presets Classic, Enhanced e Remastered GTA2 | Implementada parcialmente | Ausente | `--preset`/F10; Classic idêntico ao original; Enhanced/Remastered com nitidez, contraste, saturação, vibrance e vinheta; Enhanced e Remastered com iluminação dinâmica por pixel (a fórmula do `d3ddll`); Remastered com bloom, sombras suaves e oclusão ambiental |
| Bloom, LUT, chuva e reflexos aprimorados | Implementada e validada (LUT e bloom; o resto não se aplica) | Implementada parcialmente | LUT `.cube` 3D e bloom (só do mundo, sem o HUD) validados; chuva e reflexos molhados não se aplicam: o GTA2 não tem chuva nem superfícies molhadas |
| Rádio e efeitos originais | Implementada parcialmente | Implementada, mas não validada | Loads locais observados; audição/underrun pendentes |
| Rádio de músicas pessoais | Ausente | Implementada, mas não validada | MIXTAPE da referência |
| Gamepad clássico | Implementada, mas não validada | Implementada, mas não validada | Código local de mapping; sem controle físico testado |
| Remapeamento, rumble e mira moderna | Ausente | Implementada, mas não validada | Preservar mapping clássico como padrão |
| Saves e carregamento | Implementada e validada no cenário | Implementada, mas não validada | Perfil e status do templo; sem cobertura de interrupção, todos os slots ou áreas |
| Substituição atômica de saves | Implementada e validada | Implementada, mas não validada | Temporário + fsync + rename + fsync do diretório; morte antes do rename preserva o save anterior byte a byte |
| Multiplayer GTA2 | Implementada, mas não validada | Ausente | Local shims TCP; referência retorna indisponível |
| Traduções opcionais | Ausente | Implementada, mas não validada | Auditar fontes e licenças separadamente |
| Preservação GTA1 e London | Implementada parcialmente | Ausente | GTA1 usa as cópias corrigidas de `screen.c` e `ddraw.c`, com os ganchos desligados até um efeito ser escolhido, e tem conferências próprias em `docs/macos.md`; sem lifts London locais ou regressão completa de pacing |

## Evidências de execução e profiling

Arquivos privados desta máquina ficam em `work/gta2-audit-2026-11-27/`,
ignorado pelo Git. Não adicionar capturas, PEs, áudio ou C traduzido ao Git.
Logs iniciais também estão em `/private/tmp/gta2-audit-*`.

**Limpeza de 3 de dezembro de 2026.** As pastas de teste de `work/` foram
apagadas para liberar disco. Eram 225 pastas e o `du` contava 74 GB. Como as
cópias do jogo eram clones APFS, a liberação real foi de cerca de 20 GB.

- **O que saiu:** capturas PPM/PNG, cópias do jogo por cenário, logs e
  relatórios `result.json`.
- **Onde ficaram os resultados:** os números, hashes e contagens de cada
  execução continuam transcritos nesta auditoria, em `docs/macos.md` e em
  `docs/PROGRESS.md`. Os caminhos `work/...` citados daqui em diante dizem onde
  a evidência foi gravada, não onde ela está hoje.
- **Como refazer:** para ver uma captura de novo, rode o mesmo cenário outra
  vez. O comando de cada um está na seção correspondente, por exemplo
  `tools/audit_gta2_macos.py` e `work/scripts/gta1run.sh`.
- **O que ficou em `work/`:**
  - `scripts/` e `cam/`: as ferramentas de execução e medição do GTA1;
  - `codex-assets/`: os assets extraídos por `tools/gta2_assets.py`;
  - `archive/`;
  - os `*.functions.json` e `*.lift_stats.json` do lift;
  - `gta2_pe.json`;
  - os executáveis de teste soltos `gta2-gamma-asan`, `gta2-gamma-pure-asan`
    e `gta2-gamma-ubsan`.

1. `cmake --build build-macos --target gta2 gta1 -j 6`: sem trabalho pendente,
   ambos os targets disponíveis. Isso confirma consistência incremental;
   não é um build limpo reproduzido do zero.
2. `file build-macos/bin/gta2`: Mach-O ARM64. `otool -L`: Metal, Foundation,
   SDL, FFmpeg e bibliotecas do sistema; sem dependência direta dos tradutores
   gráficos proibidos no pedido.
3. Dry run: 216 imports do EXE resolvidos, dispatch de 30.680 entradas.
   Na execução, dmavideo resolve 47 imports e d3ddll resolve 48.
4. Execução gráfica exige acesso ao display/GPU fora do sandbox. A primeira
   tentativa isolada falhou antes da entrada por ausência de display/Metal;
   não foi contabilizada como falha do renderer.
5. Metal abriu no M4 Pro, SDL confirmou renderer `metal`, intro/menu/cidade
   foram alcançados. Software também alcançou a cidade em 1080p.
6. Baseline registra misses de `0x0043AE70` e `0x00491D80`, provenientes
   de `0x004D6925`. Disassembly local identifica construtores chamados pela
   rotina de construção de arrays do CRT. O runtime continua com `eax=0`
   quando não encontra a função; a imagem aparecer não comprova jogo correto.
7. Duas primeiras execuções 1080p tiveram sobreposição parcial. Suas taxas não
   são um benchmark comparativo controlado. As capturas também têm custo CPU.
   Janelas finais de software sem o outro jogo ativo ficaram em 18,9 e 16,4
   cenas/s. Isso é diagnóstico, não medição de percentis ou FPS apresentado.
   A tentativa `software-1080-serial.log` coincidiu com regeneração do lift e
   também não é um benchmark isolado. Usar os testes em `verified/` para
   comparar execuções sequenciais sem compilação ou captura de imagens.
8. A amostra `sample` de três segundos da execução software capturou 1.681
   amostras da thread principal, 1.560 no ramo de EndScene/rasterização; a
   chamada de flush inclui espera por workers. Não converter contagem de
   stacks em tempo exclusivo de GPU ou porcentagem global de CPU.
9. `metal-frame005.png` e `software-frame005.png` mostram a área inicial junto
   ao templo com tiles, paredes, personagem, sombra e HUD. Há diferença de
   mensagem/transiente entre as imagens. Como são amostras por tempo de parede,
   não são frames do mesmo tick e não servem para um teste pixel a pixel.

O watchdog encerra com código 4 por projeto. Esse resultado indica término
do teste e não saída normal validada. Não foram validados save/load, missão
completa, explosões, clima, multiplayer, troca de monitor ou duração longa.
Ainda faltam GPU capture/counters, percentis de frame time e replay determinista.

## Adaptação técnica e licenças

Os arquivos de licença examinados declaram MIT para nosso código, pcrecomp,
o port da referência e winrecomp, com exceções de terceiros. Trechos adaptados
precisam preservar os avisos autorais e MIT pertinentes. Isso não transfere
direitos sobre executáveis, DLLs, mapas, música ou texturas do GTA2.

| Candidato | Aproveitamento | Condições |
|---|---|---|
| Documentação GBH, Vid, áudio e timing | Alta prioridade como especificação e casos de teste | Confrontar com nosso PE e código; preservar atribuição se reproduzida |
| Interpolação em `gta2_framerate.c` | Algoritmo independente de Vulkan | Traduzir contrato `wr_*` para recomp32, testar restauração e efeitos colaterais |
| Save temporário, sync e rename | Adaptável sem renderer | Escopo GTA2, tratamento de erro e ensaio de interrupção |
| Diretórios de mods em `wr_paths.c` | Adaptável sem Vulkan | Precedência determinista, traversal, original sempre disponível |
| Anchors e câmera em `gta2_manual.c` | Parcial | Separar câmera de render da lógica antes de usar |
| Paletas, UVs, flags e luz CPU de `gbh.c` | Especificação útil | Não substituir as DLLs traduzidas antes de provar paridade |
| Minimap, rumble e rádio pessoal | Possível etapa posterior | Dependem do contrato de input/áudio e opções, não prioritários |
| Backend Vulkan e SPIR-V | Não incorporar | Reimplementar contratos em Metal quando necessário |
| librashader e packs | Não adotar nesta etapa | MPL e dependências próprias; presets Vulkan não funcionam automaticamente em Metal |
| Launcher Linux | Não incorporar ao host MIT | Licença separada GPL-3.0-or-later |
| SMAA (iryoku/smaa, `71c806a8`) | Portado: shaders e geradores das texturas | MIT; aviso preservado em `gta2_smaa.m` e `gta2_smaa_tex.c` |
| Fontes e traduções | Avaliar por arquivo | OFL e proveniência independentes; evitar copiar material do jogo |

Referências fixadas:

- [Port e código GTA2 Recompiled](https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled/tree/f0dbee94e659631be99fa36f2472a33e11dae6b4).
- [Licenças da referência](https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled/blob/f0dbee94e659631be99fa36f2472a33e11dae6b4/LICENSES.md).
- [Runtime winrecomp](https://github.com/almost-drowned-rat/winrecomp/tree/dc5527f788d697cb4682aa1711c960c5be1d6f87).
- [pcrecomp utilizado localmente](https://github.com/sp00nznet/pcrecomp/tree/1f2ec771184a0efee103cdc60a69d6eed1f970c1).

Nenhum código da referência foi incorporado na auditoria inicial.

## Correções e validação após a auditoria inicial

Foram adicionadas três seeds GTA2: `0x0043AE70`, `0x00491D80` e o construtor
interno `0x00433830` usado pelos dois anteriores. O pipeline existente
`tools/lift.py` regenerou as implementações diretamente do executável local
do usuário, sem substituir lógica por stubs. O dispatch mesclado passou de
30.680 para 30.683 entradas únicas em ordem crescente. O C traduzido continua
ignorado pelo Git; apenas seeds e referências do dispatch fazem parte da mudança.

O build dos targets `gta2` e `gta1` terminou com sucesso. O dry run GTA1
resolveu seus 166 imports e manteve 6.625 entradas; não houve alteração de
fontes ou hooks compartilhados. Isso cobre carregamento, não regressão de
gameplay ou validação de London.

`tools/audit_gta2_macos.py` executa um teste limitado com os assets locais e
produz `run.log`, `result.json` e, opcionalmente, uma amostra de CPU. Usa apenas
a biblioteca padrão Python e as ferramentas do sistema; não instala dependências.
Valida arquitetura ARM64 antes de iniciar, observa o backend e tamanho do
dispositivo, detecta chamadas/imports pendentes e distingue término esperado
pelo watchdog de crash ou timeout. Não afirma paridade gráfica nem correção
da simulação a partir desse resultado.

A cópia da sessão leva também a tabela `gta2-gta3-cars.txt` que estiver ao
lado de `--binary`. Quando há uma pasta `gta3-cars/` ao lado de `--binary`
(ou com `--cars3d`/`--cars3d-dir`), a sessão ganha um `gta2-macos.ini` com
`[game] cars3d=gta3` (ou o valor pedido) e `cars3d_dir` apontando para essa
pasta: a vista 3D da sessão desenha os carros com os modelos do GTA III.
Para as caixas de antes, use `--cars3d boxes`.

Reprodução, sem outro jogo ou compilação em andamento, executando uma linha
de cada vez a partir da raiz do repositório:

```sh
rtk proxy python3 tools/audit_gta2_macos.py --renderer metal --sample
rtk proxy python3 tools/audit_gta2_macos.py --renderer software --sample
```

O build corrigido completou a execução Metal de 45 segundos em 1080p sem
chamadas indiretas ou imports pendentes detectados. O arquivo
`work/gta2-audit-2026-11-27/verified/20261127-151348-metal/result.json`
registra hash do binário, roteiro e taxas por janela: as últimas três
ficaram em 30,3 cenas/s. O período de carga e o menu permanecem identificados
no log e não devem compor uma média de desempenho da cidade.

O teste software seguinte também completou 45 segundos sem misses, imports
pendentes ou erros de host detectados; registrou o mesmo hash de binário.
Seu resultado está em
`work/gta2-audit-2026-11-27/verified/20261127-151442-software/result.json`.
As execuções corrigidas foram sequenciais, sem compilação nem captura de
imagens concorrentes; ambas coletaram uma amostra CPU de três segundos.

| Execução corrigida 1080p | Últimas três janelas de cenas/s | Resultado do smoke |
|---|---|---|
| Metal | 30,3 / 30,3 / 30,3 | Passou |
| Software | 17,0 / 19,4 / 19,1 | Passou |

É uma observação de execuções individuais com roteiro por tempo de parede,
não um replay de ticks equivalentes. A menor taxa do software pode mudar o
estado alcançado a cada input; não calcular speedup de GPU ou equivalência
da simulação a partir desses números.

A amostra de CPU dessa execução Metal mostra espera em `pace/nanosleep`,
processamento de mensagens e atualização de textura pelo SDL. Isso reforça a
necessidade de medir pacing e apresentação separadamente da rasterização;
não determina tempo de GPU ou latência de ponta a ponta.
No software corrigido, 1.466 de 1.618 amostras da thread principal estavam
no ramo de EndScene, com rasterização e espera por bandas; o custo CPU do
software continua evidente, sem depender da falha dos construtores.

Os seis testes existentes de extração GTA2 passaram; o runner passou pela
compilação de sintaxe Python. A validação relevante para a recuperação das
seeds é a execução real e a ausência dos misses, não esses testes auxiliares.

### Gamma e isolamento do runtime

`gta2_gamma_hle.c` substitui as respostas permissivas anteriores por
Get/SetGammaRamp reais. O layout é o DirectDraw de três argumentos stdcall
(`this`, flags, rampa), também verificado em `Vid_SetGamma` na DLL local.
A interface valida flags e parâmetros nulos, devolve a rampa atual e compartilha
o estado de apresentação entre interfaces. Seu IUnknown mantém a identidade
da superfície; referências da interface mantêm a superfície viva até Release.
As regras de flags seguem a [documentação de SetGammaRamp da Microsoft](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-idirectdrawgammacontrol-setgammaramp).

`gta2_gamma.c` aplica os três canais independentemente a pixels 8/16/32 bits,
incluindo paleta, pitch e endereços não alinhados. Retém os valores de 16 bits
da rampa e arredonda para a saída RGB de 8 bits. A identidade não aloca nem
copia pixels; outras rampas reutilizam buffer e LUT RGB565. O framebuffer
original nunca é escrito pelo filtro. A transformação ocorre antes da escala
SDL e não altera o gamma do monitor nem as outras janelas.

Isso é uma correção de fidelidade no caminho atual com readback, não a
implementação final de pós-processamento GPU. Gamma após a escala, HDR,
calibração do display e remoção das transferências permanecem fora desta etapa.

`--gamma 0.5..3.0`, arredondado a décimos, semeia a chave original do Manager;
o próprio `Vid_SetGamma` calcula a rampa. Não substitui sua matemática por
outro algoritmo nem persiste alterações nos assets. Sem o argumento, a
configuração original do jogo continua determinando a rampa.

O launcher agora fixa pcrecomp no commit auditado. `cmake/Gta2Hle.cmake` verifica
o SHA256 de `screen.c` e aplica o patch de `src/macos/hle-patches/` em uma
cópia no build, sem fuzz (originalmente `screen-filter.patch`, hoje incluído
em `screen-present.patch`). Esse patch acrescenta o filtro antes da
gravação/apresentação e uma invalidação de cache ao alterar gamma. O target
GTA1 continua compilando o arquivo externo original. O checkout pcrecomp
permaneceu limpo e o hash original não mudou. A cópia de código MIT existe
somente no build, mantendo a atribuição e a licença do runtime.

Com `-DGTA2_BUILD_TESTS=ON`, dois testes CTest verificam:

- Todos os 65.536 valores RGB565 contra a conversão SDL, com curva conhecida;
  rampas por canal, paleta, pitch, alinhamento, identidade e fontes intactas.
- Chamadas pela ABI guest, flags/erros, Get/Set, referência e identidade COM,
  liberação da superfície e o caminho real de apresentação antes do recorder.

Ambos passaram. O teste de pixels também passou com UBSan. ASan+UBSan passou
na variante pura do teste, sem carregar SDL. A tentativa de carregar SDL com
ASan parou no inicializador de `sdl2-compat`, antes do `main`, em um diálogo
de erro do loader (amostra em `work/gta2-gamma-validation/asan.sample.txt`);
isso não constitui validação de memória do driver SDL. A comparação exaustiva
contra SDL foi executada nos testes normais e com UBSan.

Testes gráficos com assets locais, todos de 45 segundos:

| Execução em `work/gta2-gamma-validation/` | Resultado e alcance |
|---|---|
| `20261127-152448-metal` | Gamma original/identidade, cidade 1080p, smoke passou |
| `20261127-152649-metal` | Gamma 1,4 ativo, capturas após transformação, smoke passou |
| `20261127-152810-software` | Gamma 1,4 ativo, capturas após transformação, smoke passou |
| `20261127-153035-metal` | Build final, gamma 1,4 sem capturas; últimas três janelas de 30,3 cenas/s |

As duas capturas da cidade foram inspecionadas: o aumento de brilho aparece
na imagem, com geometria/HUD preservados na amostra. Ainda são ticks diferentes,
com transientes diferentes; não provam paridade pixel a pixel dos renderers.
As execuções não registraram chamadas indiretas pendentes nem erros de gamma
detectados. Os resultados incluem hash do binário e distinguem capturas de
medições sem captura. Os frames continuam privados e ignorados pelo Git.

O build limpo em `work/gta2-gamma-clean-build` compilou `gta1`, `gta2` e os
dois testes com `CMAKE_OSX_ARCHITECTURES=arm64`. Ambos os testes CTest passaram
nesse diretório; `file` confirmou os dois executáveis ARM64. A geração usou
os lifts locais existentes, não refez a extração dos assets do usuário.

O GTA1 desse build entrou na cidade a 640x480, carregou áudio e completou
30 segundos até o watchdog, sem fault ou chamadas pendentes detectadas.
O log registrou a cadência habitual próxima de 23 FPS e também picos de
intervalo de 531 ms e 2.561 ms, incluindo carga; não houve comparação por
ticks com o baseline para atribuir esses picos. Esse smoke demonstra que o
caminho continua executável, sem certificar toda a estabilidade ou frame pacing.
GTA London continua sem lift local para executar a regressão.

## Validação Classic após os testes de gamma

A sessão Metal de 180 segundos entrou na cidade e percorreu ruas sem misses.
Ao acrescentar saída e retorno ao menu, outro roteiro encontrou 50 chamadas
a `0x0045AE10`, destrutor de array passado ao helper CRT `0x004D69F7`.
A função foi recuperada do PE original pela seed e regeneração do lift, sem
stub. O dispatch agora contém 30.684 entradas (baseline: 30.680), incluindo
as três recuperações anteriores. O verificador
`tools/check_gta2_array_callbacks.py` confere as declarações de 90 callbacks literais dos helpers
CRT de construção/destruição no lift atual. Callbacks indiretos por registrador
ou memória continuam exigindo cobertura dinâmica.

O thread nativo de `GTA_KEYS` passou a adquirir o machine lock ao atualizar
as filas compartilhadas de teclado/DirectInput, liberando-o durante as esperas.
Essa correção afeta o auxílio de teste compartilhado com GTA1. As capturas de
estado também mostraram interferência de input físico em execuções anteriores;
o runner agora isola esse input no seu próprio processo por padrão.

`gta2_diagnostics.c` coleta amostras opcionais e somente de leitura do PE
identificado, com leituras verificadas para ponteiros indisponíveis. Não chama
funções guest nem altera dinheiro, coordenadas, ticks ou o framebuffer.
O teste C constrói estado sintético, invalida um ponteiro e confirma que a
memória guest inteira fica intacta. Os JSONL não constituem replay por ticks.

Os cenários em `config/gta2-audit-scenarios.json` executam binário e instalação
clonados, com arquivos independentes. Hashes dos arquivos player da origem
confirmam sua preservação. Não se usa overlay com redirecionamento parcial:
DeleteFile/MoveFile não oferecem whiteouts no runtime atual.

| Sessão em `work/gta2-classic-scenarios/` | Evidência |
|---|---|
| `20261127-162138-metal` | 135 s: rota ao norte ainda não entrou em carro; sem misses/faults, origem preservada; direção continua pendente |
| `20261127-161906-metal` | 125 s: rota alcançou jardim cercado, não o tráfego; direção não validada, sem misses/faults |
| `20261127-161712-metal` | 100 s: correção parcial do giro ainda não alcançou carro; direção não validada, sem misses/faults |
| `20261127-161517-metal` | 100 s: o roteiro voltou para a parede da igreja e não entrou em carro; observações de direção falharam, sem misses/faults |
| `20261127-161422-metal` | 60 s: processo novo carregou o status criado por software; primeiro cash ativo 950.000, `.svg` preservado, quit observado; passou |
| `20261127-155856-metal` | 85 s: nome MUCHCASH original na cópia privada, pagamento do templo, novo `.svg`, retorno ao menu e carregamento; passou |
| `20261127-160047-metal` | 115 s: movimento, input de ataque, F6 congelando posição/tick e retomando, quit e duas entradas na cidade; passou |
| `20261127-160525-software` | 95 s: roteiro com margem inicial, pagamento, novo status save e carregamento; passou sem misses, origem preservada |
| `20261127-160336-software` | Falhou na navegação do menu: primeiro Enter sem avanço da intro; selecionou Manager em vez de PLAY. Sem entrada na cidade, não conta como validação de saves |

O teste de templo observou 500.000 → 450.000 ao pagar → 950.000 ao carregar.
O acréscimo no carregamento é o comportamento do nome MUCHCASH original,
utilizado exclusivamente como preparação de fundos da cópia de teste.
O `.svg` é o status salvo pelo jogo original, não snapshot completo da cidade.
O perfil e o status do templo também foram carregados em outro processo,
incluindo o status escrito pelo rasterizador software e carregado com Metal.
O cenário `temple-reload` exige `.svg` pré-existente e inalterado, além de
950.000 no primeiro estado ativo; iniciar área nova com 500.000 falha.
Os scripts usam tempo de parede; o roteiro de templo ganhou margem inicial
após a falha por software, sem mascarar o resultado anterior.

A rotina de controles observou dois samples com ataque pressionado; não prova
acerto, dano ou vitória em combate. Não houve sample de jogador dentro de um
carro nesse cenário. Quatro rotas exploratórias adicionais também não entraram em carro; a
validação de direção exige movimento horizontal de pelo menos 1/4 de bloco
do mesmo veículo ocupado, entre samples próximos com input de aceleração,
e depois estado a pé. Jitter e movimento apenas vertical não contam.
O cenário era experimental nesta fase. Depois passou a ser por tick e foi aprovado (ver "Direção por tick").
Direção, missões, perseguições, todos os distritos, input
físico e gamepad continuam pendentes de validação específica.

Ao retornar ao menu, o jogo solicitou `data\gtaudio\m.wav` e o mixer registrou
falha de abertura. O manifesto do instalador local lista A.wav e D.wav,
sem M.wav; a extração local também não o contém. Não foi criado fallback nem
arquivo substituto. Isso permanece uma limitação de áudio dessa instalação,
com a causa da seleção de M ainda a investigar.

O GTA1 recompilado também completou um novo smoke de 30 s na cidade após
a correção do thread de teclado, sem misses/faults detectados. O log em
`work/gta1-input-regression/run.log` registrou aproximadamente 20–25 frames/s
no mundo e uma pausa de carga de 2.565 ms. Isso não valida frame pacing
integral nem London.

A suíte passou a seis testes CTest: pixels/gamma, ABI/apresentação, diagnóstico
somente de leitura, cobertura literal de callbacks, casos do verificador e
observações dos cenários. Os testes Python também incluem a extração: 15 casos
passaram. Esses resultados não certificam equivalência de gameplay ou paridade
visual com Windows ou com a referência.

## Fase 1: apresentação direta e locks preguiçosos

Direção: o usuário confirmou manualmente a entrada no carro após a sessão
anterior. O cenário automatizado `classic-driving` era experimental nesta
fase. Depois passou a ser por tick e foi aprovado (ver "Direção por tick").

Contadores novos (`HLE_METALSTATS=1`, ativados pelo runner) mostraram que o
pack do flip nunca executava no GTA2. Em cada quadro, o back buffer chegava
ao Flip já baixado para a memória, e o quadro era apresentado de lá. A origem,
lida no código original: `gbh_BeginScene` (d3ddll `0x00E04BF0`) chama
`Vid_FreeSurface` se o back buffer estiver travado, e `gbh_EndScene`
(`0x00E04C70`) chama `Vid_GetSurface`, travando-o de novo. O GTA2 mantém o back
buffer travado entre quadros. Cada `Lock` baixava o quadro inteiro com espera
pela GPU; Lock/Unlock incrementavam a geração da superfície e o próximo
`BeginScene` reenviava o buffer inteiro. Na cidade a 1080p: 30 downloads
síncronos e 30 uploads por segundo, cerca de 240 MB/s e 152 esperas pela GPU a
cada 5 s.

Duas mudanças, só no target GTA2, por cópias patcheadas no build com SHA256
verificado (`screen.c`, `d3d_metal.m`, `ddraw.c`; `src/macos/hle-patches/`):

- **Locks preguiçosos.** Um `Lock` de pixels que a GPU tem mais novos protege
  suas páginas (`PROT_NONE`) em vez de baixá-los. O primeiro acesso, do jogo
  ou de qualquer código, gera uma falha; `hle_metal_fault` baixa os pixels
  e o acesso prossegue. A semântica do lock é preservada; um lock que nada toca
  não custa nada. Só se aplica quando os pixels ocupam páginas próprias
  (bloco do heap no início de uma página, com folga depois). `Unlock` remove a
  proteção; a liberação de superfícies remove todas antes do heap ler cabeçalhos.
  `GTA2_EAGER_LOCKS=1` restaura o comportamento anterior.
- **Apresentação direta.** O flip copia o front para um anel de texturas na
  GPU. O presenter recebe o encoder Metal do próprio SDL
  (`SDL_RenderGetMetalCommandEncoder`) apontado para sua textura, e
  `gta2_metal_present.m` a preenche: arredonda cada canal ao formato da
  superfície (expressão idêntica ao kernel de pack), expande por replicação de
  bits e aplica a tabela de gamma. Escala, barras, crt, menu F10 e pacing não
  mudaram. Como o SDL usa outra command queue, uma textura do anel desenhada
  pelo presenter só é reescrita após `maximumDrawableCount` apresentações.
  `GTA2_PRESENT_READBACK=1` mantém o caminho por memória para comparação.

`tests/gta2_metal_present_test.m` (CTest `gta2_metal_present_pixels`) compara
o shader na GPU com o pack seguido de `gta2_gamma_filter`, em RGB565 e
XRGB8888, rampas identidade, 1,4, por canal e não monotônica, todos os valores
de cada canal: 0 pixels diferentes. Uma mutação que remove a replicação de bits
faz o teste falhar. A suíte tem sete testes CTest, todos aprovados.

Capturas 1080p com gamma 1,4 do caminho novo (`work/gta2-present-direct/
20261127-185114-metal`) contra as do caminho antigo da sessão de gamma
(`work/gta2-gamma-validation/20261127-152649-metal`): quadros 5, 8 e 11
idênticos pixel a pixel; o quadro 13 difere em 0,1% dos pixels, um pedestre em
outra posição atrás da grade (tempo de parede diferente).

| Sessão em `work/gta2-present-validation/` | Modo | Cidade, janelas de 5 s | Resultado |
|---|---|---|---|
| `20261127-185803-metal` | Locks ansiosos (anterior) | 30,3 flips/s da memória; ~240 MB/s; 152 esperas | Passou |
| `20261127-185849-metal` | Direta + locks preguiçosos | 30,3 flips/s na GPU; 0 MB/s; 0 esperas; 60 locks protegidos/s, 0 tocados | Passou |
| `20261127-185717-metal` | Readback + locks preguiçosos | 30,3 flips/s pelo pack; 0 downloads/uploads; 0 esperas | Passou |
| `20261127-185259-metal` | `classic-controls`, direta | Movimento, ataque, pausa, quit, dois episódios | Passou |
| `20261127-185455-metal` | `temple-save-load`, direta | Novo `.svg`, 500000 → 450000 → 950000 | Passou |
| `20261127-185631-software` | Software | Inalterado, 19,3 cenas/s | Passou |

A amostra de CPU da execução direta (`work/gta2-present-direct/
20261127-185008-metal`) não tem `SDL_UpdateTexture`, `m_touch` ou esperas
pela GPU na thread principal; cerca de 41% dela fica no sleep do pacing.
Taxa de cenas e de quadros exibidos continua 30,3/s, o limite do tick
original: o ganho é folga de CPU/GPU e ausência de serialização, não FPS.

O menu (640x480) ainda baixava cerca de 30 quadros síncronos por segundo:
`Vid_ClearScreen` (dmavideo `0x01002BB0`) limpa o back buffer com
`Blt(DDBLT_COLORFILL)`, que o `ddraw.c` preenchia na CPU depois de baixar da
GPU o conteúdo a ser apagado. O patch do `ddraw.c` passa o fill a
`hle_dd_fill_hook`; o `d3d_metal.m` o desenha como um clear na GPU, exceto no
primário. A cor no formato da superfície é expandida a 8 bits por replicação
de bits, e o pack a arredonda de volta ao mesmo valor (verificado para todas
as larguras de 1 a 8 bits). No menu: 0 downloads síncronos, 0 MB/s e 0
esperas em regime (`work/gta2-present-validation/20261127-192920-metal`).
Cinco capturas de menu são idênticas pixel a pixel às do fill em CPU
(`20261127-185259-metal`); `classic-controls` passou de novo
(`20261127-193006-metal`).

Limites: carregamentos e algumas janelas de gameplay ainda têm esperas pela
GPU, com cargas de textura e downloads assíncronos. O SDL ainda
escala a textura e a escreve no drawable; não há pós-processamento nosso
depois da escala. O pacing e a latência de ponta a ponta não foram medidos com
percentis. GTA1 não compila nenhum dos arquivos alterados; não foi executado
de novo nesta etapa.

## Resoluções, tempo de quadro e limites do d3ddll

`HLE_METALSTATS` também registra, a cada 5 s, os percentis do intervalo entre
flips do jogo (seus quadros, cargas incluídas), o tempo de GPU dos command
buffers por flip e o footprint de memória do processo; o runner os grava em
`frame_times_per_5s_window`.

Matriz de 45 s em `work/gta2-resolutions/`, Metal direto, sem captura, média
das últimas quatro janelas (cidade):

| Resolução | p50 | p95 | p99 (máx. janela) | GPU por flip | Footprint | Memória |
|---|---|---|---|---|---|---|
| 1280x720 | 33,01 ms | 33,47 ms | 35,04 ms | 0,93 ms | 664 MB | 3 MB/s |
| 1920x1080 | 33,00 ms | 33,72 ms | 36,35 ms | 1,83 ms | 709 MB | 7 MB/s |
| 2560x1440 | 33,00 ms | 34,04 ms | 38,25 ms | 3,10 ms | 775 MB | 13 MB/s |
| 3840x2160 | 33,00 ms | 35,59 ms | 45,67 ms | 5,96 ms | 979 MB | 28 MB/s |
| 1920x1080, locks ansiosos | 33,00 ms | 33,72 ms | 35,20 ms | 1,82 ms | 656 MB | 242 MB/s |
| 3840x2160, locks ansiosos | 33,11 ms | 36,95 ms | 39,19 ms | 6,17 ms | 805 MB | 921 MB/s, pico de 1040 ms |

O p50 fica no tick original de 33 ms em todas. São execuções únicas, com
roteiro por tempo de parede; não há replay por ticks.

**Tabela de linhas do d3ddll.** `MakeScreenTable` (`0x00E02690`) grava um
ponteiro por linha da tela a partir de `0x00E43F40`; há espaço para 1710 antes
da tabela de luzes de `gbh_AddLight` (`0x00E459F8`). Uma sonda temporária
mostrou o jogo chamando-a a cada quadro com 2160 linhas em 4K: os ponteiros
sobrescreviam as luzes. Isso é um limite do DLL original para alturas acima de
1710. `tools/patch_gen_gta2.py` troca o endereço nas duas únicas instruções que
o usam (a escrita e a leitura em `gbh_PrintBitmap`, `0x00E05855`) por
`g_gta2_screen_table`, um buffer de 8192 linhas alocado pelo host. Até 1710
linhas o resultado é o mesmo. Capturas 4K com e sem a realocação
(`20261127-194401-metal` e `20261127-194534-metal`) são idênticas nos quadros
6, 7, 9 e 10; as diferenças nos demais vêm do pedestre atrás da grade e do
tempo de carga. A sobrescrita era real, mas sem efeito visível nesta cena
diurna; cenas noturnas com luzes não foram testadas.

**5K e tamanhos personalizados.** A tabela de modos do runtime termina em
3840x2160, e o jogo voltava a 640x480 em 5K. A cópia GTA2 do `ddraw.c`
oferece também o tamanho escolhido (`--res`, F10), em ordem; o `dmavideo`
guarda os modos em lista ligada alocada por modo. `--res` vai até 8192x8192.
5120x2880 criou o dispositivo e passou (`20261127-194447-metal`, com captura).

**Proporção.** Em 16:9 o jogo mantém a largura de mundo do 4:3 e mostra menos
altura (Vert−); a imagem não é esticada. Na mesma cena, a grade ocupa x≈250–565
nas capturas 640x480 (`20261127-194655-metal`) e 1280x720 reduzida, com
altura de 38 e 35 px. A câmera usa a largura 640 (`0x280` em `sub_0041E7A0`),
e o mesmo retângulo serve à lógica. Hor+ fica pendente de uma câmera de
renderização separada.

## Janela, tela cheia e Retina

O roteiro de teclas aceita comandos do host, só no GTA2 (`gta_keys_host_hook`):
`host-fullscreen`, `host-windowed` e `host-size=WxH`. A thread do roteiro só
registra o pedido; o pump da thread de vídeo o executa e, 2,5 s depois,
registra o estado: modo, pontos, pixels, display, refresh, área útil, inset
do notch e o modo de apresentação. No GTA1, que não instala o gancho, esses
itens continuam recusados como teclas desconhecidas (smoke de 35 s após a
mudança: sem faults ou chamadas pendentes, 22–28 quadros/s).

O cenário `window-modes` (75 s, 1080p, `work/gta2-window-modes/
20261127-202343-metal`) passou: tela cheia, janela, 1280x720, 800x600,
tela cheia e janela, todos no estado pedido, com apresentação direta e
quadros a cerca de 30/s no fim. Num MacBook com notch a tela cheia ocupa
1512x949 de 1512x982 pontos, abaixo do recorte da câmera, como os apps do
macOS. O critério aceita até 2 pontos de arredondamento do inset fracionário.
Uma tentativa anterior com 1600x900 resultou em 1600x855: o macOS limita a
janela à área útil (barra de menus e Dock), então o cenário usa tamanhos que
cabem. Cada entrada e saída da tela cheia mostra um intervalo de ~600 ms entre
quadros, a animação de Space do macOS. Troca de monitor não foi testada: há um
só display nesta máquina.

## Widescreen Hor+ opcional

Decisão do usuário: Hor+ como opção, à maneira da referência, desligada por
padrão. Implementação própria em `src/macos/gta2_widescreen.c`, seguindo a
especificação de `docs/re/widescreen.md` do GTA 2 Recompiled (MIT, commit
`f0dbee9`, atribuída no arquivo), conferida contra o disassembly deste lift.
Os patches entram por `tools/patch_gen_gta2.py`: 6 hooks no topo de funções,
7 instruções substituídas e os 72 pontos de chamada das primitivas do HUD
marcados. Tudo é idempotente e para com erro se o lift não tiver a instrução
esperada.

Com a opção, numa tela mais larga que 4:3 (A = W / (4/3·H) > 1): a projeção
de cada câmera usa a largura 4:3 da mesma altura e a meia-largura da visão é
multiplicada por A (`sub_0041E7A0`); a faixa X de blocos por camada também
(`0x004721C2`); o HUD escala por H/480 (`sub_0041EB70`) e cada elemento é
ancorado à esquerda, centro ou direita; os contadores (`sub_0044B500`:
dinheiro, multiplicador, vidas) vão à direita; o teste "na tela virtual"
(`sub_0041E710`) e o recorte dos sprites de tela (`sub_004B92B0`) usam a
largura real. Desligada, ou em 4:3 e mais estreito, nenhum cálculo novo roda.
`--widescreen`, `GTA2_WIDESCREEN=1` ou o item "Widescreen (Hor+)" do F10
(próximo início, `gta2-macos.ini` junto do binário) ligam a opção.

**Mudança de comportamento, intencional.** O retângulo de visão também é o da
lógica: com Hor+, os testes de "visível a um jogador" e a geração de pedestres
e tráfego passam a cobrir a faixa lateral extra. Não há pop-in nas bordas, mas
a geração acontece mais longe na horizontal. Física, scripts e missões não
foram alterados. A referência oferece a alternativa de alargar só a câmera de
render (lógica idêntica, com pop-in), que não foi implementada.

**Detalhes deste lift.** Este lift empilha 0 como endereço de retorno
(`RECOMP_RETADDR`), então a tabela de âncoras por endereço de retorno da
referência nunca casava. Cada ponto de chamada informa sua posição antes da
chamada (`gta2_ws_site`). Os ícones do grupo direito herdam o x do contador
já ancorado e não recebem segundo deslocamento, como no código atual da
referência (o documento dela ainda os lista como "direita").

**Lista de blocos.** `sub_0046BB90` grava a entrada na posição `count` antes
de procurar duplicatas e sem limite; a lista tem 1500 e, com 1500, a gravação
cai sobre o próprio contador. A guarda recusa blocos com a lista cheia, em
qualquer modo, e registra se isso acontecer; não aconteceu. Picos medidos a pé
perto do templo: 98 (clássico), 134 (16:9 Hor+), 170 (21:9 Hor+). Zoom-out em
alta velocidade não foi medido.

**Validação** (`work/gta2-widescreen/`, `work/gta2-widescreen-final/`):

- Autoteste `GTA2_WS_SELFTEST=1`: a versão nativa do cálculo da câmera, com
  A = 1, prevê a cada quadro o que a função original escreve, e a chamada
  seguinte compara bit a bit: 2304 quadros em `classic-controls` e 801 em 4K,
  0 diferenças. Uma mutação de 1 unidade Q14 fez 194 de 194 diferirem.
- Comparar capturas entre execuções não prova equivalência: o roteiro por
  relógio dá 59–61 ticks para "cima por 2 s", e a posição final do jogador
  varia ~0,06 bloco mesmo entre execuções sem a opção. As trajetórias são
  idênticas até a primeira tecla.
- Com Hor+: 1080p, 720p e 2560x1080 passaram com captura; `classic-controls`
  e `temple-save-load` passaram (movimento, ataque, pausa, quit, dois
  episódios, novo `.svg`, 500000 → 450000 → 950000). As capturas mostram a
  mesma faixa vertical do 4:3 com mais mundo nas laterais, HUD nas bordas e a
  caixa de mensagem do templo legível, ancorada à esquerda.
- O item do F10 foi testado pela persistência no `.ini` (liga e desliga). O
  GTA1, que compartilha `gta_menu.c` e `gta_keys.c`, passou num smoke de 30 s.

Não validado: mudança de resolução durante o jogo (o patch 1 da referência,
que atualiza câmeras quando só a largura muda, não foi aplicado; a resolução
só muda no próximo início aqui), 32:9, zoom-out em carro rápido, todas as
caixas de texto de missão, e o efeito na densidade de tráfego em sessões
longas.

## Replay por ticks

A lógica do GTA2 é por tick, em ponto fixo e sem delta de tempo, e o RNG é o
`rand` da CRT semeado com `srand(1)` (`0x00472625`, `0x00472642`, semente em
`0x595410`). Um roteiro por relógio cai em ticks diferentes a cada execução
(2 s de tecla: 59 a 61 ticks). `src/macos/gta2_replay.c` aplica o roteiro pelo
tick do mundo, com um hook no início de `sub_00445A20`, que incrementa
`0x005E5BF8` uma vez por tick e para na pausa:

- `GTA2_TICK_KEYS="40:up*60,…"`: tecla pressionada no tick 40 e solta 60
  ticks depois, pela mesma entrada HLE das demais teclas;
- `GTA2_TICK_LOG`: uma linha por tick (jogador, veículo, direção, dinheiro,
  ações e o estado do `rand`). O runner grava sempre `ticks.log` na sessão;
- `GTA2_TICK_SHOTS="30,100"`: o primeiro quadro apresentado depois daquele
  número de ticks, em `presented/tickNNNNN.ppm`. No modo direto, a captura
  redesenha o quadro e o lê de volta só nesses quadros.

O menu continua pelo relógio (`GTA_KEYS`); o tick começa em 0 na cidade.
`tools/compare_gta2_replay.py` compara duas sessões: primeiro tick divergente,
pixels por tick e o melhor deslocamento de câmera. O cenário `replay-walk`
anda, vira e ataca por tick, com capturas em 30, 100, 160, 230 e 280.

Resultados (`work/gta2-replay/`):

| Comparação | Ticks | Quadros no mesmo tick |
|---|---|---|
| Metal × Metal, mesmo build | 830 em comum, 0 diferentes, inclusive o `rand` | 5 de 5 idênticos pixel a pixel |
| Metal × software (antes da correção abaixo) | 519 em comum, 0 diferentes | Parados: ≤0,01% acima de 24 níveis. Em movimento: 5–7%, explicados pelo quadro de atraso do Metal (abaixo) |
| Hor+ desligado × ligado (1080p) | Jogador idêntico nos 830 ticks; o `rand` diverge a partir do tick 12 | Outra vista, como esperado |

Leituras:

- **Determinismo.** Com a entrada por tick, duas execuções do mesmo build
  repetem o mundo inteiro: o estado do `rand` registra todos os sorteios.
- **Hor+.** A mudança de comportamento ficou medida: o jogador e os
  controles não mudam; muda a geração do mundo (sorteios do `rand`), como
  documentado na seção de widescreen.

**Correção: latência de um quadro no Metal, não câmera por quadro.** Uma
primeira leitura atribuiu os 5 px de deslocamento Metal × software a uma
câmera suavizada por quadro. Estava errada: a câmera é atualizada só no tick
(`sub_0041F2F0`, chamada apenas por `sub_004A7E80`). Capturar só em flips
não mudou os números. O quadro Metal do tick 100 é igual ao do software no
tick 99 (0% acima de 24 níveis, sem deslocamento), e o mesmo vale para 230 ×
229. A causa é o anel de apresentação do `d3d_metal.m`: o presenter mostrava o
quadro do flip anterior, enquanto o novo terminava na GPU, para nunca esperar.
O Metal exibia cada quadro um tick (~33 ms) depois do software.

Na apresentação direta, o flip agora mostra o próprio quadro; ao desenhá-lo,
o presenter espera a cópia na GPU se ela ainda não terminou (o SDL usa outra
command queue). O caminho por memória ficou como era. Depois da mudança
(`work/gta2-replay-latest/`):

| Medida | Resultado |
|---|---|
| Metal × Metal, mesmo build | 830 ticks e 5 de 5 quadros idênticos |
| Metal × software, mesmos ticks | 519 ticks iguais; quadros com ≤0,009% de pixels acima de 24 níveis e sem deslocamento (diferenças de arredondamento da rasterização, ~11% dos pixels com delta pequeno) |
| 1080p | p50 33,0 ms, p99 33,3–36,1 ms; uma espera por quadro (152/5 s), GPU 1,6 ms por quadro |
| 4K | p50 33,0 ms, p99 33,3–42,6 ms; uma espera por quadro, GPU 5,1 ms por quadro |

As "0 esperas pela GPU" registradas antes para a apresentação direta valiam
para o desenho com um quadro de atraso. Agora há uma espera curta por quadro,
limitada ao tempo de GPU daquele quadro, em troca de ~33 ms de latência a
menos. A latência de ponta a ponta não foi medida com instrumento externo; a
equivalência das capturas Metal e software no mesmo tick mostra que o quadro
exibido agora é o do tick atual.

Limites: o roteiro por tick cobre teclado; o controle físico não foi
incluído. A parte do menu ainda é por relógio. A comparação de renderers usa
um alinhamento por translação, que não modela a perspectiva dos prédios.

## 60 e 120 FPS interpolados (Fase 5)

`--fps 60|120` (ou `GTA2_FPS`, ou o item "Frame rate" do F10, no próximo
início) desenha quadros extras entre os ticks de 33 ms, que continuam
intactos. `src/macos/gta2_fps.c` segue a abordagem descrita e usada pelo GTA 2
Recompiled (`docs/re/framerate.md`, `src/gta2_framerate.c`, MIT, `f0dbee9`),
com código próprio sobre os hooks deste lift:

- topo de `sub_00462A30` (passo do loop) e a junção `0x00462B67`: depois de um
  tick, guarda a câmera; depois de um desenho, restaura; num passo sem tick
  nem desenho, chama o desenho do jogo (`sub_00461960`, render e flip) nos
  pontos fixos do tick (60: no meio; 120: nos quartos), ou dorme até o próximo
  ponto em vez de girar a CPU;
- topo de `sub_00461960`: câmera de render (`+0x98/+0x9C/+0xA0` de
  `player+0x14C`) interpolada entre os dois últimos ticks, pelo tempo desde o
  último tick;
- topo de `sub_004BE060`, o desenho de um sprite: posição `+0x14/+0x18/+0x1C`
  e rotação `+0x00` interpoladas, com histórico por ponteiro (pools
  reaproveitam objetos; saltos de 3 blocos ou mais não são interpolados).
  O ângulo é Ang16, 1440 por volta: o jogo normaliza em `0x00401C19`/
  `0x00401C33`, e os valores observados batem. Ele segue o caminho mais curto
  no círculo; uma virada de 90° ou mais num tick é tratada como corte
  (`src/macos/gta2_fps_angle.h`, testado em `tests/gta2_fps_angle_test.c`,
  incluindo a passagem por zero; uma mutação sem a normalização gera 7325
  falhas).

Tudo o que é escrito para o desenho volta ao valor do tick logo depois dele;
animação, HUD, timers e luz continuam por tick. O desenho do próprio
tick também é interpolado, para o movimento ser uniforme: a imagem fica até
um tick atrás da lógica. Com a opção, o scheduler acumula o prazo (o modo
catch-up do próprio jogo), para um quadro atrasado nunca atrasar o tick. O
presenter limita os flips ao alvo (`HLE_MAX_FPS`).

Verificações (`work/gta2-fps*/`):

- **Lógica:** `replay-walk` a 30, 60 e 120 FPS: 830 ticks iguais, inclusive o
  `rand`. Os quadros extras não mudam o jogo.
- **Ritmo:** 60 FPS: 60,0 quadros exibidos/s, intervalo entre flips p50
  16,63 ms, p99 ≤ 18,8 ms. 120 FPS: 120,0/s, p50 8,26 ms, p99 ≤ 9,1 ms.
  Ticks mantidos a ~30,4/s.
- **Sprites nos quadros extras:** a referência alertava que as listas são
  esvaziadas após o desenho. Neste lift elas são refeitas a cada render
  (`sub_0044B890` esvazia, `sub_00447390` → `sub_00446D60` preenche, tudo
  em `sub_0045A5A0`). Medido: a mesma média de sprites desenhados por quadro
  nos quadros de tick e nos extras (por exemplo, 10,3 e 10,3). Uma primeira
  medição mostrou 0 nos extras, mas o erro era do contador e foi corrigido.
- **Suavidade:** em regime, a 120 FPS, os alphas são 0 / 0,25 / 0,5 / 0,75 e
  a câmera avança 1/4 do passo do tick por quadro (128 de 512 unidades), sem
  saltos (`GTA2_FPS_TRACE=tick`). No primeiro segundo após entrar na cidade,
  o pacing do presenter ainda segura 2 refreshes por flip e sai um extra por
  tick (60 efetivos), até se ajustar.

- **Rotação:** a 120 FPS, numa virada do jogador, o ângulo desenhado anda
  12 unidades (3°) por quadro em vez de 48 por tick (`GTA2_FPS_ANGLE_TRACE=1`).
  `replay-walk` a 30 × 120 continua com os 830 ticks iguais, e
  `classic-controls` a 120 passou (`work/gta2-fps-rotation/`).

Limites: carros em curva não foram observados num cenário roteirizado (o
traçado vale para qualquer sprite, mas só o pedestre do jogador foi
rastreado); só o renderer Metal foi medido (o software não alcança 60 em
1080p); latência de um tick por desenho interpolado; rede (`sub_004626D0`)
fica no caminho original.

## Saves atômicos

`sub_0047EF40` grava um save no arquivo que o chamador nomeia ou, sem nome,
em `player\plyslot%d.svg`, formatado em `0x5E9808`. Abre o arquivo sete
vezes pela CRT: `wb` para o cabeçalho de 0x748 bytes e `ab` para cada par
tamanho + dados, fechando a cada vez. Um crash ou disco cheio no meio deixava
um save truncado no lugar do anterior.

`src/macos/gta2_saves.c`, por `tools/patch_gen_gta2.py`: na junção
`0x0047EF7B`, onde os dois caminhos do nome se encontram em `ebx`, o nome
passa a ser uma cópia própria com `.tmp`, sem escrever no buffer do chamador.
O jogo grava todos os chunks, sem alteração, no temporário. No `ret`
(`0x0047F0A4`), o temporário é sincronizado (`fsync`), renomeado sobre o
save e o diretório é sincronizado. Antes do rename, o save antigo não é
tocado; depois, o novo está inteiro. Um temporário órfão é removido no
save seguinte. `GTA2_DIRECT_SAVES=1` restaura a gravação original. A ordem
segue a transação validada pela frente paralela (rodada 2); a primitiva por chunks do
patch `kernel32-saves.patch` não foi usada, porque redirecionar o nome cobre
os sete `fopen` sem planejar chunks nem mexer no `kernel32`. Por não ser
usado, o patch saiu do código em 28/11/2026, junto com o teste dele
(`tests/gta2_save_transaction_test.c`, `tools/test_gta2_save_transactions.py`).
Os três arquivos foram guardados em `work/archive/dormant-save-patch/`,
ignorado pelo Git. A descrição da rodada 2, abaixo, continua como registro. Persistência
física em queda de energia não é garantida (`fsync` simples, sem
`F_FULLFSYNC`).

Uma primeira versão redirecionava logo após o `sprintf` (`0x0047EF6E`) e não
cobria o re-save: o chamador passa o nome pronto e o `sprintf` é pulado. Um
rastreamento (`GTA2_SAVE_TRACE=1`) mostrou a rotina retornando sem o
redirecionamento; o ponto foi movido para a junção.

Validação (`work/gta2-saves-final/`), com `GTA2_SAVE_TEST_KILL`:

| Etapa | Resultado |
|---|---|
| Save novo (`temple-save-load`) | Gravado pelo temporário e publicado, 3232 bytes |
| Re-save morto antes do rename | `.svg` idêntico byte a byte ao anterior; `.tmp` órfão deixado |
| Recarga (`temple-reload`) | Save antigo carregado, 950000 |
| Re-save seguinte | `.tmp` órfão removido; novo save publicado |

O save publicado no re-save tem o mesmo SHA256 (`c580ed13…`) que o re-save
gravado diretamente pelo jogo, sem o redirecionamento, numa execução
anterior. O conteúdo não muda; só a forma de chegar ao disco. Não se testou
disco cheio real nem queda de energia.

## Pack HD: tiles (Fase 3, primeira etapa)

Implementação da proposta `gta2-hd-pack` v1 da frente paralela
([gta2-hd-pack.md](gta2-hd-pack.md)), restrita aos **tiles** (aparência
default). Sprites, fontes, remaps e deltas continuam originais.

- `tools/gta2_hd_pack.py compile`: valida o pack inteiro contra o manifesto
  `gta2-assets` (campos exatos, hashes do STY, do original e do PNG, escala
  2/4/8, dimensões, caminhos sem traversal ou symlink, alpha binário igual
  à cobertura original) e compila um índice com RGBA bruto. O runtime não lê
  JSON nem decodifica PNG. `make-identity` e `make-tint` geram packs de teste
  a partir dos arquivos do próprio usuário. Testes: `tools/test_gta2_hd_pack.py`
  (CTest `gta2_hd_pack`), com os casos negativos da proposta.
- `src/macos/gta2_hd.c` (`--hd-pack DIR` ou `GTA2_HD_PACK`): a identidade
  vem do jogo. No registro dos tiles (`0x004C3089`: `esi` = tile, `eax` =
  descritor d3ddll), o estilo é reconhecido pelo SHA256 das páginas TILE em
  RAM (`[0x670684]+0x3C`), de novo a cada carga de estilo (tile 0). Cada tile
  é conferido pelo SHA256 dos seus índices 64×64. No upload preguiçoso do
  d3ddll (`sub_00E02810` → `sub_00E061D0`, `0x00E02939`), a superfície
  desenhada é ligada ao tile: o upload escreve no objeto `[slot+0x24]` e
  `IDirect3DTexture2::Load` (`0x00E0643A`) copia para `[obj+0x50]`, cuja
  superfície o desenho usa. A ligação vale enquanto a geração da superfície
  não mudar.
- `d3d_metal.m` (patch GTA2): ao montar a textura de um slot ligado, usa a
  imagem do slot ampliada pelo fator do pack, com o tile HD no canto superior
  esquerdo, onde o upload o escreve. As UVs normalizadas continuam valendo.
  Cada cor HD passa pelo que o texel original passou: a conversão de paleta do
  d3ddll (`gbh_RegisterPalette`, `0x00E03D20`) guarda os bits altos do formato
  da superfície, e o rasterizador os expande como `round(q/max·255)`. Alpha e
  color key vêm do texel original.

Validação (`work/gta2-hd*/`):

| Teste | Resultado |
|---|---|
| Pack de identidade (original ×2), `replay-walk`, amostragem pontual forçada (`HLE_METAL_POINT=1`) | 5 de 5 quadros idênticos pixel a pixel ao jogo sem pack; 830 ticks iguais |
| O mesmo, filtragem normal do jogo (bilinear) | ~33% dos pixels com diferença pequena, ≤0,9% acima de 24 níveis: a mesma imagem 2× filtrada tem outra área de influência |
| Pack tingido de `wil` | Substituição visível, em resolução 2× (xadrez de meio texel), HUD e sprites originais |
| Pack de `bil` jogado em `wil` | Estilo não reconhecido, nada aplicado |
| `classic-controls` com o pack | Passou; estilo reconhecido de novo em cada episódio; 155 uploads ligados, 0 tiles recusados; p50 33 ms |

Limites: só tiles; o desenho continua filtrando como o original. O que muda
é a resolução da textura amostrada, então a nitidez extra depende do filtro
do jogo. Limites de memória da proposta não foram medidos em packs grandes
(o de teste tem 992 tiles ×2, 16 MB). Uma imagem HD de autor ainda passa
pela truncagem de cor do formato da superfície (RGB565), como o original;
cores de 8 bits por canal exigiriam outro perfil.

## Pack HD: sprites e fontes

O pack passa a cobrir também **sprites e glifos de fonte**, na aparência
default ou num remap exportado. Deltas continuam recusados pelo perfil, e os
buffers de trabalho, que nunca são registrados com identidade, ficam
originais. Formato compilado v2 (`tools/gta2_hd_pack.py`).

- Registros: padrão em `0x004C27DD` (`esi` = índice absoluto SPRX, `edi` =
  registro, `eax` = descritor); remaps em `0x004C2898` (`edi` = remap; o
  índice absoluto sai da posição do registro em SPRX, `style+0x20`). Cada
  imagem é conferida pelo hash dos seus índices w×h.
- **Identificação do estilo pelo PALX** (`style+0x28`). A primeira tentativa
  usou o SPRG e não funcionou: os três distritos compartilham o mesmo SPRG
  no disco (`e845b42e…`), e em RAM ele não bate com o disco. As paletas
  (PALX/PPAL) diferem por estilo. A leitura para o hash é verificada
  (`mach_vm_read`); uma versão anterior lia além do fim do bloco do `fstyle`,
  menor, e derrubava o jogo no menu.
- A associação é desfeita quando o jogo troca a paleta (`gbh_AssignPalette`),
  trava o conteúdo (`gbh_LockTexture`) ou libera o descritor
  (`gbh_FreeTexture`); um mesmo estilo recarregado mantém as associações dos
  registros já feitos.

Validação (`work/gta2-hd2/`):

| Teste | Resultado |
|---|---|
| Identidade `wil` (tiles, sprites e fontes ×2, 3081 imagens), `replay-walk`, amostragem pontual | 5 de 5 quadros idênticos pixel a pixel; 830 ticks iguais; 72 uploads ligados; 7 imagens recusadas por índices diferentes em RAM |
| Pack tingido só de sprites e fontes | Corações, barras do HUD, `$`, texto e moldura de "TRAINING MISSION" e objetos tingidos; tiles originais |
| `classic-controls` com o pack completo | Passou; no menu, `fstyle` não reconhecido e original; p50 33 ms |

Limites: remaps só se exportados no manifesto (`--remap`); carros com dano
(deltas) e sprites montados em buffers de trabalho continuam originais; o
pack de teste cobre um estilo por vez (a ferramenta gera um estilo por
chamada, o formato aceita vários).

## Efeitos de imagem e presets (Fase 4, primeira etapa)

Efeitos por pixel desenhados junto com o quadro, no shader da apresentação
direta (`gta2_metal_present.m`, `pf_fx`), todos depois do gamma e todos
opcionais: nitidez adaptativa ao contraste (a ideia do CAS da AMD, sobre os
quatro vizinhos), contraste em torno do cinza médio, saturação e vibrance em
torno da luma Rec. 709 (vibrance favorece cores menos saturadas) e vinheta
nos cantos. Com todos desligados, o pipeline usado é o `pf` original,
intocado.

Presets (`--preset`, `GTA2_PRESET` ou "Picture" no F10, com efeito imediato
e salvo em `gta2-macos.ini`):

| Preset | Nitidez | Contraste | Saturação | Vibrance | Vinheta |
|---|---|---|---|---|---|
| Classic | 0 | 0 | 0 | 0 | 0 |
| Enhanced | 0,35 | +0,04 | 0 | +0,15 | 0 |
| Remastered | 0,50 | +0,08 | +0,05 | +0,25 | 0,20 |

Os valores são escolhas estéticas iniciais, ajustáveis; os presets da
especificação também mencionam texturas HD e iluminação, que aqui são
independentes (`--hd-pack`) ou ainda ausentes nesta etapa (iluminação dinâmica,
bloom, LUT; vieram depois, nas seções abaixo).

Validação:

- `tests/gta2_metal_present_test.m`: cada efeito, isolado e todos juntos,
  contra uma implementação em CPU das mesmas fórmulas sobre a imagem exata:
  9 casos, no máximo 1 nível de diferença (arredondamento de ponto
  flutuante). Desligados depois de usados, voltam ao caminho exato (0 pixels).
- **Classic = original:** `replay-walk` com `--preset classic` tem os 5
  quadros idênticos pixel a pixel a uma execução sem preset feita horas antes
  com outro build (`work/gta2-presets/`, `work/gta2-replay-latest/`).
- Lógica: 830 ticks iguais com Remastered.
- Custo em 4K: p50 33,0 ms e p99 ~33,2 ms nas janelas estáveis, iguais entre
  Classic e Remastered. O contador de GPU do `HLE_METALSTATS` mede só os
  command buffers do renderer, não o do SDL, onde os efeitos rodam.

Limites: só na apresentação direta Metal (pelo caminho da memória e no
software, o quadro sai sem efeitos, e o log avisa); os efeitos se aplicam ao
quadro inteiro, HUD incluído; bloom, LUT, color grading por curvas e
anti-aliasing (FXAA/SMAA) ainda não existiam nesta etapa (LUT, FXAA e bloom
vieram depois, nas seções abaixo; o bloom vem só do mundo).

## LUT de cor e FXAA

Dois efeitos a mais no mesmo shader (`pf_fx`), opcionais e independentes dos
presets:

- **LUT 3D** (`--lut ARQUIVO.cube[:intensidade]` ou `GTA2_LUT`): formato
  `.cube` (Adobe/Resolve), `LUT_3D_SIZE` 2..64, domínio 0..1; arquivo
  malformado, LUT 1D ou contagem de linhas errada são recusados com o motivo.
  Textura 3D RGBA32F, interpolação trilinear, aplicada depois do contraste,
  da saturação e da vibrance, antes da vinheta.
- **FXAA** (`--aa fxaa` ou "Anti-aliasing (FXAA)" no F10, imediato e salvo):
  a forma console do FXAA 3.11 de Timothy Lottes, sobre a imagem mostrada
  (depois do gamma), com amostragem bilinear própria; aplicado antes dos
  outros efeitos.

Validação: `tests/gta2_metal_present_test.m` compara FXAA (sozinho e com
todos os efeitos) e LUTs (identidade; inversão, que a interpolação trilinear
reproduz exatamente, a 100% e 50%) com referências em CPU: no máximo 1 nível
de diferença; a LUT identidade não muda nada. No jogo, uma LUT "quente" de
teste aplicou o tom esperado com os 830 ticks iguais (`work/gta2-lut/`).
Em 4K, Remastered + FXAA + LUT mantêm p50 33,0 ms a 30 FPS, e a 120 FPS
entregaram 120,0 quadros/s (p50 8,27 ms).

**4K a 120 FPS estável.** Execuções sem efeitos às vezes ficavam em 60
quadros/s (p50 16,6 ms). A medida (`HLE_METALSTATS`, "presenter waited")
mostrou a causa: na apresentação direta o presenter esperava a cópia do
quadro mais novo terminar na GPU, 5–7,5 ms por quadro em 4K. Com o resto do
quadro, isso passava do orçamento de 8,3 ms, e o pacing fixava dois
refreshes por flip. Só quando a GPU caía para ~3,5 ms por quadro voltava a
um refresh por flip.

Correção (`hle_metal_wait_latest`, em `d3d_metal-present.patch`): com
`--fps` acima de 30, o presenter mostra o quadro mais novo se a GPU já o
terminou. Senão mostra o anterior, que já está pronto, sem esperar. A 30 FPS
nada muda: o presenter espera, e cada tick mostra o próprio quadro. O anel
reserva o quadro anterior enquanto ele é a alternativa.

| 4K, `--fps 120`, sem efeitos (`work/gta2-4k120/`) | p50 por janela | p99 em regime | Espera | Exibidos/s |
|---|---|---|---|---|
| Antes (3 execuções) | 16,6 ms em parte das janelas | — | 5–7,5 ms por quadro | 60 em parte das execuções |
| Depois (3 execuções) | 8,27–8,38 ms | 8,8–12,9 ms | ≤0,15 ms | 119,8–120,0 nas 3 |

- **Custo:** em regime, os 600 quadros de cada janela de 5 s saíram um
  quadro atrasados, isto é, +8,3 ms de latência de exibição a 120 FPS. Em
  troca, o ritmo não cai para 60.
- **Lógica:** `replay-walk` em 4K a 30 × 120 FPS: 623 ticks em comum, 0
  diferentes, inclusive o `rand`. Os quadros dos ticks 30, 160 e 280 são
  idênticos. Os dos ticks 100 e 230 diferem em movimento, pela interpolação
  já documentada (a imagem fica até um tick atrás da lógica).
- **30 FPS:** 0 quadros mostrados atrasados; o presenter continua esperando
  (5–6 ms, dentro do tick de 33 ms).
- **Limite:** a primeira janela após entrar na cidade ainda tem p99 de
  35–40 ms (carregamento).

## Iluminação dinâmica por pixel (Fase 4)

O GTA2 já tem luzes dinâmicas: postes, faróis, sirenes e explosões passam
por `gbh_AddLight`. O `d3ddll` as avalia só nos cantos de cada polígono e
interpola a cor, por isso uma poça de luz segue a forma dos tiles.
`--lighting pixel` avalia **a mesma fórmula** em cada pixel. Está nos
presets Enhanced e Remastered; `--lighting vertex` e o Classic mantêm o
original.

**A fórmula do original**, decodificada do lift:

- **Registro de luz.** `gbh_AddLight` (`sub_00E01D70`) grava 44 bytes em
  `0x00E459E0 + 44i`, com a contagem em `0x00E43E38`:
  - tipo nos bits 16–17 da palavra do jogo;
  - intensidade = byte 0 / 255;
  - raio = byte 1 / 255 × 8;
  - raio², 1/raio, posição e cor (0..1).

  As constantes foram lidas do próprio `d3ddll.dll`: 1/255, 8, 1,0, 0,0 e
  255.
- **Avaliação.** `sub_00E02A80(n, verts, _, shade)` é chamada só por quads
  (`sub_00E02CC0`) e triângulos (`sub_00E04020`), quando a iluminação está
  ligada e `0x00E10838` < 255. Para cada vértice, a posição no mundo fica em
  `verts + 0x80 + 0x20i` e só conta luz do tipo 1. Uma luz entra quando
  d² ≤ raio² e (raio − d)/raio > 0, e soma (raio − d)/raio × intensidade ×
  cor. Cada canal = cor sem luz × shade/255 × soma + `0x00E10838`, limitado
  a 255. Os acumuladores na pilha da FPU ficam azul, verde e vermelho, na
  ordem da cor da luz.

**Implementação:**

- **Captura.** Duas edições no lift do `d3ddll` (`patch_gen_gta2.py`)
  chamam `gta2_light_prim` antes da iluminação e `gta2_light_done` depois do
  `DrawPrimitive` (`gta2_lighting.c`). Nelas vão posição na tela, posição no
  mundo e cor sem luz × shade de cada canto, e as luzes do tipo 1 (até 64).
- **Desenho.** Em `d3d_metal.m`, os vértices de cada triângulo são achados
  pela posição na tela (o front-end não recorta) e ganham esses atributos. O
  shader avalia a soma com a posição no mundo interpolada com correção de
  perspectiva.
- **Lote.** Mudar o conjunto de luzes fecha o lote, então cada desenho usa
  as luzes do seu momento.
- **Corte por polígono.** Só as luzes cuja esfera toca a caixa dos cantos
  entram, numa máscara de 64 bits. As outras dão zero em todo o polígono.
- **Fallback.** Mais de 64 luzes, ou um vértice sem par: ficam as cores dos
  cantos do `d3ddll`.

| Verificação (`work/gta2-light*/`) | Resultado |
|---|---|
| Fórmula × `d3ddll` (`GTA2_LIGHT_CHECK=1`): a fórmula em C, a mesma do shader, em cada canto, contra a cor que o `d3ddll` calculou | Cena escura: 528.660 canais, 60.636 com diferença 1, **nenhum com mais**. `replay-walk`: 499.971 canais, pior diferença 1 (arredondamento e tabela de raiz do `d3ddll`) |
| `--lighting vertex` × build anterior (cena escura, ticks 30/50/70/90) | 4 de 4 quadros idênticos; 540 ticks iguais |
| Máscara de luzes × sem máscara | 4 de 4 quadros idênticos |
| Per-pixel × cantos, cena escura | 7–18% dos pixels mudam, nenhum acima de 24 níveis (soma de canais até 28); o mapa de diferença tem a forma de uma poça redonda (mais claro dentro, mais escuro fora) |
| Lógica | Ticks iguais nas duas cenas, inclusive o `rand` |
| 4K a 120 FPS, Remastered | 120,0 exibidos/s, p99 8,7 ms. "GPU por flip" do log: cantos 7,9 ms; por pixel sem máscara 10,4 ms; com máscara 8,45 ms (medida imprecisa, veja o bloom) |

**A iluminação dos cantos em C (2026-12-23).** `sub_00E02A80` era a função
mais cara da thread do jogo no tablet (17,7% a pé, 23,1% dirigindo:
`work/android/perf-drive-2026-12-22/REPORT.md`): todos os registros de luz
para cada canto, pela pilha x87 de oito registradores do lift.
`src/macos/gta2_light_native.c` faz a mesma conta, bit a bit: as mesmas
operações em double na mesma ordem (o modelo do lift: cada operação
arredondada a double, cada `fst` a float, o `fistp` pelo RC da palavra de
controle), sem FMA, e deixa o mesmo estado: as cores, o quadro da pilha
inteiro (locais, registradores salvos e os argumentos que ela reaproveita),
eax/ecx/edx, esp, as flags, os registradores x87 como o empurra-e-puxa deixa,
o traço de entrada e a contagem de laços com o yield. Duas economias exatas:
as luzes do tipo 1 lidas uma vez por chamada, e uma luz cuja esfera não
alcança nenhum canto pulada no polígono inteiro (fora do alcance o lift não
soma nada, nem +0; o teste é um limite inferior de d² feito com as mesmas
operações a partir da caixa dos cantos, desligado com NaN ou infinito).
Leiaute que ela não pode garantir (cores ou quadro sobre o que a função lê,
mais de 1024 registros, entrada por alias) fica com o lift;
`GTA2_LIGHT_LIFTED=1` desliga. A chamada é uma edição do
`patch_gen_gta2.py` no topo do corpo levantado.

`tests/gta2_light_native_test.c` (ctest `gta2_light_native` e o passo 16 de
`tools/android/host_tests.sh`) copia o corpo levantado
(`tools/extract_lifted_fn.py`), compila em -O0 (como o Mac) e -O2 (como o
tablet), e compara byte a byte 1 MB de memória do convidado, registradores,
flags e estado x87, em casos aleatórios e de borda (0, negativos e até 1024
registros, d² = raio² exato, f = 0 exato, a soma de d² cuja ordem decide o
alcance, zeros com sinal, subnormais, infinitos, NaN, todo modo de
arredondamento, o yield no último laço). Sem NaN na entrada os três
resultados são idênticos. Com NaN na entrada o próprio lift não é
reprodutível: o ARM devolve o NaN do primeiro operando e o compilador pode
trocar os operandos (e em -O2 apagar o float → double → float que silencia
um NaN sinalizador), então -O0 e -O2 deixam NaNs diferentes no quadro da
pilha (e, por um NaN de posição que vira índice da tabela de raiz, até uma
cor); ali o teste aceita o valor de qualquer um dos dois builds.

Limites:

- **Postes, faróis, sirenes e explosões:** nas cenas testadas há até 25
  luzes, mas nenhum desses casos foi capturado num cenário fixo. A diferença
  visível nas capturas é pequena.
- **Software:** só o Direct3D em Metal desenha por pixel; o Direct3D por
  software mantém os cantos.
- **Fallback misto:** polígonos com mais de 64 luzes ficam com as cores dos
  cantos ao lado de polígonos por pixel. Não aconteceu nas cenas medidas.

## Pack HD: deltas (Fase 3)

Luzes, portas e dano dos carros, e alguns ícones do HUD, são deltas: runs
de bytes gravados sobre o sprite. Antes, um sprite com deltas ficava
original. Também acontecia com quase todo carro no trânsito: a máscara
0x00800040, de luzes, está em quase todos.

**Como o jogo faz** (`sub_0044B0C0`):

- **Cache:** 48 entradas de 0x14 bytes em `[0x5E85C0]`. Cada entrada tem
  buffer (pitch 256), sprite (índice absoluto no SPRX), máscara de deltas,
  tempo, id do sprite desenhado e uma chave de paleta.
- **Composição:** `sub_0044AEA0` aplica os bits em ordem. Um bit < 22 é o
  delta n = bit, por `sub_004C0290`. Um bit ≥ 22 é o delta bit − 17,
  espelhado na largura, por `sub_004C02D0`. Um acerto parcial no cache
  compõe só os bits que faltam.
- **Os deltas em memória:** `style+0x54` aponta para uma tabela por sprite,
  com a contagem em +2 e, por delta, ponteiro e tamanho.
- **Upload:** o `d3ddll` sobe o buffer pelo descritor da entrada; os pixels
  estão em `desc+20`.

**O que o host faz** (`gta2_hd.c`):

1. Em 0x0044B1B6 (`patch_gen_gta2.py`) registra buffer → sprite e máscara.
2. No upload, um descritor sem imagem cujos pixels são um buffer registrado
   fica ligado ao sprite base com a máscara.
3. Ao montar a textura, emula os dois aplicadores byte a byte, com os runs
   do estilo em memória. Daí sai, para cada pixel ×1, quem o escreveu por
   último e de que posição do delta.
4. Verificação: cada texel visível enviado pelo jogo tem de ser o que os
   originais ×1 dão (o sprite, ou o delta na posição de origem), pela
   largura de canal da superfície. Se algum diferir, fica original.
5. HD: o sprite HD, e nos pixels de cada delta o bloco HD da imagem do
   delta, espelhado no bloco quando o delta é espelhado.

Formato: `gta2_hd_pack.py` aceita entradas `delta/SSSS/NN` (a imagem HD do
sprite com aquele delta, paleta padrão). O compilado v3 inclui os originais
×1 de sprites e deltas, e um pack v2 é recusado com "compile it again".
`make-identity`/`make-tint --kinds ...,delta` geram packs de teste.

| Teste (`work/gta2-hd-delta/`) | Resultado |
|---|---|
| Identidade `wil` ×2 com tiles, sprites, fontes e 868 deltas; `replay-walk`, amostragem pontual | 5 de 5 quadros idênticos ao jogo sem pack; 675 ticks iguais (sem carro com deltas em cena) |
| `classic-driving`, identidade, duas execuções com `GTA2_HD_TRACE` | 37 e 62 uploads ligados; 12 e 14 em HD (sprites 4, 11, 21, 31 e 50: luzes, portas); 25 e 48 recusados, **todos** com chave de remap (≥ 3084). Nenhum carro na paleta padrão recusado; nenhum delta faltando |
| Sprites identidade + deltas pintados de magenta | Só os pixels escritos por deltas saem magenta: nos ícones de gangue (o "Z" e o rosto de respeito, também compostos por esse cache), o rosto vira magenta e a boca, do sprite, continua verde |
| Testes Python | Delta aceito e compilado com o original ×1; delta com outro original recusado; v3 no cabeçalho |

Leituras e limites:

- **Chave de paleta:** a padrão é 992 + sprite (as 992 paletas de tile vêm
  antes). Carros do trânsito quase sempre usam remap. Em `wil`, `bil` e `ste`
  as 37 paletas de remap de carro são as virtuais 3081–3117. Com só os deltas
  na paleta padrão, esses carros ficavam originais. Isso foi resolvido
  abaixo.

**Deltas por remap (atualização).** O exportador gera, para cada `--remap
car:N`, os deltas dos carros naquela paleta (`delta/SSSS/NN/remap-NNN`). O
compilado leva a linha `deltar` com o número do remap e a chave (a paleta
virtual). Num carro composto, o host procura a chave do cache (+0x12) entre
as dos deltas de remap do pack. Achando, usa o sprite daquele remap e os
deltas dele, sempre conferidos contra os originais ×1 nessa paleta. Sem
achar, cai na paleta padrão, que a conferência recusa para um remap, como
antes.

| Teste (`work/gta2-hd-remap/`) | Resultado |
|---|---|
| Exportação `wil` com 12 remaps de carro | 924 sprites e 10.416 deltas de remap (12 × 868); manifesto com variante, remap e paleta |
| Pack identidade ×2: sprites e deltas, padrão e os 12 remaps | 13.574 imagens, 10.416 linhas `deltar` |
| `classic-driving` com `GTA2_HD_TRACE` | 41 uploads ligados; 23 em HD, **17 com remap** (chaves 3084, 3089, 3092, 3093, 3100, 3101, 3104 e 3105, todas do pack) e 6 na paleta padrão; 18 recusados, todos de remaps fora do pack (3085, 3087, 3102, 3106, 3108, 3109 e 3110); nenhum delta faltando |
| Testes Python | Exportação do delta de remap (ID, variante, paleta 18 contra 16 da padrão); compilação da linha `deltar`; delta de remap sem número recusado |
| O mesmo pack no `replay-walk`, amostragem pontual, contra o jogo sem pack | 5 de 5 quadros idênticos; 830 ticks iguais |

A conferência e a composição usam as mesmas entradas. Passar na conferência
mostra que o host escolheu o sprite e os deltas do remap certo. O cenário
continua dependente de tempo: uma das três execuções não chegou a ter carro
composto em cena.
- **O espelhamento no bloco HD** não foi verificado na imagem. Com packs de
  identidade e de cor sólida, o bloco é uniforme. A posição de cada pixel
  espelhado foi verificada pelo teste contra os originais.
- O roteiro `classic-driving` era por tempo e variava entre execuções, então não
  houve comparação de quadros com carros (hoje ele é por tick). A garantia de aparência vem da
  verificação contra os originais, que roda em cada upload.

## Pack HD: memória (Fase 3)

Antes, as imagens do pack eram lidas no primeiro uso e nunca liberadas. A
memória crescia com cada tile ou sprite diferente visto, e as de um distrito
continuavam lá depois de trocar de distrito. Uma imagem só é necessária
enquanto o quadro de um slot é composto: o slot guarda a sua cópia composta.
Mudanças em `gta2_hd.c`:

- **Teto LRU** para as imagens: 256 MB por padrão (`GTA2_HD_BUDGET_MB`, 0
  sem limite). Ao passar do teto, saem as menos usadas recentemente. Uma
  imagem que saiu é lida de novo só quando um slot precisa ser composto
  outra vez.
- **Relatório** `[hd] memory`, a cada 10 s: imagens em memória (atual e
  pico), leituras, liberadas, teto, e quadros compostos dos slots (MB e
  quantidade).
- **`GTA2_HD_PRELOAD=1`**, diagnóstico: lê o pack inteiro na partida, com o
  teto aplicado.
- O runner ganhou `--hd-budget` e `--hd-preload`, e passa a limpar
  `GTA2_BLOOM` e as variáveis do pack HD herdadas do ambiente.

Medidas (`work/gta2-hd-mem/`; pack identidade `wil` ×4, tiles, sprites e
fontes, 3081 imagens; 1080p, `replay-walk`):

| Caso | Imagens em memória | Footprint do processo | Quadros × sem teto |
|---|---|---|---|
| Pack inteiro lido, sem teto | 356,6 MB | 1121 MB | — |
| Pack inteiro lido, teto 256 MB | 255,8 MB (pico 257,0; 432 liberadas, 29 relidas no jogo) | 1020 MB | 5 de 5 idênticos; 675 ticks iguais |
| Sem preload, teto 8 MB | 7,9 MB (72 leituras, 12 liberadas) | 766 MB | 5 de 5 idênticos; 675 ticks iguais |
| `classic-driving`, sem teto, 120 s | 15,3 MB (97 imagens) | 764 MB | — |

Leituras:

- **Escala.** Um estilo inteiro (tiles, sprites e fontes; 22,3 MB em ×1)
  custa 89 MB em ×2, 357 MB em ×4 e 1,43 GB em ×8. Com o teto padrão, o
  pior caso é 256 MB, mais uma imagem: o pico passa do teto pelo tamanho da
  imagem lida antes do corte.
- **Slots compostos.** Ficam fora do teto, mas são limitados pelo cache de
  texturas do `d3ddll`: foram 72 a 97 slots, cerca de 22–28 MB em ×4. A GPU
  guarda uma textura do mesmo tamanho por slot (5 bytes por texel).
- **Disco.** O formato compilado guarda RGBA sem compressão: 360 MB para
  `wil` ×4, a partir de 17 MB de PNG. Em ×8, um estilo passa de 1,4 GB.
  Ainda não há formato comprimido.
- **Ainda não medido:** uma sessão longa que percorra a cidade inteira, a
  troca de distrito com o pack de cada estilo, e ×8. Com 4,4 GB livres no
  disco desta máquina, ×8 não foi gerado.

## Bloom (Fase 4)

Bloom configurável: `--bloom FORÇA[:LIMIAR]` (força 0..2, limiar 0..0,95;
também `GTA2_BLOOM`), por cima do preset. O Remastered traz 0,5 sobre 0,75;
Classic e Enhanced não têm bloom. Funciona só na apresentação direta, como
os outros efeitos.

**Só o mundo brilha, não o HUD.** A primeira versão tirava o brilho do quadro
pronto. Nas capturas, quem brilhava era o HUD: halo em volta da faixa
"JESUS SAVES" e dos corações. O desenho de um quadro (`sub_0045A5A0`)
termina o mundo e os sprites (`sub_00472110`, `sub_004B98B0`) e só depois
chama o HUD (`sub_004CA440`). As duas entradas do ponto 0x0045A619 (com e
sem sprites) passam pela linha que o `patch_gen_gta2.py` troca ali. Nesse
ponto, `hle_metal_at_target` fecha o passo de desenho, e as partes claras do
alvo, que naquele momento contém só o mundo, vão para o primeiro nível do
bloom. Isso acontece no mesmo command buffer, entre os desenhos do mundo e
os do HUD. No flip, o resto da cadeia é feito no command buffer que copia o
quadro para o anel (`hle_metal_flip_hook`). O bloom fica pronto junto com o
quadro e herda a mesma proteção contra o uso cruzado entre filas. Um quadro
sem mundo (menus) não tem bloom.

Cadeia (`gta2_metal_present.m`):

1. Partes claras em 1/4 do lado. Quatro amostras bilineares, cada uma a
   média de 2×2 texels, combinadas com pesos 1/(1+luma) (média de Karis).
   Depois, a tabela de exibição.
2. Limiar suave (joelho 0,1) no canal mais claro, reescalado para que o
   branco dê a cor inteira: o quadro não tem faixa HDR.
3. Quatro reduções pelo filtro de 13 amostras de Jimenez (SIGGRAPH 2014),
   até 1/64.
4. Subida com um tent 3×3, somando cada nível.
5. Composição em modo screen, depois da nitidez e antes da gradação, com
   força dividida pelos 5 níveis somados.

Com o bloom em 0, nem o passo é fechado: o caminho exato continua intacto.

| Verificação | Resultado |
|---|---|
| Testes (`tests/gta2_metal_present_test.m`) | Quadrado branco: o centro fica 255; o brilho cai com a distância (26/12/3/1 a 2/8/24/48 px) e é igual nos lados; nenhum pixel escurece. Abaixo do limiar: idêntico. Bloom de outro quadro: não é usado. Caminho exato depois: idêntico |
| HUD (`work/gta2-bloom/night-world-2`, bloom 2 sobre 0,3) | Faixa e corações sem halo; o chão e a pedra brilham |
| Bloom desligado × build anterior (`replay-walk`, 1080p) | 5 de 5 quadros idênticos pixel a pixel; 675 ticks iguais |
| Lógica com bloom (0,5:0,75 e 1:0,6) | 675 ticks iguais aos sem bloom, inclusive o `rand` |
| 120 FPS, 1080p | Depois do menu, todos os 1800 flips medidos tinham o mundo (os quadros extras passam pelo mesmo ponto): sem bloom piscando |
| 4K, 120 FPS, Remastered + bloom 1:0,6 | 119,9–120,0 exibidos/s, p99 8,9 ms |
| Custo na GPU, 4K, clock cheio (200 quadros por medida) | Bloom: +0,32 ms; Remastered 1,25 → 1,43 ms com bloom |

O "GPU ms a flip" do `HLE_METALSTATS` variou de 2,9 a 4,4 ms em duas
execuções sem bloom iguais. Com carga baixa, a GPU baixa o clock, e esse
intervalo não serve para medir o custo de um efeito. Por isso o custo acima
vem da medida isolada.

Leituras e limites:

- **Cena de dia (`replay-walk`):** com o limiar 0,75 do Remastered, nada
  passou do limiar no tick 160 (0% de pixels mudaram). Com 1:0,6, 10,6%
  ganharam brilho suave no calçamento claro. O padrão só acende o que é
  realmente claro.
- **Faltam fontes de luz roteirizadas:** explosões, faróis e néon não foram
  capturados num cenário fixo. A aparência nesses casos ainda não foi vista.
- **Não medido:** o custo de fechar o passo no meio do quadro (gravar e
  recarregar o alvo) ficou fora da medida isolada. No jogo, 4K a 120
  continuou estável.
- **Sem bloom:** na leitura pela memória e no Direct3D por software.

## Redimensionamento na GPU: supersampling com Lanczos e MetalFX (Fase 2)

`--scaler off|lanczos|metalfx` (também `GTA2_SCALER` e o item Resampling do
F10). Desligado é o padrão e mantém o caminho original: o SDL estica o quadro
para a janela (nearest, sharp ou bilinear). Ligado, o quadro é
redimensionado na GPU para o tamanho em que aparece:

- **Lanczos:** Lanczos-3 nos dois sentidos. Para reduzir, o núcleo é alargado
  pela razão, então todo pixel de origem conta. Isso é o downsampling do
  supersampling: `--res` maior que a janela (por exemplo 3840x2160 ou
  5120x2880 numa janela de 2560x1440 pixels).
- **MetalFX:** o `MTLFXSpatialScaler` da Apple amplia quando o quadro é menor
  que a janela. Para reduzir, usa Lanczos. Sem suporte na GPU, cai para
  Lanczos e avisa.

O modo `integer` (pixels inteiros) continua exato e não usa o redimensionador.

**Onde roda.** Os docs da Apple limitam o rastreamento automático de hazards
às passagens de uma mesma fila; entre filas é preciso `MTLEvent`. O
apresentador desenha no command buffer do SDL, que não está acessível, então
os passos extras não podem ir para outra fila antes dele. O redimensionamento
fica no flip, no command buffer do Direct3D que copia o quadro para o anel
(`hle_metal_flip_hook`, o mesmo do bloom). O resultado fica pronto junto com
o quadro e herda a mesma espera antes da leitura. O tamanho de destino vem
do apresentador: o `screen.c` local do GTA2 passou a perguntar o tamanho da
textura (`hle_screen_gpu_size_hook`) antes de criá-la. Na primeira
apresentação num tamanho novo, o quadro ainda não tem a versão nesse tamanho
e sai como antes (o SDL estica). Os flips seguintes já vêm no tamanho novo.

**Aritmética (`gta2_metal_present.m`).** Dois passes, um por eixo. Cada
amostra é o quadro quantizado como o apresentador o mostra (largura de canal
da superfície, alargado a 8 bits) e convertido em luz linear por uma tabela de
256 valores feita na CPU. Os pesos são normalizados. O meio é guardado em
half float, arredondado no shader. A saída volta para sRGB, é limitada a
0..1 e arredondada a 8 bits. O apresentador a desenha com canais de 8 bits:
gamma, efeitos e bloom vêm depois, no tamanho final. O bloom continua o do
quadro original e é lido por coordenada normalizada. A redução é limitada a
8× por eixo (núcleo de até 49 amostras); além disso, o quadro fica como está.

| Verificação | Resultado |
|---|---|
| Testes contra CPU (`tests/gta2_metal_present_test.m`), Lanczos em dupla precisão | ~2× e ~3× para baixo, ~1,5× para cima, um eixo só: nenhum canal com mais de 1 nível de diferença, no máximo 0,3% com 1 (acumulação em float) |
| Cor uniforme | Lanczos: exata em redução e ampliação. MetalFX: no máximo 1 nível |
| MetalFX no quadro de teste, 2× | Gerado no tamanho; vizinhos continuam distintos (não vira borrão) |
| Limites | Mais de 8× e o próprio tamanho: nada é gerado |
| Desenho do quadro redimensionado | O apresentador o mostra exatamente (0 canais diferentes) |
| Bloom sobre quadro redimensionado | O brilho do quadro de origem aparece ao lado do quadrado (0 sem bloom, 10 com) |
| Desligado × build anterior (cena noturna, 1080p) | 4 de 4 quadros idênticos |
| No jogo, 3840x2160 → 2560x1440, contra o Lanczos em CPU da captura 4K | 9 quadros em duas cenas: no máximo 24 de 11 milhões de canais com 1 nível, nenhum com mais |
| Lógica (`replay-walk`) | 623 ticks idênticos: 4K sem e com Lanczos, e 1080p com MetalFX |
| 4K → 1440p, 120 FPS | 119,7–120,0 exibidos/s, p99 9,0 ms (sem: p99 8,9–12,8 ms); +121 MB de memória |
| 5120x2880 → 2560x1440 (2× de supersampling), 60 FPS | 60,0–61,3 exibidos/s, p99 20,4 ms |
| `window-modes` com Lanczos | Tela cheia, janela, 1280x720 e 800x600: o destino acompanha cada tamanho; 1 quadro sem redimensionar por mudança (7 no total) |
| GTA1 (menu do F10 compartilhado) | 35 s na cidade, 24–28 quadros/s, como antes |

Comparação visual (tick 160 do `replay-walk`, recorte ampliado): MetalFX a
partir de 1080p fica próximo do 4K reduzido por Lanczos, sem halos ou
artefatos visíveis.

Limites:

- **Pixel art:** ampliar com Lanczos ou MetalFX suaviza os pixels. Por isso
  fica desligado por padrão. Para manter os pixels nítidos, os modos
  sharp/integer continuam disponíveis.
- **Memória:** uma textura do tamanho da janela por entrada do anel, mais o
  passo intermediário.
- **Tempo de GPU:** o custo isolado não foi medido, porque o "GPU ms a flip"
  varia com o clock. O efeito no jogo é o da tabela.
- **Sem redimensionador:** na leitura pela memória e no Direct3D por software.
- **MetalFX temporal:** continua ausente. Ele precisaria de vetores de
  movimento e profundidade que o motor não fornece de forma confiável.
- **Supersampling sem atalho:** não há fator automático; é preciso escolher
  um `--res` maior que a janela.

## SMAA 1x (Fase 2)

`--aa smaa` (também o submenu Anti-aliasing do F10: Off, FXAA, SMAA 1x).
É SMAA 1x com as configurações do preset HIGH: limiar 0,1, 16 passos de
busca, 8 diagonais e arredondamento de cantos 25. Usa detecção de bordas por
luma, cálculo de pesos com diagonais e cantos e mistura com os vizinhos. Não
usa predicação, reprojeção nem as partes temporais.

**Origem e licença.** `src/macos/gta2_smaa.m` é um porte para Metal Shading
Language do `SMAA.hlsl` de [iryoku/smaa](https://github.com/iryoku/smaa)
(commit `71c806a8`, licença MIT). O aviso de copyright e a permissão estão no
cabeçalho do arquivo. As texturas de área e de busca não foram copiadas:
`src/macos/gta2_smaa_tex.c` porta os scripts `AreaTex.py` e `SearchTex.py`
do mesmo repositório (mesmo aviso) e as gera ao ligar o SMAA, em 34 ms.
`tests/gta2_smaa_tex_test.c` as compara com os `AreaTex.h` e `SearchTex.h`
publicados quando `GTA2_SMAA_REF` aponta para eles: 0 de 179.200 e 0 de 1.024
bytes diferentes. Para isso foi preciso desligar a fusão de multiplicação e
soma (FMA) no arquivo. O clang a aplica no ARM64, e ela decidia de outro jeito
as amostras que caem exatamente sobre uma linha de 45°, deixando 38% dos
valores diagonais diferentes.

**Onde roda: só no mundo.** A primeira versão rodava no quadro inteiro, no
flip. No jogo, a maior parte do que mudava era o HUD: o "Z" e o rosto do
respeito ficavam com a pixel art suavizada. A especificação pede para não
prejudicar elementos da interface. Por isso o SMAA passou para o mesmo ponto
do bloom, entre o mundo e o HUD (`gta2_world_drawn`, 0x0045A619). Ali o alvo
é copiado e o resultado é escrito de volta nele, no command buffer que o
desenha. O HUD é desenhado por cima depois e fica intacto. Menus não passam
por esse ponto e não têm SMAA. O quadro segue a quantização normal da
superfície; nenhuma mudança no `d3d_metal.m` foi necessária.

| Verificação | Resultado |
|---|---|
| Texturas geradas × publicadas | Idênticas byte a byte (área e busca) |
| Shaders na GPU (`tests/gta2_metal_present_test.m`) | Cor uniforme, borda horizontal reta e borda abaixo do limiar: 0 canais mudados |
| Erro médio na borda contra a cobertura real (16×16 amostras por pixel) | Inclinação 0,3: 40,9 → 8,4 níveis; íngreme: 37,9 → 10,9; 45°: 89,1 → 41,6 |
| Desligado × build anterior (`replay-walk`, 1080p e 4K) | 5 de 5 quadros idênticos em cada; ticks iguais |
| Lógica com SMAA (`replay-walk`, 1080p) | 675 ticks idênticos |
| Pixels mudados no jogo, 1080p | 0,05–0,10% por quadro, só em bordas do mundo |
| HUD com SMAA | Ícones do canto: 0 pixels diferentes |
| 4K, 120 FPS, Remastered + SMAA | 119,9–120,0 exibidos/s, p99 8,9 ms |

Limites:

- **Sprites:** carros e pedestres fazem parte do mundo. As bordas deles também
  são suavizadas, já que são desenhados girados.
- **Sem SMAA:** na leitura pela memória, no Direct3D por software e em menus.
- **Custo isolado na GPU:** não medido, pelo mesmo motivo do redimensionador.
- **SMAA T2x, S2x e 4x:** ficaram fora. Precisariam de reprojeção temporal ou
  de multisampling que o motor não usa.

## Sombras suaves (Fase 4)

`--shadows soft|original` (também `GTA2_SHADOWS`), por cima do preset.
O Remastered traz sombras suaves; Classic e Enhanced mantêm as originais.

**Como o jogo desenha uma sombra.** A referência documenta as flags do
`gbh_DrawQuad`, mas não as sombras. Por isso elas foram identificadas no
próprio desenho. Um diagnóstico temporário contou os triângulos por estado
de mistura e cor de vértice. Só um grupo tem vértices pretos: textura,
mistura SRCALPHA/INVSRCALPHA e alpha 160 (0xA0) nos quatro vértices.
Pintar esse grupo de vermelho, também só em caráter temporário, mostrou a
área escura deslocada para baixo e para a direita do pedestre. A sombra é a
textura do próprio sprite, em preto translúcido. A borda dela é o contorno
em que o colour key descarta o texel (cobertura bilinear de 50%), então
aparece em degraus.

**O que muda.** Só nesses desenhos, reconhecidos em `m_triangle` pelo
estado e pela cor exata dos três vértices, o shader tira a cobertura média
da silhueta num disco de 1,5 texel (13 amostras bilineares, colour key como
transparente). A rampa vai de 0, no contorno original, até a escuridão
original, onde o disco inteiro está dentro da silhueta. A penumbra é só para
dentro: um sprite que encosta na borda do próprio quad cortaria uma
penumbra externa. O raio é um valor estético, não uma medida física. O motor
não fornece a altura do sprite acima do chão nem o tamanho da fonte de luz.

| Verificação (`replay-walk`, 1080p) | Resultado |
|---|---|
| `--shadows original` × build anterior | 5 de 5 quadros idênticos; 675 ticks iguais |
| Lógica com sombras suaves | 675 ticks iguais |
| Pixels mudados | Só nos 2 quadros com sombra em cena (901 e 1.787 pixels); nos outros 3, nenhum |
| Onde mudam | Dentro da área marcada pela sombra pintada, ou a até 7 px dela (texels escuros, que o vermelho não altera); 2.685 de 2.688 ficam mais claros, como esperado de uma borda que perde escuridão |
| 4K, 120 FPS, Remastered | 119,9–120,0 exibidos/s, p99 8,8 ms |

Limites:

- **Reconhecimento pela assinatura:** a sombra é identificada pela cor e pela
  mistura, não pela chamada do jogo. Nas cenas medidas, nenhum outro desenho
  tem essa assinatura. Uma cena com outro desenho preto, de alpha exatamente
  160, também seria suavizada.
- **Não verificado:** sombras de carros e as de objetos maiores ficaram fora
  das cenas fixas. O `replay-walk` só tem pedestres.
- **Sem sombras suaves:** na leitura pela memória e no Direct3D por software.

## Oclusão ambiental (Fase 4)

`--ao FORÇA[:RAIO]` (força 0..1; raio em blocos, de 0,25 a 3, padrão 0,75;
também `GTA2_AO`), por cima do preset. O Remastered traz 0,6; Classic e
Enhanced não têm AO.

**Que dado existe.** O jogo não usa buffer de profundidade: `zbuf` é nulo
e a ordem vem do próprio GTA2 (painter's). Os vértices, porém, trazem
`z` = `rhw`. Um diagnóstico temporário gravou os triângulos de um quadro, e
os valores são frações exatas (1/7, 1/6, 1/5, 2/9, 1/4, 1/3). Isso é 1 sobre
a distância da câmera em blocos: o chão a 7, os níveis de prédio mais perto.
As paredes variam ao longo do triângulo. Sprites e HUD vêm com `rhw`
0,0001, sem perspectiva. Então a distância é real e vem do motor. Um bloco
ocupa F/d pixels. Na gravação, F foi 1703,5 em 1920×1080 e 567,8 em
640×480: acompanha a largura, não a altura. Com Hor+, F passa a ser
proporcional à largura 4:3 equivalente.

**Como é feita.**

1. **Distância.** Com a AO ligada, os passos do `d3d_metal.m` têm um segundo
   alvo `R32Float`. Cada fragmento escreve a distância, 1/`rhw` interpolado
   linearmente na tela. Uma mistura `MIN` guarda a superfície mais próxima,
   que numa vista de cima é a visível. Desenhos translúcidos não escrevem.
   Clears, cópias e desenhos sem perspectiva escrevem "nenhuma" (65504).
   Texels transparentes são descartados. O alvo é limpo uma vez por quadro.
2. **Escala.** F é medido em cada quadro nos próprios tiles vistos de cima
   (distância constante, textura 64×64, UVs de 63 texels por bloco): é a
   mediana de √(área na tela ÷ área em texels) × 63 × d. Em jogo deu
   1703,9 em 1080p, 3407,8 em 4K e 1277,9 com Hor+, como previsto.
3. **AO.** No ponto entre mundo e HUD, cada ponto volta ao espaço da câmera,
   em blocos: ((x − cx)·d/F, (y − cy)·d/F, d). A normal vem das derivadas.
   Doze amostras num disco do raio pedido ocluem conforme ficam à frente da
   superfície (SSAO orientado pela normal). A base das paredes e o chão
   junto a elas escurecem; a borda do telhado não. O cálculo é em meia
   resolução, e a reconstrução usa 3×3 vizinhos ponderados pela distância.
   O resultado multiplica o mundo, então o HUD não muda.

**A primeira versão errou.** Com `R16Float`, a distância numa parede em
perspectiva sai em degraus de 0,004. É mais ou menos a mesma variação de um
pixel para o outro, então a normal virava ruído e a própria parede se
ocluía: 29–62% dos pixels mudavam, uniformemente. Com `R32Float` passou a
2,6–14,5%, só nos cantos côncavos. A reconstrução com centro aproximado é uma
transformação afim, que leva planos em planos, então amostras no mesmo
plano não ocluem.

| Verificação (`replay-walk`, 1080p) | Resultado |
|---|---|
| AO desligada × build anterior | 5 de 5 quadros idênticos; 675 ticks iguais |
| Lógica com AO | 830 ticks iguais |
| Onde escurece | Mapa de diferença: só no canto entre as paredes dos dois prédios e no chão junto a elas (tick 100), e na base da parede escura e dos degraus (tick 30); telhados, chão aberto e paredes planas intactos |
| Pixels mudados | 2,6–14,5% por quadro; até 0,9% do mundo muda mais de 24 níveis |
| Meia resolução × resolução cheia | No máximo 3,4% dos pixels diferentes, nenhum por mais de 24 níveis |
| 4K, 120 FPS, Remastered (luz por pixel, bloom, sombras suaves e AO) | Primeira versão: 63–92 exibidos/s. Só o alvo de distância, sem as passagens: 120,0. Final, em meia resolução: 119,8–120,0 exibidos/s, p99 8,7 ms |

Limites:

- **Sprites:** carros e pedestres não ocluem nem recebem uma distância
  própria. Sob eles fica a do chão.
- **Fora da tela:** um prédio fora do quadro não oclui (limite de toda
  SSAO).
- **Raio:** é em blocos, mas o centro da projeção foi tomado como o centro da
  tela. Isso deixa a AO levemente anisotrópica, sem afetar superfícies
  planas.
- **Sem AO:** na leitura pela memória e no Direct3D por software.

## Distância da câmera (Fase 2)

`--view V` (1,0 a 1,5; também `GTA2_VIEW` e o submenu View do F10, aplicado
na hora, em passos de 100, 115, 130 e 150%). Afasta a câmera e mostra V vezes
mais cidade em cada eixo. 1,0 é o original e o padrão.

**Como é feita.** O GTA2 já tem zoom próprio: `sub_0041E7A0` deriva, a cada
quadro, a escala de projeção (`cam+0x60`, `+0x64`) e o retângulo de visão
(`+0x78..+0x84`, mais a margem `+0x20..+0x2C`) do zoom `cam+0xA4`, que o
jogo aumenta e diminui com a velocidade. A opção usa a mesma conta do Hor+
(`camera_compute`, já verificada quadro a quadro pelo autoteste), com o zoom
dividido por V. `cam+0xA4` só é lido, nunca gravado. O renderizador de
blocos (`sub_00472110`) também deriva do zoom os meios-alcances de cada
camada. Em 0x004721C2, o x (`[esp+0x18]`, já multiplicado por A no Hor+) e
agora o y (`eax`) são multiplicados por V. Sem isso, a borda ficaria sem
blocos. O HUD não muda: a escala dele vem da viewport. Com 1,0 e Hor+
desligado, roda o código original.

**Muda o que o jogo considera "na tela", de propósito, como o Hor+.** O
retângulo de visão também é o que os testes de visibilidade e a geração de
pedestres e trânsito usam.

| Verificação | Resultado |
|---|---|
| `--view` padrão × build anterior (`replay-walk`, 1080p) | 5 de 5 quadros idênticos; 830 ticks iguais |
| Autoteste da câmera (`GTA2_WS_SELFTEST`) | 790 quadros de câmera comparados, 0 diferentes |
| `--view 1.3` | Posição e estado do jogador idênticos nos 830 ticks; o `rand` diverge a partir do tick 13 (mais geração em volta), como esperado |
| Imagem com 1,3, com e sem Hor+ | Mais cidade, sem faixas sem blocos nas bordas; HUD inalterado |
| Lista de blocos | Pico de 164 (1,3), 208 (1,3 com Hor+) e 272 (1,5 com Hor+ em 4K) de 1.500; nenhuma recusa |
| 4K, 120 FPS, Hor+ | 1,5 Classic: 57–62 exibidos/s, com GPU de 5,9 ms (limite de CPU). 1,5 Remastered: 60. 1,3 Remastered: 77–102 |
| 4K, 60 FPS, Remastered, 1,5, Hor+ | 59,1–60,0 exibidos/s, p99 17,2 ms |
| GTA1 (menu compartilhado; chave própria `camera` no ini) | Cidade alcançada, 21–25 quadros/s, como antes |

Limites:

- **Custo de CPU:** com mais cidade, o jogo gera e desenha mais. Em 4K, 120
  FPS só se mantém na distância original; com 1,3 ou 1,5, o alvo realista
  é 60.
- **Não testado:** a câmera acima de 1,5 e as missões. O texto acima dos
  pedestres e os indicadores seguem a projeção do jogo, mas não foram
  verificados um a um com a câmera afastada.

## Escala independente da interface (Fase 2)

`--ui-scale U` (0,5 a 1,5; também `GTA2_UI_SCALE`). Muda o tamanho do HUD
sem mudar o mundo. 1,0 é o original e o padrão.

**Como é feita.** As três primitivas do HUD (`sub_004C71B0`, sprites;
`sub_004C7280` e `sub_004BA2C0`, texto) recebem x e y num espaço virtual de
640×480, o y logo depois do x na pilha. Elas multiplicam os dois pela escala
`cam+0xA8` da viewport (`sub_0041EB70`). A opção multiplica essa escala por U
no mesmo ponto em que o Hor+ já a troca. Depois cada parte volta para a
borda real da tela:

- **x:** pela tabela de âncoras do Hor+ (esquerda, centro, direita) e pelos
  contadores da direita, com o deslocamento da largura real em unidades
  virtuais.
- **y:** pela posição (novo): o terço de baixo vai para a borda inferior, o
  do meio fica centralizado.

Com Hor+ e U = 1, a altura real em unidades virtuais é exatamente 480. Nada
se move em y, e os contadores usam a fórmula antiga.

**Ampliar tem limite.** Acima de 1, o layout de 640 de largura deixaria de
caber: com 1,4 em 16:9, os corações da direita recuavam para trás da faixa
central. Por isso U é limitado ao que cabe na largura. Sem Hor+, o original
já ocupa a largura toda, então o limite é 1,0. Com Hor+ é W/(4/3·H): 1,33 em
16:9. Reduzir funciona sempre.

| Verificação (`replay-walk`, 1080p) | Resultado |
|---|---|
| U = 1 sem Hor+ × build anterior | 5 de 5 quadros idênticos; 830 ticks iguais |
| U = 1 com Hor+ × execução de 27/11 (build anterior) | 5 de 5 quadros idênticos; 830 ticks iguais |
| U = 0,6, com e sem Hor+ | HUD menor; ícones à esquerda, corações e dinheiro à direita, faixa centralizada; mundo inalterado |
| U = 1,4 com Hor+ (limitado a 1,33) | HUD maior, sem sobreposição |
| Lógica com U = 0,6, e com 1,4 e Hor+ | 830 ticks iguais em ambos |

Limites:

- **Âncora vertical por posição:** não há tabela por chamada, como existe
  para x. Uma parte que mude de terço durante uma animação pode trocar de
  âncora.
- **Não vistos com outra escala:** menus do jogo, pager, mensagens de missão
  e textos de baixo. O `replay-walk` mostra só o HUD do topo.
- **Sem opção no F10.** Só por linha de comando ou variável.

## Pack HD: cobertura, remaps na carga do distrito e partículas (Fase 3 e 4)

**Pergunta.** Partículas (fumaça, sangue, faíscas, explosões) são sprites do
estilo no GTA2. O pack os cobre? Em vez de supor, foi medido se toda textura
enviada à GPU numa cena tem par no pack. `GTA2_HD_TRACE` agora guarda o que é
cada descritor registrado (tile, sprite, remap, instância). Para cada envio
sem par, ele diz o que era e de qual sprite são os pixels.

**Os seis pontos de registro.** O jogo chama `gbh_RegisterTexture`
(`[0x5952E4]`) em seis lugares:

| Endereço | O que registra |
|---|---|
| `0x004C3083` | Tiles |
| `0x004C27D3` | Sprites na paleta padrão |
| `0x004C2885` | Matriz de remaps: cada sprite × cada remap do grupo; em `wil`, uns 40 mil |
| `0x004C2A94` | Instâncias que o próprio jogo redesenha (as tiras de dígitos dos contadores, sprites "user" 9×143) |
| `0x004C3022` | Texturas quadradas do cache de composição de carros com deltas |
| `0x004C317F` | Uma textura vazia de 128×128 |

Não há caminho próprio de partículas: elas passam pelos registros de sprite,
na paleta padrão ou num remap.

**O defeito encontrado.** Na carga de um distrito, a matriz de remaps roda
antes dos sprites padrão. Nesse momento, o objeto de estilo ainda aponta
para o PALX do menu, no mesmo endereço, e a identificação do estilo não se
refazia. Todos os registros de remap eram descartados antes de anotar ou
vincular. Na prática, nenhum sprite com remap recebia HD dentro da cidade:
pedestres (cuja roupa é um remap), o pedestre do jogador e carros com remap
sem dano. Os testes anteriores de remaps não pegaram isso, porque cobriam
carros compostos, que são vinculados por outro caminho.

**A correção (`gta2_hd.c`).** Registros de remap feitos com o estilo ainda
desconhecido vão para uma fila (até 65.536). Quando o estilo é reconhecido,
eles são vinculados, cada um ainda conferido pelo SHA-256 dos índices. A
fila recomeça a cada nova matriz, para nunca aplicar registros de outro
estilo. Nessa carga entram 27.684 registros.

| Verificação (`replay-walk`) | Resultado |
|---|---|
| Envios sem par, pack de identidade só com a paleta padrão, antes | 154 "não registrados", em sua maioria pedestres (sprites 296–297, 350–357, grupo `ped`), e 66 remaps |
| Depois | 84 remaps (o pack não os tinha), 79 instâncias redesenhadas pelo jogo e 57 sprites do menu (estilo fora do pack); nenhum pedestre sem identificação |
| Pack de identidade com os 7 remaps de pedestre da cena | Todos os envios de pedestre vinculados (149 contra 72); 5 de 5 quadros idênticos ao jogo sem pack (amostragem pontual), 779 ticks iguais |
| Pack pintado só com sprites de remap | O pedestre do jogador sai pintado (antes ficava original) |

Leitura: com as imagens no pack, todo sprite desenhado na cidade recebe HD,
partículas inclusive. Ficam de fora só as texturas que o jogo reescreve:
tiles animados, instâncias (dígitos) e a de 128×128.

Limites:

- **Partículas:** nenhuma foi capturada numa cena fixa (falta um cenário com
  tiros ou explosões). A conclusão vem dos pontos de registro e da cobertura
  medida, não de uma imagem.
- **Remaps de pedestre:** são 53 em `wil`, e todos precisam estar no pack.
  O teste usou os 7 da cena.

## Sessão longa: memória e ritmo (9 minutos)

Duas sessões de 540 s em 4K a 120 FPS, com o jogador parado na cidade depois
do menu. O runner passou a aceitar até 1.800 s (antes, 300).

| Sessão | Memória depois do aquecimento | Ritmo |
|---|---|---|
| Remastered completo (luz por pixel, bloom, sombras suaves, AO), SMAA e pack HD com remaps de pedestre | 1.160–1.195 MB, plana do 1º ao 9º minuto | Mediana 120,0 exibidos/s; p99 por janela 8,8–9,6 ms; 9 de 103 janelas abaixo de 119 |
| Classic, sem pack | 938–997 MB, plana | 11 de 104 janelas abaixo de 119 |

- **Sem vazamento:** nem do pack (93 leituras, 2,7 MB de imagens), nem das
  texturas dos efeitos, nem do anel de quadros.
- **Travadas isoladas:** de 0,1 a 1 s, sem mensagem no log, com a lógica
  seguindo normal (cerca de 150 ticks a cada 5 s). Acontecem nas duas
  sessões, na mesma altura (por volta de 7,3 min, janelas 88–90), então não
  vêm dos efeitos novos nem do pack.
- **Causa das travadas: a gestão de energia da tela.** As sessões rodam sem
  ninguém mexendo, e as teclas sintéticas do runner não contam como
  atividade. Uma terceira sessão igual, sob `caffeinate -dimsu` e com
  medição temporária do tempo de obter o drawable e do `SDL_RenderPresent`
  (avisos acima de 50 ms), teve uma única lacuna acima de 100 ms (141 ms),
  contra cinco de até 1.049 ms. A medição não registrou nenhuma espera
  longa. Jogando de verdade, com entrada do usuário, a tela não dorme.
- **Queda sob carga contínua:** nessa terceira sessão, a partir do 5º minuto,
  o p50 sobe de 8,27 para 9,1 ms e a taxa fica em 104–118 exibidos/s. A cena
  não ficou mais pesada (sprites e triângulos por quadro sem tendência), o
  que aponta para clock reduzido por aquecimento sob carga máxima. O macOS
  não registrou aviso térmico. Para 4K com todos os efeitos por muito
  tempo, 60 FPS ou o preset Enhanced dão folga.

## Filtragem anisotrópica (Fase 2)

`--aniso N` (2 a 16; também `GTA2_ANISO`). Opcional e desligada em todos os
presets.

O `d3d_metal` amostra as texturas no shader, por vizinho mais próximo ou
bilinear com colour key, sem mipmaps. Por isso a anisotropia é feita ali.
Quando um pixel cobre mais de um texel ao longo de um eixo da textura
(derivadas de uv), tiram-se até N amostras bilineares espalhadas ao longo
do eixo maior, e a média vira a cor. O colour key é tratado como no caso
bilinear. No eixo menor continua uma amostra só, porque não há mipmap. Onde
a textura está ampliada, que é o caso comum em alta resolução, sai uma
amostra só, com a mesma aritmética de antes.

| Verificação (`replay-walk`, 1080p) | Resultado |
|---|---|
| Desligada × referência | 5 de 5 quadros idênticos; 830 ticks iguais |
| `--aniso 16` | 0,05–1,2% dos pixels mudam, só nas faces de parede vistas quase de lado (a borda dos degraus); as diagonais serrilhadas dessas faces ficam limpas; ticks iguais |
| 4K, 120 FPS, Remastered + 16 | 107–120 exibidos/s, p99 8,9 ms, numa máquina já aquecida por sessões longas seguidas, em que até 8 amostras oscilaram (105–114) |

Por isso a anisotropia não entrou nos presets: o Remastered mantém os
120 FPS em 4K que já tinha comprovado. O custo isolado ainda precisa ser
medido com a máquina fria.

## Memória: um vazamento nas transições, corrigido

Com a suspeita de vazamento por trás das travadas, foram feitas duas medidas.

- **10 min de jogo em movimento:** o jogador andando em quadrados e dando
  socos, para o jogo criar e descartar pedestres e texturas. Remastered,
  SMAA e pack HD com remaps de pedestre, 1080p, sob `caffeinate`. O uso
  total ficou entre 743 e 753 MB do 1º ao 10º minuto, sem tendência. O pack
  fez 211 leituras e manteve 208 composições, sem passar do limite. Nenhuma
  lacuna acima de 100 ms. No jogo contínuo não há vazamento.
- **Revisão do código novo:** o `d3d_metal.m` criava, por alvo de desenho, a
  textura de distância da oclusão ambiente (`r->dist`), mas `rec_free` não a
  liberava. Com a AO ligada, cada alvo recriado deixava para trás uma textura
  do tamanho da tela (8 MB em 1080p, 33 MB em 4K). O jogo recria alvos ao
  trocar entre menu e cidade e ao mudar de resolução. Agora ela é liberada
  junto com as outras.

| `classic-controls` em 4K, Remastered (dois ciclos menu ↔ cidade) | Antes | Depois |
|---|---|---|
| Cidade, 1º ciclo | 1.019 MB | 1.020 MB |
| Cidade, 2º ciclo | 1.074 MB | 1.006–1.011 MB |
| No fim, já no menu | 719 MB | 588 MB |

Os demais pontos de alocação do trabalho novo liberam o que criam e foram
revistos um a um: texturas por entrada do anel (bloom, redimensionador),
buffers do SMAA e da AO, MetalFX, imagens do pack (com limite LRU) e
capturas. As travadas de até 1 s das sessões longas vinham da gestão de
energia da tela (ver "Sessão longa").

### Segunda varredura

- **`leaks` do macOS no processo vivo:** `classic-controls`, Remastered,
  SMAA, aos 60 s e aos 105 s. 418 blocos e 19,5 KB nas duas vezes, sem
  crescer. São três ciclos de `NSXPCConnection` do LinkServices (os App
  Intents que o AppKit abre sozinho) e, com `MallocStackLogging`, duas strings
  de 32 bytes do `recomp_pe_bind`, feitas uma vez ao abrir. Nada do código do
  GTA2 nem dos efeitos.
- **Trocas de janela em ciclo:** com `host-size` (1280x720, 1920x1080,
  1600x900, 2560x1440), `host-fullscreen` e `host-windowed`, uma a cada 3 s,
  Remastered e SMAA ligados.
  - Com Lanczos, 60 trocas: a memória acompanha o tamanho, entre 819 e
    993 MB. Os vales ficam em 819–833 MB do primeiro ciclo ao último, e o
    final estável em 911 MB.
  - Com MetalFX, 48 trocas, com o escalonador refeito a cada tamanho: vales
    em 830–835 MB e final estável em 915 MB.
  - Nos dois casos não há acúmulo.
- **Ajustes da revisão:**
  - Desligar o SMAA (F10) soltava só a cópia intermediária. As texturas de
    bordas e pesos ficavam presas, cerca de 44 MB a 5120x1440. Agora saem
    junto (`gta2_smaa_release`) e voltam na próxima vez que o SMAA for
    ligado.
  - No leitor de WAV compartilhado com o GTA 1, um arquivo com dois blocos
    `data` perdia o primeiro buffer. Os arquivos dos jogos não têm isso.
    Continua valendo o último bloco, agora sem perder o anterior. As músicas
    do GTA 1 e do GTA2 carregam como antes.

## Primeira execução depois de mudar shaders

O `d3d_metal`, o apresentador e o SMAA compilam os shaders a partir do
código-fonte ao abrir. Na primeira execução depois de um build que mudou um
shader, o Metal compila de novo e guarda no cache do sistema. Duas sessões de
teste ficaram presas no menu numa dessas aberturas, porque o roteiro do menu é
por relógio e passou antes da hora.

Medido depois, forçando a compilação a frio com um comentário único no código
dos shaders (instrumentação temporária, desfeita):

| Biblioteca | A frio | No cache |
|---|---|---|
| `d3d_metal` | 751 ms | 5 ms |
| apresentador | 421 ms | 0 ms |
| SMAA | 269 ms | 0 ms |
| 16 pipelines do `d3d_metal` | 3 ms | 1 ms |

São cerca de 1,4 s, uma vez por atualização. O maior intervalo da abertura foi
4,2 s a frio contra 1,9 s no cache. Os 8,5 s observados antes somavam também
a primeira abertura de um binário recém-ligado.

Pré-compilar (`xcrun metal`, um `.metallib`) exigiria baixar o Metal
Toolchain do Xcode, cerca de 1 GB, que não vem instalado aqui. Para ganhar
1,4 s uma vez por atualização, isso seria uma dependência desnecessária, e
fica fora.

## Pendência: um cenário fixo com tiros, explosão e faróis

Falta para ver partículas, explosões, faróis, bloom e sombras de carros numa
cena reproduzível. O que se apurou ao tentar:

- **`NAVARONE` não dá armas neste executável freeware.** `sub_004590F0`
  compara um hash (Σ caractere × peso, pesos em `0x591F48`). O hash 0x49362
  liga os códigos; outros 24 alternam flags de depuração em
  `0x5EAD51..0x5EADA6`.
- **O que as flags fazem na partida.** `0x004A6DA0` aplica as flags ao
  jogador:
  - `0x5EAD97`: +200 mil de dinheiro;
  - `0x5EADA6`: +9.999.999;
  - `0x5EAD8F`: 99 vidas;
  - `0x5EAD7B`: multiplicador 9;
  - `0x5EAD70`, `0x5EAD9B`: munição infinita em dois tipos de arma;
  - `0x5EAD83`, `0x5EAD8E`, `0x5EAD65`: bônus via `sub_004A5780`;
  - nenhuma dá todas as armas; as armas vêm dos dados salvos.
- **Nenhum carro perto do início.** O objeto vermelho junto ao jogador é a
  cabine telefônica das missões, dentro do jardim cercado da igreja. A
  saída do jardim e um carro foram achados depois (ver "Direção por tick").

Caminho que sobra: com o carro de `classic-driving`, incendiá-lo batendo, ou
achar uma arma no mapa.

Tentativa de incendiar o carro batendo, com o roteiro por tick do
`classic-driving` e um despejo temporário da estrutura do carro (desfeito):

- **O dano aparece num só campo.** De toda a estrutura (0x300 bytes, a cada
  tick), só o byte em +0x75 cresce nas batidas, de 0 a 34 em cerca de 3.000
  ticks de colisões curtas. Não se sabe a partir de quanto o carro pega fogo.
- **A rota longa dá batidas fortes.** Da avenida (x=169) o carro segue reto
  para o sul por uns 20 blocos, atravessa o canteiro e a via transversal e
  chega à parede do prédio em y=157. Na primeira batida o campo foi a 5.
- **A polícia encerra a tentativa.** As batidas pegam o trânsito da via
  transversal. Com nível de procurado 1, a polícia tirou o jogador do carro no
  tick 1170, quando o campo estava em 10. O jogador reapareceu preso em
  (233, 187).
- **Em colisões curtas o carro escapa.** Indo e voltando junto à parede, ele
  escorrega para o beco em x=164–165.

Fica em aberto. Para uma cena de explosão seria preciso bater sem tocar no
trânsito (num beco sem carros) ou achar uma arma. A cena serve só para
conferir efeitos visuais e não é requisito.

## Direção por tick

O `classic-driving` era por relógio e nunca chegou a dirigir. Agora é por tick
do mundo, como o `replay-walk`.

- **A rota sai do mapa, não de tentativa.** Um leitor do `wil.gmp` (o mapa do
  treino), usado só na análise, dá por bloco o tipo de chão (rua, calçada,
  grama) e as faces com o bit de parede. Uma busca em largura a partir de
  (159, 139), na camada 2, chega à avenida em (168, 136).
  - O caminho é: leste até x=163, norte até y=136, leste até a rua.
  - O bloco (164, 137) é uma parede diagonal (rampa 45, paredes ao sul e a
    leste). Quem sobe colado em x=164 para nela, então a rota sobe pelo meio
    da célula, em x≈163,5.
- **Direções do jogador:** 720 = norte, 360 = leste, 0 = sul. Virar à direita
  diminui o ângulo. Oito ticks de virada dão ≈348 unidades, perto de um
  quarto de volta. A pé, o jogador anda 1/16 de bloco por tick, e a metade
  disso quando desliza junto a uma parede.
- **O carro:** parado na faixa, o jogador faz o trânsito parar. A partir do
  tick 660, um carro vermelho fica parado cerca de 2 blocos ao norte.
  - **Tick 680:** o Enter leva o jogador até a porta.
  - **Tick 750:** ele entra no carro.
  - **Ticks 770–830:** com a aceleração, o carro anda 6,6 blocos para o sul.
  - **Tick 850:** o Enter o tira do carro, e ele fica a pé ao lado.

| `classic-driving` | Resultado |
|---|---|
| Duas execuções, Metal | aprovadas (`vehicle_motion`, `vehicle_exit_after_driving`); 1.275 ticks em comum, 0 diferentes; capturas idênticas |
| Remastered com SMAA contra Classic | aprovada; 1.275 ticks, 0 diferentes |


## Metal × software na cena de direção

O renderer por software é a referência que a Fase 1 manda manter. Com o
`classic-driving` por tick, as duas saídas foram comparadas no mesmo tick em
cinco capturas: trânsito, pedestres, o jogador andando até o carro, dirigindo
e saindo dele.

- **Lógica:** 1.223 ticks em comum, 0 diferentes.
- **Imagem:** de 11,2 % a 12,3 % dos pixels diferem, sempre por um único
  degrau do formato de 16 bits. No quadro alargado para 8 bits, isso dá 8 ou
  9 níveis no vermelho e no azul e 4 ou 5 no verde, e nada além disso.
- **A causa está no caminho das cores.** O software desenha direto na
  superfície 565 e arredonda a cada desenho e a cada mistura. O Metal desenha
  em 8 bits por canal e só arredonda para 565 ao apresentar. A fórmula de
  arredondamento é a mesma (`x·(2^b−1) + 0,5`). O que muda é o arredondamento
  intermediário, e por isso as diferenças ficam espalhadas pelo mundo. O HUD
  é idêntico.
- **Exceção:** em 5 quadros de 1280×720, um único canal passa de um degrau.
  É um pixel na borda diagonal de um polígono, que cada renderer atribui a um
  lado.

| Captura (tick) | Pixels diferentes | Canais acima de um degrau |
|---|---|---|
| 700 | 12,22 % | 1 (borda) |
| 760 | 12,25 % | 0 |
| 800 | 11,25 % | 0 |
| 840 | 11,80 % | 0 |
| 880 | 12,12 % | 0 |

Um objeto faltando, fora de ordem ou com a transparência errada daria
diferenças grandes, e não há nenhuma. Ficar bit a bit igual ao software
exigiria misturar as cores no shader, lendo o destino a cada desenho, só
para replicar o arredondamento intermediário. Seria uma mudança no centro do
renderer por uma diferença invisível, e não foi feita.
## Roadmap com critérios de passagem

| Ordem | Trabalho | Critério para concluir |
|---|---|---|
| P0 realizado no smoke | Recuperar construtores faltantes por seeds e regeneração do código original | Entradas reais no dispatch; dois testes da cidade sem misses. Sessões de 9 min em 4K a 120 FPS, com e sem efeitos: memória plana; travadas isoladas de até 1 s também no Classic |
| P0 realizado | Fixar dependência reproduzível | Launcher fixado, SHA256 de screen.c verificado e build limpo ARM64 de GTA1/GTA2 e testes concluído |
| P0 realizado | Criar replay por ticks e captura equivalente | Mesmo build: 830 ticks e 5 quadros idênticos; Metal × software no mesmo tick: ≤0,009% de pixels acima de 24 níveis, após remover o quadro de atraso do Metal |
| P0 | Paridade visual do backend existente | Edifícios, ruas, veículos, peds, explosões, partículas, alpha, sombras, HUD, menus, clima e câmera sem regressão crítica |
| Fase 1 realizado na cidade | Remover pack/readback/upload da apresentação normal | Textura Metal desenhada no frame do SDL; readback só para captura e modo de comparação; locks preguiçosos; 0 transferências e 0 esperas nas janelas da cidade. Fills de `Vid_ClearScreen` na GPU; menu também sem readback |
| Fase 1 | Medir recursos e pacing | Tempos CPU/GPU, draws, uploads, bytes transferidos, waits, p50/p95/p99 e RAM em cenas fixas |
| Fase 1 | Otimizar lotes e recursos conforme profiling | Nenhuma reordenação visível; limites de memória e lifetime estáveis em sessão longa |
| Fase 2 em parte | Modos de vídeo e Retina | 640x480 a 5K, custom, tela cheia, janela, tamanhos, Retina, escala da UI e distância da câmera validados; falta troca de display |
| Fase 2 em parte | Widescreen | Hor+ opcional feito, com mudança intencional da área lógica; falta replay por ticks para provar física/RNG idênticos com a opção desligada além do autoteste |
| Fase 2 em parte | Filtros opcionais Classic/Enhanced | FXAA, SMAA 1x, CAS, Lanczos (supersampling) e MetalFX espacial feitos e opcionais; anisotropia opcional feita depois (`--aniso`, ver "Filtragem anisotrópica"); MetalFX temporal só com dados confiáveis |
| Fase 3 realizado | Resolver assets por IDs estáveis | Manifesto `gta2-assets` v1 (frente paralela) e pack v1 com identidade do jogo para tiles |
| Fase 3 em parte | Packs HD externos | Tiles, sprites, fontes e deltas (padrão e remaps exportados) e limite de memória medido; falta arte HD real |
| Fase 4 em parte | Efeitos um a um e presets | Nitidez, contraste, saturação, vibrance, vinheta, LUT e FXAA testados contra CPU; Classic exato; bloom só do mundo, iluminação dinâmica por pixel, SMAA, sombras suaves e oclusão ambiental feitos depois; chuva e reflexos molhados não se aplicam (o GTA2 não tem chuva) |
| Fase 5 realizado | Interpolação 60/120 | Tick preservado; `replay-walk` idêntico a 30/60/120; 60,0 e 120,0 quadros/s; câmera, posição e rotação dos sprites interpoladas |

GTA2 deve ter opções e hooks próprios. Mudanças em arquivos compartilhados
precisam manter o caminho GTA1 intacto e passar smoke tests desse jogo.
London não possui lift local para teste; ausência de mudança em seus hooks
reduz risco, mas não prova compatibilidade. Não publicar releases nem declarar
paridade com a referência enquanto esses critérios permanecerem abertos.

## Trabalho paralelo

27/11/2026. Sem commits. Diretório de compilação exclusivo `build-codex/`;
saídas exclusivas `work/codex-*`. Os arquivos reservados à frente principal, os lifts,
os patches de geração e `build-macos/` não foram alterados por este trabalho.
As conclusões abaixo não substituem as seções anteriores.

### 1. Áudio: origem de `data\gtaudio\m.wav`

**Conclusão:** o pacote freeware local não contém `M.wav`. Não é um arquivo
perdido pelo extrator, nem uma escolha de idioma feita pelo port. Não foi
adicionado fallback, renomeado outro áudio ou alterado o runtime.

Evidência estática do lift local:

- `sub_004B6700` em `src/recomp/gen_gta2/recomp_0019.c` recebe um índice de
  0 a 2. Em `0x004B673C–0x004B673F`, calcula `0x575214 + índice * 6`.
  Os três nomes originais são `d.wav`, `m.wav`, `a.wav`, com seis bytes cada,
  incluindo o NUL. Copia o prefixo do objeto (`this+5`) e concatena esse nome.
- O chamador do frontend `sub_00411A50`, em
  `src/recomp/gen_gta2/recomp_0001.c`, empilha 1 em `0x00411B35` e chama
  `sub_004B6700` em `0x00411B3C`. Os outros ramos empilham 0 ou 2. A letra
  M vem dessa seleção explícita do jogo; não há tradução ou substituição de
  caminho no mixer.
- A chamada indireta em `0x004B6779` usa o import em `0x56E2EC`
  (`_AIL_open_stream@12`). `src/macos/gta_mss.c:454` recebe a string em
  `ASTR(1)`, resolve o caminho por `hle_host_path` e chama `mixer_load_wav`.
  `src/macos/gta_mixer.c:483` abre o arquivo por `fopen(path, "rb")`.
  Nenhum dos dois escolhe "M". A ausência resulta em PCM nulo e no log
  `stream FAILED`. O shim ainda retorna um handle mesmo nessa falha;
  corrigir esse contrato Miles é questão separada, não feita aqui.

O instalador examinado é `GTA2INSTALLER/GTA2.exe`, SHA256
`0cd380498dfbe62448d56aaddd3e36593cfda324aa8a3972b06a02d015b083a0`.
`walk_manifest`/`overlay_offset` de `tools/extract_gta2.py` encontraram 15
registros externos. O `data1.hdr` foi lido por `ISCabinet` do pcrecomp local:
391 registros, 22 em `data\GTAudio`, índices 308–329, terminando com `A.wav`
e `D.wav`. Nenhum registro externo ou interno é `M.wav`; os mesmos 22 nomes
existem na instalação. Os dois volumes foram descobertos (`data1.cab`,
`data2.cab`). O nome `GTAudio\M.wav` que também aparece dentro do executável
não é um registro do catálogo InstallShield: sua presença no EXE não coloca
o WAV no instalador. Não foi determinada a razão editorial da omissão.

Reprodução: importar `walk_manifest` e `overlay_offset`, enumerar os arquivos
do instalador, gravar somente seus `.hdr`/`.cab` sob
`work/codex-audio/payload/`, abrir `ISCabinet(data1.hdr, data1.cab)` e enumerar
`cabinet.files`, filtrando `fd.directory.lower()` por `gtaudio`. Os catálogos
completos e o resumo estão em `work/codex-audio/{outer-manifest,
cabinet-manifest,summary}.json`. Nenhum jogo foi executado para essa conclusão.

Arquivos de código alterados nesta tarefa: nenhum. Comando de regressão:
`rtk proxy python3 -m unittest tools/test_extract_gta2.py`: **6 testes OK**.
Não há correção de extração nem teste de correção a acrescentar, porque a
premissa de arquivo fornecido e descartado pelo extrator não se confirmou.

### 2. Manifesto de assets e exportador STY

Arquivos novos: `tools/gta2_assets.py`, `tools/test_gta2_assets.py`.
Alteração auxiliar: `.gitignore` ignora `build-codex/`. Nenhuma integração com
o runtime ou modificação dos assets originais. A ferramenta usa somente a
biblioteca padrão de Python, sem Pillow e sem dependência gráfica.

Comandos executados:

```sh
rtk proxy python3 -m unittest tools/test_gta2_assets.py
rtk proxy python3 tools/gta2_assets.py --output work/codex-assets --manifest-only
rtk proxy python3 tools/gta2_assets.py --output work/codex-assets
rtk proxy python3 tools/gta2_assets.py gta2-game/extracted/data/bil.sty --output work/codex-assets-remap --remap car:0
rtk proxy git check-ignore build-codex/bin/gta2 work/codex-assets/manifest.json work/codex-assets/bil/tile/0000/default.png
```

Os **11 testes** usam exclusivamente fixtures sintéticas. Cobrem páginas e
stride de tiles/sprites, paletas intercaladas inclusive na segunda página,
BGRA→RGBA, transparência do índice 0, fontes, aplicação de deltas com offsets
relativos, PNG/CRC e pixels, remap explícito, identidade após realocação dos
pixels/reordenação de chunks, hashes após mudança de pixel ou paleta,
cabeçalhos/tabelas truncados, chunks duplicados, índices fora dos limites e
chunks desconhecidos. Todos passaram.

Saída local: `work/codex-assets/manifest.json` e **13.613 PNGs**:

| Estilo | Tiles | Sprites sem fontes | Glifos | Deltas armazenados |
|---|---:|---:|---:|---:|
| bil | 992 | 1366 | 723 | 868 |
| ste | 992 | 1366 | 723 | 868 |
| wil | 992 | 1366 | 723 | 868 |
| fstyle | 0 | 44 | 1722 | 0 |

A exportação adicional de `bil` com `--remap car:0` contém 4.026 imagens,
incluindo as 77 variantes candidatas dos sprites de carros. Um decoder de
PNG separado do caminho de exportação descomprimiu todos os 13.613 arquivos
base e conferiu dimensões e SHA256 RGBA contra o manifesto: zero diferenças.
A amostra visual em `work/codex-assets/contact-sheet.png` foi inspecionada;
os IDs das células estão em `contact-sheet.json`. Carros, tiles, glifos e
deltas se apresentam coerentes, incluindo sprites com altura de 220 pixels.
Isso valida a leitura dos assets, não paridade com a tela do renderer.
`git check-ignore` confirmou que builds, manifesto e PNGs estão ignorados.

#### Contrato do manifesto versão 1

O documento tem `schema: "gta2-assets"`, `schema_version: 1`, `styles` e
`coverage`. Não contém horários ou caminhos absolutos. Cada estilo registra
nome, versão GBST, tamanho e SHA256 do arquivo original, mais tamanho, offset
e hash de **todos** os chunks, inclusive os não interpretados.

IDs são nomes lógicos, não ponteiros nem hashes de conteúdo:

```text
gta2/sty/bil/tile/0001/default
gta2/sty/bil/sprite/car/0001/default
gta2/sty/bil/font/00/0001/default
gta2/sty/bil/delta/0001/00
gta2/sty/bil/sprite/car/0001/remap-000
```

`index` é relativo à categoria para sprites; `sprite_index` guarda também o
índice absoluto SPRX. Fontes guardam `font_index` e `glyph_index`, sem supor
que todos os estilos usam Unicode ou uma tabela ASCII idêntica. O ID de delta
usa o índice absoluto do sprite pai e o número do delta **armazenado**.
Realocar páginas ou chunks preserva IDs e hashes dos assets; reindexar os
próprios assets num estilo modificado não é uma operação transparente e deve
ser detectado pelo hash do original. Estilos homônimos de duas instalações
não podem entrar no mesmo manifesto: a ferramenta recusa essa ambiguidade.

Cada entrada tem `type`, índices, dimensões, variante, paleta virtual/física,
`indexed_sha256`, `original_sha256`, `rgba_sha256` e caminho relativo do PNG.
`original_sha256` é SHA256 de `LE16(width) || LE16(height) || pixels indexados
em linhas compactas || paleta original de 1024 bytes BGRA`, antes de converter
alpha. O hash da paleta é separado. Deltas registram também hash, offset e
tamanho dos bytes DELS; o PNG é o sprite base com **um** delta aplicado.
O hash integral do STY protege ainda os metadados e todos os bytes não usados
nessa representação do asset. `--manifest-only` deixa `png: null`.

`remap_palettes` enumera cada paleta por categoria e índice. A exportação
padrão usa as paletas originais de cada gráfico. `--remap GROUP:INDEX` exporta
também a paleta solicitada para aquela categoria (`car`, `ped`, `code_object`,
`map_object`, `user`, `font`); é uma combinação candidata para inspeção, não
uma afirmação de que todo modelo usa esse remap. A seleção por modelo em
CARI não foi implementada. Não há deltas espelhados/combinações, packs HD,
regravação do STY, PSXT ou carregamento pelo jogo nesta versão.

#### Formato validado nos arquivos do usuário

Referência consultada: texto original DMA Design, *GBH Style Format*,
16/11/1999, [espelhado no GTAMP](https://gtamp.com/gta2/gta2-style-sty-graphics-file-format/comment-page-1/).
O parser é uma implementação própria, validada com as fixtures e os quatro
STYs locais, todos `GBST` **700**. A versão 600 mencionada no documento
antigo não foi validada e é recusada. Os detalhes abaixo descrevem a
validação local; não prometem ler todo arquivo customizado existente.

- Inteiros little-endian; cabeçalho de 6 bytes (`GBST`, `u16 version`), seguido
  de chunks com tag de 4 bytes e `u32 size`, sem alinhamento extra. Chunks
  podem estar em qualquer ordem. Duplicados ou tamanhos além do EOF falham.
- TILE e SPRG usam páginas indexadas de 256×256 bytes. Cada tile ocupa 64×64,
  com 4 por linha e 16 por página. SPRX tem registros `<u32 offset,u8 w,u8 h,
  u16 pad>`; offset é relativo ao SPRG, pitch 256, não endereço do host.
  Não se impõem os limites antigos de largura/altura par ou altura 64.
- PALX tem 16.384 `u16`. PALB tem oito contagens; os prefixos cumulativos
  definem bases para tiles, sprites e seis grupos de remaps. PPAL é paginado:
  cor `c` da paleta física `p` começa em
  `(p//64)*65536 + c*256 + (p%64)*4`. Os bytes são B,G,R,ignorado.
  Índice de pixel 0 vira alpha 0; demais índices viram alpha 255.
- SPRB tem seis contagens (car, ped, code object, map object, user, font).
  FONB tem a contagem de fontes seguida de contagens de glifos. Prefixos
  cumulativos identificam a categoria e fonte de cada sprite. As somas são
  verificadas contra SPRX/PALB, sem truncamento silencioso.
- DELX tem conjuntos `<u16 sprite,u8 count,u8 pad,u16 sizes[count]>`.
  DELS concatena os streams na mesma ordem. Cada run é `<u16 skip,u8 length,
  bytes[length]>`; o cursor, de pitch 256, avança por skip e depois length.
  Foram consumidos exatamente 202.947 bytes/868 deltas por estilo de cidade;
  todos cabem no retângulo original do sprite. Versões que violarem esses
  limites falham explicitamente.
- SPEC, CARI, OBJI e RECY têm seus chunks inventariados e hashados, mas não
  são interpretados. A associação semântica de modelos/carros e superfícies
  fica para uma futura versão. Não se inventam IDs a partir de ponteiros.

Falhas observadas no processo: `Pillow` não está instalado no `python3`
disponível; a checagem dos PNGs foi feita com `struct`/`zlib`, sem instalar
dependências. A primeira URL do espelho da especificação retornou HTTP 403;
o endereço `/comment-page-1/` respondeu. Nenhuma dessas falhas afeta o CLI.

### 3. Iluminação do distrito industrial em 4K

**Validada nesta cena:** a luz vermelha intermitente da entrada do templo no
distrito industrial continua acendendo/apagando em 3840×2160, com posição,
cor e fase coerentes com 640×480. É evidência concreta para a realocação da
tabela de linhas acima de 1710 linhas; não é cobertura de todas as luzes.
Nenhum arquivo de código foi alterado nesta tarefa.

Execuções sequenciais, usando sempre `build-codex/bin/gta2`, com SHA256
`a233b341f1dce9681298b043d4d0e3c9ab3adda27a5c95ac1a6f9c301f758f1a`:

| Saída em work/ | Tempo | Resultado |
|---|---:|---|
| codex-night/20261127-223445-metal | 105 s, 4K | Entrada de nomes, área 3, movimento, retorno ao menu; smoke passou, 901 ticks registrados |
| codex-night-low/20261127-223728-metal | 55 s, 640×480 | Mesma instalação privada, cena industrial reconhecida; smoke passou, 1009 ticks |
| codex-night-fixed-low/20261127-223903-metal | 35 s, 640×480 | Sem movimento, capturas nos ticks 30/50/70/90; smoke passou, 541 ticks |
| codex-night-fixed-4k/20261127-223939-metal | 35 s, 4K | Sem movimento, capturas nos mesmos ticks; smoke passou, 487 ticks |

Os quatro resultados registram `source_player_unchanged: true` e zero
chamadas não resolvidas. O processo do jogo saiu pelo watchdog com código 4,
como previsto pelo runner; não foi um teste de saída normal. As resoluções
reais foram conferidas nos PPMs: 3840×2160 e 640×480. O build usado já
continha a implementação de replay em andamento da frente principal; este trabalho
apenas usou os argumentos disponíveis, sem editar replay ou regenerar hooks.

Um wrapper consultou os nomes de processos antes de iniciar e uma vez por
segundo durante cada execução. Se outro GTA fosse detectado, encerraria
somente o nosso runner/jogo. Não ocorreu interrupção por concorrência. A
execução anterior da frente principal foi observada e aguardada antes de iniciar.
Não foram feitas medições de desempenho enquanto se compilava.

**Nome para desbloquear áreas:** o roteiro tentou `GOURANGA`, depois o nome
solicitado `ITSALLUP`. Neste lift, o hash de `ITSALLUP` é `0x4A9B8`, ausente
nas comparações de `sub_004590F0`; a comparação que chama o desbloqueio
`sub_004A8B00` é `0x45B2C`, em `0x00459425–0x00459442`. Por isso o roteiro
confirmou também `DSERAAAA`, que produz esse hash, com GOURANGA já ativo.
Foi exclusivamente entrada de teclado na cópia privada, sem patch de save,
memória ou executável. A confirmação do distrito é a mensagem original
"Industrial District" e a imagem do templo. O menu capturado antes do
segundo Right mostra área 2; o segundo Right seleciona a área 3, iniciada
em seguida. O perfil original do usuário permanece inalterado.

O roteiro completo está em `work/codex-night/keys.txt` e o comando em
`command.json`. A primeira execução usou:

```sh
rtk proxy python3 tools/audit_gta2_macos.py --renderer metal --binary build-codex/bin/gta2 --output work/codex-night --res 3840x2160 --capture --seconds 105 --keys "$(cat work/codex-night/keys.txt)"
```

Para as comparações finais, `--game` aponta à instalação privada preparada
pela primeira execução, sem repetir a digitação de nomes:

```sh
rtk proxy python3 tools/audit_gta2_macos.py --renderer metal --binary build-codex/bin/gta2 --game work/codex-night/20261127-223445-metal/game --output work/codex-night-fixed-low --res 640x480 --capture --seconds 35 --keys '4:enter,9:enter,14:enter' --tick-shots '30,50,70,90'
rtk proxy python3 tools/audit_gta2_macos.py --renderer metal --binary build-codex/bin/gta2 --game work/codex-night/20261127-223445-metal/game --output work/codex-night-fixed-4k --res 3840x2160 --capture --seconds 35 --keys '4:enter,9:enter,14:enter' --tick-shots '30,50,70,90'
```

As capturas `tick00030.ppm` e `tick00070.ppm` mostram o halo vermelho ligado;
`tick00050.ppm` e `tick00090.ppm`, desligado. As duas sequências foram
inspecionadas visualmente, em `work/codex-night-fixed-{low,4k}/ticks.png`.
O 4K foi reduzido por amostragem pontual de cada bloco 6×6 para 640×360;
a região equivalente do 640×480 é seu recorte central de 360 linhas
(o modo clássico 16:9 usa Vert−). Não se exige igualdade do HUD e de todo
o quadro: há mudança de aspecto e amostragem.

Métrica da luz: média de R−G na região x=[285,350), y=[275,325) da imagem
640×480; no 4K reduzido, y recebe −60. Valores em unidades de canal 0–255:

| Tick | 640×480 | 4K reduzido |
|---|---:|---:|
| 30 | 24,643 | 24,695 |
| 50 | −2,141 | −2,094 |
| 70 | 24,643 | 24,695 |
| 90 | −2,141 | −2,094 |

A alternância forte e repetida, com diferença entre resoluções inferior a
0,06, confirma que a luz dinâmica dessa cena não foi perdida em 4K.
Dados em `work/codex-night-fixed-4k/light-metrics.json`. A cena muito escura
na primeira tentativa não foi tomada como aprovação: foi conferida contra
resolução baixa e capturas estacionárias; o movimento havia levado a câmera
sob o teto. Não foram comparados contra um binário sem realocação, nem
testados faróis/sirenes, explosões, todas as luzes dos distritos ou sessões
longas. Não se declara paridade visual global.

### 4. Escrita atômica de saves — proposta, não implementada

O arquivo relevante deste runtime não é `kernel32.c`, mas
`../pcrecomp/runtime/win32hle/kernel32_ext.c`. Hoje `hfile` guarda só o fd
(linha 57), `file_closer` apenas fecha (linha 58), `k_CreateFileA` abre com
`O_TRUNC` para CREATE_ALWAYS/TRUNCATE_EXISTING (linhas 109–148), e
`k_FlushFileBuffers` só testa se o fd é válido (linha 197), sem `fsync`.
`WriteFile` já tenta completar escritas curtas/EINTR. Esses pontos foram
inspecionados, não modificados. A referência documenta temp+fsync+rename em
`docs/milestones.md`; não foi encontrada uma cópia local de seu kernel32 para
confirmar a implementação inteira.

Local proposto: cópia GTA2 de `kernel32_ext.c`, preparada pelo mecanismo de
`cmake/Gta2Hle.cmake`, com helper/transação exclusiva de saves GTA2. Antes de
implementar, combinar com a frente principal os hooks e os arquivos compartilhados.
Um temp único no **mesmo diretório** do destino preservaria o arquivo antigo.
Somente após completar a operação: flush dos buffers CRT, `fsync(temp)`,
fechar com checagem, `rename(temp,destino)`, `fsync(diretório)`; propagar os
erros Win32 e manter o save antigo se uma etapa antes do rename falhar.
Temporários não são candidatos a load; a limpeza precisa ocorrer sem apagar
uma transação ainda ativa. Durabilidade contra perda de energia no macOS
exige avaliar também `F_FULLFSYNC`; atomicidade de rename e persistência
física não são a mesma garantia.

**Cuidado essencial:** `sub_0047EF40` escreve `.svg` chamando
`sub_00402CF0` (`wb`) e `sub_00402DA0` (`ab`) para os vários chunks
(`0x0047F00F–0x0047F09A`). Publicar em todo CloseHandle pode tornar visível
um prefixo válido mas incompleto. A fronteira de commit deve ser o retorno
bem-sucedido de **toda** a função de save, não um único WriteFile/CloseHandle.
Alternativa a avaliar: hooks de begin/commit/abort no wrapper original de
save, direcionando todas as suas aberturas para o mesmo temp. Perfis `.dat`
e `hiscores.hsc` precisam de suas próprias fronteiras verificadas. A regra
não deve interceptar genericamente qualquer escrita no diretório `player`.

Teste proposto (não executado): processo filho e instalação descartável com
um save A conhecido; tentar gravar B com failpoints após criação do temp,
primeiro chunk, append, flush, fsync, antes/depois de rename e sync do
diretório. Matar o filho com SIGKILL em cada ponto; reiniciar e conferir que
o destino é A ou B **inteiro**, nunca vazio/misto, e que o jogo o carrega.
Injetar ENOSPC, escrita curta, EINTR, erro no fsync/rename e append que falha.
Incluir primeira criação sem A, conflitos de nomes, leitura durante escrita,
overlay e encerramento sem commit. SIGKILL não simula falta de energia;
durabilidade precisaria de uma validação separada.

Risco GTA1/London: o backend de handles, CRT e caminhos é compartilhado.
Alterar globalmente CreateFile/CloseHandle afetaria truncamento, append,
leitores concorrentes, DeleteFile/MoveFile, memória mapeada e overlays dos
outros jogos. A cópia exclusiva GTA2 reduz o alcance; ainda se deve compilar
e testar GTA1 e, quando houver lift, London. Nenhum código desta proposta
foi implementado e nenhum arquivo reservado foi editado.

### Compilação e verificações de suporte

```sh
rtk proxy cmake -S . -B build-codex -DGTA2_BUILD_TESTS=ON
rtk proxy cmake --build build-codex --target gta2 gta2_gamma_test gta2_gamma_hle_test gta2_diagnostics_test gta2_metal_present_test -j 4
rtk proxy ctest --test-dir build-codex --output-on-failure
rtk proxy ./build-codex/gta2_metal_present_test
rtk proxy git diff --check
```

Configuração e build passaram. CTest: 6 testes passaram, o teste de pixels
Metal foi **skipped** no sandbox (não contar como teste gráfico aprovado).
Executado separadamente com acesso à GPU, o teste Metal passou as 7
comparações RGB565/XRGB8888, identidade/gamma/per-channel/non-monotonic:
0 de 25.511 pixels diferentes por comparação. `git diff --check` passou.
Nenhum teste de jogo foi executado simultaneamente a outra instância por
iniciativa deste trabalho. A consulta inicial de processos foi negada pelo
sandbox; as consultas seguintes usaram a permissão de leitura de processos.

Checagens adicionais do exportador: tentativa de saída não ignorada em
`docs/codex-assets-invalid` foi recusada com exit 1, sem criar assets; remap
`car:999` também foi recusado antes de escrever. Compilação Python com
`rtk proxy python3 -X pycache_prefix=work/codex-pycache -m py_compile tools/gta2_assets.py tools/test_gta2_assets.py`
passou. A tentativa inicial sem esse prefixo falhou porque o Python da Apple
tentou gravar bytecode fora do workspace, em `~/Library/Caches`; não foi
necessário ampliar a permissão. Uma verificação auxiliar usou inicialmente
`hashlib.file_digest`, indisponível no Python 3.9: foi substituída por SHA256
incremental; o exportador não usa essa API. A última execução conjunta de
`tools/test_gta2_assets.py` e `tools/test_extract_gta2.py`: **17 testes OK**.

Arquivos de produto tocados pela frente paralela: `.gitignore`,
`tools/gta2_assets.py`, `tools/test_gta2_assets.py` e somente esta seção nova
de `docs/gta2-remaster-audit.md`. Builds, catálogos, manifestos, PNGs, logs,
cópias privadas e temporários permanecem nos diretórios ignorados indicados.

### Rodada 2 (frente paralela): áudio, ponto de troca de texturas e patch de saves

27/11/2026. Sem commits e sem integração com a Fase 5 da frente principal. Nesta
rodada os arquivos de produto tocados são `src/macos/gta_mss.c`,
`tests/gta_mss_stream_test.c`, `tools/test_gta_mss_stream.py`,
`src/macos/hle-patches/kernel32-saves.patch`,
`tests/gta2_save_transaction_test.c`, `tools/test_gta2_save_transactions.py`
e esta subseção. O novo patch de saves é a exceção específica solicitada à
reserva geral de `hle-patches/*`: nenhum patch existente foi editado.

#### 1. Contrato real de AIL_open_stream e correção

Fonte primária: página gerada pela RAD do manual **Miles Sound System SDK
7.2a**, [AIL_open_stream, mirror do SDK](https://github.com/sigmaco/milesss-v7.2a/blob/main/docs/htmlhelp/AIL_open_stream.html).
O campo Returns diz: “A handle to the new stream, or NULL if the open failed.”
É um manual posterior às versões dos jogos; o comportamento é corroborado
pelos testes explícitos de zero nos dois lifts. Não foi executada a DLL Miles
original no Windows para esta verificação. A cópia do HTML consultado está
em `work/codex-round2-sources/AIL_open_stream.html`, SHA256
`8c24c0416285e2dbd9b43fc71ce15ad906da8b6f0afefecdc13b2325bdd16379`.

Uso no código original traduzido:

| Jogo / ponto | Tratamento do retorno |
|---|---|
| GTA2 `0x004B6779`, IAT `0x56E2EC` | Guarda em `this+0x9C` em `0x004B6781`; `test eax,eax` e ramo `0x004B6788` saltam configuração/start quando o handle é zero |
| GTA2 `0x00411B35–0x00411B3C` | Frontend solicita índice 1, o `m.wav` ausente; nas iterações seguintes, o campo nulo permite outra tentativa |
| GTA1 IAT `0x4A7210`, probe `sub_0040C300` | Abre em `0x0040C359`, guarda em `0x501A9C`; `0x0040C379` evita `stream_info` em zero; comprimento inicial zero continua tratando a faixa como ausente |
| GTA1 `0x0040C731–0x0040C747` | Playback do rádio testa zero, guarda o handle e retorna imediatamente se a abertura falhou |
| GTA1 `0x00473329–0x00473336` | Outro stream guarda em `0x770608`; zero salta o caminho de informações/configuração/start |

O import GTA2 foi conferido também no PE: `mss32.dll!_AIL_open_stream@12`
no endereço `0x56E2EC`. As fontes dos chamadores são
`gen_gta2/recomp_0019.c`, `gen_gta2/recomp_0001.c`, `gen/recomp_0000.c` e
`gen/recomp_0011.c`; não foram editadas.

Correção em `gta_mss.c`: o stream só passa a `active` depois de obter PCM e
uma voz do mixer. Falha de caminho/abertura/decodificação, nome nulo ou
falta de voz retorna **0**, libera PCM se houver e deixa o slot disponível.
O log também distingue falta de voz de uma abertura reproduzível. Não se
adicionou arquivo substituto, fallback ou regra exclusiva para `m.wav`.

Teste `tests/gta_mss_stream_test.c`: chama os exports reais pela ABI guest,
com o resolvedor e o WAV decoder/mixer reais. Usa somente WAVs sintéticos.
Cobre 12 aberturas ausentes seguidas, nome nulo, arquivo inválido, codec não
suportado, quatro streams válidos com dados/formato corretos, limite de
streams, fechamento e reaproveitamento, esgotamento das 64 vozes do mixer,
oito falhas nesse estado e recuperação da voz/slot. Não depende de dispositivo
de áudio. Resultado: **PASS**. O mesmo teste compilado contra o `gta_mss.c`
anterior à correção falhou com **17 assertions**, exit 1, confirmando que
detecta o defeito. Logs e comandos completos em `work/codex-mss-stream/`.

Comandos de build e teste, sem editar CMake:

```sh
rtk proxy cmake --build build-codex --target gta1 gta2 -j 4
rtk proxy python3 tools/test_gta_mss_stream.py
```

O script usa os objetos HLE do target `gta2_gamma_hle_test`, já construído na
rodada 1. Em um build novo, construir antes esse target com
`rtk proxy cmake --build build-codex --target gta2_gamma_hle_test -j 4`.
Não usa a pasta de build da frente principal.

Smokes, sempre com verificação `pgrep -fl 'gta2 --run'` e verificação contínua
dos processos de jogo, sem simultaneidade. O teste aguardou a execução do
a frente principal terminar. GTA1 recebeu uma cópia APFS privada da instalação e uma
cópia do binário; o runner GTA2 fez sua própria cópia privada.

| Jogo / evidência | Resultado observado |
|---|---|
| GTA1 `work/codex-mss-smokes/gta1/` | 30 s, 166 imports resolvidos, dez faixas de rádio carregadas; captura final mostra Liberty City com pedestres e tráfego, sem fault ou import pendente |
| GTA2 `work/codex-mss-smokes/gta2/20261127-231510-metal/` | 35 s: cidade, prompt de quit e frontend novamente; `smoke_passed: true`, zero chamadas não resolvidas, `source_player_unchanged: true` |

Ambos terminaram pelo watchdog com exit 4 esperado; não se testou saída
normal. O runner GTA2 exige pelo menos 35 s, por isso seu smoke excede os
30 s solicitados. Usou `--res 640x480 --capture --seconds 35` e teclas
`4:enter,9:enter,14:enter,24:esc,26:enter`. O GTA1 usou `--classic
--watchdog 30` e `GTA_KEYS=4:enter,9:enter,14:enter,22:up*2`. Os argumentos
completos estão nos `command.json`; os binários usados ficam sob `host/`.
O SHA256 GTA2 desta execução é
`a21a8a8023392eca6322ce4c1353ccbd0389fb4cab1790751e079aedcaece6de`.
Essa compilação já inclui os arquivos da Fase 5 em desenvolvimento da frente principal,
com a opção desligada; não é uma validação da interpolação.

**Mudança observável esperada:** o frontend fez 225 tentativas de `m.wav`
até o fim do smoke, mantendo seus quadros. Antes o handle falso suprimia
essas novas tentativas. Não se disfarçou a ausência nem se atribuiu à
correção uma solução para a música que falta no pacote.

#### 2. Fase 3: onde casar as texturas com o manifesto (somente pesquisa)

O levantamento abaixo foi conferido no lift local e por disassembly dos
bytes dos binários, não apenas copiado da referência. Evidência em
`work/codex-texture-research/verified-sites.json`, `exports.json` e
`lift-instructions.txt` (29 funções). SHA256 dos binários examinados:

- gta2.exe: `420af867036b1a66ef94c54b8db2e7e654da359031987c6602bcfa74972e089f`.
- d3ddll.dll: `c2567d616617039caa2dd609568aaa51c9dbaa6f994a2d241df7e68b7a815666`.

Os endereços do DLL abaixo usam a base de carga **0x00E00000** do host.
Não houve instrumentação ou substituição de textura em execução.

**Identidade ainda disponível no jogo.** O estilo corrente está em
`[0x670684]`; a tabela de texturas fica no objeto `[0x671978]`. Usar a
abertura do estilo (`sub_004C0820` para frontend; caminho de nível
`sub_004C08D0`) para associar sua vida útil ao nome canônico e ao SHA do STY
do manifesto. O ponteiro pode indexar um mapa temporário, mas não entra no
ID externo. Na troca frontend/cidade é preciso encerrar essa geração.

| Etapa verificada | Dados úteis para a identidade |
|---|---|
| `0x004BFB35` / `sub_004BFB20` | Base SPRG em `style+0x34` |
| `0x004BFC74` / `sub_004BFC60` | Tabela SPRX em `style+0x20`; registros de 8 bytes |
| `0x004BF95A–0x004BF969` | Soma a base SPRG aos offsets SPRX, **alterando os registros em RAM** |
| `0x004BFAE5` / `sub_004BFAD0` | Base TILE em `style+0x3C` |
| `0x004BFBB3`, `0x004BFB65` | PALX em `style+0x28`, PPAL em `style+0x2C` |
| `sub_004BF280`, `0x004BF28C` | `SPRX + sprite_absoluto*8`, com ponteiro, w e h |
| `sub_004BF2A0` | Converte categoria/índice relativo via bases SPRB cumulativas |
| `sub_004BF430` | Soma a base PALB da categoria ao índice: ainda produz a **paleta virtual** |
| `sub_004BF530`, `0x004BF53C` | Resolve `PALX[virtual]`: a partir daqui o resultado é a paleta **física** |

No arquivo, SPRX contém offsets, SPRB/PALB/FONB contêm contagens; em RAM
os offsets são relocados e as contagens viram bases cumulativas. O hash do
manifesto é do original em disco, não desses buffers já transformados.

**Tiles.** `sub_004C3040` registra os tiles no call site **0x004C3083**:
`esi` é o número do tile, argumentos 64×64, ponteiro retornado por
`sub_004C2EB0`, paleta física `PALX[esi]`, flag 0. O resultado é guardado
no array de handles do objeto de texturas em `0x004C3089`. Nesse ponto é
possível ligar o handle a `gta2/sty/<estilo>/tile/<índice>/default`.
O cálculo do ponteiro em `0x004C2EB0–0x004C2ECE` equivale a:

```text
TILE + (tile/16)*65536 + ((tile%16)/4)*64*256 + (tile%4)*64
```

É um recorte 64×64 dentro de uma página 256×256, com pitch 256. O loop de
registro vai a **1024**, embora os arquivos locais só contenham 992 tiles.
`sub_004BF7F0` inicializa o mapa de animação em `style+0x40` (0..991 e 32
entradas adicionais); não se devem fabricar 32 assets de disco no manifesto.
Aliases/frames de animação precisam guardar também o tile original e a
geração do conteúdo, em vez de identificar tudo pelo ponteiro atual.

**Sprites e fontes.** O registro padrão em **0x004C27D3**, dentro de
`sub_004C2780`, ainda tem `esi = índice absoluto SPRX`, `edi = registro`
com dimensões e pixels. Resolve a paleta virtual de sprite e PALX antes de
chamar o DLL. `sub_004C27F0` cria matrizes por categoria/remap; em
**0x004C2885**, `ebp` é o índice relativo da categoria, `edi` o índice de
remap, `ebx` o registro SPRX; `this+8` identifica a categoria de sprite e
`this+0xC` a categoria de paleta. O handle é armazenado na matriz em
`0x004C2898`. O método `sub_004C2A00`, call **0x004C2A94**, registra
também instâncias a partir de um sprite user/tipo 6. Capturar nesses pontos
preserva a distinção de categorias e remaps que o backend já não consegue
recuperar sozinho.

Para o manifesto v1: converter o índice absoluto usando os intervalos SPRB
do arquivo; para fonte, usar também os intervalos FONB. Guardar índice
virtual e variante lógica antes de PALX. Categorias de sprite 2..7 são car,
ped, code_object, map_object, user, font. As paletas default de sprites
começam em PALB.sprite; os remaps usam suas próprias bases PALB.

**Paletas não são IDs de variantes.** `sub_004C2970` registra as paletas
físicas pelo call **0x004C29A2**, usando `sub_004BF4E0` para o ponteiro da
coluna PPAL. No DLL, **gbh_RegisterPalette = 0x00E03D20**. O argumento de
paleta de RegisterTexture já é **físico**, não virtual. PALX é muitos-para-um;
nenhum lookup inverso por paleta física recupera unicamente o remap do
manifesto. Registrar a proveniência virtual antes da conversão é necessário.
Além disso, RegisterPalette altera os dados recebidos: zera a entrada 0 e
troca outras entradas pretas por `0x00010000`. Calcular hashes do original
depois dessa chamada causaria falsos desacordos.

**O que o d3ddll registra e envia à GPU.** Exports confirmados no PE:

| Export / rotina | Endereço | Contrato relevante |
|---|---|---|
| gbh_RegisterTexture | `0x00E03C50` | Aloca descritor de 0x20 bytes; armazena w/h em +0xE/+0x10, pixels indexados em +0x14, paleta convertida em +0x18, cache em +0x1C |
| gbh_LockTexture | `0x00E03F70` | Expõe pixels em +8, pitch 256 em +6, seta lock e invalida/evicta cache por `sub_00E01EC0` |
| gbh_UnlockTexture | `0x00E03FA0` | Limpa o estado do lock; próximo desenho volta a carregar o conteúdo |
| gbh_AssignPalette | `0x00E03FC0` | Troca a paleta convertida; se necessário, faz lock/evict/unlock para invalidar o upload |
| Upload original | `0x00E061D0` | Lê índices com pitch 256 e converte por paleta 16-bit para o slot de textura DirectDraw/Direct3D |
| gbh_Convert16BitGraphic | `0x00E02780` | Converte pixels X1R5G5B5 in-place para o formato de tela; **não é o upload dos índices STY** |
| ConvertColourBank | `0x00E02800` | Stub `ret 4` neste DLL; não faz a conversão efetiva de cada texel |

RegisterTexture não sobe uma página STY inteira à GPU. Retém um ponteiro
para o retângulo individual; o upload é preguiçoso, durante o desenho.
O cache classifica pelo maior lado, com slots quadrados e variantes opacas
ou com alpha. O uploader converte os índices, preenche bordas e entrega a
superfície ao Direct3D. O endereço do slot/surface é reutilizado pelo LRU e
não identifica o asset. O serial do descritor também é só u16 e pode dar
volta. Não usar nenhum deles como ID persistente.

`gbh_Convert16BitGraphic` existe nos exports do DLL, mas **a string desse
nome não existe no gta2.exe local** e o resolvedor de exports do jogo não
cria um slot para ela. A auditoria estática não encontrou esse caminho como
entrada dos tiles/sprites. Não selecionar essa função como hook só pelo
nome. Imagens 16-bit/frontend fora de STY exigem namespace/formato próprio.

**Deltas e buffers mutáveis.** `sub_004BF840` expande DELX em registros de
RAM de 8 bytes por delta; `sub_004BF900` reloca os offsets para DELS;
`sub_004BF230` localiza o delta por sprite/número. O caminho de composição
`sub_0044AEA0` chama esse lookup em **0x0044AED2/0x0044AEFA** e aplica o
delta por `sub_004C02D0` (espelhado) ou `sub_004C0290` (normal). Índices
espelhados >=22 são transformados pelo código antes do lookup. O desenho
pode combinar vários bits/deltas, enquanto o manifesto v1 exporta cada
delta armazenado separadamente; esse PNG isolado não é uma variante final
de todo estado do carro.

Há ainda buffers/sprites temporários: `sub_004C2F90` registra 48 texturas
de trabalho no call **0x004C3022**; `sub_004C30A0` registra outra 128×128
com ponteiro inicialmente nulo em **0x004C317F**. Não são assets novos de
disco. `sub_004C2BC0` altera ponteiro/altura dentro de lock em
**0x004C2C00–0x004C2C1B**; `sub_004C2C30` aplica remap em
**0x004C2C59–0x004C2C6E**; `sub_004C2C80` troca dimensões e paleta em
**0x004C2CA8–0x004C2CCF**. O último é chamado pelo caminho de desenho
`sub_004BE060` em **0x004BE2C8/0x004BE4DB**. O lock em
**0x00460CF1**, com alterações entre ele e o unlock `0x00460D23`, também
demonstra que registro não congela o conteúdo. Não atribuir a um buffer
reutilizado a identidade do primeiro sprite que passou por ele.

**Ponto recomendado, ainda não implementado:** tabela de proveniência de
vida curta `handle GBH + geração -> ID lógico`, preenchida nos registros
acima e atualizada em AssignPalette/Lock/Unlock/Free. Para deltas, carregar
proveniência no compositor (sprite original, máscara, espelhamento e remap
virtual), não tentar deduzir o estado somente do hash do buffer final.
O lugar de trocar a imagem pode ficar no limite de upload ou no backend,
mas a identidade precisa vir do jogo. Preservar largura/altura e geometria
lógicas; uma imagem HD requer contrato separado de UVs/escala, sem expor um
ponteiro RGBA ao código original que espera índices e pitch 256.

Riscos para a implementação futura: alias de paleta física, mutação do PPAL,
reuso de cache/buffers, mudança de estilo, animação de tile, combinações de
deltas não representadas no schema v1, recorte de fontes altas (há sprites
de 220 px no disco), color key/alpha e padding de borda. Também manter a
ordem de draw original e o lifetime dos uploads em voo. Esses pontos foram
mapeados estaticamente; não se afirma que todos os caminhos foram exercidos
pelos smokes de áudio. Arquivos de runtime alterados nesta pesquisa: nenhum.

#### 3. Patch de saves preparado, sem integrar

Entregue `src/macos/hle-patches/kernel32-saves.patch`, contra
`runtime/win32hle/kernel32.c` do pcrecomp
`1f2ec771184a0efee103cdc60a69d6eed1f970c1`, SHA256 original:
`bb5c48036880568dfa5689b2db4bc06bdf5c0b9b753acec4d8b0b9f835fbfff1`.
O arquivo do checkout pcrecomp não foi escrito. O script de teste verifica
esse SHA antes de copiar/aplicar e novamente depois de testar; patch com
`-F 0`, sem aceitar contexto aproximado.

Como o core `kernel32.c` não contém as operações de arquivo (elas estão em
`kernel32_ext.c`), o patch acrescenta uma **primitiva explícita de transação**,
guardada por `GTA2_SAVE_TRANSACTIONS`. Não altera CreateFile/CloseHandle,
exports, dispatch ou o comportamento de GTA1/London. Não foi colocado no
`Gta2Hle.cmake` nem definido para nenhum target de jogo. A compilação sem
a flag foi testada e `nm` confirmou ausência dos símbolos `gta2_save_*`.

API host, com tipo opaco `struct gta2_save_tx`:

```c
gta2_save_tx *gta2_save_begin(const char *host_path, uint32_t chunks, uint64_t bytes);
int gta2_save_chunk(gta2_save_tx *, const void *host_data, size_t bytes);
int gta2_save_commit(gta2_save_tx *);
void gta2_save_abort(gta2_save_tx *); /* dispose após sucesso OU falha */
```

Begin recebe o número e o tamanho total planejados da operação inteira e
cria temp único (`mkstemp`, O_EXCL) no mesmo diretório. Chunk completa
escritas curtas/EINTR; erro é persistente e impede commit. Commit recusa
prefixos incompletos, número errado de chunks ou bytes incompletos, e faz
`fsync(temp) -> close -> rename -> fsync(diretório)`. O arquivo anterior não
é aberto com truncamento. Preserva permissões usuais de um destino existente;
primeira criação usa 0600. Destinos não regulares/symlinks são recusados.
Abort limpa o temp pertencente à transação, sem remover um destino publicado.

Retorno de commit: **1** = publicado e fsync concluído; **0** = não publicado;
**−1** = rename já publicou o arquivo inteiro, mas a confirmação posterior
falhou. Essa distinção evita que a integração faça uma nova operação de save
cegamente após um erro de sync do diretório. Não há garantia de persistência
física em perda de energia no Mac (`F_FULLFSYNC` ainda precisa de decisão).

**Cobertura dos chunks reais:** `sub_0047EF40` escreve header de **0x748
bytes** (`0x0047F00F`), depois três pares `u32 tamanho + payload opcional`:
`0x0047F028/0x0047F040`, `0x0047F054/0x0047F06C`,
`0x0047F080/0x0047F09A`. São **4 a 7 chamadas**, conforme quais payloads
estão vazios. O teste reproduz os oito layouts possíveis com conteúdo
inteiramente sintético. Não usa um save de usuário como fixture.

```sh
rtk proxy python3 tools/test_gta2_save_transactions.py
```

Resultado: **123 casos, zero falhas**, compilando e linkando o
**kernel32.c inteiro da cópia já patchada** com os objetos reais HLE do
`build-codex`, não uma reimplementação Python do algoritmo. Cobertura:

- Todos os prefixos de chunks de todos os oito layouts são recusados;
  todos os layouts completos publicam exatamente os bytes esperados.
- `SIGKILL` depois de cada chunk em todos os layouts; também dentro de uma
  escrita parcial, após criação, antes/depois de sync/close/rename e depois
  do sync do diretório. Antes do rename, A fica inteiro; depois, B inteiro.
  Interromper a primeira criação deixa o destino ausente, não um save parcial.
- Falhas injetadas nas fronteiras de I/O, ENOSPC no meio da escrita,
  escritas de 13 bytes, EINTR, excesso de bytes, quantidade correta de chunks
  com total de bytes truncado, nova criação e destino symlink. O teste confere
  o destino depois de cada caso e a distinção de publicação após o rename.

Logs, hashes do patch/original/resultado e comandos de compilação em
`work/codex-save-transactions/{test.log,result.json,commands.json}`.
Não se testou o carregamento das fixtures sintéticas no jogo, nem perda de
energia; o teste cobre atomicidade contra interrupção do processo e os
retornos de erro da primitiva.

**Integração que fica para revisão da frente principal:** stage exclusivo GTA2 do
kernel32 patchado e flag, declarar a API ao host e cercar toda a operação
`sub_0047EF40` com begin/chunk/commit/abort. Calcular antecipadamente
`4 + número de payloads não vazios` e `0x748 + 12 + soma dos payloads`.
Interceptar as chamadas de File.cpp apenas enquanto essa transação estiver
ativa; não publicar em cada fclose nem deixar a escrita original truncar
o destino em paralelo. Converter guest pointers por `hle_ptr`, verificar
tamanhos/erros e o caminho de overlay antes da API host. Perfis `.dat` e
hiscores precisam de fronteiras próprias: não entram automaticamente só
por estarem em `player/`. Também faltam validação de save/load real e smoke
dos outros jogos após a integração. O patch isolado ainda não protege os
saves produzidos pelo binário atual.

Falhas corrigidas durante esta rodada: acesso direto às páginas RAD e à API
GitHub pelo sandbox não respondeu; o manual foi localizado no catálogo do
mirror público e baixado em ação de leitura autorizada. A primeira compilação
do teste Miles usou o campo de cache CMake vazio para pcrecomp e não encontrou
`win32hle.h`; o script passou a obter o include resolvido de `flags.make` e
então compilou/passou. Nenhuma dependência foi instalada. O teste red contra
o shim antigo falhou intencionalmente, como descrito acima.

### Rodada 3 (frente paralela): revisão do ponto de troca e proposta de pack HD

Entregue [gta2-hd-pack.md](gta2-hd-pack.md): proposta
`gta2-hd-pack` v1, perfil `exact-appearance-v1`, ligada ao manifesto
`gta2-assets` v1. **Sem integração ao runtime, sem commits.**

A revisão reconferiu seis funções do DLL no lift local (registro de textura
e paleta, lock, troca de paleta, escolha do cache e upload), com os mesmos
SHA256 de executável/DLL da rodada 2. Evidências em
`work/codex-hd-pack-review/{review.json,00E*.txt}`. Mantém-se a recomendação:
capturar a identidade no jogo antes de PALX e substituir no upload nativo,
usando proveniência por handle/geração. O registro GBH já recebe paleta
física ambígua; o slot LRU não é um ID persistente. As páginas STY são
armazenamento de origem, enquanto o cache GPU contém retângulos individuais
em slots quadrados. Isso impede propor apenas uma troca de página 256×256.

Decisões principais da proposta:

- Compatibilidade por SHA256 do STY e `asset_id + original_sha256`, sem
  vincular ao hash do JSON inteiro, que varia com exportação de PNG/remaps.
- PNG RGBA8, escala inteira 2/4/8, dimensões lógicas e máscara originais;
  remaps exigem registro explícito no manifesto. `default` não é curinga.
- Deltas combinados, buffers sem origem e recortes desconhecidos continuam
  originais. O PNG de um delta armazenado não descreve todos os estados.
- Preservar UVs, padding, modo de alpha, iluminação e gamma; nenhuma troca
  de ponteiro indexado guest por RGBA. Limites de memória são propostas
  para revisão, ainda não medidos.

Exemplo sintético local completo em
`work/codex-hd-pack-review/sample-pack/pack.json`, com tile bil/0001
128×128 (escala 2), RGB quadriculado e cobertura original. Não é arte HD
para distribuição. PNG SHA256:
`4d3051d8f2bcd1deef44017ded7c4b3ce38b856a72c94931ec67c088a27bd18c`.

Comando reproduzível usado:

```sh
rtk proxy python3 -X pycache_prefix=work/codex-pycache work/codex-hd-pack-review/check_example.py
```

Resultado: exemplo válido e **nove casos negativos recusados**: hash do STY,
ID inexistente, hash do original, hash do PNG, escala/dimensões divergentes,
path traversal, ID duplicado, delta fora do perfil e alpha alterado mesmo
com hash PNG atualizado. O script é uma checagem específica dessa fixture,
**não um validador geral**; não cobre o parser completo, todos os limites,
symlinks ou ativação no runtime. Resultado em `example-check.json`.

Arquivos alterados nesta rodada: novo `docs/gta2-hd-pack.md` e apenas esta
subseção acrescentada à auditoria. Evidências, script e PNG/JSON sintéticos
ficaram em `work/codex-hd-pack-review/`, ignorado pelo Git. Nenhum asset foi
adicionado ao Git. Nenhum arquivo de runtime/build reservado foi editado.
Não foi necessário compilar nem executar o jogo nesta revisão.

Limitação de ferramentas: `jsonschema` em Python e Ajv em Node não estavam
instalados; nenhuma dependência foi instalada. A entrega define o contrato
em documentação e JSON ilustrativo, sem alegar validação por JSON Schema.
A confirmação visual do hook, do lifetime e dos caminhos mutáveis fica para
a futura integração; não se declara esse comportamento validado em jogo.

## Pack HD: lettering local (`font-restyle-v1`)

O perfil opcional `font-restyle-v1` permite redesenhar somente glifos de
fonte. Ele conserva a identidade do STY, célula, baseline, largura lógica,
paleta e escala, mas permite alpha próprio para a letra nova. Tiles, sprites
e deltas continuam obrigados à cobertura original. O índice compilado marca
o glifo; o runtime usa o alpha novo apenas para uma fonte sem composição ou
mutação. Falta de identidade mantém o original.

`tools/gta2_font_pack.py` usa CoreText para gerar um pack local a partir de
uma fonte instalada no macOS. Para cada glifo ASCII imprimível, mede a altura
de `H`, centraliza a letra na célula do jogo, limita sua largura, e reproduz
o preenchimento e contorno/sombra inferidos dos glifos de origem. A fonte do
sistema e os PNGs gerados não são incluídos no repositório. Os acentuados
(glifos 95–143: À … Ü ß à … ü Ñ ñ ¿ ¡, na ordem lida dos próprios glifos)
também são redesenhados; só o glifo 94, vazio, fica de fora.

Verificação: o pack `wil` local gerou e compilou **4.700 imagens** (7.150 depois dos
acentuados: 5 fontes, padrão e 9 remaps, 143 letras cada). Nos
smokes de 45 s, inclusive `--res 5120x1440 --widescreen`, o host reconheceu
o estilo, atrelou 34 slots a imagens do pack e registrou 12.009 usos HD, sem
recusa por índice ou identidade. Essa rota não mostra todos os glifos; ela
valida carregamento e uso efetivo, não paridade visual do alfabeto inteiro.

`tools/test_gta2_hd_pack.py` agora cobre a fronteira do perfil: cobertura nova
em fonte é recusada no perfil exato e aceita/marcada no perfil de lettering.
`tools/test_gta2_font_pack.py` cobre o mapa glifo → letra e a leitura do
estilo (sombra, contorno, simples) em glifos sintéticos.

Em jogo: a faixa "TRAINING MISSION" (fonte com contorno) e as mensagens do
pager, inclusive o texto colorido por remap (o azul da fala e o dourado de
"$50,000"), saem na letra nova, com posição e espaçamento do original. Os
números do HUD (dinheiro, multiplicador) não mudam: são as tiras de dígitos
que o jogo redesenha, não texto de fonte.
Os **10 testes** passam. O alvo `gta2` também recompilou em `build-codex`.

## Reconferência em 2 de dezembro de 2026

Depois do trabalho no GTA1 (que divide `gta_menu.c`, `gta_hooks.c` e as cópias
de `screen.c` e `ddraw.c`), oito cenários com a build atual (`work/gta2-recheck/`),
todos aprovados pelo runner: `classic-controls`, `replay-walk` a 30 e a 60 FPS,
`classic-driving` em Metal, em software e com Remastered e SMAA,
`temple-save-load` e `window-modes`. O runner não julga a aparência.

Conferência contra a especificação, pelo que a matriz e as seções acima
registram; nada além dos oito cenários foi rodado de novo:

| Fase da especificação | Situação |
|---|---|
| 0, auditoria | Feita, com matriz e roteiro |
| 1, renderer Metal | Feito; em `classic-driving`, Metal e software diferem por um degrau de 565. Sem cena de explosão, partículas e fogo; atlas global e instancing não existem no GTA2 |
| 2, resolução e imagem | Feita, menos MetalFX temporal (faltam dados do motor) e troca de monitor, não testada |
| 3, texturas e assets | O sistema de pack está feito (tiles, sprites, fontes, deltas, remaps); falta arte HD real |
| 4, luz e efeitos | Luz por pixel, sombras suaves, AO, bloom, LUT, gamma e cores feitos. Chuva e reflexos não se aplicam. Faróis, luzes de emergência e explosões: sem cena fixa para conferir |
| 4, presets | Classic, Enhanced e Remastered feitos; nenhum traz texturas HD (não há arte HD) nem partículas novas |
| 5, 60 e 120 FPS | Feita; a lógica é idêntica por tick. A cópia da especificação desta máquina acaba no início desta fase: o que vinha depois não foi conferido |

Não validados: missões, gamepad físico, áudio de ouvido, multiplayer.

## Vista 3D: conferência de cima (Tarefa 5)

A vista 3D opcional (`--3d`, `GTA2_3D=1`) desenha a cidade a partir do mapa
que o jogo guarda na memória (`[[0x662C08]]`) e dos tiles do estilo. Para
conferir a geometria contra a imagem do próprio jogo, `GTA2_3D_CHECK=topdown`
deixa o jogo desenhar em 2D e, a cada 10 quadros, desenha a cidade 3D com a
projeção do jogo (`sub_0046BC70`: profundidade 8 − z + z da câmera, escala em
câmera+0x60), iluminada pelo sombreamento que o próprio jogo deu aos tiles, e
conta os pixels que diferem mais de 24/255 num canal (sprites e sobreposições
mascarados). Uma linha `[3d] topdown:` a cada 5 s, com a divisão por classe de
face na linha seguinte. `GTA2_3D_TOPDOWN_DUMP=DIR` grava as duas imagens e a
diferença (vermelho difere, magenta sem face 3D, amarelo sem tile do jogo, azul
mascarado) aos 15 e 40 s, ou nos segundos de `GTA2_3D_TOPDOWN_DUMP_AT=a,b`.
O limite é 2% e é medido, não ajustado: nenhuma constante foi afinada para ele.

Resultados (1280x720, `work/t5/r19`, depois das correções da rodada 1):

| Cidade, cenário | Vista parada | Janelas acima de 2% |
|---|---|---|
| wil, `classic-driving` | 0,11% (câmera 170,06 143,61) | 5,16%, 4,79% saindo da igreja (163,5 139,1 e 168,6 136,0); 2,27-3,06% andando até o carro (169,1-170,1) |
| ste, `city-ste` | 0,58% (111,07 128,62) | 3,80% nos primeiros 5 s (112,00 128,55, a câmera chegando) |
| bil, `city-bil` | 0,64% (42,69 106,19) | 2,82% nos primeiros 5 s (43,63 106,14) |
| wil parado no início, troca de nível pelo menu | 4,58-4,60% (159,50 139,50) | todas |
| bil depois da troca (wil → bil no mesmo processo) | 4,18-4,49% (44,50 102,00) | todas |

Regiões que restam, com a evidência (imagens em `work/t5/r16` e `r19`):

- **wil, o letreiro da igreja ao norte do início** (o painel com treliça e
  texto): na 3D aparece espelhado da esquerda para a direita e a treliça fica
  deslocada; é o que mantém as janelas da saída da igreja e a vista parada do
  início acima de 2%. A causa (o espelho do verso de um lado plano nesse
  sentido) não foi achada.
- **ste, os trilhos a leste do início**, blocos (116-117, 128): em z 1 o código
  de rampa 63 com tampa (0x4286, 0x0285), em z 2 uma rampa com tampa plana
  (0xD231). A 3D não desenha nada para o código 63 (`gta2_view3d_map.c`); o jogo
  mostra essa tampa pelos texels recortados da tampa plana. São os pixels sem
  face 3D (3,0% da imagem) enquanto a câmera passa por 112-113,5; somem quando
  ela para em 111,07. Blocos assim (código 63 com tile sob uma tampa plana):
  wil 321, ste 461, bil 733.
- **bil, as rosáceas da igreja**, blocos (42 e 46, 101-102, z 3-4): um lado
  plano (0x1D84) e o oposto com o mesmo tile 0x184 sem o bit plano. O jogo
  desenha a rosácea só na borda do lado plano. A 3D a desenhava também na borda
  do outro lado, um bloco para dentro, onde o jogo mostra o chão (12,9% na vista
  do início); corrigido (o outro lado vira só o verso). Resta o verso: a 3D
  recorta os texels de índice 0 dele e não há face atrás, enquanto o jogo mostra
  a rosácea inteira (3,6% sem face 3D no início).
- **wil, a caminhada até o carro** (2,27-3,06%, câmera 169,1-170,1): não foi
  gravada imagem dessas janelas; sem explicação por ora.

Troca de nível: pelo menu (Esc, Enter, o cursor da página 11 para o item 2,
Enter na página 0, a página 1 até "Start Play in Area", Direita, Enter) o jogo
saiu de wil e começou bil no mesmo processo. O ponteiro do mapa e o número do
nível ficam iguais nessa troca; a 3D agora compara também os ponteiros e as
contagens das colunas e dos blocos e lê o mapa de novo (`[3d] map: rebuilt for
data\bil.gmp: 164687 faces`).

## Vista 3D: a câmera ao vivo (Tarefa 7)

A câmera 3D segue o jogador por trás: a pé 4 blocos atrás e 1,5 acima, no
carro de 5 a 7 atrás conforme a velocidade (medida entre ticks) e 2 acima,
suavizada pelo tempo do jogo como o quadro o mostra. O jogador é `[game+0x1C]`, o da câmera que o jogo
desenha (`sub_0045A5A0` põe `[0x5E3CC4] = [game+0x1C]+0x14C`,
0x0045A5A0..0x0045A5AE); em execução foi igual a `[game+0x38]` (o que
`gta2_replay.c` registra: 10502120 nas duas leituras), e a primeira diferença,
se houver, é registrada. Nos modos de câmera 2 e 3 do jogo (player+0x68,
tabela em 0x4A81CC) a 3D segue o alvo da câmera auxiliar (player+0x208: ped
em +0x34, objeto em +0x38). O alvo é tomado como foi desenhado (o sprite do
carro pelo endereço, o do ped por `[[sprite+8]+0x7C]`, como `sub_004BE060` o
lê em 0x004BE2ED/0x004BE2F8), com a mistura do `--fps`. O tempo da câmera é
o do jogo que o desenho mostra: (ticks − 1 + a mistura) × 33 ms, o contador de
ticks do mundo (0x5E5BF8) desdobrado e a mistura de `gta2_fps.c`; assim a
câmera anda com os sprites que segue e para quando o jogo para (pausa, aviso
de saída).

Colisão: o raio sai de um pivô 1 bloco acima do alvo, e o olho nunca desce
abaixo dele. Com uma parede logo atrás, a câmera vem por cima do jogador e
olha para baixo (`test_wall_right_behind`; a câmera anterior falhava em 5
verificações: olho na altura dos pés, vista nivelada).

Retângulo de render: alargado 4 vezes em torno do centro enquanto a 3D
desenha. Os retângulos da câmera de render (+0x78..+0x84 a vista, +0x20..+0x2C
com a margem) escolhem os sprites que o jogo chama (`sub_00447390`): com x3,
as chamadas de `sub_004BE060` foram de 11,8 para 20,2 por quadro
(`work/t7/r2`), mas o d3ddll descartava o quad fora da tela antes do Direct3D
(`gbh_DrawQuad`, 0x00E043D0 → `sub_00E02CC0`, os quatro testes em
0x00E02DDF..0x00E02E29 → 0x00E031C5), e nenhum sprite a mais chegava à 3D
(6,0, 6,0 e 9,4 por quadro com x1, x2 e x3, `work/t7/r1`). Agora, com a
passada 3D desenhando o quadro e dentro do desenho de um sprite, esse descarte
é pulado (`gta2_view3d_offscreen_kept`, posto pelo `tools/patch_gen_gta2.py`
nos quatro saltos): o quad segue para a captura, que o tira da imagem 2D como
todo sprite na 3D. Só desenho: com a 3D desligada a função dá 0 e o salto é o
original. Sprites desenhados por quadro nas oito janelas de 5 s do
`classic-driving` (`work/t7/r1c`):

| Fator | Média | Janelas |
|---|---|---|
| x1 | 13,0 | 5,9 11,6 11,8 11,8 11,6 14,0 19,4 18,0 |
| x2 | 16,9 | 8,3 14,4 16,4 16,1 15,2 19,8 24,0 21,4 |
| x3 | 20,4 | 10,1 15,2 20,2 20,2 18,7 24,2 28,6 26,3 |
| x4 | 22,9 | 14,9 17,7 20,6 23,0 20,4 26,2 31,4 28,8 |

Cada passo traz menos (3,9, 3,5, 2,5), mas nenhum deixa de trazer; as listas
de blocos não usam esses retângulos e ficam no pico de 142 de 1500 (o guarda
`gta2_tile_full`, 0x0046BB9A, nunca registrou lista cheia). O fator ficou em
4, o topo da varredura. O alargamento é feito no início do desenho e desfeito
em 0x0045A619, só onde a palavra ainda tem o valor escrito; o fim não olha a
opção, e `test_toggle_mid_frame` passa pelas mesmas chamadas que o desenho
faz (F9 no meio do quadro, nos dois sentidos, e um fim perdido).

Fade: carros, pessoas e objetos somem ao longo dos últimos 1,5 blocos do
retângulo de vista alargado, no sentido em que a câmera olha (de 1,3 a 4,0
sprites esmaecidos por quadro com x4).

Replays (tick a tick, `tools/compare_gta2_replay.py`), 3D desligada contra
3D ligada com F9 seis vezes (dois no tick, dirigindo ou andando; dois em
pausa com F6; dois no aviso de saída com Esc):

| Replay | Fator 1 | Fator 2 | Fator 4, build final (`work/t7/r3d`) |
|---|---|---|---|
| dirigir (`classic-driving`, F9 nos ticks 780 e 800) | 1483 ticks em comum, 0 diferem | 1483, 0 diferem | 1483, 0 diferem |
| andar (`replay-walk`, F9 nos ticks 130 e 200) | 986, 0 diferem | 1037, 0 diferem | 1037, 0 diferem |

Com o fator 4 já com o descarte do d3ddll pulado, antes da última correção
(o alvo da câmera auxiliar), os mesmos replays deram 1483 e 1037 ticks em
comum, 0 diferem (`work/t7/r3c`).

Regularidade, `classic-driving` (`work/t7/r4d`). Primeiro a câmera não pode
tremer mais que o alvo que segue. Com o tempo do relógio no lugar do tempo do
jogo, tremia: pelos quadros mostrados (j/FPS), cada quadro contra os dois
vizinhos com o olho a mais de 1 bloco/s, o olho media 4,12 e 2,28 ms a 60 e
120 FPS, e o alvo desenhado 2,29 e 1,18 ms (`work/t7/r4c`), porque os
desenhos não vêm espaçados por igual (a 60 FPS alternam 13 e 20 ms) e o
`--fps` põe os sprites pelo tempo do tick, não pelo do desenho. Com o tempo
do jogo, o olho mede 2,47 e 1,27 ms, e o alvo 2,37 e 1,29 ms: a câmera não
acrescenta nada. O `work/cam/even.py` da Tarefa 7 (o do GTA1) mede o tempo da
câmera, ticks + mistura (`[cam] ... a ... n`), contra o relógio e contra os
quadros mostrados, em janelas de 60 quadros com 12 a 30 passos por segundo.
O GTA2 anda a 30,3 ticks por segundo, então quase nenhuma janela passa nesse
filtro; `work/t7/even_gta2.py` é o mesmo com 12 a 40 e as janelas e os
quadros mostrados no FPS pedido:

| FPS | `even.py` (relógio / quadros) | `even_gta2.py` (relógio / quadros) |
|---|---|---|
| 60 | 1,86 / 0,10 ms (poucas janelas) | 4,00 / 3,35 ms (pior 14,1 / 15,6) |
| 120 | 1,55 / 24,82 ms (quadros a 60) | 3,19 / 16,06 ms (pior 16,9 / 108) |

O resto é o relógio da mistura do `--fps` (`gta2_fps.c`: a mistura conta
desde a hora em que o tick rodou, e os ticks não rodam no compasso), o mesmo
que move a imagem 2D; a 120 FPS a máquina desenhou 88,7 quadros por segundo,
e a régua dos quadros mostrados supõe 120. A meta de 1,5 ms não é atingida
por essa mistura, e não pela câmera. O ajuste linear de meio segundo sobre o
caminho do olho (`even3d.py`) não mede tremor: nesse cenário a câmera quase
só acelera e freia.

Vazamentos (`leaks` 60 s depois do início, `classic-driving` 90 s, fator 4):
419 vazamentos, 20048 bytes, com a 3D desligada e ligada (`work/t7/r4d`).

Saltos e renascer. Morte: duas tentativas (`work/t7/r5`, `r5b`: os códigos de
nome GOURANGA e ADWDVDBE digitados, tiros em giro por 90 s) não mataram o
jogador. Prisão: duas tentativas (`work/t7/r7`). A primeira, a pé, socando em
volta por 100 s, não saiu do lugar (o jogador ficou a 2 blocos do início). A
segunda, no carro do `classic-driving` batendo por 30 s, foi presa: no tick
1136 a polícia tira o jogador do carro, no 1157 o jogo o põe na delegacia
(233,5 187,5) com a vista parada na prisão (BUSTED!, a câmera auxiliar, modo
2) e no 1227 ele sai da delegacia num carro de polícia (215,5 179,5), como a
imagem 2D do mesmo replay mostra (`work/t7/r7b`). Na 3D: no tick 1158 a
câmera auxiliar ainda apontava o jogador, já na delegacia, e a 3D pulava 69,5
blocos até lá e voltava no tick seguinte; corrigido (um alvo auxiliar a 3
blocos ou mais do centro da câmera de render não é seguido, `test_pick`). Com
a correção (`work/t7/r7c`) o único salto é o do renascer: `[3d] camera
snapped: the player's car at 215.5 179.5 2.0, moved (tick 1228)`, 49,8
blocos, e o olho cai no primeiro quadro já 5 blocos atrás e 2 acima (passo
seguinte 0,01 bloco): sem varredura. A troca de nível pelo menu (wil → bil no
mesmo processo, a rota da Tarefa 5, `work/t7/r6`) também salta: `moved (tick
1818)`, 121 blocos, o olho a 4,27 do alvo no primeiro quadro e parado depois.

## Vista 3D: céu, tiles animados e as regiões restantes (Tarefa 9)

**Código de rampa 62 e 63.** O desenho de blocos do jogo, `sub_00471F20`,
escolhe pelo byte de rampa & 0xFC (0x00472063..0x004720CC):
- 1-44 vão para `sub_00471CE0`, 45-48 para `sub_0046EDD0`, 49-52 para
  `sub_0046EE40` e 53-61 para `sub_00471C30`.
- O resto (0, 62 e 63) vai para `sub_00471D60`, o bloco comum: os pares de
  lados e a tampa em z + 1, sem ler o byte de rampa.

A 3D não desenhava nada para 62 e 63; agora desenha um bloco comum. Os
trilhos de ste em (116-117, 128, 1) são esse caso. Conferência de cima
depois (75 s, `work/t9/r3.log`, uma linha a cada 5 s):

| Cidade, cenário | Antes (Tarefa 5) | Agora |
|---|---|---|
| wil, `classic-driving` | 5,16, 4,79, 2,56, 2,51, 2,27, 3,06, 0,13, 0,11% | 2,25, 0,90, 0,66, 0,65, 0,60, 0,37, 0,12% |
| ste, `city-ste` | 3,80, 0,59, 0,58% | 1,12, 0,59, 0,58% |
| bil, `city-bil` | 2,82, 0,64, 0,64% | 1,77, 0,63, 0,63% |

A caminhada até o carro em wil, antes sem explicação (2,27-3,06%), era o
mesmo caso. As imagens aos 17 s e aos 27 s (`work/t9/r3/dwil`) não têm mais
pixels sem face 3D e diferem 0,66% e 0,17%. Sem o código 63, essas imagens
tinham 3,80% e 2,03% de pixels sem face.

**Os lados pela regra do jogo, os blocos parciais e o verso.** Todo lado
passa por `sub_0046BEA0`: a tabela do lado no índice palavra >> 13
(esquerda 0x5930D4, direita 0x5930F4, cima 0x593114, baixo 0x593134; a tampa
0x593154) escolhe os cantos do tile, e o vértice i recebe o canto i. Feita a
conta para as oito combinações de espelho e rotação dos quatro lados e da
tampa (40 casos), todas dão o mesmo: o tile em pé visto de fora, a coluna 0 à
esquerda de quem olha, espelhado e girado como numa tampa. A direita e o
baixo já estavam assim (medidos na Tarefa 5); a esquerda e o cima estavam
invertidos e foram virados.

Os blocos parciais (53-61, os nove desenhos de `sub_00471C30`, tabela em
0x00471C8C) e o bloco comum (`sub_00471D60`) desenham os lados pelos mesmos
quatro ajudantes, `sub_00470060`, `sub_00470250`, `sub_00470440` e
`sub_00470620` (palavra, a1, a2, a3): esquerda e direita em x a1, de y a2 a
a3; cima e baixo em y a3, de x a1 a a2. As medidas vêm de `[0x6634FC]` 0x1800
e `[0x6635B8]` 0x2800 em ponto fixo de 14 bits (0,375 e 0,625). Cada face
mostra a janela do tile que a face inteira do bloco mostraria ali
(`sub_0046C0C0`). Num par com um lado plano, a outra palavra é desenhada na
linha do lado plano pelo ajudante dela (virada como o lado dela), e a face
própria dessa outra palavra não é desenhada. As faces de lado são de uma face
só, como os desenhos do jogo as cortam (`sub_0046C2C0` em 0x0046C31A,
`sub_00470620` em 0x0047069C). O verso fica 1/256 de bloco para dentro do seu
bloco: o jogo desenha primeiro o bloco mais perto (anéis da borda da tela para
dentro, 0x004724C1..0x0047250A, e a lista desenhada do fim por
`sub_004720E0`), e o lado vizinho na mesma linha perde o empate.

O letreiro "JESUS SAVES" de wil é o lado de baixo de um bloco parcial
(159-160, 138, 3, código 55) e agora se lê como no jogo; as rosáceas de bil
aparecem. Conferência de cima (`work/t9/r9.log`, `work/t9/r10.log`):

| Cidade | Antes | Agora | Esquerda e cima ao contrário (`GTA2_3D_SIDE_MIRROR=5`) |
|---|---|---|---|
| wil, primeira janela | 2,25% | 1,22% | 1,52% |
| wil, estável | 0,12% | 0,07% | 0,12% |
| ste | 1,12, 0,58% | 0,97, 0,58% | 1,16, 0,58% |
| bil | 1,77, 0,63% | 0,62, 0,55% | 1,40, 0,54% |

A coluna da direita foi medida antes do passo de 1/256 (com ele, wil abriu
em 1,12% e bil em 1,35%). O 0,55% estável de bil é a marquise iluminada,
igual nas duas rodadas; o que muda entre elas são as máscaras dos pedestres.
As rampas (1-44, `sub_00471CE0` e os quatro desenhos por direção a partir de
`sub_0046EF10`) continuam sem pares planos e sem espelho nem rotação.

**Céu e neblina.** A cor é `k_sky` vezes a luz ambiente da cena, a mesma
leitura de `gta2_lighting.c`: o `[0xE10838]` do d3ddll sobre 255.
`gbh_SetAmbient` (`sub_00E01D50`) grava ali o argumento vezes 255. O jogo
passa 1,0 no início do nível (0x00456BE7) e depois, a cada quadro com a
opção `lighting` ligada (`[0x595011]`, lida do registro por `sub_004CB1D0`),
o ambiente do nível `[[0x6633C8]]` em Q14 (`sub_00472110`, 0x00472129). Em
wil, ste e bil a leitura foi 1,00. Nenhum nível noturno foi alcançado pelos
cenários, então o céu escuro não foi visto num nível real.

**Chuva.** O GTA2 não tem chuva. No `gta2.exe`, "rain" só aparece dentro de
"train", e não há "weather".

**Tiles animados.** A tabela `[[0x670684]+0x40]` tem 1024 palavras, uma por
tile, e é lida a cada quadro:
- é criada por `sub_004BF7B0`;
- as animações do ANIM (`sub_00464670`, `sub_00464550`, `sub_004C3470`)
  escrevem nela a cada tick (`sub_004C3300`, `sub_004C3260`, `sub_004BF770`);
- todo desenho de face consulta a tabela (`sub_004BF6B0`).

O log mostra `animated tiles: 1 of the map's tiles drawn as another now` nas
três cidades.

**Pack HD na 3D.** Com `--hd-pack`, cada tile do pack cujos índices batem
(SHA256, como no 2D) vai para um segundo array com mipmaps, na escala do pack
até 256 texels por lado. O recorte (índice 0) continua o do tile original.
Neste computador não há pack, e gerar um está fora de questão; a conversão
tem teste (`gta2_view3d_tiles_test`).

**HUD presa ao mundo.** O lift lê a câmera de render (`[0x5E3CC4]`) em 22
lugares; o 0x0045A5AE é a escrita que a define. Nenhuma dessas leituras
precisa ser redesenhada além das setas:
- Desenho do mundo, que a 3D substitui ou captura:
  - projeção e luz dos cantos dos blocos: `sub_0046BBF0`, `sub_0046BC70`,
    `sub_0046BD40` e `sub_0046BDF0`, oito leituras de 0x0046BBFB a 0x0046BE64;
  - o laço de blocos, `sub_00471F20` (0x00472010);
  - os sprites: `sub_004BE060` (0x004BE380), que projeta os cantos por
    `sub_004BA4D0` (0x004BA512, 0x004BA53F, 0x004BA58A), e `sub_00447390`;
  - as luzes e o ambiente, `sub_00472110` (0x00472162).
- HUD que só usa a escala `+0xA8`: `sub_004C71B0`, `sub_004C7280`,
  `sub_0044B490` e `sub_004BA2C0`.
- Sobreposições de depuração, que projetam por `sub_004BA3C0`:
  `sub_004BC590`, `sub_004BACF0` e `sub_004BAEF0`, cada uma atrás de um byte
  de debug. Além delas, `sub_00474530` também depende de um byte de debug, e
  `sub_004023E0` não tem quem a chame.
- As setas, que já são redesenhadas (Tarefa 8).

Os endereços de cada leitura estão em `docs/macos.md`.

## Vista 3D: ritmo, retângulo, soak e limites (Tarefa 10, 10 de dezembro de 2026)

**Ritmo.** Uma sessão do `tools/audit_gta2_macos.py --renderer metal` por
caso, com `GTA2_3D=1` (fator 4), `--res` e `--fps`: wil é o
`classic-driving` sem capturas (anda e, do tick 680, dirige), ste e bil são
`city-ste` e `city-bil` (anda). Quadros mostrados por segundo pelas linhas
`[fps]` (janelas de 5 s na cidade, sem a janela em que o nível começa); os
ticks ficaram entre 30,2 e 30,6 por segundo em todas. 4K é `--res 3840x2160`
(a tela desta máquina é de 3024x1964; o jogo desenha em 4K e o quadro é
reduzido para a janela). Média (pior janela), `work/t10/fps`:

| Cidade | Resolução | 3D a 60 | 3D a 120 | 2D a 60 | 2D a 120 |
|---|---|---|---|---|---|
| wil | 1080p | 57,0 (52,6) | 104,1 (74,2) | | |
| wil | 1440p | 56,6 (51,8) | 97,4 (75,6) | | |
| wil | 4K | 54,1 (47,2) | 96,6 (71,8) | 57,4 (53,4) | 113,8 (103,8) |
| ste | 1080p | 59,8 (59,6) | 100,3 (79,4) | | |
| ste | 1440p | 59,4 (58,8) | 80,6 (68,2) | | |
| ste | 4K | 58,7 (57,6) | 74,2 (60,2) | 58,8 (58,4) | 119,4 (119,0) |
| bil | 1080p | 60,0 (60,0) | 116,3 (114,8) | | |
| bil | 1440p | 59,8 (59,8) | 111,7 (99,8) | | |
| bil | 4K | 59,0 (58,6) | 88,8 (58,2) | 60,0 (59,6) | 119,3 (118,4) |

A 60 o 3D segura o ritmo, menos na direção em wil: em 4K as duas janelas da
direção deram 47 e 50 quadros por segundo em 3D e 53 e 54 em 2D, os dois
perdendo cerca de meio segundo ao decodificar o stream do rádio ao entrar no
carro (`[mss] stream loaded 'data\gtaudio\5.WAV' (63505548 bytes ...)`, um
quadro de ~0,5 s nos dois modos). A 120 não segura. A GPU gasta 1,2 a 3,8 ms por quadro;
o limite é a CPU na thread do jogo. O `--fps` (`gta2_fps_step_end`) só desenha
um quadro extra se puder começar 2 ms antes do próximo tick, e o 3D soma a
conferência do mapa (`v3d_chunk_hash`: 390 de 2609 amostras da thread em ste)
e o desenho de sprites do jogo no retângulo alargado (`sub_004BE060`: 420
amostras contra 137 em 2D). A passada 3D em si teve 21 amostras e a captura
dos sprites 50 (`sample` de 5 s, `work/t10/prof`). A conferência já rodava uma
vez por tick, não por quadro: o custo era um pico, no primeiro quadro de cada
tick, do hash byte a byte dos 256 chunks, que estourava os 8,3 ms daquele
quadro. Corrigido depois (ver "Correções finais" abaixo).

**Retângulo além de x4** (`work/t10/fs.log`, 1080p, 120 FPS, com um
`sample` de 3 s por rodada):

| Cidade, fator | Sprites por quadro | Quadros/s, média (pior) | Amostras de `sub_004BE060` |
|---|---|---|---|
| wil x1 / x4 / x5 / x6 | 14,5 / 24,1 / 30,7 / 41,3 | 74,9 / 75,6 / 81,6 / 77,3 (54 a 66) | 71 / 125 / 179 / 186 |
| ste x1 / x4 / x5 / x6 | 38,1 / 60,2 / 68,6 / 75,0 | 85,9 / 85,8 / 70,2 / 82,8 (59 a 80) | 187 / 293 / 322 / 343 |

As listas de blocos não passaram do pico de 142 de 1500 e o atlas não
encheu. Os sprites continuam aumentando, mas o custo também, na thread do
jogo, e o 3D já não segura 120 com x4: o fator fica em 4.

**Replays no build final** (203f44f, `work/t10/rp`): 3D desligada contra
3D ligada com F9 seis vezes, fator 4, como na Tarefa 7: dirigir 1483 ticks em
comum, 0 diferem; andar 1037, 0 diferem. O F9 agora passa pelo menu
(`gta_menu_gta2_toggle_3d`, a correção do GTA 1). Nesses logs, com o jogo
pausado, a câmera registrava saltos `moved` de 0,0 bloco: `v3d_cam_update`
tratava um quadro sem avanço do tempo do jogo como salto (`!(dt_s > 0)`).
Corrigido depois (ver "Correções finais" abaixo).

**Morte.** As duas tentativas roteirizadas (`work/t10/death.sh`) não
mataram: A, no carro do `classic-driving`, indo e voltando para bater até o
carro pegar fogo, foi preso (BUSTED, delegacia em 233,5 187,5, de volta no
carro de polícia em 215,5 179,5: salto de 52,1 blocos); B, a pé cruzando a
avenida, não foi atropelado. A morte veio nos testes curtos do soak (andar e
dirigir pelo relógio, 120 FPS): em wil (`wasted.wav`; a 3D segue a câmera
auxiliar no modo 2 durante o WASTED e salta 55,8 blocos até o hospital em
126,5 95,5, tick 6350) e em bil depois da troca de cidade (75,3 blocos, tick
4792). No soak de 40 minutos com a 3D ligada (abaixo) houve seis mortes e
oito prisões; com `GTA2_3D_CAM_LOG=1`, em cada salto o olho já está no
primeiro quadro no lugar de repouso atrás do alvo (4,27 blocos a pé) e anda
centésimos de bloco depois: sem varredura.

**Soak** (`work/t10/soak.sh`; o binário rodado direto, porque o runner
limita uma sessão a 1800 s). 1080p, `--fps 120`, sem som, entrada só do
roteiro: os códigos de área digitados, wil, e pelo relógio andar, virar,
entrar num carro, dirigir um pouco e sair a cada 30 s; aos 1040 s a troca
de cidade pelo menu (Esc segurado 0,3 s e a rota da Tarefa 5) para bil; o
mesmo jogo depois. `leaks` a cada 5 minutos. 40 minutos com a 3D ligada e
25 com ela desligada:

| Minuto | 3D desligada | 3D ligada | Cidade |
|---|---|---|---|
| 5, 10, 15 | 419 vazamentos, 20048 bytes | 419, 20048 | wil |
| 20, 25 | 419, 20048 | 419, 20048 | bil |
| 30, 35, 40 | | 419, 20048 | bil |

Plano em todas as leituras, nos dois modos, antes e depois da troca; cada
relatório tem 17 raízes, 3 delas os ciclos de XPC do sistema, e nenhuma
linha cita o jogo ou a 3D. Os blocos vivos (não vazados) com a 3D ligada
sobem uma vez, cerca de 32 mil entre os minutos 10 e 15, e ficam em 225 a
226 mil até o fim; com ela desligada, 192 a 194 mil. Nenhuma queda. Na
primeira tentativa a troca de cidade não aconteceu: o roteiro roda em zsh,
onde `"$T:esc"` aplica o modificador `:e` a `$T` e o item ficou sem dois
pontos (ignorado); corrigido com `${T}`.

**GTA 1.** Desde a Tarefa 1 o `bin/gta1` não ligava (o menu compartilhado
citava o estado do 3D, que só o alvo do GTA2 compila); corrigido no 203f44f.
Esta tarefa compilou todos os alvos (`gta1`, `gta2` e os 13 executáveis de
teste), rodou o CTest inteiro (21 de 21, com os três testes do conversor do
GTA3 que entraram no main) e abriu o GTA1 por 20 s (intro e menu, 28 quadros
por segundo).

**Limites conhecidos**, além dos que as seções acima já dão:
- pessoas em pé como cartões planos com a arte vista de cima;
- altura do carro inventada (0,3 bloco);
- sem luzes dinâmicas na 3D;
- sprites que surgem e somem na borda do retângulo alargado, com o fade de
  1,5 bloco;
- a 120 FPS o ritmo cai (acima); a regularidade do `--fps`, 3 a 4 ms fora de
  um movimento constante a 60 e 120, é a mesma do 2D, e a câmera não
  acrescenta nada;
- as rampas 1-44 não seguem espelho e rotação nos lados (Tarefa 9);
- o desempate do verso (1/256 de bloco) foi medido num caso só;
- as setas de cor 5, que piscam, nunca foram vistas em execução (só teste);
- nenhum nível noturno foi alcançado: céu e neblina abaixo de 1,00 de luz
  ambiente não foram vistos;
- tiles HD na 3D só com teste unitário (não há pack nesta máquina);
- um modo com modelos do GTA3/Vice City (B) e os controles do GTA3 (C) ficam
  para depois e precisam das cópias do próprio jogador.

## Vista 3D: correções finais (revisão final, 10 de dezembro de 2026)

Os scripts e logs estão em `work/fix/`. Cada execução passou pelo
`work/scripts/slot.sh`, com `GTA_AUDIO_MUTE=1`.

**Conferência do mapa.** O hash agora processa 8 bytes por vez (xor,
multiplicação por uma constante ímpar e dobra da metade alta), e
`gta2_view3d_map.c` é compilado com `-O2`. O mapa inteiro levava de 2,7 a
3,1 ms e agora leva de 0,46 a 0,53 ms (`gta2_view3d_map_test` nos mapas
reais). Os 256 chunks também passaram a ser repartidos entre os quadros do
tick (`v3d_sweep_next`: um quarto por quadro a 120). Todo chunk continua
conferido até o primeiro quadro do tick seguinte (`test_sweep_covers`,
`test_sweep_finds_change`). O retângulo visível de cada sprite também fica
guardado por textura e geração (`opaque_part`). No mesmo dia, comparado com
o build anterior (`work/fix/rate.log`, duas rodadas de cada, `--fps 120`,
média e pior janela):

| Caso | Antes | Depois |
|---|---|---|
| ste 4K | 99,4 (78,6); 106,2 (82,4) | 117,3 (115,8); 117,5 (115,4) |
| wil 1080p | 109,6 (87,0); 109,7 (88,8) | 114,8 (106,6); 115,0 (107,6) |

O p99 do quadro caiu de 34 para 19 ms em ste e de 29 para 14-17 ms em wil.
No `sample` de 5 s de ste em 1080p (`work/fix/prof.log`), o hash caiu de 414
para 89 amostras e `opaque_part` de 52 para 2. As piores janelas de wil
continuam sendo as da direção, com o stream do rádio.

**Câmera parada.** Durante a pausa o contador de ticks fica parado, mas o
blend do `--fps` continua indo de 0 a 1 a cada 33 ms sobre sprites que não
se movem. O tempo da câmera (`v3d_game_time`) agora nunca volta: termina o
blend do último tick e para junto. Com `dt` 0 e sem salto, `v3d_cam_update`
mantém olho, alvo e direção e só roda a colisão. Na rodada com pausa
(`work/fix/pause2.log`, girando no lugar na hora da pausa, `GTA2_3D_CAM_LOG=1`),
o olho ficou parado nos 4,5 s da pausa. O passo de entrada foi de 0,077 bloco,
contra no máximo 0,173 no segundo anterior. O único salto registrado foi o do
primeiro quadro. No build anterior, a mesma rodada registrou 136 saltos
`moved`, um a cada volta do blend.

**Outros pontos.** A decisão 3D fica fixa por quadro (`g_frame_on`, tomada no
início do desenho). O `host-3d` de um script de teclas vai para o pump. O
hook de triângulo é lido uma vez em `m_triangle`. `city_free` libera os
buffers de rascunho. Falhas que antes passavam em silêncio agora são
registradas uma vez. `GTA2_3D=0` e `GTA2_3D=1` são respeitados. O código morto
foi removido. Replays com F9 seis vezes: dirigir 1483 ticks, 0 diferem; andar
1037, 0 diferem. `leaks` com a 3D ligada, desligada, ligada e desligada:
417, 417, 419 e 417 blocos.

## Vista 3D: a câmera atrás em todas as direções (10 de dezembro de 2026)

Os scripts e logs estão em `work/camfix/`. Cada execução passou pelo
`work/scripts/slot.sh`, com `GTA_AUDIO_MUTE=1`.

**O defeito.** Em viagem norte-sul, a câmera ficava na frente do jogador,
olhando para ele. `v3d_heading_of_ang16` tomava o Ang16 `a` como o rumo da
câmera (0 = norte, sentido horário, frente `(sin h, −cos h)`). No jogo, porém,
o Ang16 0 aponta para o sul. Leste e oeste coincidiam nas duas convenções, e
por isso o `test_no_mirror` antigo passava: ele montava o rumo direto no
referencial da câmera, sem passar pelo Ang16.

**A convenção do jogo, no lift.** As tabelas são seno e cosseno de
i × 2π/1440: `0x5D3938` é montada em `0x0040F390` (`fsin` em `0x0040F3D6`) e
`0x5D6718` em `0x0040E6B0` (`fcos` em `0x0040E6F6`). O fator é π
(`[0x56E7C0]`) vezes 1/720 (`[0x56E7D8]`), lidos do `gta2.exe`. As tabelas
são lidas por `sub_0040F500` e `sub_0040F520` (`movsx` do Ang16 e
`[ecx*4 + tabela]`). O passo polar `sub_0041E210` monta
`(r·sin a, r·cos a)`, com x em +0 e y em +4, pela multiplicação Q14
`sub_00401B60`. Com y para o sul, 0 é sul, 360 é leste, 720 é norte e 1080 é
oeste. Isso confere com "Direção por tick" acima.

**A convenção do jogo, em execução.** O log por tick (`ticks.log`) tem o
lugar e o Ang16 do ped (`[ped+0x168]+0x40`) e do carro (sprite `+0x00`). Em
cada tick em que o alvo andou pelo menos 1/32 de bloco sem mudar de Ang16,
`work/camfix/conv.py` compara o passo com as duas convenções:

| Alvo | Ticks | cos médio com `(sin a, +cos a)` | com `(sin a, −cos a)` |
|---|---|---|---|
| carro (classic-driving) | 70 (sul, Ang16 0) | 1,000 | −1,000 |
| ped (classic-driving) | 270 | 0,978 | 0,182 |
| ped (caminhada em 4 direções) | 195 | 0,698 | −0,050 |

Na caminhada, o ped desliza nas paredes: 720 anda para o norte, 372 para o
leste, 12 para o sul e 912 encosta para o oeste.

**A correção.** `v3d_heading_of_ang16` agora devolve π − a, em [0, 2π). A
direção é a mesma, e uma virada à direita (Ang16 descendo) gira o rumo no
sentido horário. Todos os usos passam pela função: o ped, o sprite do carro
e `g_pend.heading`, que só alimenta o alvo. Nada compensava a convenção
antiga. O carro e os sprites são desenhados pelos cantos do quad do jogo, e
as setas, pelos lugares dos alvos. O fade e o `v3d_cam_matrices` usam o
`yaw` da própria câmera. O log `GTA2_3D_CAM_LOG=1` ganhou o Ang16 do alvo e o
rumo e o yaw resultantes (`ang`, `head`, `yaw`).

**Testes.** `test_ang16` fixa as quatro direções e confere, a cada 5 Ang16
em duas voltas, que a frente do rumo é `(sin a, cos a)`. Confere também que a
virada à direita é horária. `test_behind_every_ang16` testa a pé e de carro,
a cada 45: o olho fica atrás do alvo ao longo do caminho do jogo, sem
desvio lateral, e o ponto olhado fica à frente. Andando 4 s nas quatro
direções, o olho continua atrás. `test_no_mirror` testa as quatro direções a
partir do Ang16: o chão à direita da viagem fica à direita na imagem, a
esquerda fica à esquerda, e o que está à frente e acima sobe na imagem. Com
o mapeamento antigo, o teste dá 644 falhas, entre elas o espelho do
`test_no_mirror` no sul e o olho na frente ao andar para o norte e para o sul.

**Antes e depois** (`work/camfix/runs.sh`; quadros em viagem, olho atrás do
alvo / total, pelo quadrante da viagem):

| Caso | Antes | Depois |
|---|---|---|
| caminhada, norte | 2 / 38 | 38 / 38 |
| caminhada, sul | 0 / 43 | 43 / 43 |
| caminhada, leste | 37 / 39 | 39 / 39 |
| caminhada, oeste | 48 / 48 | 48 / 48 |
| direção, carro para o sul | 0 / 68 | 68 / 68 |
| direção, ped norte / sul / leste | 1/75, 0/40, 154/154 | 75/75, 40/40, 154/154 |

Os 2 quadros restantes do carro (de 7 para o oeste) são os ticks 755 e 756.
Nesses ticks, o carro parado no Ang16 0 é empurrado de lado ao receber o
jogador, e o rumo da câmera acaba de trocar para o do carro. No tick 800,
antes, o olho estava em y 142,8, ao sul da van (137,7), que ia para o sul.
Depois, o olho fica em y 132,0, atrás dela. Os quadros estão em
`work/camfix/*.png`: a pé para o norte, sul, leste e oeste, e de carro para o
sul, antes e depois. Depois da correção, o canteiro central fica à esquerda,
olhando para o sul. Antes, olhando para o norte, ficava à direita: as duas
vistas são coerentes e nenhuma é espelhada.

**Verificações** (`work/camfix/gate.sh`). Todos os alvos foram compilados,
inclusive o `gta1`. O `ctest` passou em 23 de 23 testes, e o GTA1 rodou 20 s
sem erro. Nos replays com F9 seis vezes contra a 3D desligada, a câmera é só
apresentação: dirigir teve 1483 ticks, 0 diferentes, e andar teve 986, 0
diferentes. O `leaks` com a 3D ligada, desligada, ligada e desligada deu 419
blocos nas quatro medições.

## Vista 3D com carros do GTA III: a chave de cada carro (10 de dezembro de 2026)

**O campo.** A chave da tabela `config/gta2-gta3-cars.txt` é o número do
modelo de carro do GTA 2, o byte em `[carro+0x84]` (`car_key` em
`src/macos/gta2_view3d.m`). O carro é o dono de um sprite de tipo 2
(`[sprite+8]`, `sub_0040FEB0`) e o `ped+0x16C` do jogador; ele guarda o seu
sprite em `[carro+0x50]`. No código levantado:
- `sub_00421F40` lê o byte `[esi+0x84]` (0x00421F49), passa-o a
  `sub_004BF1F0` e depois pega o sprite do mesmo objeto em `[esi+0x50]`
  (0x00421F5B); `sub_00422020` faz o mesmo com os dois campos.
- `sub_004BF1F0` é a busca da ficha do carro:
  `[[estilo+0x5C] + (modelo & 0xFF) * 4]`, com o estilo em `[0x670684]`;
  `sub_00420200` (0x0042020C) dá o modelo por válido quando essa entrada
  não é 0.
- `sub_004C0410` monta essa tabela a partir do bloco CARI do `.sty`:
  `tabela[ficha[0]] = ficha` (0x004C04FA), então o primeiro byte da ficha é
  o modelo; e troca `ficha[1]` pelo total corrido de sprites dos modelos
  (0x004C051F), o número do sprite base do modelo no grupo dos carros.

O `car_key` só aceita o modelo quando a entrada existe e devolve o mesmo
número. Se não (sem estilo, sem entrada), cai para o número do sprite base
do carro, `[[carro+0x50]+0x22]` (o número do sprite no grupo, que
`sub_004BA230` lê em 0x004BA230), mais 256, para nunca ser confundido com um
modelo (os modelos são bytes). Essa troca não aconteceu na execução abaixo.
Só leitura; o modo A desenha o mesmo que antes.

**Conferido em execução** (`classic-driving` com `GTA2_3D=1`, 70 s, sem som;
1587 ticks; um log temporário por carro, tirado depois). Em 36 carros
criados em 14 vagas de carro do jogo: o byte `+0x84` sempre igual à chave;
`[carro+0x50]` sempre o próprio sprite desenhado; o número do sprite
(`+0x22`) sempre igual ao sprite base da ficha (`ficha[1]`). O mesmo modelo
deu sempre o mesmo sprite e a mesma chave com pinturas diferentes (modelo 63
com remaps 3, 5, 14, 16, 21, 24, 27 e 31), e modelos diferentes deram chaves
diferentes. O carro do jogador (`ped+0x16C` = 0x252E2C28 no estado do
diagnóstico) é uma dessas vagas: chave 68. As 14 chaves vistas (nomes do
`e.gxt`, chave `car<modelo>`):

| Chave | Carro do GTA 2 | Sprite base | Tamanho (px) | GTA III |
|---|---|---|---|---|
| 0 | Romero | 0 | 32x64 | corpse |
| 4 | G4 Bank Van | 4 | 40x79 | rumpo |
| 5 | Beamer | 5 | 32x64 | sentinel |
| 8 | Bug | 8 | 30x52 | manana |
| 12 | Cop Car | 11 | 32x63 | police |
| 13 | Minx | 12 | 30x58 | manana |
| 18 | Shark | 16 | 34x63 | stallion |
| 27 | Ice-Cream Van | 21 | 44x86 | mrwhoop |
| 36 | Schmidt | 31 | 24x53 | manana |
| 50 | B-Type | 44 | 36x64 | sentinel |
| 56 | Taxi | 50 | 34x64 | taxi |
| 63 | Truck Cab | 57 | 40x63 | nenhum (caixa) |
| 68 | Van | 61 | 42x72 | rumpo |
| 69 | U-Jerk Truck | 62 | 32x56 | rumpo |

**A tabela.** Os 83 modelos dos blocos CARI de wil, ste e bil (0 a 86, sem
9, 15, 20 e 43; os três blocos são iguais) têm uma linha cada, com o nome do
GTA 2 e o motivo: 60 com um carro do GTA III e 23 com `nenhum` (vagões e
locomotivas, reboques, os dois cavalos mecânicos sem a carreta, as dez
carcaças e as quatro entradas "Hot Dog Dummy"). *Atualizado depois (commit
41d502b, "cada carro um modelo do GTA III"): são 73 de 83 chaves com
modelo, 49 modelos distintos, e só as carcaças 72 a 81 ficam `nenhum`; os
trens, reboques e cavalos recebem o veículo mais próximo do GTA III
(securica, coach, barracks, flatbed...). Os números acima são os da
Tarefa 5.* O modelo é escalado pelo
comprimento do carro do GTA 2; onde a largura sobre o comprimento ficava mais
de 20% fora, ele foi trocado por um carro de formato melhor (o furgão do
banco vira `rumpo` e não `securica`, 0,37 contra 0,51; o caminhão-baú vira
`linerun` e não `mule`) ou por `nenhum` (Truck Cab e Truck Cab SX: o
`linerun` leva o baú). A exceção é a ambulância, exemplo fixo da
especificação, 20,1% mais larga. O teste `test_real_table` confere que a
tabela entregue lê sem erro, que cada nome é um carro do GTA III
(`tools/gta3_xbox/carnames.txt`, só os nomes) e que os pares fixos da
especificação estão lá.

**Limites.** O Truck Cab foi o carro mais comum nesta execução (8 de 36) e
fica caixa. Não se sabe ainda se um carro queimado troca o modelo para uma
carcaça (72 a 81): não houve carro queimado nesta execução. Se não trocar,
ele seria desenhado inteiro: a ver na Tarefa 6.

## Vista 3D com carros do GTA III: medido, sustentado e escrito (10 de dezembro de 2026)

**Medido** com a tabela anterior de 60 chaves e o cache dela, antes da
tabela de 73 chaves (41d502b); a tabela nova não foi medida de novo
(`work/t7/fps.sh`, evidência local, não versionada, 24 execuções curtas, `--3d`, sem som, linhas
`[fps]`): wil (a direção), ste e bil, 1080p e 1440p, `--fps 60` e `120`, com
`cars3d=gta3` e com `cars3d=boxes`. A 60 quadros, os dois modos ficam em
57,6-60,2 por segundo (janelas mais baixas 53,8-60,2). A 120, os modelos
dão 115,1-120,1 e as caixas 109,6-120,1; no 1080p de ste e bil os modelos
ficam 3-4 quadros abaixo das caixas (janelas mais baixas 107,6 e 108,2
contra 119,2 e 119,6) e em wil acima delas (115,5 contra 109,6, caixas com
uma janela de 90,6). São execuções únicas; os ticks ficaram em 30,2-30,4
sempre. Tabela completa em docs/macos.md.

**Fôlego.** Também com a tabela de 60 chaves e o cache dela; a de 73 não
foi submetida ao teste. (`work/t7/soak-on/`: evidência local, não versionada.) 30 minutos a 1080p e `--fps 120`, 3D ligado e `cars3d=gta3`, sem
som, jogo por script; wil e, pelo menu (sair, menu principal, Start Play in
Area), troca para bil aos 1040 s. A troca foi confirmada (`[3d] map:
rebuilt for data\bil.gmp`; as leituras dos minutos 20 a 30 dizem bil), a
câmera encaixou na troca e em três renascimentos, e nada travou. `leaks` a
cada 5 minutos: 418 vazamentos, 19968 bytes nas seis leituras, 17 raízes
(3 delas o XPC do sistema), nenhuma linha com o jogo ou a vista 3D;
pegada 836-882 MB, sem crescer.

**Limites, como escritos em docs/macos.md:** sem portas, dano nem vidro
quebrado; sem faróis (nenhum estado de luzes legível; uma linha no log);
a largura pode diferir da colisão do GTA 2 (proporção do GTA III, escala
uniforme pelo comprimento); carros que a tabela dá como `nenhum` ficam
caixa (com a tabela de 41d502b são só as dez carcaças, chaves 72 a 81;
73 de 83 chaves têm modelo, 49 modelos distintos; a lista e os motivos
estão em `config/gta2-gta3-cars.txt`);
não se sabe se um carro queimado troca para a carcaça (nenhum foi visto
queimado); a inclinação em rampa só tem o teste de unidade, nenhuma rampa
foi capturada no jogo; o cache é lido na thread de desenho ao ligar a opção
(um quadro de pausa); um extra por carro, escolhido pelo ponteiro do carro.
O conversor só funciona com o disco do próprio usuário (a imagem Xbox do
dono do projeto é a única testada; o SHA-256 da imagem fica em `index.txt`
e o carregador apenas o lê, sem comparar) e a pasta convertida nunca deve
ser distribuída. Repetições: 0 ticks diferentes (corrida de 1483 e
caminhada de 1037 ticks, contra 3D desligado, nos dois modos); `leaks` 419
nos dois modos.

## Fogo, fumaça e explosões dos carros: o que a vista 3D lê (2026-12-11)

A captura da vista 3D (`src/macos/gta2_view3d.m`, `fx_read`) passa a ler, só
lendo e pelas leituras verificadas (`guest_read`), o que o fogo dos carros
precisa: num sprite de tipo 8 (partícula), `fx_rel` = quadro − BASE, com BASE
= a palavra `[[0x665B40] + 0x8CA4]` (sub_00488E50: o primeiro quadro do
objeto de código 0x70), lida uma vez por nível; num sprite de tipo 4, `flame`
quando o quadro está nos do objeto 0xC5 (chamas em pedestre ou carro); num
carro, `car_damage` (palavra em car+0x74, 0..32000, 0x7D01 explodido) e
`car_stage` (byte em car+0x8C). `GTA2_3D_CHECK=fire` registra o que foi lido;
sem ele nada novo é impresso.

**Medido** (`work/fire/`, evidência local, não versionada: scripts por tick com
os códigos de nome GOURANGA e GODOFGTA, que liga `get_all_weapons`, e pistola
ou lança-foguetes num carro parado):

- BASE = 305 em wil, ste e bil; chamas 0xC5 = quadros 270..277 nos três.
- Estágio 3 (dano ≥ 16000): fumaça, rel 0x61..0x66 (cada partícula 20..26
  ticks). Estágio 4 (≥ 25000): a fumaça para e vem o fogo, rel 0x94..0xA2
  (15 ticks, um quadro por tick). Nenhuma chama 0xC5 em carro.
- O dano sobe sozinho 1 por tick nos estágios 3 e 4: um carro no estágio 4
  explode sozinho (wil: último tiro no tick 1233, explosão no 6727; a 1 por
  tick, 25000 → 32000 são 7000 ticks, 3 min 53 s).
- Explosão: car+0x74 = 0x7D01, car+0xA9 = 50 e conta até 0 em 50 ticks (então
  o sprite de carcaça). Nesse tempo nasce uma bola de fogo por tick, rel
  0x14..0x23 (26..30 ticks, até 1,5 bloco), e um único anel, rel 0x25..0x28
  (imagem 128x128, de 1,01 a 4,67 blocos em 25 ticks), no centro do carro; uma
  rajada de fumaça 0x61..0x67. Depois a carcaça queima sem fim (0x94..0xA2).
- Não há quatro "quartos": cada explosão de carro (tiro ou foguete, wil, ste
  e bil) desenha um só sprite de anel; as quatro figuras 0x25..0x28 da folha
  são os quadros dele. Os quadros 0x38..0x48 e as explosões 0x16..0x19 (só
  criadas pelo script de missão, sub_00479EA0) não apareceram.
- Estágios 3 e 4 vistos em wil e ste; em bil só a explosão por foguete (perto
  do início nenhum carro fica na linha de tiro, e atirar na rua deu prisão).

A tabela completa (rels, vidas, tamanhos) está nas notas da tarefa
(`.superpowers/sdd/2026-12-10-gta2-3d-fire-wrecks-gta3/task-1-fire-log.md`,
local).

## Vista 3D com pessoas do GTA III: a pessoa do GTA 2, lida e registrada (11 de dezembro de 2026)

**Os campos, lidos na captura.** Para um sprite de tipo 3, `gta2_view3d.m`
(`ped_read`) guarda em `v3d_sprite_t`, sem escrever nada (a Tarefa 3 tinha
cada leitura conferida por `guest_read`; desde a Tarefa 6 só o bloco do
ped, ver a seção de 11 de dezembro abaixo):
- `owner = [sprite+8]` (`sub_0040FEA0`), o objeto em que o escolhedor de
  quadros `sub_00497DF0` roda a cada tick (chamado por `sub_0049C460` em
  0x0049C5D7);
- `ped = [owner+0x7C]` (`sub_00433A20`, como `sub_004BE060` o pega em
  0x004BE2F8);
- `anim_state = [owner+0x6C]`, o estado de animação, 0 a 21 (a tabela de
  saltos em 0x004992BC);
- `remap = byte [ped+0x244]` (0xFF nenhuma: `sub_00435720` em 0x00435762);
- `ped_set = [ped+0x26C]`, o conjunto de sprites 0, 1 ou 2 (base do quadro
  0, 0x9E ou 0x13C, 0x00497E1C..0x00497E44);
- `ped_pos = ped+0x1AC/0x1B0/0x1B4` em Q14.

`GTA2_3D_CHECK=peds` escreve uma linha por segundo por pessoa desenhada
(esses campos, mais alguns, e a velocidade), um histograma de velocidade por
estado a cada 10 s, cada motorista de carro uma vez, os registros de gangue
quando mudam e, em `gta2_view3d_cars.m`, a escala de encaixe de cada modelo
de carro do GTA III uma vez. Sem a variável nada novo é escrito.

**Conferido em execução** (wil, ste e bil; andando, dirigindo, atirando com
a polícia atrás; cerca de 17 mil ticks; 30 ticks por segundo). Velocidade no
chão por tick, em blocos por segundo:

| Estado | Velocidade | Quadros | Pose |
|---|---|---|---|
| 0 | 0,47 (1/64 de bloco por tick), às vezes 0,94 | 0..7 (armado 0x25..) | em pé, andando |
| 1 | 1,875 (1/16 de bloco por tick); policiais 1,4..1,9; 0 contra parede | 8..15 (armado 0x2D..) | em pé, correndo |
| 2 | 0 | 0x35..0x38; 0x8B armado (`ped+0x21C` bit 0x800) | em pé, parado |
| 4 | 0 quase sempre | 0x73..0x82 | mirando e atirando |
| 5, 6, 7, 8 | variada | 0x10..0x24 | soco, entrar e sair de carro, arremessado |
| 10, 12, 13, 14 | 0 | 0x48, 0x50, 0x51.. | caído |
| 19, 20 | 0 | 0x9C, 0x9D | morto |

O estado 3 nunca apareceu. O portão (`k_ped_gate`) fica com os estados 0, 1
e 2; o 4 fica de fora por ser a pose de tiro, que o parado do GTA III
desenharia errado.

**A chave.** A cor da roupa separa os tipos:
- civis usam o conjunto 0 e as cores 15, 17..21 e 31..51;
- o jogador, o conjunto 1 e a cor 25, armado ou não;
- membros de gangue, o conjunto 1 e a cor da gangue (ste: 5, 7 e 8; a cor 8
  dirigia um Z-Type, o carro da Zaibatsu);
- policiais, o conjunto 2 e a cor 0.

As gangues do nível são 10 registros de 0x144 bytes em `[0x5EB898]`
(`sub_0045AE60`), com a cor no byte +0x101 (lido para a pessoa em
0x0043DCF0 e 0x004407D9); um registro sem uso fica com 1. Cores das
gangues: wil 13, 8 e 11; ste 5, 7, 8, 22 e 0; bil 9, 8, 10 e 6. A 8 está nas
três cidades: a Zaibatsu. Nenhum civil usou cor de gangue nem a 0. Ressalva:
o registro 4 de ste tem a cor 0, a da polícia; seus membros não apareceram,
e o conjunto (1 contra 2) os separaria. SWAT, FBI e exército não foram
alcançados. O construtor `sub_00435720` não recebe tipo: só `this`, termina
num `ret` simples (0x00435B7D).

O `ped+0x26C` não é a arma: 0 é o corpo dos civis, 1 o do jogador e dos
membros de gangue, 2 o da polícia. A arma aparece nos quadros (0x25.., 0x2D..,
0x8B), com o bit 0x800.

**A escala.** A escala de encaixe dos carros do GTA III (a escala uniforme de
`g3c_fit`, blocos por unidade do GTA III), uma vez por modelo, em 31 modelos
vistos em wil, ste e bil: de 0,139 (yankee) a 0,268 (mule), média 0,190,
mediana 0,1888 (mafia). É o `V3D_PED_BLOCKS_PER_UNIT`; na Tarefa 3 ainda não era usado (hoje é: a escala do modelo, ver a seção de 11 de dezembro abaixo).

**Repetição:** o trajeto armado de wil (tiros na rua, policiais, morte e
renascimento), 1578 ticks, três vezes: 3D desligado contra 3D ligado, e
contra 3D ligado com `GTA2_3D_CHECK=peds`: 0 ticks diferentes nos dois
casos. (`work/peds/`: evidência local, não versionada.)

## Vista 3D com pessoas do GTA III: medido, sustentado e escrito (11 de dezembro de 2026)

**O que o código lê hoje** (corrige a seção da Tarefa 3, acima, no que ela
diz de leituras conferidas e da escala). Em `ped_read`, só o bloco do ped
(`ped+0x168..+0x26F`, que traz a posição, o conjunto e o remap) é lido com
`guest_read`, uma leitura conferida por pessoa. O `owner = [sprite+8]`, o
`ped = [owner+0x7C]` e o `anim_state = [owner+0x6C]` são `MEM32` sem
conferência: são as leituras que o próprio jogo faz neste sprite
(`sub_004BE060` pega o ped em `owner+0x7C`; `sub_00497DF0` lê o estado em
`owner+0x6C` a cada tick), e o `target_note` já as fazia assim. O estado é
limitado a 0..21 antes de ser usado e um ped que não pôde ser lido vira
sprite, contado em "not read". A escala `V3D_PED_BLOCKS_PER_UNIT` (0,1888)
é usada: é a escala do modelo e da passada do clipe. Nada é escrito no
guest.

**A cabeça.** A pessoa desenhada como modelo toma o rumo do próprio ângulo do
sprite (o `s->heading` que `sub_004BE060` fixa depois de `gta2_fps_sprite`,
misturado pelo `--fps` como a posição) e não mais o de `[ped+0x168]+0x40`:
é o mesmo valor nos ticks (100% de 12133 desenhos na medição da tarefa
anterior), na mesma convenção (`v3d_heading_of_ang16`), mantém posição e giro
no mesmo relógio (suave a 120) e tira uma leitura do guest por pessoa. A
leitura de `+0x40` fica só sob `GTA2_3D_CHECK=peds`, para a linha de rumo.
Conferido a `--fps 120` (wil, caminhada): o movimento fica a -0,1 grau do
rumo do tick (média circular; 96% dentro de 30 graus, 7924 movimentos) e o
ângulo do sprite fica a 1,33 grau em média do rumo do tick, igual em 74% de
9495 desenhos: a pessoa que gira fica atrás por no máximo um tick, como a
posição. Repetições depois da mudança: caminhada (1037 ticks) e corrida
(1483), 3D desligado contra 3D ligado com pessoas `gta3` e com `sprites`,
F9 seis vezes e "3D people" alternado duas vezes: 0 ticks diferentes nas
quatro.

**Medido** (`work/p7/fps.sh`, evidência local, não versionada; execuções
únicas, `--3d`, sem som, `cars3d=gta3`, `--fps 120`, linhas `[fps]`; wil
é a direção do `classic-driving` e "wil a pé" uma caminhada por relógio;
ste e bil, a caminhada do `city-*`): quadros por segundo, média (janela de
5 s mais baixa), `peds3d=gta3` contra `sprites`, e modelos por quadro:

| Cidade | Resolução | gta3 | sprites | Modelos |
|---|---|---|---|---|
| wil, direção | 1080p | 115,4 (108,4) | 115,3 (108,6) | 13,1 |
| wil, direção | 4K | 101,0 (74,4) | 107,2 (88,2) | 11,8 |
| wil, a pé | 1080p | 120,1 (120,0) | 120,0 (120,0) | 5,3 |
| wil, a pé | 4K | 119,9 (119,4) | 118,0 (106,8) | 5,4 |
| ste | 1080p | 119,8 (119,0) | 120,0 (119,2) | 24,3 |
| ste | 4K | 108,4 (76,8) | 103,7 (58,6) | 24,3 |
| bil | 1080p | 120,0 (120,0) | 120,0 (120,0) | 25,8 |
| bil | 4K | 106,4 (89,2) | 113,6 (100,2) | 25,9 |

Os ticks ficaram em 30,2-30,4 sempre. A 1080p os modelos não custam nada
visível (de 5 a 26 por quadro). A 4K as execuções únicas diferiram nos dois
sentidos (a primeira janela de cada execução carrega o nível e em ste fica em
77 contra 59; em wil e bil os modelos ficaram 6 a 7 quadros abaixo dos
sprites). Por isso wil (direção) e bil foram repetidos a 4K, `--fps 120`,
três execuções por opção, alternando a ordem, sem a primeira janela
(`work/p8/fps4k.sh`; média e, entre parênteses, a janela mais baixa):

| Cidade | gta3, execuções 1 / 2 / 3 | sprites, execuções 1 / 2 / 3 |
|---|---|---|
| wil, direção | 113,5 (105,2) / 113,7 (105,8) / 113,7 (105,6) | 113,2 (104,6) / 113,7 (105,2) / 113,6 (105,8) |
| bil | 118,8 (118,6) / 118,8 (118,2) / 118,7 (118,0) | 118,6 (117,8) / 118,7 (118,2) / 118,6 (118,0) |

As médias diferem em 0,3 quadro por segundo ou menos, os bonecos nunca abaixo dos sprites, e as
janelas mais baixas em 1 ou menos: a diferença entre opções não passa da
variação entre execuções da mesma opção. Os 6 a 7 quadros das execuções
únicas não se repetiram (foram tomadas com outra sessão usando a máquina, a
causa provável, não isolada). Então os modelos não custam nada mensurável a
4K nesses dois casos, e a volta ao sprite das pessoas distantes (decisão 11 do
desenho) não foi preciso aplicar. Não se tirou perfil: onde o custo cairia
(CPU ou GPU) não se sabe. Não se mediu a 60 quadros nem a 1440p.

**Correções da revisão final.** (1) A frente do boneco passou a ter teste
como a dos carros: a matriz do modelo para o mundo saiu do `.m` para
`g3p_world_matrix` (C puro) e o `test_heading` fixa que a frente (+Y do
modelo) cai no norte com rumo 0 e no leste com rumo pi/2, que a direita (+X)
não troca de lado (o mesmo espelho de `v3d_car_matrix`: o mapa tem y para
baixo) e que o desvio dos pés vai em z. (2) Um clipe que chega no meio de
uma transição (parado, andar na primeira medida e correr dois ticks depois,
a transição de 0,15 s) fazia a pessoa voltar de golpe para o parado por cerca
de 0,1 s. Agora a pose na tela (clipe atual e clipe saindo, cada um com o seu
peso) vira a pose velha e sai inteira, e o clipe novo começa com peso 0:
`prev2_clip` guarda um segundo clipe da pose velha e `g3p_pose_slot` a mistura;
com um quarto clipe ainda em transição cai o mais leve dos três
(`test_third_clip_continuous`: o ângulo mostrado não muda no instante da troca).

**Fôlego** (`work/p7/soak-on/`: evidência local, não versionada). 30 minutos
a 1080p e `--fps 120`, 3D ligado, `cars3d=gta3` e `peds3d=gta3`, sem som,
jogo por script; wil e, pelo menu (sair, menu principal, Start Play in
Area), troca para bil aos 1040 s. A troca foi confirmada (`[3d] map: rebuilt
for data\bil.gmp`; as leituras dos minutos 20 a 30 dizem bil), a câmera
encaixou no primeiro quadro e em oito saltos do jogador (a troca incluída), e nada travou. `leaks` a
cada 5 minutos: 418 vazamentos, 20016 bytes nas seis leituras (minutos 5,
10, 15, 20, 25 e 30; as repetições da Tarefa 6 leram 419: são execuções
diferentes), 17 raízes (3 delas o XPC do sistema), nenhuma linha com
o jogo ou a vista 3D; pegada 868, 1023, 1010, 854, 873 e 730 MB, sem
crescer: o pico foi no minuto 10 (1023 MB) e depois desceu; não foi
investigado (o fôlego só com carros leu 836 a 882 MB). Os modelos apareceram nas duas cidades (de 1 a 26 por quadro).

**Limites do primeiro estágio, como escritos em docs/macos.md:**
- só os estados 0, 1 e 2 (parado, andando, correndo) são modelos; os outros
  ficam sprite. O estado 4 (mirando e atirando) também: **o jogador vira
  sprite enquanto atira**; soco, entrar e sair de carro, arremessado, caído e
  morto também;
- sem motoristas (pessoa em carro e pessoa escondida não são desenhadas como
  modelo);
- sem arma na mão: o armado anda, corre e fica parado com os clipes sem arma;
- a caminhada do GTA 2 (0,47 bloco por segundo) é 1,9 vez a do clipe de
  caminhada do GTA III: toca a cerca de 1,9 vez a taxa, e parece apressada;
  passado o limite de 2 vezes na taxa há um pequeno deslize;
- a pessoa sem par na tabela fica sprite: SWAT, FBI e exército nunca foram
  alcançados (sem chave) e o registro 4 de gangue de ste (remap 0, conjunto
  1) não tem par; a chave é o remap com o conjunto (`remap@conjunto`) e as
  gangues são escolhidas pela cor da roupa, com o visual do GTA III
  escolhido a olho, não sabido (`config/gta2-gta3-peds.txt`);
- conferido a olho: wil (capturas da tarefa 6: o jogador, civis e policiais
  em pé, com os pés no chão e do tamanho do GTA III ao lado de um carro do
  GTA III); ste e bil (capturas únicas a 1280x720, caminhada por relógio: o jogador e civis em pé na calçada, a gangue de ste de camisa vermelha, civis de bil andando; em ste 25 a 27 modelos e 2 sprites por quadro, os caídos e mortos). Os ciclos de andar e correr foram julgados só em imagens paradas;
- a pasta convertida (`gta3-peds`, 79 modelos, 22 clipes, 77 texturas, 5,1 MB)
  é a arte do GTA III e nunca deve ser distribuída; o conversor foi testado
  só com a imagem Xbox do dono do projeto.

## Vista 3D com fogo do GTA III: medido, sustentado e escrito (2026-12-11)

**O que foi feito.** Com o cache v2 do conversor (`tools/gta3_xbox_cars.py
convert` de novo, 52 carros, 7 rodas, 220 texturas, 18 MB), a vista 3D
desenha o que o jogo faz com um carro e as partículas do GTA 2 com arte do
GTA III, só lendo o estado do jogo (dano em car+0x74, estágio em +0x8C,
contagem da carcaça em +0xA9) e sem mudar a lógica. A opção é `[game]
fx3d=gta3|sprites` (padrão `gta3`) e o item "3D effects" do F10.
- **Amassados:** estágios 3 e 4 e carcaça usam as peças `_dam` do modelo;
  o estado é lido a cada quadro, nunca guardado.
- **Carbonizado:** carcaça desde o instante da explosão (dano 0x7D01):
  pintura quase preta (12/255), texturas e materiais sem textura a 0,22,
  pré-luz a 0,5 (ambiente e sol iguais), sem mapa de ambiente; as rodas junto. As carcaças que o jogo
  coloca (chaves 72 a 81, marcadas `burnt` na tabela) são sempre carbonizadas
  e amassadas, nunca soltam fogo do motor e usam carros civis do GTA III
  escolhidos pela forma (o limite de no máximo duas vezes não vale para elas).
- **Fumaça e fogo do motor** saem do ponto do motor (o capô; um ponto
  calculado da caixa do modelo pelo conversor, que não achou pontos de motor
  nos modelos), numa taxa fixa ajustada a olho, cada
  partícula nascida na hora devida entre dois quadros. Uma carcaça só queima
  depois da contagem de 50 ticks do GTA 2 (car+0xA9).
- **Partículas do GTA 2 com arte do GTA III:** fumaça (0x60..0x6E), fogo
  (0x93..0xA2), explosões e chamas de pessoa viram quadriláteros virados para
  a câmera. Uma explosão do GTA III por sprite de anel do GTA 2, mais bolas de
  fogo do GTA III para os sprites de bola de fogo (sem "quartos": o log de
  execução mostrou um anel por explosão); os tamanhos seguem os cantos do
  próprio sprite do jogo (o anel cresce de 1 a 4,7 blocos), não os pixels da
  imagem. Com mais de cinco quadriláteros de explosão num bloco, o alfa é
  dividido pela contagem (o GTA 2 mantém cerca de 25 bolas de fogo no mesmo
  lugar, que somadas davam uma coluna branca).
- **Cache v1:** sem amassados, partículas como sprites do jogo, e uma linha
  no log pedindo para rodar o conversor de novo (v2).

**Repetições** (`tools/compare_gta2_replay.py`, 3D desligado contra 3D ligado):
fogo (wil, do estágio 3 à carcaça, 115 s), caminhada (55 s, 1080p) e direção
(72 s), com `fx3d=gta3` (F9, "3D effects" e "3D cars" alternados, um F9
durante a explosão) e com `fx3d=sprites`: 0 ticks diferentes nas seis (1661,
1037 e 1483 ticks em comum com gta3; 1712, 1037 e 1483 com sprites). Com
`fx3d=sprites` e carros como caixas, quatro quadros do fogo ficam idênticos,
pixel a pixel, aos do binário de antes (`identical: true`). `leaks` no
fogo, a 110 s e 130 s: 419 vazamentos, 20048 bytes, nos dois modos, igual ao
que vem com a opção desligada.

**Medido.** O mesmo trajeto de fogo (wil, tiro de pistola num carro parado:
estágio 3, estágio 4, a explosão perto do tick 1330, a carcaça queimando
depois), `--fps 120`, tabela de 83 chaves e cache v2 desta sessão, carros
`gta3`, sem som, duas execuções de 115 s para cada combinação, linhas `[fps]`
(`work/f6/fps.sh`). Quadros por segundo na janela de 5 s que contém a
explosão, `fx3d=gta3` contra `fx3d=sprites`: a 1080p, 119,6 e 119,2 contra
119,4 e 119,4 (média da execução 117,0 e 117,5 contra 117,0 e 117,6; janelas
mais baixas 108,2 e 108,2 contra 108,0 e 108,4, as mesmas nos dois modos,
entre os ticks 650 e 960, antes do primeiro tiro); a 4K, 70,2 e 63,8 contra
62,0 e 64,4 (médias 83,3 e 86,9 contra 87,5 e 84,0; mais baixas 50,0 e 52,6
contra 52,2 e 51,0). Os ticks ficaram em 30,2 a 30,8. A 4K as janelas antes
da explosão, sem fogo nenhum, já rodavam a 50-53 em ambos os modos, e a
da explosão ficou acima (62-70): `gta3` e `sprites` ficam dentro da diferença
entre duas execuções do mesmo modo; a 4K a 120 continua abaixo de 120,
como antes. Os efeitos não custaram nada medido.

**Fôlego.** 30 minutos a 1080p e `--fps 120`, 3D ligado, `cars3d=gta3` e
`fx3d=gta3`, cache v2, tabela de 83 chaves, sem som, jogo por script
(`work/f6/soak.sh`): wil com o trajeto de fogo, depois salvas de foguete por
tick, e aos 1040 s a troca de cidade pelo menu (sair, tela de resultados,
menu principal, Play, Start Play in Area) para bil, confirmada por `[3d] map:
rebuilt for data\bil.gmp` e pelas leituras dos minutos 20 a 30. O jogador foi
preso duas vezes (a câmera encaixou em cada renascimento) e nada travou.
`leaks` a cada 5 minutos: 419 vazamentos, 20048 bytes nas seis leituras,
nenhuma linha com o jogo ou a vista 3D; pegada 846, 848, 680, 875, 856 e
821 MB, sem crescer. **Ressalva:** o fôlego viu uma só explosão de carro (a do
trajeto, com a carcaça queimando e o fogo do motor: 11 de 343 janelas de 5 s
desenharam fogo do GTA III, 6 fumaça, 1 uma explosão com anel). A troca de
nível não zera o tick do mundo, então o script por tick não se repete
reiniciando o nível, e as salvas de foguete depois do trajeto não
explodiram (o jogador ficou sem armas depois da prisão). As explosões
repetidas ficaram cobertas fora desta execução: o trajeto de fogo em processo
novo oito vezes para a taxa acima e os `leaks` das repetições anteriores (419
a 110 s e 130 s, ligado e desligado).

**Limites, como escritos em docs/macos.md:** a chama de uma pessoa
queimando é uma só chama estreita e alta do GTA III (o sprite de chama do
jogo é estreito), não várias chamas pequenas no corpo; o carbonizado é
literal (quase preto, pouco detalhe de textura); nenhuma carcaça colocada
pelo jogo (chaves 72 a 81) apareceu nas execuções de teste, então essas dez
estão conferidas pela tabela e pelos testes de unidade, não vistas em jogo;
os tamanhos, alfas e velocidades da fumaça e do fogo foram ajustados a olho
contra as capturas (`src/macos/gta2_fx3d.h`), sem referência do GTA III ao
lado. (`work/f6/`, evidência local, não versionada.)

## Vista 3D com objetos do GTA III: a mobília do mapa, lida e registrada (11 de dezembro de 2026)

**O estilo carregado.** `v3d_style_name()` (`src/macos/gta2_view3d.m`) devolve
"wil", "ste" ou "bil" pelo arquivo de estilo que o jogo abriu, não por um
hash. O objeto do frontend em 0x5EC070 guarda três caminhos de 256 bytes:
+0 o mapa, +0x100 o estilo, +0x200 o script (`sub_0045E410`,
`sub_0045E430`, `sub_0045E450` os copiam; `sub_0045E4F0` devolve +0x100).
A carga do nível pega o estilo dali: 0x0045B4A4 chama `sub_0045E4F0` e
0x0045B4B0 passa o caminho a `sub_004C0820` com ecx = [0x670684]. Uma
leitura conferida (`guest_read`); qualquer outro estilo dá NULL.

**`GTA2_3D_CHECK=props`.** Só lê, e só com a variável:
- uma vez por nível, na reconstrução do mapa: o estilo, o caminho, e as
  tampas flutuantes por ladrilho (bloco acima do chão da coluna, quatro
  lados 0, com tampa, rampa 0, tipo de chão 0);
- a cada 1 s, cada sprite de tipo 4 ou 5 desenhado: `obj = [spr+8]`, o
  modelo `[obj+0x18]`, `[obj+0x0C]` (a animação: byte +7 o quadro, +6 os
  ticks no quadro, palavra +4 as voltas que faltam), `[info+0x24]` igual ao
  modelo, `[obj+4]` igual ao sprite, o quadro `[spr+0x22]`, o lugar e a
  direção. O tipo 8 (partícula) nunca é lido como objeto;
- na hora, cada troca de modelo de um objeto desenhado, e cada troca de
  quadro de um objeto de mapa (tipo 5).

**Medido** (`work/o3/`, evidência local, não versionada; wil, ste e bil com
a vista 3D). O estilo saiu `data\wil.sty`, `data\ste.sty`, `data\bil.sty`; as
tampas flutuantes lidas da memória (2465, 5700, 4205) e a lista por ladrilho
batem com a contagem feita no arquivo `.gmp`. Nenhuma leitura de objeto
falhou nem divergiu.

**O que as imagens dos ladrilhos mostram (corrige o plano).**
- Os ladrilhos que o plano tinha como postes de ste (55, 891, 892) e de bil
  (830, 886) são fios aéreos, não postes.
- Os postes de ste e bil são ste 96 e 98 e bil 576, 578 e 895. wil tem um
  terceiro, 750 (luminária de braço em poste alto no canteiro central),
  além de 203 e 737.
- wil 203 e 737 são luminárias de parede: o braço sai da borda de cima do
  ladrilho e entra na parede de um prédio (818 de 820 e 301 de 301). O par
  espelhado de 203 é uma luminária só: a carcaça atravessa a borda comum.
- Nenhum lado "flat" embaixo de um ladrilho de poste é o poste do GTA 2:
  o 194 de wil é uma grade (sob 7 de 820); o 832 de bil e o 990 e o 112 de
  ste ficam sob fios (tábuas, uma moldura, uma treliça). O poste do GTA 2
  existe, como dois lados flat em X, mas na coluna vizinha, do outro lado da
  borda em que o braço termina: wil 757, ste 97, bil 577. Em ste e bil um
  poste desses carrega uma luminária de cada lado; o resto das 96 de ste
  pendura de pórticos de placa sobre a rua.
- As copas: uma por cidade, wil 856, ste 526, bil 219.

**O semáforo.** Não é ladrilho nem ladrilho animado (as animações do ANIM
são janelas, placas e pisca-piscas). É um par de objetos de código, criado
por `sub_004C3C70` nos cruzamentos: o tipo 0xAA (170, a caixa, quadro 548) e
o 0xFF (255, a barra de luz, quadros 549, 550, 551: vermelho, verde,
amarelo), por `sub_004852E0` em 0x004C3D61/0x004C3DE2 e mais três vezes. A
cor é posta pelo código, não pela animação do objeto. Visto em jogo em wil
em (144, 148), (141, 152) e (147, 152), e em ste e bil.

**O cone.** Conferido em jogo em ste, nos cones do MOBJ em (50..52; 145,81). Andando
até eles pelo caminho lido em `ste.gmp`, o jogador derruba o cone em
51,047: o modelo vai de 3 para 155 no tick 1490 (quadro do sprite 29) e de
155 para 53 no tick 1506 (quadro 31, deitado), no mesmo objeto, depois de
deslizar 1,16 bloco. Numa segunda execução, com o código de nome GODOFGTA e
tiros, os quatro cones fizeram 3 → 155 → 53, e um cone deitado atingido de
novo fez 53 → 155 → 53. O estado 155 durou de 10 a 38 ticks. Nenhuma
leitura falhou ou divergiu.

**Não há fração de queda num campo.** Em 155 o quadro da animação
(`[[obj+0x0C]+7]`) gira 0, 1, 2, um por tick, com a palavra de voltas `+4` em
0xFFFF, então `sub_00485FD0` nunca encerra a queda por ali. Quem troca 155
por 53 é o passo de movimento `sub_00487A30`, quando a palavra
`[[obj+0x10]+0x28]` chega a 0 (0x00487B49..0x00487BAA); essa contagem pula
alguns ticks, e por isso a duração varia. O quadro do sprite diz o estado (28
em pé, 29..31 tombando, 31 deitado), não quanto falta.

Os pontos de lâmpada e de poste de cada ladrilho, com as imagens, estão
nas notas da tarefa (`.superpowers/sdd/2026-12-11-gta2-3d-props-gta3/task-3-findings.md`,
fora do repositório versionado).

## Vista 3D com objetos do GTA III: as árvores, etapa 2 (11 de dezembro de 2026)

**A copa do GTA 2.** wil 856, ste 526 e bil 219 são o mesmo desenho: um
quarto de uma copa de galhos sem folhas vista de cima, com o centro no canto
de baixo à direita do ladrilho. Quatro ladrilhos girados e espelhados em
volta de um canto comum fazem uma árvore do GTA 2, de 1,75 bloco de
diâmetro (galhos até 0,87 bloco do centro). No mapa, as copas são quase
todas inteiras: wil 72 árvores de 4 ladrilhos (288 ladrilhos), ste 358 de
364 (1449 ladrilhos), bil 119 (476 ladrilhos), todas um nível acima do chão.

**As árvores escolhidas.** As linhas `patch` da tabela
(`config/gta2-gta3-props.txt`) usam, sorteadas por copa, as árvores de
folha larga do GTA III do mesmo tamanho: `veg_tree1` (copa de 1,56 × 1,48
bloco, 2,37 de altura), `veg_treea3` (1,61 × 1,44; 2,45), `veg_treenew08`
(1,44 × 1,55; 2,36) e `veg_treenew16` (1,43 × 1,55; 1,85). Ficaram de fora
as maiores (`veg_tree3`, `veg_treeb1`, `veg_treea1`, de 2,2 a 4,3 blocos:
entrariam na árvore vizinha, a 2 blocos), as pequenas (até 1,3 bloco) e as
coníferas (`pinetree_wide`, `pinetree_narrow`, `vegclubtree02`,
`vegpathtree`), porque a copa do GTA 2 é de folha larga. As imagens estão em
`work/o8/` (evidência local, não versionada).

**Uma árvore por copa (decisão do dono, 2026-12-11, trocou a grade
fixa).** O espelho e o giro da face levam o centro do desenho (o canto u 1,
v 1 do ladrilho) a um dos quatro cantos do bloco: o canto da copa daquele
ladrilho. Uma copa é um canto de bloco que pelo menos 2 ladrilhos da mancha
têm como canto da copa. Cada copa recebe uma árvore do GTA III, com o tronco
nesse canto, no chão do bloco a sudeste dele (`src/macos/gta2_props3d.c`,
`crown_corner` e `patch_trees`). Um ladrilho cujo canto nenhum outro
ladrilho da mancha divide é solto: a mancha fica toda como ladrilho
(decisão 12), contada à parte no log ("patch with a tile in no crown"). Nos
mapas reais não há ladrilho solto: as copas têm 4 ladrilhos (em ste, 5 de 3
e 1 de 2).

A grade fixa de antes (uma árvore por célula 2×2 de x e y pares com pelo
menos 2 ladrilhos) foi medida e descartada. O centro de uma árvore do GTA 2
é um canto de bloco qualquer, e só cerca de um quarto deles caía no centro
de uma célula (wil 21 de 72, ste 85 de 364, bil 23 de 119). As árvores
ficavam até um bloco fora das copas, eram mais que as do GTA 2 (wil 90, ste
443, bil 152), e 59 manchas ficavam ladrilho por não ter célula com 2
ladrilhos.

**A colocação no mapa real** (a pasta de objetos convertida do disco do dono,
a tabela versionada, o código de colocação de `gta2_props3d.c`, sem rodar o
jogo):

| cidade | ladrilhos | manchas | árvores | manchas trocadas | recusadas (pé) | com ladrilho solto |
|---|---|---|---|---|---|---|
| wil | 288 | 59 | 72 | 59 | 0 | 0 |
| ste | 1449 | 203 | 364 | 203 | 0 | 0 |
| bil | 476 | 82 | 119 | 82 | 0 | 0 |

Toda copa ganhou a sua árvore e todo ladrilho de copa saiu da malha.

## Vista 3D com as sombras do GTA III: medido e escrito (2026-12-11)

**O que mudou.** Com "3D effects" em `gta3` (`[game] fx3d=gta3`), cada carro
desenhado com modelo do GTA III ganha a mancha macia `shad_car` do próprio
GTA III embaixo, e cada pessoa desenhada com modelo ganha `shad_ped` reta
embaixo dos pés. Sai o retângulo preto duro (alfa 0,35 sobre a pegada do
sprite do GTA 2, mais 0,08 bloco) que a vista 3D desenhava embaixo de todo
carro desde as caixas do modo A. **A pasta de carros precisa ser convertida
de novo:** `tools/gta3_xbox_cars.py convert` agora grava também `shad_car` e
`shad_ped` (de `models/particle.txd`, pelo nome; o formato não muda). Uma
pasta antiga não tem as duas: o jogo escreve uma vez `[3d] cars: convert
again for GTA III shadows` e o retângulo de hoje fica. O resumo do conversor
diz `shadows: shad_car, shad_ped from particle.txd`, ou qual das duas falta no
`particle.txd` do disco; nesse caso converter de novo não adianta, e a linha
do jogo avisa isso.

**No chão.** O retângulo da sombra é cortado nas linhas dos blocos do mapa, e
cada pedaço fica no chão do seu próprio bloco (`v3d_ground_z`) mais 0,01. O
chão de um bloco é um plano (plano ou rampa dos códigos 1 a 44), então a
sombra inteira fica no chão, não só os cantos: no alto e no pé de uma rampa
ela dobra junto com o chão, sem afundar nem flutuar, e num degrau entre dois
níveis ela também faz o degrau. Um pedaço sobre um bloco sem chão até dois
níveis abaixo fica de fora sozinho; o resto da sombra fica. O meio-fio do
GTA 2 é desenho de tile, não altura: não há o que seguir ali. (Antes, uma
sombra só, um plano pelos quatro cantos, afundava cerca de 0,25 bloco no alto
de uma rampa de 45 graus e flutuava o mesmo no pé.)

**Como foi medido.**
- A margem do carro: em `shad_car` (32x32) o alfa é pelo menos metade do pico
  de 1 a 29 de 32 na largura e de 1 a 28 na altura, 0,89 do quadrado. O
  quadrado é o meio-tamanho do corpo (caixa do modelo vezes a escala do
  ajuste) sobre 0,89, mais 0,04 bloco da borda macia: `V3D_SHADOW_CAR_MARGIN`
  0,07 bloco. Um recorte 6x de uma van mostrou a borda 1 a 2 pixels além do
  corpo, sem degrau duro; o valor ficou.
- A pessoa: os 79 modelos têm 0,73 unidade do GTA III de largura na mediana
  (pose de bind, braços abertos), 0,138 bloco a 0,1888 bloco por unidade;
  em `shad_ped` o alfa é pelo menos metade do pico em 0,7 do quadrado:
  0,138 / 0,7 = 0,197, `V3D_SHADOW_PED` 0,20 bloco.
- Força: 150/255 (o `Shdw` do meio-dia do `timecyc.dat`) vezes o alfa da
  textura, vezes o fade do sprite, vezes a névoa da vista 3D.

**Sustentado.**
- Repetições: caminhada (1037 ticks), direção (1483) e fogo (1661 e 1712)
  com 0 ticks diferentes do 3D desligado, em `gta3` (com F9, "3D effects" e
  "3D cars" alternados) e em `sprites`.
- `leaks`: 419 vazamentos, 20048 bytes, igual ao programa instalado sem as
  sombras.
- Pasta antiga (`fire-v2-cache`): o retângulo fica e a linha aparece uma vez.
- "3D effects" desligado e ligado no meio do jogo: com `sprites` só o
  retângulo (e nenhuma sombra de pessoa), com `gta3` só a mancha; nunca as
  duas juntas (capturas em `work/s1/toggle/`).
- Conferido de novo no build final (sombra cortada nas linhas dos blocos):
  caminhada 1037, direção 1483 e fogo 1661 ticks, 0 diferentes, nas duas
  opções; `leaks` 419 / 20048 nele e no programa instalado sem sombras;
  "3D effects" desligado e ligado com a van na rampa: só o retângulo, depois
  só a mancha (`work/s1/fix/toggle/`); a pasta antiga na mesma rampa: o
  retângulo e a linha uma vez (`work/s1/fix/old-cache/`).
- Rampa: uma van subindo a rampa de 2 blocos de wil em (177-178, 137-138),
  do pé (x 177) por cima do alto (x 179) até o patamar na altura 3; a sombra
  segue os degraus e passa inteira do alto da rampa para o patamar, sem corte
  (`work/s1/fix/ramp/`). Testes de unidade: alto e pé de rampa de 45 graus e
  de 2 blocos, sombras giradas sobre quatro blocos e um degrau, com cada
  canto, meio de lado e centro de cada triângulo no chão mais 0,01. Contra o
  comportamento antigo (um plano pelos quatro cantos) o mesmo teste falha em
  86 verificações.
- Taxa só das sombras, `--fps 120`, média (janela mais baixa de 5 s), um só
  programa com `cars3d`, `peds3d` e `fx3d` em `gta3` nas duas colunas (o fogo
  e a fumaça do GTA III nas duas): a pasta de carros com `shad_car` e
  `shad_ped` (sombras) contra uma cópia com os dois nomes trocados (o
  retângulo, o caminho de uma pasta antiga; o log confirmou uma vez por
  execução). Três execuções por opção alternando a ordem, primeira janela
  descartada (`work/s1/fix/fps-shadows.sh`):

  | Cidade | Resolução | sombras | retângulo | GPU ms por flip, médias |
  |---|---|---|---|---|
  | wil, direção | 1080p | 115,0 (107,0) / 115,0 (107,0) / 114,8 (107,4) | 115,2 (107,8) / 115,0 (107,6) / 114,8 (107,4) | 1,72 / 1,97 |
  | wil, direção | 4K | 110,3 (104,2) / 113,0 (104,4) / 113,3 (104,8) | 102,6 (64,4) / 110,7 (104,6) / 113,2 (104,6) | 3,17 / 3,38 |
  | ste | 1080p | 119,7 (119,0) / 119,4 (118,4) / 104,8 (94,6) | 119,6 (118,6) / 119,6 (118,6) / 119,3 (118,6) | 2,15 / 1,99 |
  | ste | 4K | 100,0 (82,8) / 113,7 (108,2) / 100,5 (82,8) | 89,3 (73,8) / 109,5 (82,8) / 101,2 (61,4) | 2,92 / 3,17 |

  Sete dos doze pares ficam a 0,7 quadro por segundo um do outro, quatro dão
  mais com as sombras (2,3 a 10,7) e um dá menos (ste 1080p, execução 3, 14,5
  a menos, por uma janela em 94). O tempo de GPU por flip é menor com as
  sombras em três das quatro linhas e maior em uma, tudo dentro da variação
  das execuções. Não aparece custo das sombras nesta medição; um custo de
  poucos quadros por segundo a 4K em ste, onde as execuções de uma mesma
  opção variam 14 a 20, não pode ser descartado. Máquina compartilhada, tão
  ocupada quanto na primeira tabela: carga média 2,7 a 4,5 no início das
  execuções, contra cerca de 3,5 lá; o slot da máquina deixou de fora outros builds e jogos, mas
  outros apps (um processo do sistema a cerca de 70% de um núcleo, o window
  server, um navegador, o editor) usavam CPU; a direção de wil a 1080p deu
  115, como em sessões anteriores. Não medido com a máquina ociosa, a 60 fps
  nem a 1440p.
- A primeira medição (`work/s1/fps.sh`, antes das correções, carga média
  cerca de 3,5) comparou `fx3d=gta3` com `fx3d=sprites`. Isso liga e desliga
  todo o "3D effects" (fumaça, fogo e explosões do GTA III também), não só as
  sombras, então as diferenças dela não podem ser postas nas sombras:

  | Cidade | Resolução | gta3 | sprites | GPU ms por flip, médias |
  |---|---|---|---|---|
  | wil, direção | 1080p | 94,8 (69,8) / 87,2 (76,6) / 90,7 (82,6) | 104,4 (80,2) / 93,4 (79,6) / 108,9 (89,8) | 1,85 / 1,76 |
  | wil, direção | 4K | 78,6 (62,8) / 83,2 (64,6) / 93,6 (85,8) | 86,2 (64,8) / 101,5 (88,2) / 94,9 (88,4) | 3,35 / 3,37 |
  | ste | 1080p | 109,7 (106,6) / 112,9 (93,6) / 116,5 (106,8) | 102,8 (78,2) / 113,1 (94,8) / 103,2 (80,6) | 1,98 / 2,06 |
  | ste | 4K | 93,0 (73,2) / 103,0 (80,8) / 90,8 (66,8) | 82,6 (72,2) / 117,8 (116,4) / 77,0 (73,4) | 3,14 / 3,28 |

  Em wil os sprites deram mais nos seis pares (1,3 a 18,3 a mais), 11,3
  quadros por segundo a mais nas médias a 1080p (90,9 contra 102,2) e 9,1 a
  4K (85,1 contra 94,2), e toda janela mais baixa a 1080p foi menor com
  `gta3`; em ste `gta3` deu mais em quatro dos seis pares. O tempo de GPU por
  flip foi igual dentro do ruído, então a diferença de wil, se não for ruído,
  foi de CPU ou de ritmo dos quadros. A tabela só das sombras, acima, não
  mostra essa diferença.

**Limites, como escritos em docs/macos.md:** sem sombra de prédios; sem
deslocamento por sol (a sombra fica reta embaixo, o GTA 2 não tem sol e a do
GTA III inclina para longe do dele); força fixa do meio-dia (sem noite nem
tempo, o GTA 2 não tem relógio); nada para objetos de rua, postes ou peças
voando; uma pessoa jogada ou caindo só tem sombra enquanto é modelo; a
sombra de uma pessoa é fraca no asfalto escuro (pico de alfa 196 de
`shad_ped` vezes 150/255, cerca de 0,45 no meio, num quadrado de 0,2 bloco:
a força do meio-dia do GTA III); carro em salto só coberto por teste de
unidade, sem captura (nenhum foi alcançado); margem e tamanho da pessoa
ajustados a olho contra as capturas. (`work/s1/` e `work/s1/fix/`, evidência
local, não versionada.)

## Vista 3D com pessoas do GTA III, etapa 2: cada estado da pessoa, rastreado (11 de dezembro de 2026)

**O registro.** `GTA2_3D_CHECK=peds2` (`gta2_view3d.m`, `peds2_log`) escreve,
uma vez por tick do mundo, só com leituras conferidas (`guest_read`) e
tabelas estáticas, sem escrever nada no jogo: uma linha por pessoa a até 10
blocos do jogador quando algo muda (o `Char` `[ped+0x168]` com estado
`+0x6C`, quadro e contador em bytes `+0x68`/`+0x70`, a duração do quadro
`+0x71`, o carro em que entra `+0x154`, a porta `+0x24C`, o carro em que
está `+0x16C`, as flags `+0x21C`, a vida `+0x216`, `+0x238`/`+0x240`,
`+0x278`/`+0x27C`, a arma, e o lugar da pessoa no referencial do carro);
uma linha por carro dessas pessoas (as quatro portas, motorista,
passageiros, posição e rumo); quem é quem uma vez por tipo; a arma, os
pontos de procurado (`ped+0x20A`, 600 por estrela) e o nível de polícia do
jogador quando mudam. A palavra é inteira: `peds` (etapa 1) e `peds2` não
ligam uma à outra (`check_word`).

**O que se viu** (wil; carro, roubo de carro, policial tirando o jogador do
carro, cada arma, atropelamento, 10 minutos procurado; tabela completa em
`.superpowers/sdd/peds2-research/trace-findings.md`):
- todo sprite de pessoa desenhado tem `[spr+8] == [ped+0x168]` (0 exceções);
- estados: 4 soco ou arremesso (armas de fogo atiram no 2 com a flag
  0x800), 5 um pulo de 9 quadros antes de parar ou da porta, 6 entrar
  (quadros 0..4 junto com a porta, 9..12 o puxão num roubo), 7 sair, 8
  arremessado do carro, 9 o policial puxando o motorista, 10 caído, 12
  tropeço ou mergulho (e queimando), 13 de bruços vivo, 15 e 16 caindo de
  frente e de costas, 18 transitório, 19 e 20 mortos de bruços e de costas,
  21 morto queimado; 3, 11 e 17 não apareceram;
- morto é `+0x278 == 9` com vida 0, não o estado: 19 e 14 também servem a
  pessoas vivas;
- a porta do motorista é a porta 0, à esquerda do carro: `+rx` do CARI é a
  esquerda e `+ry` a frente; o motorista do GTA 2 entra pelo lado LHS do
  GTA III, o do volante, sem `CAR_shuffle`;
- a porta abre em 3 ticks por quadro, fica aberta 1 tick e fecha antes de a
  pessoa sentar (entrar 26..38 ticks, sair 25); a espera de 50 ticks nunca
  aconteceu;
- no roubo a vítima é criada e arremessada no tick em que a porta chega ao
  quadro 4; o motorista do trânsito antes disso é um boneco compartilhado
  (o segundo ped do pool, o `car+0x54` de vários carros ao mesmo tempo);
- pessoa sentada tem `Char` 0 sempre;
- armas: o índice do jogador é o tipo da arma (−1 punhos, 0 pistola, 1
  metralhadora, 2 bazuca, 3 eletroarma, 4 molotov, 5 granada, 6 escopeta,
  8 lança-chamas, 9 metralhadora com silenciador, 10 pistola dupla; a 7
  não veio com `GODOFGTA`); policiais com tipo 0.

A cada 5 s do relógio, enquanto o mundo roda, uma linha `at HH:MM:SS` com
a hora local e o estado do jogador (estado, vida, carro, arma, pontos de
procurado, posição), para alinhar uma sessão ao vivo com o que o dono fez.

**Não alcançado por roteiro** (fica para uma sessão ao vivo do dono, com
`trace.sh live`: o menu normal do jogo, o teclado e o controle do dono, uma
captura a cada 2 s; o roteiro em `work/peds2/ROTEIRO-DONO.txt`): os estados 11 e 17 (eletrocutado: a eletroarma atirou e não
acertou ninguém), mais de uma estrela de procurado (o jogador morre logo e
renasce sem armas), portanto SWAT, FBI e exército, e médico e bombeiro (nenhuma
ambulância nem caminhão de bombeiros veio em 60 a 80 s).

**Repetição:** o trajeto das armas duas vezes, `GTA2_3D_CHECK=peds2` contra
sem a variável, 3D ligado: 2020 ticks em comum, 0 diferentes. `leaks` aos
100 s: 419 contra 418; o nó a mais está nos ciclos do `NSXPCConnection` do
próprio sistema, as outras linhas iguais. Com `GTA2_3D_CHECK=peds`, 641
linhas da etapa 1 e nenhuma de `peds2`. Duas execuções de 10 minutos
procurado foram até o fim sem queda. (`work/peds2/`: evidência local, não
versionada.)

## Vista 3D com trens do GTA III: o que se desenha hoje e o disco medido (11 de dezembro de 2026)

**O registro.** `GTA2_3D_CHECK=vehicles2` (`gta2_view3d_cars.m`) escreve, uma vez
por segundo, um quadro dos trens, caminhões e reboques: para cada carro desenhado
com chave em {6, 7, 54, 55, 58, 59, 60, 61, 63, 64, 65, 66}, a linha
`[3d] vehicles2 check: key K car %08X at x y z fwd fx fy len L damage D stage S ->`
o modelo, ou `box (no entry | none | missing | no GPU model | no key)`. Um reboque
(55, 65, 66) com um cavalo (63, 64) a até 2,5 blocos diz `hitch front` se a frente do
seu sprite aponta para o centro do cavalo, senão `hitch back`; um carro com o centro
sobre um 66 diz `on 66: dz` (a altura sobre a plataforma). Tudo vem do `v3d_car_t` que
o desenho já recebe; nada novo é lido do jogo e nada é escrito. Memória: um vetor
estático de 64 carros, preenchido só no quadro registrado.

**O que se desenha hoje** (wil, ste e bil, "Carros 3D" em "Modelos do GTA III",
oito execuções de 120 a 220 s): **nenhuma caixa**. A linha de 5 s disse
`boxes 0.0` em todas, e nenhuma linha `drawn as a box` apareceu. As chaves vistas
e o que as desenha: 59 → `coach`, 60 → `barracks`, 6 → `securica` (trens de ste e wil),
63 e 64 → `yankee` (cavalos em wil, ste e bil), 66 → `flatbed` (bil), 7 → `mule`.
As chaves 55, 61 e 65 (tanque, plataforma de trem, contêiner) não apareceram; a
tabela as mapeia (`linerun`, `flatbed`). O "são caixas" do pedido são, portanto, os
substitutos de formato errado, não caixas.

**Trens no jogo.** Cada peça é um carro com o próprio sprite de 2,0 blocos: o cavalo
(60) à frente, depois vagões 59 e 6. Em ste correm em dois trilhos elevados (x 120,5
para o sul e 121,5 para o norte, z 3), param na estação em y 122 a 130 e descem
rampas nas duas pontas (z 3 → 1 perto de y 113 a 118; z 3 → 2 perto de y 140 a 142).
Em wil, um trem sobe uma rampa em x 141,5 (z 1,38 → 3,0 entre y 203 e 209) e faz a
curva para leste em y 198,5, num túnel sob a rua (z 1,0).

**Engate.** Em nenhuma execução um cavalo passou a menos de 2,5 blocos de um
reboque: o único reboque visto, um 66 parado sozinho em bil (34,2; 92,0), disse
`hitch none` em todos os quadros, e os cavalos 63/64 andaram sem reboque. Que ponta
do reboque fica no engate **não foi medido**; precisa de um caminhão articulado na
tela (uma sessão ao vivo, ou um roteiro que engate um cavalo no 66 de bil). Nenhum
carro apareceu sobre um 66 (`on 66` não saiu).

**Capturas "antes"** (`work/vehicles2/before/`): o trem na estação de ste, visto da
praça; o trem saindo da estação rumo à rampa; um cavalo 63 longe, num cruzamento de bil.
Não se conseguiu: o caminhão articulado de lado e de cima (nenhum apareceu), a cegonha
com carros (o 66 estava vazio) e o trem na curva na tela (a curva de wil fica no túnel).
A câmera segue o jogador, então "de cima" só pode ser o olhar inclinado dela sobre um
veículo perto. O roteiro `work/vehicles2/route.keys` (cenário `city-ste`) passa pelos
trens e pelo cavalo 64.

**O disco** (`work/vehicles2/measure.py`, só leitura, `python3 -I`; os números com a
medida que os deu em `work/vehicles2/findings.md`):
- **`train.dff`** (20,0 × 3,06 × 3,8): sete vãos ao longo de y, as pontas (-10 a -7,4 e
  7,4 a 10), portas em -7,4 a -5,8, -0,8 a 0,8 e 5,8 a 7,4, janelas em -5,85 a -0,75 e
  0,75 a 5,85. As peças `door_lhs_hi` e `door_rhs_hi` ficam as duas no lado esquerdo
  (x -1,44 a -1,22): são as duas folhas de cada porta dupla; as portas do lado
  direito são do `chassis_hi`. O piso é a face `subfloor` em **z 1,000**; os vértices
  dele vão de 0,99999 a 1,00044 e as folhas das portas começam em 1,000435, então
  apagar acima de 1,0 leva 34 das 58 unidades² do piso: 1,0001 guarda 57,6 e tira as
  portas; 1,0005 guarda o piso todo e deixa lascas de 0,00007 das portas.
- **O período do vagão: não há**, pela definição da Task 2 (posição e UV). A
  `derive.find_period` devolve `None` em todas as regiões naturais. O deslocamento
  que mais se repete é 6,6 (porta + janela, 541 vértices), mas os truques e os arcos
  das rodas ficam só nas pontas, cada vão mostra um anúncio diferente
  (`corporateads64`) e a textura das janelas é mapeada de outro jeito em cada vão
  (`subexteriorb64`: uv (0, 1) vira (0, 0) a +6,6). Mesmo um período 6,6 perfeito não
  daria um comprimento entre 7,5 e 12: tirar um deixa 13,4, tirar dois deixa 6,8.
  Assim `train_s` não seria escrito, `train_flat` também não, e 59, 60, 61 e 66 ficariam
  nos substitutos. **Decisão pendente antes da Task 3.**
- **`linerun.dff`** (8,73 de comprimento): é um cavalo mecânico. Na frente vem a cabine,
  logo atrás o baú (y -1,6 a 0,79, topo z 2,09, piso por baixo em z -0,60, todo no
  `chassis_hi`, sem peça própria). Atrás do baú, uma cauda baixa com os dois eixos de
  trás e a plataforma sobre as rodas, em z -0,26.
  - **A frente do baú é modelada:** é uma face no plano y 0,7903, com painéis inclinados
    acima dela. A parede de trás da cabine começa em y 0,8094, e **0,80** separa as
    duas. As chaminés (até z 2,49) são da cabine.
  - **As peças fora do chassi ficam todas na cabine:** para-choque, para-lamas,
    portas, capô e para-brisa, todas em y ≥ 1,236.
  - **Rodas:** `wheel_lighttruck`, raio 0,5496. As da frente ficam em y 3,564, o
    primeiro eixo de trás em -2,416 e o segundo em -3,564, todas em x ±1,2 e z -0,95.
  - **Cortes do cavalo:** cortar no eixo (y -2,416) dá 6,860, mas a caixa de apagar
    inclui as bordas e levaria os pontos das rodas desse eixo. Em -2,420 dá
    **6,864**, dentro de 4,1 a 6,9. Atrás do pneu (-2,966) dá 7,409, que passa 0,509.
  - **O baú derivado:** `linerun_box` (y ≤ 0,80) fica com o baú e a cauda, 5,090 de
    comprimento. Na escala do cavalo isso ocupa **0,74** dos 2,0 blocos do reboque, e
    não os "uns 1,1" da especificação.

**Evidência** (local, não versionada): `work/vehicles2/` com `run.sh`, as execuções
`s3-*`, `p2-*` e `p3-*` (`run.log`, `ticks.log`, capturas), `measure.py`, `measure.out`,
`findings.md`, `route.keys` e as capturas "antes" em `before/`.

## Vista 3D com controles do GTA III: as teclas, o mouse e o giro do GTA 2, lidos e registrados (11 de dezembro de 2026)

Etapa 0 do plano `docs/superpowers/plans/2026-12-11-gta2-3d-controls-gta3.md`: só leitura, nada novo no
jogo. O que entrou no código:

- `gta2_controls3d_tick` (`src/macos/gta2_controls3d_host.c`), chamado a cada tick depois das teclas do
  roteiro. Com `GTA2_3D_CTRL_LOG` ele registra uma vez por jogo as 12 teclas configuradas
  (`[0x5E8F5C + 4i]`, `[0x5E8F1C + 4i]` e o padrão `[0x591E9C + 4i]`, de `sub_0044BF30`), lidas com
  `mach_vm_read`. Sem a variável, ele volta depois de um teste.
- `gta2_replay_tick` virou `replay_tick()` (o corpo de antes, atrás do mesmo `g_on`) mais essa chamada;
  `gta2_replay_read_at` é o `read_at` exportado.
- A mão de roteiro do host: `host-mouse=DX,DY`, `host-mouseabs=X,Y`, `host-click=l|m|r`, `host-wheel=N`,
  `host-keydown=NOME` e `host-keyup=NOME`, numa fila de 32 com mutex, entregues no pump, na thread do
  jogo, pelo mesmo caminho do SDL (a tecla passa antes pelo gancho de teclas do host). Nas teclas por
  tick, a vírgula de um item do host fica com ele (`host-mouse=40,0`).

O que as sessões mostraram (`work/c0/stage0.sh`, replay-walk a pé em wil, 2D, sem som; evidência local,
não versionada):

- **O teclado chega pelo DirectInput do win32hle**, como códigos DIK; a recusa do `DirectInput8Create`
  em `gta2_main.c` não está instalada. A seta para cima é guardada como 0xC8 com ext 0. As 12 teclas
  guardadas são as padrão: C8 D0 CB CD 1D 1C 39 2C 2D 0F 38 36.
- **A tecla i acende o bit i** de "actions" (cima, baixo, esquerda, direita, Ctrl esquerdo, Enter,
  espaço, Z, X, Tab, Alt esquerdo, Shift direito), cada uma sozinha por 3 ticks.
- **Um evento de teclado por tick:** cima e esquerda apertadas no mesmo tick chegam com um tick de
  diferença (`sub_0044C0F0` lê um evento por chamada).
- **O mouse não muda o jogo:** 252 itens de mouse, clique e roda nos ticks 50 a 400 contra a mesma
  sessão sem eles, 830 ticks em comum, 0 diferentes. A troca de `gta2_replay_tick` também: a sessão
  sem mouse contra o replay-walk de uma build anterior, 830 em comum, 0 diferentes.
- **Andar e virar:** o giro é 20, 40 e 48 unidades por tick também andando, e o passo segue 1/16 de
  bloco; o arco tem raio de 0,30 bloco, e um quarto de volta andando leva uns 0,58 bloco.
- **A pausa é F6:** `[[0x5EB4FC]+0]` vai a 2 (escrita em 0x0045A6E6) e o tick do mundo para; volta a 1
  (0x0045BA69). Esc abre a pergunta de sair com o mundo rodando, e a palavra fica 1.
- **Teclas fixas do jogo:** entre W, A, S, D, Q, E, R, C, Home e Caps Lock, só C e Home, e só com
  `do_debug_keys` no registro.

Build inteira e `ctest` (42/42) passam; nenhuma sessão nova mudou um tick do jogo.

## Vista 3D com tiros do GTA III: as partículas de arma, rastreadas (11 de dezembro de 2026)

`GTA2_3D_CHECK=shots` (só leitura, `guest_read`, nada escrito; uma palavra ao lado de `fire`) registra, uma linha por
tick de vida, cada sprite de tipo 8 fora dos intervalos já conhecidos e cada bala em voo: lugar, ângulo, os quatro
cantos, o tamanho da imagem, as palavras do sprite sem segui-las e a pessoa desenhada mais perto; no máximo 400 linhas
por segundo, e o que passa disso é contado e dito. Rodadas em wil com todas as armas (`GODOFGTA`), 3D ligado, sem som.

O que se viu:
- os deslocamentos `0xC6..0xC8`, que se pensava serem a bala, são o clarão do tiro: parados 3 ticks a 0,3 bloco na
  frente de quem atira; o `0xC5` nunca chega a ser desenhado;
- a bala em voo é um objeto de código desenhado como sprite de tipo 4 (tipo 254 nas metralhadoras, 265 nas pistolas),
  0,1875 bloco por tick;
- as faíscas `0x7F..0x82` nascem onde a bala acaba e se movem; também aparecem quando um carro raspa;
- em toda partícula, a borda do canto 0 ao canto 3 é o lado longo da imagem, no ângulo do sprite;
- os endereços são reusados logo e entre tipos;
- nenhuma palavra guarda quem atirou; a regra de proximidade deu ao jogador 100% dos tiros dele;
- o GTA 2 não desenha sangue: pessoas mortas a tiro e atropeladas, sem partícula e sem poça.

**Repetição:** o trajeto das armas quatro vezes, 3D ligado: sem a variável contra `shots`, 1574 ticks em comum, 0
diferentes; contra `fire,peds,peds2,shots`, 1574 e 0. As linhas do fogo e de `peds2` marcadas com tick saem iguais com e
sem `shots` (2668 linhas; as duas a mais são de um tick depois do fim da outra execução). (`work/shots/`: evidência
local, não versionada.)

## Vista 3D com a água do GTA III: a tabela ANIM do jogo, lida e registrada (11 de dezembro de 2026)

**A fonte, escolhida no lift** (`src/recomp/gen_gta2`; os endereços estão no
comentário acima de `water_tiles_read`, em `gta2_view3d.m`). A primeira das
três fontes do plano vale, com o fim dado pela segunda:

1. O mapa é `[0x662C08]`: a carga do nível `sub_0045B470` chama
   `sub_00464990` com `ecx = [0x662C08]` (0x0045B4BF..0x0045B4C6), e o seu
   laço de chunks passa cada um a `sub_00464890` com o mesmo `ecx`;
   `sub_004646A0` põe o DMAP em `[mapa+0]`, o `[[0x662C08]]` que
   `map_update` já lia. O ANIM vai a `sub_00464670`, que aloca os bytes
   (`sub_004059B0`), guarda o ponteiro em `[mapa+0x340]`, enche
   (`sub_00402FB0`) e interpreta (`sub_00464550`). O buffer vive com o
   mapa: só `sub_00464B30`, o desmonte do mapa, o libera junto com o DMAP.
2. O comprimento em bytes **não fica guardado**: é um argumento na pilha,
   passado a `sub_00464550` em `ebx` e perdido. Por isso o fim vem dos
   objetos de animação do jogo: cada registro ganha um objeto do pool
   `[0x671C0C]` (`sub_004C3470` → `sub_004C3380`: da lista livre
   `[pool+0]` para a lista em uso `[pool+4]`, encadeada por `+0x14`), com
   `+0xC` o endereço do registro e `+0x10` o tile base (`sub_004C32A0`).
   O pool é um por nível (criado em `sub_0045C4D0` com o mapa, apagado em
   `sub_0045D3D0`), e cada objeto nasce com `+0xC = 0` (`sub_004C33A0`).
   Os objetos de script também têm `+0xC = 0` (`sub_004C33F0`). Um registro
   cujas repetições acabam (`sub_004C3300`) só volta à lista livre
   (`sub_004C3500`), com o `+0xC` intacto; todos os registros de wil, ste e
   bil repetem para sempre (repetição 0).
3. Assim: os registros são os objetos do pool, em uso ou livres, cujo
   `+0xC` aponta para `[mapa+0x340]`; o comprimento é o fim do último; o
   buffer inteiro, interpretado por `v3d_anim_bases`, tem de dar
   exatamente esse número de registros, com a base de cada objeto entre
   eles. **Checagem de fechamento:** um registro terminado no fim do buffer
   cujo objeto um script reaproveitou (`+0xC` zerado) deixaria o fim curto;
   por isso os bytes depois do fim não podem parecer mais um registro (base
   e quadros em 1..991, ao menos um quadro, dentro do limite de 64 KiB). Se
   parecerem, o comprimento não é conhecido e não há tabela (a água fica em
   tiles, com o motivo no log); nunca uma tabela sem um registro. O arquivo
   `.gmp` (a terceira fonte) não foi preciso. Toda leitura passa por
   `guest_read`; nada é escrito. Se o DMAP não puder ser lido, a tabela da
   água é zerada também.

**O registro.** Uma linha por nível, ao montar o mapa inteiro (antes de
qualquer `chunk_build`, que agora conta as faces `v3d_face_water`; as
faixas e o desenho não mudam ainda). Em falha, uma vez:
`[3d] water: no ANIM (<motivo>); the water is drawn as tiles`.

**As execuções** (`slot.sh`, sem áudio, 3D ligado, 60 s cada, Smoke: PASS
nas três, repetidas com a checagem de fechamento; `work/water3d/t3f-*`,
evidência local, não versionada):

```
[3d] water: the map's ANIM from [[0x662C08]+0x340] 255DCAD0 (sub_00464670), 242 bytes ended by [0x671C0C]'s 11 objects, no record after: 11 records; 4942 water faces (608: 4942); g_anim[608] = 0 at the build
[3d] water: the map's ANIM from [[0x662C08]+0x340] 255DB020 (sub_00464670), 206 bytes ended by [0x671C0C]'s 14 objects, no record after: 14 records; 5084 water faces (608: 5084); g_anim[608] = 0 at the build
[3d] water: the map's ANIM from [[0x662C08]+0x340] 255DAB50 (sub_00464670), 1276 bytes ended by [0x671C0C]'s 16 objects, no record after: 16 records; 2607 water faces (608: 2607); g_anim[608] = 0 at the build
```

wil, ste e bil, nessa ordem. Os bytes (242, 206, 1276) e os registros (11,
14, 16) são os do chunk ANIM dos arquivos, e as faces de água (4942, 5084,
2607, todas do tile 608) são as contagens da Tarefa 2 sobre os arquivos.

**A checagem do construtor da especificação: `g_anim` sozinho não teria
marcado o 608.** No momento da montagem `g_anim[608]` vale 0 nos três
níveis: `map_update` roda antes de `tiles_update` e de `anim_update` no
mesmo quadro, e a tabela do 3D ainda não foi lida. Mesmo depois, `g_anim`
é só o quadro atual da animação (as linhas de 5 s mostram de 8 a 11 tiles
trocados por quadro em wil), e um quadro pode ser igual à sua base. A água
vem, portanto, dos registros ANIM do mapa, como decidido.

## Vista 3D com marcadores e radar do GTA III: os tipos de alvo lidos da tabela do jogo (11 de dezembro de 2026)

`sub_004C7CF0` atualiza o lugar de cada alvo de seta a cada tick saltando por uma tabela de 7 endereços em `0x4C7E24`
(`MEM32(eax * 4 + 0x4C7E24)` em `recomp_0021.c`, 0x004C7D03). A vista 3D lê essa tabela uma vez por nível (a mesma
chave de `fx_level_update`), só leitura, com `guest_read`, e classifica cada destino (`gta2_view3d_marks.c`): nenhum
número de tipo fica escrito no código. O log de abertura, igual em todas as rodadas em wil:

| Tipo | Destino | Classe |
|---|---|---|
| 1 | `0x4C7DF9` | lugar |
| 2 | `0x4C7D60` | pessoa ou sprite |
| 3 | `0x4C7DA2` | carro |
| 4 | `0x4C7DC1` | objeto |
| 5 | `0x4C7DF9` | lugar |
| 6 | `0x4C7D0A` | pessoa |

O tipo 0 (alvo vazio) aponta para `0x4C7E1D`, fora dos cinco, e nunca é classificado.

O que se viu (rodadas em wil, 3D ligado, 1080p, sem som; `work/marks/`, evidência local, não versionada):
- **O tipo 4 é objeto,** e não pessoa nem carro: são os alvos das setas dos telefones (cores 1 a 3), parados nas
  células dos orelhões, aos pares nos telefones duplos. O tipo 5 é lugar: as três setas das gangues.
- **Nenhuma missão foi aceita.** O telefone do começo (158,5; 138,5) mostra "TRAINING MISSION" e "TUTORIAL!", mas
  nenhuma seta nova apareceu em 1850 ticks; os telefones de gangue não tocavam por perto. O tipo de uma seta de missão
  fica para as capturas da Task 8.
- **O HUD do GTA 2 fica todo em cima:** barras de respeito, faixa do pager, cabeças de procurado, multiplicador,
  dinheiro, corações e arma. Com `--ui-scale 1.5`, com `--widescreen` e com os dois, nada dele cai no quadrado de baixo
  à esquerda que o radar ocupa (20% da altura vezes 1,5, mais a margem: 367 px a 1080p); só a seta de borda da própria
  vista 3D, que o radar substitui. Textos de missão embaixo não foram vistos (não houve missão).
- **A escala do HUD:** a 16:9, `--ui-scale 1.5` sem Hor+ não muda nada (o original já ocupa a largura) e com Hor+ é
  limitada a 1,33, que dá o mesmo tamanho do HUD sem Hor+. `gta2_ui_scale_get()` devolve o valor pedido, não o limitado.
- **`cam+0x78..+0x84`** é o retângulo de vista inteiro x0, x1, y0, y1 em Q14 (blocos), como diz
  `gta2_view3d_live.h`: 9,01 × 6,76 blocos sem Hor+ (4:3) e 12,02 × 6,76 com Hor+ (16:9), centrado no alvo da câmera.

`GTA2_3D_CHECK=marks` registra a cada 30 quadros o tipo, a classe, a cor e se está à vista de cada seta mostrada, e o
retângulo do jogo. **Repetição:** o trajeto a pé duas vezes, com `marks` e o log das setas contra sem nada: 1140 ticks
em comum, 0 diferentes.

## Vista 3D com detalhes de carro do GTA III: as luzes e os amassados, rastreados (11 de dezembro de 2026)

**O registro.** `GTA2_3D_CHECK=cardetail` (`gta2_view3d.m`, `cardetail_log`) escreve, uma vez por tick do mundo, só
com leituras conferidas (`guest_read`) e tabelas estáticas, sem escrever nada no jogo: uma linha por carro desenhado a
até 12 blocos do ponto que a câmera olha, com a máscara de deltas `car+8`, o byte de intenções `car+0xA4`, o estado do
motor `car+0x9C`, o modelo `car+0x84`, as flags do CARI `+0x0C`/`+0x0D`, o índice absoluto do sprite
(`[[style+0x14]+0] + [[car+0x50]+0x22]`) e quantos deltas ele tem; e uma linha por modelo com o centro (x, y da
imagem) e a contagem de pixels dos deltas 5, 6, 15, 16, 17 e 18, percorrendo os trechos do estilo como o `comp_map`
de `gta2_hd.c`. A palavra é inteira (`gta2_view3d_check_word`).

**O que se viu** (wil, uma rodada de 220 s com o roteiro de teclas e os códigos GOURANGA e GODOFGTA; tabela completa
em `.superpowers/sdd/cardetail-research/trace-findings.md`, evidência local em `work/cardetail/`):
- luz de freio 5/22 acesa exatamente quando `a4 & 1`, faróis 6/23 exatamente quando `a4 & 2`, e todo carro com o motor
  ligado (`9c == 3`) estava de faróis acesos, de dia; carro estacionado (`9c == 1`) fica sem luz nenhuma;
- o amassado dianteiro esquerdo (bit 2) apagou o farol 6 no mesmo tick, e o dianteiro direito (bit 3) o 23;
- a sirene da polícia alterna 16 e 15, 10 ticks acesa e 5 apagada cada fase, num ciclo de 30 ticks;
- o lado: o delta 6 fica em x maior que a metade da imagem em todos os 15 modelos vistos, e o delta 5 (freio) nas
  primeiras linhas da imagem: a frente do carro fica embaixo na imagem, e o lado sem espelho é o esquerdo;
- o índice absoluto do sprite é igual à base do CARI (`rec+1`) nos 15 modelos e confere com as linhas `composite` do
  `GTA2_HD_TRACE` (241 iguais, nenhuma contradição).

**Correções à tabela da especificação:**
- carro de farol escamoteável (CARI `+0x0D & 2`, só o modelo 46 em wil): os bits 11/28 são o primeiro quadro do farol
  subindo; `sub_00423C30` passa 11→12→13→14→6 e 28→29→30→31→23, então o farol aceso é 6/23 também;
- o bit 15 tem quatro escritores: a fase A da sirene, a luz de teto com os faróis (`+0x0C & 0x04`, o caminhão do
  modelo 63), a luz de táxi livre a cada tick (`+0x0C & 0x20`: motor ligado e `[car+4] == 0`, o táxi 56) e um
  **decalque, não luz**: `+0x0C & 0x40` com modelo diferente de 19 liga o 15 uma vez na criação do carro (a antena da
  van de TV, modelo 67, 340 pixels).

**Não alcançado pelo roteiro:** a oficina de pintura, batida de trás, para-brisa, alarme (`a4 & 8` nunca apareceu),
ambulância (17/18), o modelo 46 e o modelo 19. Essas linhas ficam pelo código.

**Repetição:** o mesmo roteiro com `cardetail,trace` e `GTA2_HD_TRACE=1` contra nada: 4727 ticks em comum, 0
diferentes.

## Vista 3D com o céu do GTA III: a luz da cena, a lista de luzes e o semáforo, rastreados (11 de dezembro de 2026)

**O registro.** `GTA2_3D_CHECK=sky` (`gta2_view3d.m`, `sky_trace_log`, chamado em `gta2_view3d_draw_end`) só lê, com
leituras conferidas (`guest_read`), e não escreve nada no jogo:
- uma vez por segundo, a luz da cena (`gta2_light_ambient()`, o `[0xE10838]` do d3ddll), o byte da opção de
  iluminação `[0x595011]`, o ambiente da própria fase (`[[0x6633C8]]`, Q14), a fase e o estilo;
- a cada quadro, a contagem `[0xE43E38]` e os 8 primeiros registros de `0xE459E0`, cada posição também menos a da
  câmera de desenho (`[0x5E3CC4]` +0x98..+0xA0);
- a cada tick, cada barra de semáforo desenhada (tipo 255), com o quadro e o rumo, e a caixa (tipo 170) mais perto a
  até 1 bloco.

A palavra é inteira (`gta2_view3d_check_word`). Para ligar e desligar a iluminação do jogo, `GTA2_GAME_LIGHTING=0|1`
(`gta2_main.c`, `gta2_registry_seed`) grava `Screen\lighting` no registro, como a caixa "Lighting" do GTA2 Manager. O
jogo lê esse valor em `sub_004CB1D0` e, quando ele falta, usa 1. Sem a variável nada muda.

**As rodadas.** Uma sessão do slot, sem som, 1280x720. Cada cidade (wil, ste e bil) roda duas vezes, cerca de 60 s
de jogo, com a iluminação ligada e desligada. O começo de cada cidade já mostra um cruzamento com semáforo, e o
jogador anda um pouco para a frente e para trás. A evidência fica local em `work/sky/` e a tabela completa em
`.superpowers/sdd/sky-research/trace-findings.md`.

**O que se viu:**
- **Luz da cena com a iluminação ligada** (o padrão do jogo, que todas as rodadas anteriores usaram sem saber): é
  **0,30** em wil, ste e bil (0,10 no primeiro segundo), igual ao ambiente da fase.
- **Luz da cena com a iluminação desligada:** fica no 1,00 que o começo da fase põe.
- **Lista de luzes, iluminação ligada:** 24 a 29 luzes por quadro, em posições do mundo, e não relativas à câmera (as
  posições ficaram paradas com a câmera andando, 2192 de 2192 pares em wil). Ela se enche sem olhar a luz da cena,
  porque o enchimento só testa `[0x595011]` (0x00472406).
- **Lista de luzes, iluminação desligada:** vazia.
- **Luz do semáforo na lista:** cada semáforo põe lá uma luz na posição da caixa, na cor da barra.
- **Barra e caixa:** cada barra tem uma caixa só, a 0,094 bloco e com o mesmo rumo, a corrida toda.
- **Os dois lados do semáforo:** barras viradas para lados opostos mostram sempre o mesmo quadro (wil, 1752 pares, 0
  diferentes). Barras cruzadas diferem.
- **O ciclo do semáforo:** 100 ticks verde, 24 amarelo e 402 vermelho, nas três cidades, com a iluminação ligada ou
  desligada.

**Correções ao "O que se sabe" da especificação** (também anotadas, com data, na própria especificação):
- **A luz "1,00 em wil, ste e bil" estava errada.** Ela foi lida no começo do quadro (`gta2_view3d_draw_begin`, o
  `sky_update` de hoje). Nesse momento ainda vale o 1,0 que o HUD devolve a cada quadro (`sub_004C6DA0`, chamado em
  0x004CA450), porque o desenho do mundo só põe o ambiente da fase depois (`sub_00472110`). Hoje o céu e a neblina do
  3D ficam em dia claro, enquanto os ladrilhos chegam escurecidos. As tarefas 3 e 4 têm que ler a luz no fim do mundo.
- **A lista de luzes se enche** sempre que a iluminação está ligada, com qualquer luz, em posições do mundo.
- **Os 4 números sem nome do `timecyc.dat`** são a cor do borrão de movimento (R, G, B, A), e não água.

**re3** (o código público, só o comportamento, sem copiar código; arquivos `Timecycle.cpp`, `Weather.cpp`,
`Clouds.cpp`, `Coronas.cpp`, `TrafficLights.cpp`):
- **Mistura de horas e climas:** confirmada. É bilinear, pelos minutos ÷ 60 e pelo valor de interpolação do clima. A
  cor da neblina é (céu de cima + 2 × céu de baixo) ÷ 3.
- **Gradiente na tela:** confirmado. Vai do céu de baixo na linha do horizonte ao de cima, meia tela acima, com uma
  faixa na cor da neblina no horizonte. Com a câmera olhando quase reto para baixo, o fundo é cinza 50, 50, 50.
- **"Só à noite":** confirmado, das 19h às 6h59 (hora > 18 ou < 7). `G3S_NIGHT_FROM` = 19 e `G3S_NIGHT_TO` = 7.
- **Ritmos de pisca:** confirmados. Os piscas 1, 2 e 3 ficam 512, 1024 e 2048 ms acesos e o mesmo tempo apagados,
  com atraso de 128, 256 e 512 ms por luz do modelo. A tremulação usa o byte aleatório do objeto.
- **Estrelas:** confirmadas. São 11 `coronastar` em forma de "R" e uma estrela grande, inteiras das 23h às 4h59,
  entrando às 22h e saindo às 5h.
- **Troca de clima:** confirmada. Leva uma hora do jogo, ou seja, 60 s reais, e não "alguns segundos".
- **Duas correções à etapa 4:**
  - a poça de uma luz `2dfx` vale cor × SprBght × força ÷ 255, e não × LightShd;
  - a corona `2dfx` usa o tamanho e a cor do `2dfx` sem SprSz e sem SprBght, que só entram na corona do semáforo.

**Não alcançado:** as fases bônus e de multijogador.

**Repetição:** wil com a iluminação ligada e o registro desligado, contra a mesma rodada com `sky`: 1703 ticks em
comum, 0 diferentes.

## Vista 3D com objetos do GTA III: medido, sustentado e escrito (11 de dezembro de 2026)

As três etapas (postes, árvores, objetos soltos e coletáveis) conferidas em
jogo numa passada só (decisão do dono: os testes no jogo ficam para a última
tarefa do plano). A pasta de objetos e a dos carros (com `shad_ped`) foram
convertidas do disco do dono numa pasta de rascunho; a das pessoas é a do
dono, só lida. Evidência local em `work/o10/` (não versionada).

**Dois defeitos achados e corrigidos antes de fechar.**
- *Postes atravessando o que o mapa desenha.* Em bil, os três
  `doublestreetlght1` em (75,66; 121,5 a 123,5) ficavam de pé no piso de baixo
  da viga treliçada da ferrovia, dentro dela, com os braços saindo pela
  treliça (0,124 bloco, a profundidade que o censo mede nos 11 de bil). O mesmo em mais oito de bil (dentro da outra
  viga em (112,66; 211,5 a 213,5), quatro em (230 a 235; 3,34), um em
  (13,5; 83,66)), dois de wil em (83,49 e 108,49; 60,17) e um de ste em
  (10,5; 40,66) com o braço por um lado desenhado, e um de wil e três de ste
  com o poste subindo por um piso acima dele (0,95 bloco). São justamente os
  18 postes de regras com `below` cuja coluna de poste não tem o poste do
  GTA 2: a luminária do GTA 2 ali pende da viga, de um pórtico ou de um piso,
  e o poste do GTA III seria inventado. Correção (`gta2_props3d.c`,
  `through_face`): um poste não é posto quando o modelo atravessa uma face
  desenhada (o lado de um bloco comum na sua borda, ou a sua tampa plana) mais
  que 1/16 de bloco (`G3O_THROUGH`), contado no log como "through a wall".
  Ficam de fora as tampas do próprio grupo, as tampas flutuantes do mesmo
  ladrilho (os pares de wil 203 encostados em (171-172, 198-199)), os lados
  `below` (o poste do GTA 2, escondido junto) e faces já escondidas. Menos que
  1/16 é o encosto de um poste na parede onde ele está preso: `lamppost1` 0,010
  a 0,018, `doublestreetlght1` 0,040 nos três mapas. Resultado: wil 3, ste 4 e
  bil 11 recusados, exatamente esses 18; nenhum outro poste mudou.
- *A copa do GTA 2 ficava junto da árvore do GTA III.* Sobre cada ladrilho de
  copa o GTA 2 põe uma agulha: uma rampa diagonal de 3 lados (códigos 49 a 52,
  tampa 1023) que sobe até o centro da copa; quatro delas fazem a pirâmide que
  se vê da árvore do GTA 2 na vista 3D. Todos os ladrilhos de copa dos três
  mapas têm uma, menos 10 de ste. A colocação escondia só a tampa, e a pirâmide
  furava a copa do GTA III. Correção (`hide_spire`): com a árvore posta, os
  quatro lados da agulha saem junto com a tampa; com a árvore recusada, os
  dois ficam.
- Testes (`tests/gta2_props3d_test.c`): `test_place_through` (lado de outro
  ladrilho atravessado: recusado; o mesmo lado sendo o `below`: posto e
  escondido; piso sobre o pé: recusado; o piso na coluna ao lado: posto; carta
  vizinha do mesmo ladrilho: os dois postos) e `test_patch_spires` (as quatro
  agulhas escondidas com a árvore; ficam com a árvore recusada; um bloco comum
  sobre a copa fica). Os dois falharam antes da correção (RED) e passam
  depois.

**Colocação** (a linha `[3d] props:` no início de cada fase, igual em todas
as execuções, 3,0 a 3,8 ms):

| Cidade | objetos do GTA III | postes | árvores | ladrilhos mantidos: rua | sem chão | altura | atravessa face | outros |
|---|---|---|---|---|---|---|---|---|
| wil | 775 | 703 | 72 | 2 | 21 | 183 | 3 | sólido 1 |
| ste | 366 | 2 | 364 | 224 | 9 | 193 | 4 | sólido 4 |
| bil | 182 | 63 | 119 | 54 | 20 | 248 | 11 | sólido 1 |

Toda copa tem a sua árvore e nenhum grupo é recusado. Os postes altos de ste
e bil não ficam de pé (a luz ficaria mais de um nível acima da base do
poste): ste mostra só 2 postes do GTA III em pé. Desde a Tarefa 11 (abaixo,
"Postes pendurados"), todo poste que não fica de pé pendura a cabeça do
modelo do GTA III no lugar do ladrilho.

**O que as capturas mostram** (pasta do dono `work/o10/owner/`, com
`INDEX.txt`; capturas ao vivo 1280x720 e, para as vistas de cima, desenhos
ortográficos feitos da colocação sobre os mapas, porque a câmera não olha para
baixo):
- A viga de bil vista do leste: antes da correção, três postes dentro da
  treliça com os braços saindo por cima; depois, igual aos ladrilhos. O poste
  de telhado de bil em (43,16; 136,88) está no chão do telhado (4,0), nem
  flutuando nem dentro de parede.
- Árvores: o GTA 2 desenha a copa um nível acima e a agulha até dois níveis no
  centro; as árvores do GTA III, de 1,85 a 2,45 blocos, chegam mais ou menos
  ao topo do GTA 2. O alfa das folhas não deixa borda escura. A câmera entra
  na copa quando o jogador passa sob a árvore: as folhas enchem a tela,
  borradas (textura do GTA III de perto). Os parques vistos de cima: wil
  (46-62, 238-254), ste (0-14, 22-38), bil (190-206, 226-242); as pirâmides do
  parque de bil são um prédio do GTA 2, não árvores.
- Semáforo (ste): `trafficlight1` encaixado no cruzamento, a lâmpada vermelha
  acesa na lente de cima; a linha de 5 s conta 2,0 a 4,5 lâmpadas acesas por
  quadro, nenhuma recusada em ste e wil. Em bil, 6 dos 10 vistos não têm
  poste ao alcance (recusa "reach"): pendem no meio da avenida de seis faixas
  sob a ferrovia (y 118 a 124) e em (80; 117), a 3 blocos da calçada, além do
  braço do `trafficlight1` mais um bloco (2,27). Eram a carta do GTA 2; pela
  decisão do dono ("3D pendurado") são agora as cabeças do GTA III penduradas
  no meio da carta, sem poste (veja abaixo). A sombra do semáforo (a
  caixa de poste e braço) aparece só como uma faixa fina na rua sob o braço, à
  distância e na neblina.
- Objetos soltos: 5 a 11 modelos do GTA III por quadro nas rotas, 3 a 7 deles
  coletáveis girando, 0 a 1,5 decalques.
- Os coletáveis eram pequenos e escuros: no tamanho do GTA III uma pistola
  ou uma uzi mede uns 0,1 bloco, o `package1` do token 0,2 e o `bonus` 0,3, e
  armas e mina não têm prelight no disco (desenho fora do jogo a 512 pixels
  por bloco). Corrigido pela decisão do dono (abaixo). O token não foi
  capturado de perto (o `bonus` só comparado fora do jogo, a tabela não
  mudou), nem o tipo 2 (o frade, como decalque: o único visto fica num
  telhado de wil atrás da placa da igreja).
- O tipo 149 (quadro 0), visto em ste e bil, anda com o trânsito (um parou
  antes de um sinal vermelho): vai com um carro. Não identificado; desenhado
  como a própria carta deitada (decalque).

**Rodada de correção 1 (12 de dezembro de 2026): as decisões do dono e a rota dos cones.**
- *Coletáveis "maior e claro".* Cada coletável (linha `spin`) é escalado por
  igual para que o lado maior do modelo, visto de cima, meça o lado maior da
  imagem do GTA 2 que ele substitui, como desenhada (a parte opaca:
  `g3o_spin_scale`), e tem uma luz fixa própria (`G3O_PICKUP_LIGHT`, 1,0) no
  lugar do prelight e da luz da tampa (`g3o_object_lit`); os outros objetos
  não mudam. O giro continua. No parque de ste uma arma ao lado de uma pessoa
  caída passou de uns poucos pixels escuros a uma arma cinza da largura da
  carta da pessoa; um disco de bônus atrás de uma copa ficou do tamanho do
  GTA 2 (`work/o10/owner/pickup-weapon-00100-*`, `crown-order-00180-*`). A
  mina que um carro solta (tipo 10, `whole`) não é coletável e fica como
  antes, escura.
- *Semáforos "3D pendurado".* Onde a regra do alcance deixava a carta (os 6
  de bil), as duas cabeças do `trafficlight1` pendem no meio da carta do GTA
  2, com a mesma direção e as mesmas lâmpadas acesas, sem poste, braço nem
  sombra (`g3o_signal_hang`; as cabeças são os triângulos dentro da caixa das
  luzes crescida 0,6 unidade, `g3o_head_tris`: 399 dos 657 índices). Na rota
  da viga de bil: 3 a 4 cabeças penduradas por quadro, nenhum semáforo
  recusado, lâmpadas de cima, do meio e de baixo acesas
  (`bil-signal-00990-*`). Os outros semáforos seguem a regra de antes.
- *Sombras antes das folhas.* Os materiais transparentes dos objetos (as
  folhas) agora são desenhados depois das sombras e das pessoas: uma sombra
  atrás de uma copa não escurece as folhas, e as pessoas atrás de uma copa na
  frente da câmera não aparecem mais por cima dela (`crown-order-00180-*`).
- *A rota dos cones de ste* (a do Task 9, `work/o10/conerp.sh`): o jogador
  derruba um cone no tick 1490 (tipo 3 a 155, deitado, 53 a partir do 1506).
  Replay da rota inteira, 3D desligada contra 3D ligada com os objetos do GTA
  III e com ladrilhos, "3D objects" e a vista 3D trocados duas vezes e de novo
  depois da derrubada: 2745 e 2797 ticks em comum, 0 diferem. As capturas
  acharam um defeito: o cone derrubado desliza para a rampa da ponte em
  (50,3; 146,7), onde o GTA 2 mantém o z em 2,000 e a rampa está a 2,35, e o
  cone deitado ficava enterrado. O pé de um objeto solto agora sobe até o
  chão sob ele quando este é a superfície de uma rampa (códigos 1 a 44) mais
  alta; uma tampa plana não o levanta, e um objeto afundando na água (a tampa
  do nível 0 é chão ali) continua afundado (`g3o_object_floor`,
  `test_object_floor`, que falhou antes e passa depois;
  `cone-knocked-01504-*`, `cone-lying-01520-x2.png`).
- Testes novos: `test_spin_scale`, `test_pickup_light`, `test_signal_hang`,
  `test_head_tris` e `test_object_floor`, todos vistos falhando antes (RED);
  a bateria passa 48 de 48. Ritmo depois da rodada, bil a 1080p, duas
  execuções alternadas: `gta3` 119,8 e 110,3, `tiles` 110,5 e 113,4 quadros
  por segundo, GPU 1,29 e 1,36 contra 1,43 e 1,45 ms por flip: sem mudança.

**A lógica não muda:** `tools/compare_gta2_replay.py`, 3D desligada contra 3D ligada com F9
seis vezes e "3D objects" trocado duas vezes em jogo (`host-props3d`), para
`props3d=gta3` e `tiles` (carros, pessoas e fogo do GTA III em todas): a
caminhada 1037 e 986 ticks em comum, a direção 1483 e 1483, 0 diferem nas
quatro. A caminhada com `tiles` parou nos 986 pelo vigia de 55 s da
ferramenta (as outras chegaram a 1037); a comparação vale nos ticks em comum.

**Ritmo.** `--fps 120`, quadros por segundo, média (menor janela de 5 s), carros,
pessoas e fogo do GTA III nas duas colunas, `props3d=gta3` contra `tiles`; três
execuções alternadas, a primeira janela fora (`work/o10/fps.sh`):

| Cidade | Res. | gta3, execuções 1 / 2 / 3 | tiles, execuções 1 / 2 / 3 | ms de GPU por flip, médias |
|---|---|---|---|---|
| wil, direção | 1080p | 103,3 (94,8) / 110,2 (98,4) / 105,3 (93,0) | 101,1 (93,8) / 107,6 (95,6) / 107,1 (95,0) | 1,24 / 1,23 |
| wil, direção | 4K | 113,2 (104,0) / 113,0 (103,6) / 113,2 (105,0) | 110,8 (105,4) / 113,4 (105,4) / 113,2 (104,8) | 3,02 / 3,07 |
| ste | 1080p | 112,3 (96,0) / 116,6 (107,4) / 116,0 (107,2) | 116,5 (107,6) / 113,1 (105,8) / 112,4 (106,4) | 1,60 / 1,58 |
| ste | 4K | 115,0 (105,2) / 118,6 (117,0) / 115,4 (106,6) | 118,2 (116,8) / 118,4 (117,8) / 111,2 (88,6) | 2,28 / 2,22 |
| bil | 1080p | 119,6 (119,6) / 113,5 (109,8) / 110,4 (107,2) | 109,8 (101,0) / 110,7 (98,4) / 116,7 (107,4) | 1,40 / 1,42 |
| bil | 4K | 118,3 (117,2) / 118,2 (117,6) / 115,4 (111,2) | 118,5 (117,8) / 118,8 (118,4) / 114,2 (101,4) | 2,64 / 2,62 |

As médias de cada linha ficam a até 2,1 quadros por segundo, `gta3` acima nas
seis (0,1 a 2,1), e o tempo de GPU por flip a até 0,06 ms: nenhum custo dos
objetos aparece. ste, com 364 árvores, lê como as outras. A recolocação num
pedaço mudado (2,5 a 3,2 ms) nunca rodou: 0 pedaços mudados nas 36 execuções.
Máquina compartilhada, carga média 2,6 a 8,6 no início das execuções.

**Soak de 30 minutos.** (`work/o10/soak2/`): wil a 1080p e `--fps 120` de uma sessão nova,
caminhadas e direções curtas pelo relógio, troca para bil aos 1040 s, "3D
objects" desligado aos 600 s e 1500 s e ligado de novo aos 660 s e 1560 s.
`leaks` a cada 5 minutos: 419 blocos / 20048 bytes nas seis leituras (e nas
quatro da execução curta com as trocas), nenhum vazamento citando o jogo ou a
vista 3D; footprint de 692 a 1051 MB, sem crescimento; nenhum crash. Os únicos
pedaços refeitos foram as quatro trocas (215 em wil, 73 em bil, 8 a 43 ms):
o jogo em si não mudou nenhum em 30 minutos. Um primeiro soak deu os mesmos
`leaks` mas não trocou a opção (as trocas estavam fora de ordem no roteiro de
teclas) e foi refeito.

**Correções da revisão final (12 de dezembro de 2026).**
- *Coletáveis com tamanho firme.* Os coletáveis do GTA 2 giram em 8 quadros no
  plano da imagem (a arma em pé, na diagonal, deitada), e o lado maior da
  carta oscila 20 a 30% de um quadro a outro; escalado quadro a quadro, o
  modelo crescia e encolhia várias vezes por volta. Agora cada tipo guarda a
  maior carta vista no nível (`g3o_spin_side`, zerada a cada nível novo) e o
  modelo é escalado a ela. No parque de ste, com a câmera parada, a pistola
  mantém o tamanho do tique 100 ao 145
  (`work/o10/final/pickup-spin-00100-00145-x2.png`).
- *A mina solta.* Um modelo sem prelight no disco (todos os vértices pretos,
  o preenchimento do conversor: `g3o_atomic_t.prelit` 0) que não é coletável,
  a mina que um carro solta (tipo 10), toma a luz que o GTA 2 dá à carta que
  ele substitui (a sombra do próprio sprite), em vez da regra dos carros sobre
  um prelight preto. Fica tão clara quanto o GTA 2 a desenha, inclusive à
  noite. Nenhuma mina foi solta nas rotas; a regra é fixada por
  `test_unlit_object`.
- *Cartas atrás de copas.* As folhas são desenhadas depois da passada sólida
  das cartas do GTA 2 (ainda depois das sombras), e uma carta atrás de uma
  copa não aparece mais por cima dela
  (`work/o10/final/card-behind-crown-00255-00260-x6.png`). As cartas
  misturadas (as que somem na borda da vista) ainda passam por cima.
- *O conversor.* Um modelo só com o átomo danificado é pulado, com o motivo
  na linha de resumo, e `write_prop` recusa gravar um sem átomo inteiro (o
  leitor em C recusaria o arquivo e, com ele, o cache inteiro).

**Limites.** Ainda sem luzes: os postes e o semáforo (fora a lente acesa) não
iluminam nada; as 25 luzes 2dfx que o conversor lê ficam no cache para o
trabalho da noite. Os postes altos de ste e bil e os 18 pendurados em viga,
pórtico ou piso são cabeças do GTA III penduradas no lugar do GTA 2, sem
braço, sem poste e sem sombra, com o poste chato do GTA 2 mantido (Tarefa
11). Os ladrilhos de poste pintados num bloco com paredes, rampa ou tipo de
chão (não são tampas soltas: wil 58, ste 25, bil 368, quase todos bil 576
nas vigas sobre a rua) não são colocados e ficam do GTA 2. Os semáforos das avenidas largas de
bil são cabeças penduradas sem poste, vistas só de longe. A luz dos
coletáveis é fixa (não segue a tampa nem a noite).
Balas em voo (tipos 254 e 265) são do traçador do plano dos tiros com "3D
effects" em GTA III; os impactos (tipo 120) ficam cartas do GTA 2.
Postes e árvores sem sombra; a câmera pode entrar numa copa.

## Vista 3D com objetos do GTA III: postes pendurados (12 de dezembro de 2026)

O dono escolheu "3D pendurado" para os postes que ainda ficavam como
ladrilhos 2D (tarefa 11 do plano dos objetos). Todo poste que o encaixe não
deixa ficar de pé, e todo ladrilho de poste cuja coluna não tem chão, agora
pendura a cabeça do modelo do GTA III no lugar exato do poste do GTA 2, sem
poste novo, e o poste chato do GTA 2 fica como está. Da cabeça só se
desenham os triângulos dentro da caixa das luzes do modelo, crescida 0,6
unidade, como nos semáforos pendurados: sem braço, sem poste, sem sombra. A
luz fica no ponto do poste do ladrilho, o alto da cabeça na altura da tampa
onde o ladrilho era desenhado, e a cabeça vira como viraria o poste de pé
(apontando para longe da coluna do poste do GTA 2). O modelo é o da própria
linha da tabela: `lamppost1` (wil 203, bil 895), a cabeça de
`doublestreetlght1` (wil 750, ste 96 e 98, bil 576 e 578) e a travessa com
globos de `streetlamp2` nos 7 postes altos de wil 737. ste 96 e bil 576
penduram duas cabeças, nos dois pontos da travessa (a palavra nova `heads`
da tabela).

**Contagem** (ferramenta de rascunho sobre o código de colocação, a tabela
entregue e o cache de rascunho; a mesma linha no jogo):

| Cidade | de pé (igual) | postes pendurados | cabeças | ladrilhos mantidos | postes do GTA 2 mantidos |
|---|---|---|---|---|---|
| wil | 775 | 210 | 210 | 0 | 0 |
| ste | 366 | 434 | 851 | 0 | 0 |
| bil | 182 | 334 | 542 | 0 | 0 |

Nenhum poste ficou sem pendurar: nenhum sem modelo, sem cabeça ou com a
cabeça atravessando uma face desenhada. Os motivos de não ficar de pé são os
mesmos da tarefa 10. 38 cabeças de `lamppost1` passam da borda do bloco em
até 0,026 bloco, sem atravessar face desenhada.

**No jogo** (`work/o11/`, com `INDEX.txt`; o "antes" é o binário da base no
mesmo tique da mesma rota): no pórtico de ste 96, onde as cartas chatas
apareciam de lado como traços pretos, ficam duas cabeças do GTA III por
ladrilho (`ste-gantry-00240-x4.png`); na viga do trem de bil aparecem
cabeças ao longo da viga (`girder-00990-x4.png`); as 576 distantes de bil
viram pares de cabeças (`bilw-00760-x6.png`). A mesma rota com
`props3d=tiles` sai idêntica pixel a pixel antes e depois. A rota de wil não
enquadrou o poste 750 que mirava (fica atrás da faixa do nome do bairro); as
vistas de cima e de lado desenhadas fora do jogo (`work/o11/ortho/`) mostram
cada ladrilho amarelo trocado pela cabeça em wil 737, wil 750, ste 96 e bil
576.

**Custo.** `--fps 120`, bil em 1080p, gta3 contra ladrilhos, quatro
execuções alternadas: médias 119,9 / 120,0 / 110,5 / 120,1 contra 120,0 /
116,7 / 119,9 / 119,9; as janelas de 107 vieram uma vez em cada modo, com a
carga perto de 6; o tempo de GPU varia até 1 ms entre execuções do mesmo
modo (médias 1,52 contra 1,70 ms). Nenhum custo aparece. `leaks` aos 75 s
de uma execução em bil: 418 vazamentos / 19968 bytes, nenhum do jogo ou da
vista 3D (as leituras anteriores foram 418 e 419).

**Limites.** Os ladrilhos de poste pintados num bloco que tem paredes,
rampa ou tipo de chão não são tampas soltas e nunca foram colocados, nem
antes nem agora: wil 58, ste 25, bil 368 (bil 576 nas vigas sobre a rua é a
maior parte), listados com o lugar em `work/o11/nonfloat-*.txt`. Continuam
ladrilhos do GTA 2. As cabeças penduradas não têm luz própria: a luz 2dfx
delas é do trabalho da noite.

## Céu do GTA III: o brilho do semáforo aceso (tarefa 7 do céu)

O semáforo do GTA 2 tem uma barra de lâmpadas (tipo 0xFF) cujo quadro diz a cor
(549 vermelho, 551 âmbar, 550 verde). Com "objetos 3D" no GTA III, as props
acendem uma lâmpada só, a da cabeça de `trafficlight1` voltada para o sentido da
barra (`gta2_view3d_props_signal_lamp`, regra AA); o re3 acende a cabeça voltada
para a câmera. Vale a regra das props: o céu a segue, para haver um só caminho do
quadro à cor (K5). Cada barra tem exatamente uma carcaça (a 0,094 bloco, mesmo
rumo), então o pareamento não é ambíguo nem cruza a junção. Uma cabeça pendurada
(`g3o_signal_hang`, onde o alcance recusa o poste) acende do mesmo jeito: a mesma
`g3o_signal_lamp` dá a lente nos dois caminhos.

Quando a lâmpada é desenhada, `gta2_view3d_props_signal_lamp` devolve 2 e, em
`out`, o centro da lente (a translação da matriz de `g3o_signal_lamp`, em
blocos). `draw_sprites` chama então `gta2_view3d_night_signal(centro, quadro,
fade)`, entre `night_frame` e `night_ground`, em qualquer hora (o re3 acende o
semáforo pelo sinal, não pela noite). Com o céu clássico nada é enfileirado e fica
só o disco aceso das props (K13).

- **Corona** (`g3s_signal_corona`, re3 `DisplayActualLight`): cor da lâmpada
  (vermelho 1,0,0; âmbar 1,128/255,0; verde 0,1,0) × SprBght × 0,7, lado de
  1,75 × SprSz × 0,1888 bloco, desvanecida por `g3s_corona_fade` a
  `G3S_SIGNAL_FAR` (50 unidades) e pelo fade da barra. Sem tom e sem
  `gta2_view3d_corona_bright()`: o brilho é o SprBght do céu. Textura `coronastar`: o re3 (`TrafficLights.cpp`, `CTrafficLights::DisplayActualLight`) registra a corona do semáforo como `CCoronas::TYPE_STAR` (regra K16).
- **Luz no chão** (`g3s_signal_pool`): `shad_exp`, meio lado de 8 unidades, a cor
  da lâmpada antes do SprBght, alfa LightOnGround / 8 (0 a 1) vezes o fade, em
  todas as horas; usa a lista e o limite das poças da tarefa 6, e o excesso entra
  em "lost".
- **Não desenhado:** a luz pontual do re3 (alcance 8, de noite ou com neblina): a
  vista 3D não ilumina modelo nenhum por luzes pontuais.

Testes: `test_signal_corona` e `test_signal_pool` em `tests/gta2_sky_test.c`
(inclusive a ordem `G3O_LAMP_*`). Sem execução do jogo nesta tarefa: as capturas
ficam para a tarefa 10.

maior parte), listados com o lugar em `work/o11/nonfloat-*.txt`. A tarefa
12 (abaixo) pendura todos eles. As cabeças penduradas não têm luz própria: a
luz 2dfx delas é do trabalho da noite.

## Vista 3D com objetos do GTA III: postes embaixo da viga (12 de dezembro de 2026)

O dono escolheu "Embaixo da viga" para os 451 ladrilhos de poste que ainda
ficavam 2D (tarefa 12 do plano dos objetos): os pintados num bloco que não é
tampa solta, porque tem paredes, rampa ou tipo de chão (as vigas sobre a
rua, os painéis de placa, o alto da própria coluna do poste do GTA 2). Todos
penduram a cabeça do GTA III, nunca de pé, uma por ladrilho ou as duas da
palavra `heads`, virada e posta como as da tarefa 11. O alto da cabeça fica
no lado de baixo do bloco:
- **embaixo da viga ou do bloco** (na base dele) quando o andar de baixo é
  ar, ou um bloco sem tipo de chão e sem tampa, e a cabeça não atravessa
  face desenhada ali; ilumina a rua, como as luzes de pórtico do GTA III;
- **embaixo da tampa** numa tampa aberta (sem parede), no bloco do alto da
  coluna do poste do GTA 2 (todas as paredes são o ladrilho `below`) e numa
  rampa aberta, aí no ponto mais baixo da rampa sobre a cabeça (os painéis
  de placa de ste 96, que sobem para longe da travessa);
- **embaixo do próprio alto** quando nada cabe embaixo e o GTA 2 desenha o
  bloco transparente (sem tipo de chão, toda parede uma figura chata ou o
  verso de uma).

Os 451 ladrilhos são figuras chatas sobre texels transparentes, e as
estruturas embaixo deles não têm tampa própria: o poste pintado some e o alto
liso do bloco não desenha nada; as paredes do bloco ficam. A luz da cabeça é
a da rua embaixo dela (o nível da tampa do chão, como nos semáforos
pendurados), não a do ladrilho. Em tudo mais é uma cabeça pendurada da
tarefa 11, a luz 2dfx incluída. De passagem, a checagem de parede da cabeça
pendurada passou a medir o lado "de lá" a partir da luz da cabeça, não da
origem do modelo (a revisão da tarefa 11, item menor 3); a contagem da
tarefa 11 não muda.

**Contagem** (ferramenta de rascunho sobre o código de colocação, a tabela
entregue e o cache de rascunho; a mesma linha no jogo de bil):

| Cidade | ladrilhos | embaixo do bloco | embaixo do alto | cabeças | mantidos |
|---|---|---|---|---|---|
| wil | 58 | 11 | 47 | 58 | 0 |
| ste | 25 | 0 | 25 | 47 | 0 |
| bil | 368 | 274 | 94 | 682 | 0 |

Em bil, as 274 embaixo do bloco são as vigas de parede 591 sobre a rua, cada
célula um poste: 548 cabeças, duas por célula. Os números da tarefa 11 não
mudam (de pé wil 775, ste 366, bil 182; pendurados 210, 434, 334; cabeças
210, 851, 542; nenhum mantido). Nenhum ladrilho de poste fica 2D em nenhum
mapa. 53 ladrilhos (wil 20, bil 33) não têm lugar embaixo (o bloco está
sobre o chão ou sobre um bloco com tampa) e penduram embaixo do próprio alto,
dentro do bloco transparente; a lista com nível e lugar está em
`work/o12/noroom53.txt`, para o dono olhar.

**No jogo** (`work/o12/`, com `INDEX.txt`; o "antes" é o binário da base no
mesmo tique da mesma rota): a linha da colocação de bil é a da contagem (`lamp
tiles not floating 368: hung under their block 274, under their top 94 (682
heads)`), e a de wil também. Na rota da viga do trem da tarefa 11, por baixo
das vigas 591 de bil em (49-54, 117-122, 3), um quadro desenha 134 a 149
cabeças penduradas contra 43 antes; no mesmo tique, as cartas chatas vistas de
lado sobre a viga somem e uma fila de cabeças do GTA III fica pendurada
embaixo dela, duas por célula, com as paredes da viga mantidas
(`png/beam-00500-street-x3.png`, `beam-00560-x2.png`). A mesma rota com
`props3d=tiles` sai idêntica pixel a pixel antes e depois (6 tiques). À noite
(céu gta3, 23:00 fixas) cada cabeça da viga tem a sua coroa e a sua poça de
luz na rua (`png/beam-00500-day-night-x2.png`); a linha de 5 s entrega 134 a
149 cabeças penduradas por quadro às luzes da noite. Os outros lugares (a viga
em (23-25, 32, 4), bil 576 embaixo do alto em (125, 3, 2), os painéis de ste
96 em (59, 23, 5), o alto da coluna de wil 750 em (56, 18, 5), e os da tarefa
11: ste 96 numa coluna e wil 750 num canteiro) ficam fora do alcance das
rotas (a de wil para num pátio, como a da tarefa 11) e aparecem nas vistas
desenhadas fora do jogo (`work/o12/ortho/`, antes e depois, sobre o mesmo
código de colocação): cada ladrilho amarelo trocado pelas cabeças embaixo da
viga, do painel, da tampa ou do alto, as colunas do poste do GTA 2 mantidas.

**Custo.** `--fps 120`, bil em 1080p, gta3 contra ladrilhos, duas execuções
alternadas (o método de `work/o10/fps-fix1/`): médias 120,1 e 120,0 contra
119,9 e 120,0, nenhuma janela abaixo de 119,8; tempo de GPU 1,60 e 1,81 ms
contra 1,43 e 1,65 ms. A diferença entre as médias dos modos (0,17 ms) fica
dentro da variação de cada modo entre execuções (0,21 e 0,22 ms; a tarefa 11
mediu até 1 ms). Nenhum custo aparece. `leaks` aos 75 s de uma execução em
bil: 419 vazamentos / 20048 bytes, nenhum do jogo ou da vista 3D (as leituras
da tarefa 11 foram 418 e 419).

**Limites.** Os 53 postes sem lugar embaixo ficam dentro do bloco
transparente, embaixo do alto dele; a lista é do dono olhar. Limite da noite
(do céu): uma cabeça pendurada cuja luz fica mais de dois andares acima do
chão no seu ponto acende a coroa mas não deita a poça de luz
(`v3d_shadow_mesh` procura o chão só dois andares abaixo): wil 197, ste 446,
bil 504 das cabeças penduradas, das tarefas 11 e 12 (a linha do registro
"heads too high for a light pool").

## Vista 3D com trens do GTA III: medido e escrito (12 de dezembro de 2026)

O lote único de execuções do plano dos trens (tarefa 5). O cache novo foi convertido
com o conversor do `main` (19c0e56) em `work/vehicles2/gta3-cars` (fora do git):
`converted 52 cars, 7 wheels, 256 textures` e
`derived: train_s (train, closed y -4.2..4.2: 11.60 x 3.06 x 3.80 ...), train_flat (... 11.60 x 3.00 x 1.20 ...),
linerun_cab (... 6.86 x 3.22 x 3.75 ...), linerun_box (... 5.09 x 2.82 x 3.35 ...); not written: none`.
O "antes" é o cache instalado hoje (`build-macos/bin/gta3-cars`, só leitura), que não tem os quatro modelos:
com a tabela nova ele desenha os `or=` (o log diz `key 59 -> train_s not in the cache; using coach`, e
`using barracks`, `using flatbed`, `using yankee`). Nenhuma caixa em nenhuma execução: todas as linhas de 5 s
dizem `boxes 0.0`. Todas as execuções pelo `slot.sh`, sem som (`GTA_AUDIO_MUTE=1`), 1280x720 salvo indicação.

**Capturas** (`work/vehicles2/after/`; execuções em `work/vehicles2/t5/`, roteiros `run5.sh`,
`session5a.sh` a `session5d.sh`):
- **Trem na estação** (ste, `route.keys`, tique 1290): `ste-train-at-station-new-t1290.png` contra
  `...-today-t1290.png`. Com o cache novo, o trem são vagões do metrô do GTA III encostados, sem vão entre eles;
  o recorte ampliado (`ste-train-at-station-new-crop-t1290.png`) não mostra emenda no corte fechado do
  vagão encurtado nem buraco para dentro da malha. Hoje: ônibus `coach` e o caminhão `barracks`.
  O último vagão do trem é o 6 (Box Car), que continua o Securicar. Dois trens se cruzando:
  `ste-two-trains-*-t1350.png`; o trem rumo à rampa: `ste-train-toward-ramp-*-t1500.png` (de longe; a rampa
  em si fica fora do quadro).
- **Cavalos sozinhos:** 64 em ste (`ste-cab64-far-*-t2080.png`, longe) e 63 em bil vindo de frente para o
  jogador (`bil-cab63-front-*-t870.png`): `linerun_cab` contra `yankee`.
- **A cegonha 66** parada em bil (34,2; 92,0), alcançada pela segunda rota de bil (o jogador a ~5 blocos):
  `bil-66-transporter-new-train_flat-t600.png` (o vagão plataforma, piso e truques, sem buraco),
  `...-today-flatbed-t600.png` (o caminhão do exército) e a comparação `...-comparison-trailer-t600.png`,
  com o carrinho de bagagem do GTA III (`trailer.dff`, objeto de mapa de `gta3.IDE`, txd `luggage`) girado 90°
  num cache de comparação no scratchpad (não versionado, não escolhido: decisão 5). Os três recortes lado a lado:
  `bil-66-crops-new-today-trailer-t600.png`. O carrinho fica alto e largo demais ao lado dos carros.
- **Não alcançado:** a rampa e a curva do trem de wil (x 141,5; y 199 a 213, a curva em y 198,5 num túnel).
  Na rota de wil o jogador renasce no hospital (152,5; 197,5) no tique 3886, de costas para a rampa; a
  tentativa de virar para oeste levou o jogador para a escadaria do hospital
  (`wil-ramp-not-reached-hospital-steps-t5060.png`). O trem passa ali nos tiques 5040 a 5120 (o log diz
  `key 60 ... at 141.50 207.38 2.38 ... -> train_s`, depois `at 142.62 198.50 1.00`), mas fora da tela.
  Por isso não se verificou na tela se o trem atravessa o teto do túnel; em ste não há túnel no trecho visto.
- **Não alcançado:** o caminhão articulado (cavalo com reboque) de lado e de cima, e a cegonha com carros.
  Em nenhuma execução (as 8 da tarefa 1 e as 12 de captura desta) um 55 ou 65 apareceu, nenhum 66 disse
  `hitch front|back` (o único 66, o de bil, diz `hitch none (no cab within 2.5 blocks)`) e nenhum carro
  ficou sobre um 66 (nenhuma linha `on 66: dz`).

**As verificações do construtor:**
- **Destroço do trem:** nenhum vagão chegou ao estado de destroço. Em todas as linhas `vehicles2` das chaves
  6, 59, 60 e 61 (ste-new 318, ste-old 320, wil 15-16, e as da tarefa 1) o `stage` é 0; só o 6 teve
  `damage 0x0076` em dois quadros (ste-new) e quatro (ste-old). Fumaça de um vagão do metrô: não vista.
- **Junta cavalo-reboque:** não medida (nenhum caminhão articulado na tela). `at=front` dos 55/65 segue o que
  a regra T2 deu, sem confirmação. Limite registrado, nada ajustado.
- **Altura dos carros na cegonha** contra o piso do `train_flat` (`on 66: dz`): não medida (o 66 sempre
  vazio). Limite registrado.
- **66 contra `trailer.dff`:** feito (acima).

**Replay** (`session5c.sh`, sem o registro `vehicles2`, `tools/compare_gta2_replay.py`): "Carros 3D" em
"Modelos do GTA III" (cache novo) contra "caixas", na caminhada (`replay-walk`, 1080p), no passeio de carro
(`classic-driving`) e na rota `route.keys` de ste:
`walk: ticks: 986 in common, 0 differ`, `drive: ticks: 1431 in common, 0 differ`,
`route: ticks: 2777 in common, 0 differ`. Com os modelos, o maior número de carros desenhados num quadro
médio de 5 s foi 10,7 no passeio e 31,3 na rota (que passa pelos trens e pelo cavalo 64); na caminhada nenhum
carro entra no quadro (0,0).

**Leaks** (`route.keys` em ste, 1080p, `--fps 120`, lido a 140 s): com "Modelos do GTA III" (cache novo)
`419 leaks for 20048 total leaked bytes`; com "caixas" `417 leaks for 19904 total leaked bytes`. Os mesmos
grupos nos dois: os ciclos do XPC do sistema (`NSXPCConnection` `LNDaemonApplicationInterface`, `xpc_connection_t`,
`dispatch_mach_t`); a diferença de 2 blocos (144 bytes) está num desses ciclos (139 contra 137 nós).
Nenhuma linha nomeia o jogo ou a vista 3D (`gta2_`, `v3d_`, `g3c_`, `hle_`, `d3d_metal`: 0 nos dois).
Pegada 884 MB contra 863 MB.

**FPS** (wil, `classic-driving`, 1920x1080, `--fps 120`, 50 s, sem capturas, cache de hoje contra o novo,
3 rodadas alternadas, a primeira janela de 5 s fora; `work/t10/fpsparse.py -w`):

| Rodada | Cache novo: média (menor janela) | Cache de hoje: média (menor janela) |
|---|---|---|
| 1 (novo, depois hoje) | 112,5 (95,0) | 112,5 (107,6) |
| 2 (hoje, depois novo) | 116,1 (108,0) | 114,9 (107,4) |
| 3 (novo, depois hoje) | 115,1 (108,0) | 112,8 (107,8) |

Os tiques ficaram em 30,2 a 30,4; GPU 1,30 a 1,66 ms por flip (novo) e 1,23 a 1,42 (hoje). A janela de 95 da
rodada 1 do cache novo é uma só (a primeira execução da sessão); nas outras duas o mínimo é igual. Sem
mudança de ritmo. A rota de wil não passa por trens; o custo dos modelos novos não aparece nela.

**Limites** (também em `docs/macos.md`): o baú dos reboques 55/65 ocupa uns 0,74 dos 2,0 blocos, na escala
verdadeira do cavalo (regra T3; os "uns 1,1" eram estimativa); a locomotiva (60) é o próprio vagão; o 6 continua
o Securicar; a junta cavalo-reboque, a altura dos carros na cegonha, a rampa e a curva de wil e o destroço de
um vagão não foram vistos.

**O registro do modelo:** a linha `[3d] cars: key K -> <modelo> (scaled)` agora só diz `(scaled)` quando o
modelo desenhado tem escala diferente de 1 (`g3c_entry_scale(en, alt)`): o modelo `or=` é desenhado na escala 1
(regra T4) e não diz mais `(scaled)`. Só texto de log; `g3c_entry_scale` já tem teste (`test_at_shift`).

**Instalação:** não feita por esta tarefa (a pasta `build-macos/bin/gta3-cars` é usada por outras execuções);
fica com o controlador, após a revisão final.

## GTA 2 no Android, etapa 0 (12 de dezembro de 2026)

**O que foi entregue:** o jogo 2D do GTA 2 roda no tablet do dono (Lenovo TB390FU, serial `HND2UPL6`) com o Direct3D por software do win32hle sobre o SDL2. A tradução é a mesma do Mac, recompilada com `RECOMP_MEM_BASE=0x2000000000`. Os detalhes, os comandos e os formatos estão em `docs/android.md`.

**A prova:** `tools/android/smoke.sh` termina em `SMOKE PASS` em todas as seis execuções da tarefa final, com as 12 verificações `ok` (boot, reads, settings, frontend, in_game, pad, walk, keyboard, audio, screens, no_crash, alive). O menu foi alcançado, o jogo começou, o boneco andou com o gamepad virtual (pelo menos 3 posições distintas entre as amostras com movimento segurado), o Esc do teclado abriu a pergunta de sair, o mixer abriu e um player ficou ativo no `dumpsys audio`, as capturas não eram pretas nem uniformes e o aplicativo seguia vivo antes da parada.

**Números medidos** (quadros desenhados por segundo andando, duas execuções cada):

| Ajuste | Execução 1 | Execução 2 |
|---|---|---|
| 1752x1095, 60 fps | 18,8 | 18,7 |
| 1168x730, 60 fps | 21,6 | 22,7 |
| 1168x730, 30 fps | 23,0 | 22,8 |

**A regra de desempenho:** abaixo de 50, a resolução cai para 1168x730; ainda abaixo, `fps=30`. As duas etapas foram aplicadas e a taxa continua abaixo da meta (cerca de 23 contra 30). O padrão de `push_data.sh` passou a ser **1168x730, fps=30**, o melhor ajuste que passa. Nada mais foi ajustado. O limite é o rasterizador por software na CPU; **a correção real é a etapa 2 (Direct3D sobre Vulkan, na GPU)**.

**Evidências** (git-ignoradas, em `work/android/t6/`): `smoke-20261212-234233`, `-234330` (padrão), `-234449`, `-234542` (1168x730), `-234659`, `-234752` (1168x730, 30 fps); mais `build.txt`, `package-push.txt`, `mac-gate.txt` e `host-tests.txt`. Última linha de cada `result.txt`: `SMOKE PASS`.

**Olhadas nas capturas finais** (`-234752`): menu principal do GTA 2 com PLAY em vermelho, OPTIONS e QUIT; no jogo, a praça avermelhada sob o letreiro "JESUS SAVES" com as barras de respeito, a pontuação e os corações; depois da caminhada, o telhado escuro com a seta do jogador e a legenda do ponto de salvamento; e a pergunta "Is that it?" com ENTER e ESC.

**Tamanhos e tempos:** `libmain.so` com 37.675.560 bytes; APK com 40.100.961 bytes; envio dos dados (384 MB, 333 arquivos) em cerca de 16,5 s; do início ao menu, cerca de 4 s.

**Decisões e desvios que valem:**
- AN1: os itens 3D e de imagem do F10 ficam escondidos no Android; F9 registra que o 3D precisa do Vulkan (etapa 3).
- AN4 e AN5: trava compartilhada do aparelho; nenhuma execução interrompe outro aplicativo (espera até 9 minutos, sem fechar nada).
- AN6: o log vai para um arquivo (`files/log/gta2-last.log`), para sobreviver ao `_exit`.
- AN7: a abertura (Bink) não termina sozinha; o primeiro início pede uma tecla até a etapa 1.
- O Mac não mudou: arquivos compartilhados só mudam dentro de `#ifdef __ANDROID__`.

**Não verificado de propósito:** um gamepad físico (só à mão; o DualSense do dono usa o mesmo caminho do SDL), segundo plano e retomada (etapa 1) e os filmes (etapa 1).
