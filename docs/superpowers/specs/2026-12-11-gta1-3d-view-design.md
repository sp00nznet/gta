# GTA 1 em 3D, câmera em terceira pessoa (modo A)

Data: 11 de dezembro de 2026.

Estado: aprovado pelo dono em 2026-12-11 (todas as recomendações).

## Intenção

O dono quer jogar o GTA 1 e o GTA 2 "como o GTA 3": em 3D, com a câmera
atrás do personagem. O GTA 2 já tem o modo A (`2026-12-07-gta2-3d-view-design.md`)
e, depois dele, os carros, as pessoas, o fogo, os objetos e as sombras do
GTA III de Xbox do dono. O desenho do GTA 2 deixou o GTA 1 "para um documento
próprio, que reaproveita o que este construir". É este documento, o último
item da fila.

Ele cobre só o modo A do GTA 1: a cidade montada com o material do próprio
jogo, carros e pessoas como figuras, a câmera atrás do jogador. Os modelos do
GTA III no GTA 1 (o modo B) e os controles do GTA 3 (o modo C) terão desenhos
próprios, depois deste. O London fica de fora (ver "Fora do escopo").

O GTA 1 é diferente do GTA 2 em três pontos que mudam o desenho:
- **Ele desenha por software.** A cidade é desenhada em 16 bits na memória,
  não por Direct3D. O que já existe na GPU é a cópia exata dos preenchimentos
  do jogo (`--gpu-city`, `gta1_gpu.m`) e o apresentador do GTA 2 sobre o quadro
  pronto (`gta1_present.m`).
- **Não há referência pronta.** O GTA 2 tinha os documentos do GTA 2
  Recompiled (`docs/re/`). Para o GTA 1, o que se sabe é o que o projeto já
  achou no lift (`gta1_fps.c`, `gta1_raster.c`, `docs/macos.md`) e o que a
  pesquisa achou agora. Cada endereço novo tem que ser achado no lift.
- **A repetição é curta.** A repetição gravada do GTA 1 (`gta1_replay.c`) só
  bate por cerca de 200 quadros com teclas. Ela não serve como o teste de
  "0 ticks diferentes" do GTA 2. O GTA 1 tem, em troca, a conferência da
  memória inteira do jogo que o `--fps` já usa (`GTA1_FPS_CHECK`).

## Objetivos

- **Cidade:** a cidade inteira em 3D, a partir dos blocos do mapa que o jogo
  tem na memória (paredes, tetos, rampas, cercas, água), com os ladrilhos do
  estilo carregado e as cores que o jogo usa. As mudanças de mapa feitas pelas
  missões aparecem.
- **Câmera:** em terceira pessoa, atrás do jogador, a pé e no carro, sem
  atravessar prédios, como no GTA 2.
- **Coisas que se movem:** carros, pedestres e objetos saem nas posições e
  rotações que o jogo usa e com a imagem que ele escolheu para aquele quadro.
- **Névoa:** esconde onde o jogo deixa de desenhar carros e pessoas.
- **HUD:** desenhado por cima, como hoje: pontos, multiplicador, pager,
  mensagens. A seta de missão é a exceção (etapa 4).
- **Liga e desliga:** `--3d`, um item na F10, uma chave no ini e uma tecla
  durante o jogo. Desligado, nada deste código roda, e o jogo é idêntico ao
  de antes.
- **Funciona junto com o resto:** `--fps 60/120`, resoluções até 4K, presets
  de imagem, bloom, SMAA, LUT, `--gpu-city` e o pack HD de ladrilhos.

## Restrições

As do projeto, iguais às dos planos anteriores:
- "Priorizar exclusivamente macOS ARM64 e Apple Silicon."
- "Utilizar Metal como API gráfica nativa."
- "Não introduzir dependências desnecessárias."
- "Preservar a lógica original do jogo."
- "Não alterar física, colisões, scripts, missões, IA ou comportamento original inadvertidamente."
- "Não prejudicar GTA 1, GTA London 1969 ou GTA London 1961."
- "Isolar funcionalidades específicas do GTA 2 quando necessário."
- "Não distribuir executáveis, assets ou outros arquivos proprietários do jogo."
- "Não mascarar problemas com stubs, hacks ou retornos artificiais."
- "Não considerar uma funcionalidade concluída apenas porque compilou."
- "Todos os efeitos devem ser opcionais."
- "Não aplicar técnicas de renderização 3D que dependam de informações inexistentes no motor original sem antes definir uma implementação tecnicamente correta."

E as regras de trabalho: testes do jogo em silêncio (`GTA_AUDIO_MUTE=1`),
commits sem atribuição de ferramenta, os arquivos instalados em
`build-macos/bin` trocados só na instalação final.

### O que não pode acontecer (anti-objetivos)

- **Mexer na lógica.** O 3D só lê a memória do jogo. A única exceção é a da
  etapa 3: um desenho a mais dentro de uma transação, com a memória do jogo
  devolvida inteira depois, como o `--fps` já faz (ver a etapa 3).
- **Mudar o zoom da câmera do jogo** fora de uma transação.
- **Mudar o que o GTA 2 faz.** Nenhum arquivo `gta2_*` muda de comportamento.
  Se algum precisar mudar (por exemplo, para expor uma função), a mudança é um
  commit à parte, e os testes do GTA 2 e as capturas do 3D dele passam iguais.
- **Tocar no London.** Nada deste trabalho compila no alvo `london`.
- **Esconder falhas.** O que não puder ser mostrado em 3D fica de fora com uma
  linha no log, nada de valor inventado em silêncio.
- **Vazar memória.** `leaks` estável.

## O que se sabe

A marca H indica fato lido no lift ou medido nos arquivos do dono. M indica
dedução a partir do código e dos dados. "?" fica para o construtor.

### O mapa (.CMP) na memória

- **Onde (H).** O carregador `sub_00438200` lê o cabeçalho de 28 bytes,
  confere a versão 331 (`0x00438244`) e lê o resto num bloco só:
  - `[0x5C1C1C]` é a base: 256×256 palavras de 32 bits, o deslocamento de
    cada coluna;
  - `[0x5C2C70]` são as colunas (base + 0x40000);
  - `[0x5C0BFC]` são os blocos (colunas + tamanho das colunas).

  É o mesmo arranjo do arquivo. Nos três mapas do dono, todas as 65536
  entradas da base são válidas.
- **Coluna (H).** Uma palavra de altura `h` (0 a 5; 6 é coluna vazia, o
  carregador testa isso), depois `6 − h` números de bloco. São só 6 níveis,
  contra 8 do GTA 2.
- **Ordem (M).** A lista vai de cima para baixo: o nível 0 é o mais alto, o 5
  o mais baixo. Exemplo em NYC (100,128): a tampa do telhado (43) no nível 0,
  paredes nos níveis 0 a 3, portas no 3, ar no 4 e no 5. Nas ruas, o chão
  visível é a tampa do nível 4, e o tipo do chão (rua, calçada) fica no bloco
  de cima, o nível 3. Os objetos do mapa têm z perto de 255, logo acima de
  4 × 64: o z conta para baixo, 64 unidades por bloco.
- **Bloco (H no tamanho, M nos bits).** São 8 bytes:
  - uma palavra de tipo: direções, tipo do chão (ar, água, rua, calçada,
    campo, prédio), o bit "flat", a rampa e o giro da tampa;
  - um byte extra: semáforo, remapeamento de cor, espelhos de lado, trilho;
  - os ladrilhos dos quatro lados e o da tampa, um byte cada, 0 = nenhum.

  Os lados e as tampas são conjuntos separados de ladrilhos no estilo. O maior
  número de lado e de tampa de cada mapa cabe exatamente no tamanho de cada
  conjunto do seu estilo (NYC: 194 de 195 lados, 153 de 154 tampas).
- **Rampas (H nos valores, M no sentido).** Só os códigos 1 a 44: os mesmos
  intervalos do GTA 2 (26° em dois passos, 7° em oito, 45°). Não há as
  diagonais nem os blocos parciais do GTA 2 (45 a 63). A fórmula do GTA 2
  (`v3d_slope`) serve, se a conferência de cima confirmar o sentido.
- **O mapa muda durante o jogo (H).** O `MISSION.INI` tem `CHANGE_BLOCK` (26),
  `CHANGE_TYPE` (242) e `BLOCK_INFO` (253). A área de blocos tem espaço fixo
  (0xADD4 bytes, 5562 blocos; NYC carrega 5318), então as missões podem
  acrescentar blocos. O 3D confere cada pedaço por hash, como no GTA 2.

### O estilo (.G24)

- **Ladrilhos (H).** Páginas de 256×256 de 8 bits em `[0x78C110]`, 16
  ladrilhos de 64×64 por página. A cor passa pela CLUT do ladrilho
  (`sub_004385B0`: paleta virtual pelo índice em `[0x77552C]`, as CLUTs a
  partir de `[0x7750CC]`). Isso é o que `gta1_raster.c` e `gta1_hd.m` já leem.
- **Carros (M).** O primeiro registro de carro do estilo começa com largura
  30, comprimento 62 e profundidade 10, em 1/64 de bloco. O GTA 1 tem altura
  de carro nos dados; o GTA 2 não tinha, e usou 0,3 bloco fixo.
- **Grupos de sprites (H nos números, ? na ordem).** Os últimos 42 bytes do
  estilo são 21 contagens de grupo. Podem dar o tipo de cada sprite pelo
  número, como o SPRB fez no GTA 2.

### O que se move

- **Posição (H).** `sub_0047C050` desenha um registro de posição e os que
  estão presos a ele (`+0x50`): x, y e z em 16.16 em +0, +4 e +8, o ângulo em
  +0x18 (1024 por volta). `sub_0047C130` projeta. O `--fps` já interpola esses
  campos ali (`gta1_fps_object`).
- **Imagem (M).** Dentro do desenho de um registro, o polígono
  `sub_00496CF0` traz a página, o retângulo do sprite e a CLUT. O
  `gta1_raster.c` já calcula isso (`span_t`: page, lut, umin..vmax).
- **Tipo (?).** Carro, pedestre ou objeto: pelo número do sprite contra os
  grupos do estilo, ou pelo endereço do registro dentro das tabelas de carros
  e de pedestres em `.data`. O construtor acha.
- **Câmera (H).** O registro de vista do jogador: `0x74F160 + 0x1BC × [0x74F83C]`,
  altura em +0x18, posição em +0x1C e +0x20, 64 unidades por bloco.

### O quadro

- **Ordem (H).** `sub_00430D40` desenha o quadro: a cidade (`sub_004389F0`,
  camada por camada) e depois o HUD (`sub_00483390`).
- **A separação do HUD já existe (H).** No topo de `sub_00483390`, o gancho
  `gta1_world_drawn` copia a cidade. O apresentador acha o HUD onde o quadro
  difere dessa cópia e recompõe o quadro. É assim que o SMAA, o bloom e o HUD
  ampliado já funcionam.
- **A transação existe (H).** Os quadros extras do `--fps` chamam o desenho do
  jogo com a memória `.data` (0x4AB000 a 0x791000) copiada antes e devolvida
  depois. Um teste deu 59 de 59 quadros idênticos, palavra por palavra.

### O que o 3D do GTA 2 já tem

| Parte | Para o GTA 1 |
|---|---|
| `gta2_view3d_cam.c` (câmera, suavização, colisão por callback) | Serve como está. Falta só converter o ângulo do GTA 1 (1024 por volta). |
| `gta2_view3d_spr.c` (caixa, cartão, quadrado no chão) | Serve como está. |
| `gta2_view3d_live.c` | O fade, a velocidade e o tempo de jogo servem. O retângulo esticado e a escolha do alvo são do GTA 2. |
| `gta2_view3d_map.c` | A fórmula das rampas e a forma das faces servem. A leitura é do formato do GTA 2 (8 níveis, blocos de 12 bytes, faces de 16 bits). |
| `gta2_view3d_shaders.metal.h` | Os shaders da cidade e dos sprites servem quase todos. |
| `gta2_view3d.m` (3347 linhas) | É do GTA 2: ganchos no Direct3D, sprites tirados dos quads do D3D, endereços do GTA 2. Serve de modelo, não de código a ligar. |
| Testes `tests/gta2_view3d_cam_test.c`, `_spr_test.c` | Valem sem mudança. |

O alvo `gta1` já compila arquivos `gta2_*` puros (`gta2_cube.c`,
`gta2_metal_present.m`, `gta2_smaa.m`). Ligar `gta2_view3d_cam.c` e
`gta2_view3d_spr.c` nele segue esse padrão.

## Abordagens consideradas

1. **Um núcleo comum.** (não escolhida) O 3D do GTA 2 é dividido em um núcleo neutro (malha,
   passadas de Metal, câmera, névoa) e uma parte por jogo.
   - Um só código para manter.
   - Mexe em 3347 linhas do GTA 2 que funcionam e foram medidas. Cada
     etapa do GTA 1 obrigaria a refazer as conferências do GTA 2. É a maior
     das três.
2. **Uma frente própria do GTA 1 que usa as partes puras do GTA 2 (escolhida pelo dono).**
   - Arquivos `gta1_view3d*`, só no alvo `gta1`.
   - Usa sem mudar `gta2_view3d_cam.c`, `gta2_view3d_spr.c`, as funções
     genéricas de `gta2_view3d_live.c` e os shaders.
   - O leitor do mapa é novo (o formato é outro) e entrega as mesmas faces
     (`v3d_face_t`).
   - A passada de Metal é nova, mais curta que a do GTA 2, porque não há
     Direct3D a interceptar: o 3D desenha numa textura sua, e o apresentador
     do GTA 1 compõe o HUD por cima.
   - O GTA 2 fica intocado. Há alguma repetição na passada de Metal
     (estimo 800 a 1200 linhas parecidas com as do GTA 2).
3. **Desfazer a projeção do que o jogo desenha.** (não escolhida) Os preenchimentos do GTA 1
   são trapézios na tela, com profundidade conhecida por nível. Daria para
   levá-los de volta ao mundo.
   - Seria fiel ao pixel.
   - Só mostra o retângulo que o jogo desenha, uns poucos blocos em volta
     do jogador. É o mesmo motivo que fez o GTA 2 descartar essa ideia.

**Decisão do dono: a 2.** Ela isola o GTA 1, não arrisca o GTA 2 e reaproveita o que
já é independente de jogo. Se um dia houver um terceiro jogo em 3D (o London),
a extração do núcleo da abordagem 1 passa a valer a pena, com três casos
para guiar.

## Desenho recomendado, em etapas

Cada etapa é testável sozinha e termina com medição e capturas antes da
próxima.

### Etapa 1: a cidade em 3D e as figuras como cartões

É a etapa equivalente à primeira do GTA 2.

- **A opção.** `--3d`, `mode3d=on` no `gta-macos.ini`, um item "3D view" na
  F10 do GTA 1 e a tecla F9, se o GTA 1 não a usar (o construtor confere).
  - A variável é própria do GTA 1 (`g_gta1_3d_want`), dona do menu, como a
    do GTA 2. O GTA 2 não a lê.
  - Sem o apresentador em Metal (`gta1_present_start` falhou), o 3D não liga,
    e o log diz por quê.
- **Os ganchos.** São só os que já existem, em `tools/patch_gen.py`:
  - **Início da cidade (`sub_004389F0`):** o quadro decide se é 3D, uma vez
    só.
  - **Cada registro desenhado (`sub_0047C050`, `0x0047C05F`):** o 3D anota
    o registro, depois do `gta1_fps_object`, para ler a posição já
    interpolada.
  - **Cada polígono (`sub_00496CF0`):** dentro da janela de um registro, a
    imagem desse registro.
  - **Início do HUD (`sub_00483390`):** a passada 3D.

  Os ganchos podem ser novas linhas nas mesmas funções, chamadas na mesma
  ordem. Com a opção desligada, cada um testa uma variável e volta.
- **O jogo continua desenhando a sua cidade 2D na página.** Isso mantém:
  - a página do jogo idêntica, logo a soma de cada quadro no log da
    repetição continua a mesma, com 3D ou sem;
  - a separação do HUD por diferença, que já funciona.

  O apresentador mostra a cena 3D onde hoje mostraria a cidade, e o HUD por
  cima. Com `--gpu-city`, o desenho 2D custa uns 5 ms a 4K. Por software, uns
  28 ms. O construtor mede e registra.
- **O mapa (`gta1_view3d_map.c`, C puro, com teste).**
  - Lê base, colunas e blocos pelos três ponteiros acima, com a checagem de
    leitura do `--fps`. Nada é escrito.
  - Monta as faces em pedaços de 16×16 colunas, com o mesmo `v3d_face_t` do
    GTA 2. O nível L do GTA 1 vai de `5 − L` a `6 − L` blocos de altura (z para
    cima).
  - As rampas 1 a 44 usam `v3d_slope`. O giro da tampa vem dos bits 14-15, os
    espelhos dos lados vêm do byte extra, e o bit "flat" faz a face
    transparente e de dois lados.
  - Um hash por pedaço refaz a malha quando uma missão muda um bloco. A
    conferência é espalhada pelos quadros, como no GTA 2 (`v3d_sweep_*`).
- **Os ladrilhos.** Os de lado e os de tampa saem das páginas em
  `[0x78C110]`, pela CLUT que o jogo usa para aquele ladrilho e
  remapeamento. Vão para um array de texturas 64×64. Se o pack HD do GTA 1
  (`--hd`) tiver o ladrilho, entra a imagem HD, pelo mesmo nome que
  `gta1_hd.m` dá.
- **As figuras.** Cada registro anotado vira uma figura:
  - **Imagem:** o retângulo do sprite na página, convertido pela CLUT num
    atlas do quadro, como o atlas do GTA 2.
  - **Lugar e giro:** os do registro.
  - **Forma:** pedestres e objetos ficam em pé, virados para a câmera. Os
    carros ficam deitados na altura do registro, com a imagem de cima. Sem
    tipo confirmado, a figura fica em pé e o log conta.
- **A conferência de cima.** É uma câmera do 3D posta exatamente na vista do
  jogo (posição e altura do registro de vista, a projeção tirada de
  `sub_0047C130` e de `sub_00497035`). A imagem 3D é comparada com a página do
  próprio jogo no mesmo quadro: bordas de blocos, ladrilhos, rampas e o lugar
  das figuras. É aqui que as deduções M (a ordem dos níveis, o tipo acima da
  tampa, o sentido das rampas, os espelhos) se confirmam ou se invertem.
- **Uma câmera atrás simples**, sem suavização, só para olhar.

### Etapa 2: a câmera de verdade, a névoa e os carros como caixas

- **A câmera** é a `gta2_view3d_cam.c`, sem mudança:
  - o alvo é o pedestre do jogador, ou o carro dele;
  - a suavização é por tempo real;
  - salto de 3 blocos ou mais vai direto;
  - colisão com um `v3d_solid` do GTA 1.

  Os ponteiros do jogador, do pedestre e do carro são achados no lift.
- **A névoa e o céu.** A névoa da cidade fica longe, com alvo de 40 blocos,
  ajustada pelo ritmo de quadros. As figuras aparecem e somem com fade na
  borda do que o jogo desenhou (`v3d_fade_alpha`).
- **Os carros** viram caixas como no GTA 2: a imagem no teto, as bordas
  escurecidas nos lados. A altura vem da profundidade do registro de carro do
  estilo, se o construtor confirmar o campo. Se não, fica 0,3 bloco como no
  GTA 2, e o log diz.

### Etapa 3: o alcance das figuras

O jogo só desenha as figuras que caem na sua vista de cima. Atrás do jogador,
a câmera olha bem mais longe.

- **A ideia.** Uma segunda chamada do desenho do jogo, dentro de uma
  transação igual à do `--fps`:
  - antes, a altura do registro de vista sobe;
  - os preenchimentos não desenham nada;
  - só se anotam os registros;
  - depois, a memória `.data` volta inteira.

  A câmera da lógica nunca vê a altura mudada.
- **A conferência.** Uma `GTA1_3D_CHECK` compara `.data` depois de cada
  transação, como a `GTA1_FPS_CHECK`.
- **Se der diferença** ou se o custo for alto demais, a etapa sai. A névoa
  das figuras fica na borda da vista do jogo, e isso fica registrado.

### Etapa 4: a seta de missão

- A seta do HUD aponta numa tela com o norte para cima. Com a câmera girando,
  ela apontaria errado.
- **No 3D, a seta do jogo não é desenhada.** O construtor acha a função dela
  dentro de `sub_00483390` e confere com `GTA1_3D_CHECK` que pulá-la não muda
  nada na memória.
- **No lugar dela, entra uma seta no mundo** sobre o alvo, e uma na borda da
  tela quando o alvo está fora da vista, como no GTA 2. A posição do alvo vem
  da memória do jogo.
- **Os outros desenhos do HUD** que dependem do lugar no mundo são listados.
  Cada um é refeito ou fica registrado como limitação.

### Etapa 5: junto com o resto, medido

- **`--fps 60/120`:** os quadros extras já são desenhos do jogo, então os
  ganchos rodam neles com as posições interpoladas. O 3D desenha em cada um.
- **Efeitos:** o SMAA e o bloom passam a trabalhar sobre a cena 3D. O HUD
  ampliado continua sobre o HUD separado.
- **Medição:**
  - resoluções de 1080p, 1440p e 4K, a 60 e a 120 quadros;
  - `leaks`;
  - 40 minutos sem falha;
  - capturas a pé, no carro, nas três cidades;
  - a documentação em `docs/macos.md`.

### Tamanho, honesto

Medido contra o modo A do GTA 2: 28 commits entre 7 e 10 de dezembro, sem
contar o desenho. O GTA 1 deve dar um pouco mais, porque cada endereço novo
tem que ser achado no lift sem referência pronta.

| Etapa | Linhas novas (código e testes) | Commits |
|---|---|---|
| 1. Cidade e cartões, com a conferência de cima | 1800 a 2200 | 12 a 15 |
| 2. Câmera, névoa, caixas | 400 a 600 | 4 a 6 |
| 3. Alcance por transação | 250 a 400 | 3 a 5 (pode terminar em "não deu", registrado) |
| 4. Seta de missão | 300 a 400 | 3 a 5 |
| 5. Junto com o resto, medição, documentação | 150 a 300 | 4 a 6 |
| **Total** | **cerca de 3000 a 3900** | **26 a 37** |

No ritmo do GTA 2, são **5 a 7 dias de trabalho**. A etapa 1 é quase metade,
e é nela que mora o risco: os campos M e "?" acima.

## Fora do escopo

- **Os modelos do GTA III no GTA 1 (o modo B).** Decisão do dono: é o passo
  seguinte a este modo, antes dos controles, num desenho próprio. Carros,
  pessoas e objetos do GTA III no GTA 1:
  - as pastas convertidas (`gta3-cars`, `gta3-peds`, `gta3-props`) não
    dependem do jogo, e os leitores (`gta2_cars3d.c`, `gta2_peds3d.c`,
    `gta2_props3d.c`) leem arquivos;
  - o que é novo é do GTA 1: as tabelas de correspondência (modelo de carro do
    GTA 1, tipo de pedestre, tipo de objeto), os campos de dano, portas e
    animação nos registros do GTA 1;
  - a altura e o tamanho dos carros do GTA 1 já estão no estilo, o que ajuda
    no encaixe;
  - as árvores do GTA 1 já são figuras, não ladrilhos, então trocá-las é mais
    simples que no GTA 2.
- **London 1969 e 1961.** Não rodam no macOS hoje: o alvo `london` é só do
  host Windows, e não há lift do London nesta árvore. Nada daqui compila nele.
  Os endereços do GTA 1 ficam num arquivo só, para que um porte futuro saiba
  o que procurar.
- **Os controles e a física do GTA 3 (o modo C).** Os controles do GTA 1 já
  são relativos ao personagem, e combinam com a câmera atrás.
- **Luzes dinâmicas, sombras e efeitos** além das figuras do jogo.
- **O jogo em rede:** o 3D segue o jogador local. Funciona se funcionar, mas
  não entra nos testes.
- **Sem Metal:** se o apresentador não sobe, o jogo fica em 2D.
- **O estilo de 8 bits (.GRY):** não é testado, porque o jogo daqui carrega o
  `.G24`.

## Como saber que funcionou

- **Lógica intacta:**
  - `GTA1_3D_CHECK=1` compara `.data` antes e depois de cada passada 3D e de
    cada transação, e não acha diferença, a 30, 60 e 120;
  - nas repetições de andar e de dirigir, dentro da janela em que o GTA 1
    repete, o log de quadros (somas da página e estado do `rand`) dá igual com
    3D e sem.
- **Cidade correta:**
  - um teste em `tests/` monta a malha a partir dos `.CMP` do dono (NYC, SANB,
    MIAMI), quando `GTA1_DATA` aponta para eles, e confere contagens de faces,
    rampas e faces "flat";
  - em jogo, a conferência de cima bate com a página do jogo nas bordas e nos
    ladrilhos, e a diferença que sobra é medida e explicada.
- **Figuras:** na conferência de cima, as figuras caem onde o jogo as desenha.
- **Mapa vivo:** uma missão que muda blocos aparece em 3D no quadro seguinte.
- **Ritmo:** a 1080p, 1440p e 4K, a 60 e a 120 quadros, com `--gpu-city`, sem
  derrubar os 23,3 passos por segundo.
- **Memória e estabilidade:** `leaks` estável e 40 minutos sem falha, em
  silêncio.
- **GTA 2 intacto:** compila, os testes `gta2_view3d_*` passam e as capturas
  do 3D do GTA 2 saem iguais.
- **A olho:** capturas a pé, no carro e numa missão, nas três cidades, entram
  na documentação.

## Decisões minhas (aceitas pelo dono)

1. **A abordagem 2.** É a única que não mexe no GTA 2. Decisão do dono: arquivos próprios do GTA 1, sem mexer no GTA 2, e não um núcleo compartilhado.
2. **A página do jogo continua com a cidade 2D.** O 3D troca só o que o
   apresentador mostra. Com isso, a repetição e a separação do HUD continuam
   valendo. Desligar os preenchimentos para ganhar tempo fica para depois, se
   a medição pedir.
3. **O 3D exige o apresentador em Metal**, mas não exige `--gpu-city`. A
   documentação recomenda `--gpu-city` em resolução alta, com os números
   medidos.
4. **As deduções do mapa (M) entram como hipóteses** e são confirmadas ou
   invertidas pela conferência de cima, como no GTA 2. As hipóteses são a
   ordem dos níveis, o tipo de chão no bloco acima da tampa e o sentido das
   rampas.
5. **A altura dos carros vem do estilo** se o campo se confirmar. Se não, fica
   o 0,3 do GTA 2, com aviso.
6. **O alcance por transação (etapa 3) é uma tentativa.** Ela usa o mecanismo
   que o `--fps` já provou. Se não passar na conferência, sai. Decisão do dono:
   tentar o desenho extra com a memória do jogo restaurada depois, e desligar
   se a verificação falhar; a névoa na borda do que o jogo desenha é só o
   recurso para quando ele sair.
7. **Os arquivos novos** se chamam `gta1_view3d*.{c,m,h}`, com os endereços do
   GTA 1 reunidos num só. Os `gta2_view3d_cam.c` e `gta2_view3d_spr.c` são
   ligados no alvo `gta1` sem mudança. O `gta2_view3d_map.c` também, por
   `v3d_slope` e `v3d_sweep_*`, já que é C puro e não lê a memória do GTA 2.
8. **A tecla é F9 e a chave do ini é `mode3d`,** como no GTA 2, cada jogo com
   a sua variável.

## O que fica para o construtor

- **Endereços do GTA 1:**
  - o sinal de "em jogo";
  - os ponteiros do jogador, do pedestre e do carro dele;
  - o campo de tipo de cada registro desenhado, ou os limites das tabelas de
    carros e pedestres;
  - os dados da seta de missão e a função que a desenha.
- **Confirmar no lift os bits do bloco** (tipo, flat, rampa, giro, espelhos,
  remapeamento), a ordem dos níveis e as unidades do z dos registros.
- **Confirmar que os polígonos de um registro** são desenhados dentro da
  chamada dele, sem ordenação adiada.
- **Achar a CLUT de cada ladrilho** como o jogo escolhe: a paleta virtual mais
  o remapeamento do bloco. Achar também a regra de sombra das paredes (as
  flags 0x4000, 0x8000 e 0xC000) e se há tiles animados, e onde fica o estado
  deles.
- **Tirar a projeção da vista de cima** de `sub_0047C130` e de
  `sub_00497035`, para a conferência.
- **Conferir se F9 está livre** no GTA 1.
- **Os números da câmera e da névoa,** ajustados olhando o jogo e
  registrados.
- **A organização dos arquivos e dos testes,** e o ponto exato de encaixe da
  cena 3D no `gta1_present.m`.
