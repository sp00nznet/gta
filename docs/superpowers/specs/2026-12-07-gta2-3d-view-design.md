# GTA 2 em 3D, câmera em terceira pessoa (modo A, caminho 2)

Data: 7 de dezembro de 2026. Estado: aprovado pelo dono em 7 de dezembro de 2026.

## Intenção

O dono do projeto quer jogar o GTA 1 e o GTA 2 "como o GTA 3": em 3D, com a
câmera atrás do personagem. Ele aprovou fazer isso em três etapas:

- **A:** o 3D montado só com o material do próprio jogo. É este documento.
- **B:** os modelos 3D lidos da cópia do GTA 3 ou do Vice City do próprio
  usuário.
- **C:** controles e física no estilo do GTA 3.

Este documento cobre só o A, e só no GTA 2. O GTA 1, o B e o C terão desenhos
próprios, que reaproveitam o que este construir.

No A, o dono escolheu o **caminho 2**:

- a cidade é montada a partir do mapa que o jogo mantém na memória;
- carros, pessoas e objetos vêm do que o jogo desenha, nas posições exatas
  dele.

## Objetivos

- **Cidade:** a cidade inteira em 3D de verdade, a partir dos blocos do mapa
  (paredes, tetos, rampas, cercas, água), com os tiles originais do estilo
  carregado. As mudanças de mapa feitas pelos scripts aparecem.
- **Câmera:** em terceira pessoa, atrás do jogador.
  - A pé, segue a direção do pedestre.
  - No carro, segue a direção do carro, mais alta e mais afastada conforme a
    velocidade.
  - Não atravessa prédios.
- **Coisas que se movem:** carros, pedestres, objetos, projéteis e explosões
  saem nas posições e rotações que o jogo usa e com a imagem que ele escolheu
  para aquele quadro (animação, cor do gang, amassados, luzes).
- **Névoa:** esconde onde o jogo deixa de simular e desenhar carros e
  pessoas.
- **HUD:** desenhado por cima, como hoje: dinheiro, textos, pager, menus de
  pausa. As setas de missão são a exceção (ver "As setas de missão").
- **Liga e desliga:** com uma opção de linha de comando, com o item no ini e
  com uma tecla durante o jogo. Desligado, nada deste código roda, e o jogo é
  idêntico ao de antes.
- **Funciona junto com o resto:** com `--fps 60/120` (posições interpoladas),
  widescreen, resoluções até 4K, presets de imagem, bloom, SMAA, LUT e o pack
  HD.

## Não objetivos (fica para depois)

- **Modelos 3D de carros e pessoas:** ficam para o B. No A, carros são
  caixas e pessoas são figuras planas (ver Desenho).
- **Controles e física:** controles analógicos, mira livre e física 3D ficam
  para o C. No A, os controles são os originais. Eles já são relativos ao
  personagem (para cima anda para frente, os lados giram), por isso combinam
  com a câmera atrás.
- **Luzes dinâmicas noturnas:** postes, faróis e explosões que iluminam o chão
  ficam para uma segunda passada do A. A primeira versão usa a luz de cada
  face que o mapa traz e a luz ambiente do nível.
- **GTA 1:** fica para um documento próprio.
- **Renderer por software:** o renderer por software (`GTA2_SOFTWARE_D3D=1`,
  ou a falta de um dispositivo Metal) não terá 3D. O jogo avisa no log e
  segue em 2D.

## Antiobjetivos (falha, mesmo que funcione)

- **Mexer na lógica do jogo:** qualquer escrita na memória do jogo que a
  lógica veja, mudança no sorteio, na IA, na física, no spawn ou nos ticks.
  A única escrita permitida é a do retângulo de desenho (ver "Névoa e céu"):
  ela vale só durante o desenho e é desfeita antes do próximo tick, como o
  `--fps` já faz com as posições. Com o 3D ligado, a sequência de ticks de um
  replay tem que ser idêntica à sem 3D. A ferramenta
  `tools/compare_gta2_replay.py` já faz essa conferência.
- **Mudar o zoom da câmera do jogo** para ele desenhar mais longe. A
  referência mostra que isso muda o spawn e a remoção de carros e pessoas, ou
  seja, a jogabilidade.
- **Usar arquivos de outros jogos:** baixar ou incluir no Git qualquer arquivo
  de outro jogo. No A, nada vem de fora do GTA 2 do usuário.
- **Esconder falhas:** se algo não puder ser mostrado em 3D, o log diz e o
  item fica de fora. Nada de stub nem de valor inventado silenciosamente.
- **Vazar memória:** os `leaks` têm que ficar planos, como nos outros modos.

## Restrições

- **Plataforma:** só macOS ARM64 e Metal, sem dependências novas.
- **Opcional:** todo efeito é opcional, e o padrão continua sendo o 2D
  original.
- **Escopo:** nada pode afetar o GTA 1, nem o London quando ele existir. O
  código fica em arquivos `gta2_*` e nos ganchos do GTA 2.
- **Referência:** o GTA 2 Recompiled (MIT, commit `f0dbee9`), pasta
  `docs/re/`. Endereços tirados de lá levam a atribuição, como já fazem
  `gta2_fps.c` e `gta2_widescreen.c`. Os documentos de lá dizem "nada testado
  em execução": cada endereço tem que ser conferido no nosso lift antes do
  uso.
- **Repo:** commits por etapa, no padrão do repositório, sem coautoria de
  ferramenta.

## Abordagens consideradas

1. **Só o que o jogo desenha.** Cada vértice traz `rhw = 1/(8 − z + cam_z)`,
   e a projeção é `tela = mundo · escala · rhw + centro`. Dá para desfazer
   tudo exatamente. Seria 100% fiel, mas o jogo só desenha o retângulo da
   visão de cima, uns 10 blocos em volta do jogador. Com a câmera atrás, a
   névoa teria que ficar a poucos blocos. **Descartada** por mostrar pouco.
2. **A cidade pelo mapa da memória, e o que se move pelo que o jogo desenha.**
   A cidade vai até longe, e carros e pessoas ficam exatos perto do jogador.
   Mais longe, a névoa cobre. **Escolhida pelo dono.**
3. **Tudo pela memória, inclusive as listas de carros e pessoas.** Exigiria
   reimplementar como o jogo escolhe quadro, cor e amassados. Além disso, o
   jogo só cria carros e pessoas perto do jogador. Mais risco e pouco
   ganho. **Descartada.**

## Desenho

### Onde entra no quadro

Para desenhar um quadro, o GTA 2 faz três passos:

1. `sub_0045A5A0` desenha o mundo e os sprites.
2. Em `0x0045A619` chama o gancho `gta2_world_drawn` (o bloom, o SMAA e a
   oclusão de ambiente já entram aí, por `hle_metal_at_target`).
3. `sub_004CA440` desenha o HUD.

Com o 3D ligado:

- **Mundo:** os tiles da fase do mundo não são desenhados no alvo 2D. O jogo
  continua chamando tudo igual; só o `d3d_metal.m` deixa de rasterizar
  aqueles draws.
- **Sprites:** são capturados numa lista do quadro em vez de desenhados (ver
  "O que se move").
- **Em `gta2_world_drawn`:** a passada 3D desenha a cena no `color` do alvo,
  com o próprio buffer de profundidade. A cena cobre o quadro inteiro, e o
  céu entra onde não há nada.
- **HUD:** o jogo desenha por cima, como sempre.
- **Efeitos:** os do `gta2_world_drawn` (bloom, SMAA) passam a trabalhar
  sobre a cena 3D. Eles rodam depois da passada 3D, na mesma ordem de hoje.
  A oclusão de ambiente por distância depende da distância do desenho 2D e
  fica desligada no 3D, com aviso no log.

### A cidade

- **Fonte dos dados:** o mapa está em `[[0x662C08]]`, no layout do bloco
  DMAP do `.gmp`:
  - `base[256·256]` é o índice da coluna;
  - as palavras de coluna trazem a altura, o deslocamento e os índices dos
    blocos;
  - os blocos têm 12 bytes: faces esquerda, direita, cima, baixo e tampa, as
    setas e o tipo de rampa.

  A busca é a de `sub_004653C0` (minimap.md §1.2 da referência).
- **Formato das faces:** cada palavra de face tem o tile (10 bits), a luz, o
  bit "flat" (transparente, desenhado dos dois lados), o espelho e a rotação.
  O construtor segue o formato de mapa do GTA 2 para:
  - a regra de qual bloco é dono de cada face lateral;
  - as rampas (tipos 1–60: rampas de 26° e 7° em 8 direções, de 45°, paredes
    diagonais e blocos parciais);
  - as faces "flat".

  O resultado é conferido contra o desenho 2D do próprio jogo (ver Validação).
- **Malha:** em pedaços de 16×16 colunas. Cada pedaço guarda um hash das suas
  colunas e dos seus blocos e é refeito quando o hash muda, conferido uma vez
  por tick. Os scripts mudam poucos blocos.
- **Texturas:** os tiles saem do estilo carregado (objeto `[0x670684]`),
  decodificados com a paleta que o jogo usa para cada tile (o índice de
  paleta virtual, PALX). Vão para um array de texturas 64×64. Se o pack HD
  estiver carregado e tiver o tile, entra a imagem HD, pela mesma
  identificação que `gta2_hd.c` já usa.
- **Desenho:** com frustum culling por pedaço. O filtro de textura segue a
  opção que já existe (bilinear ou nearest).
- **Água:** é a lista 3 do SPEC (minimap.md §1.3). Na primeira versão é
  desenhada como os outros tiles.
- **Tiles animados (chunk ANIM):** se o estado da animação estiver na memória
  e for achado, é usado. Se não, o tile fica no primeiro quadro, e o log e a
  documentação dizem isso.

### O que se move

- **Posição:** no gancho que já existe em `sub_004BE060` (o desenho de um
  sprite, usado por `--fps`), o 3D anota o sprite: posição (+0x14, +0x18,
  +0x1C, em Q14) e rotação (+0x00, Ang16, 1440 por volta). Com `--fps`, esses
  campos já estão interpolados naquele momento.
- **Imagem:** o draw de quad que esse sprite gera (`gbh_DrawQuad`, nos sites
  `0x004BE43B`, `0x004BE458` e `0x004BE50B`) é capturado no `d3d_metal.m`.
  Dele vêm a textura (a mesma superfície do cache, já com a cor e os amassados
  escolhidos pelo jogo), os UVs, os flags de mistura e o `shade`. Assim a
  imagem é exatamente a do jogo.
- **Que tipo de coisa é:** carro, pedestre, objeto ou projétil sai do sprite
  ou do objeto dono. O construtor confirma o campo no lift. Sem confirmação,
  o sprite cai em "objeto plano".
- **Carros:** são uma caixa com a área do sprite.
  - O teto é o próprio sprite do carro.
  - As laterais pegam as cores da borda do sprite, escurecidas.
  - A altura é constante: 0,3 bloco. É uma aproximação, porque o jogo não
    tem altura de carro, e o log e a documentação dizem isso. O B troca as
    caixas por modelos.
- **Pedestres:** ficam em pé, numa figura plana virada para a câmera, com a
  imagem que o jogo desenharia. A arte do GTA 2 é vista de cima, então em pé
  ela parece achatada. É a limitação conhecida do A, e o B resolve.
- **Objetos, projéteis, explosões e partículas:** figuras planas viradas para
  a câmera, ou deitadas, se forem decalques de chão. A regra fica com o
  construtor: tudo cuja imagem é decalque do chão fica deitado.
- **Sombras:** as sombras de sprite que o jogo desenha (o quad deslocado) não
  entram. Os carros ganham uma sombra simples no chão, opcional.

### A câmera

- **Alvo:**
  - A pé: a posição do pedestre do jogador.
  - No carro: a posição do sprite do carro (`[car+0x50]`).
  - A direção é a do pedestre (`[ped+0x168]+0x40`) ou a do sprite do carro.
- **Origem dos valores:** o construtor confirma os ponteiros no lift. A
  referência dá `player = game+0x38`, `ped = player+0x2C4` e
  `car = ped+0x16C`, e o nosso `gta2_fps.c` usa `game+0x1C` para o jogador
  atual.
- **Posição:** a pé, 4 blocos atrás e 1,5 acima. No carro, 5 a 7 blocos
  atrás conforme a velocidade, e 2 acima. A câmera olha um pouco à frente do
  alvo. Campo de visão vertical de 60°.
- **Suavização:** a posição e o ângulo são suavizados por tempo real, e não
  por tick, para ficarem lisos a 60 e 120 FPS. Um salto de 3 blocos ou mais
  (respawn, teletransporte) não é suavizado: a câmera vai direto, como em
  `gta2_fps.c`.
- **Colisão:** se a linha do alvo até a câmera atravessa um bloco sólido do
  mapa, a câmera vem para perto do alvo.
- **Cutscenes:** quando o jogo usa outra câmera (script, câmera de objeto,
  morte), o 3D segue o alvo dessa câmera (`player+0x208` nos modos 2 e 3).
  Ainda assim, a vista fica atrás e acima.

### As setas de missão

- **O problema:** as setas do HUD que apontam o objetivo são posicionadas na
  tela 2D, com o norte para cima e o centro na câmera. Numa câmera que gira
  com o jogador, elas apontariam errado e as missões ficariam impossíveis de
  seguir.
- **No 3D, as setas do jogo não são desenhadas.** O desenho é feito só por
  `sub_004C84C0`, chamado uma vez dentro do desenho do HUD. A referência diz
  que pulá-lo não muda estado nenhum do jogo (minimap.md §2), e o construtor
  confere isso no lift.
- **No lugar delas, o 3D desenha as setas como objetos do mundo.** Os dados
  vêm do gerenciador de setas, em `[0x672F40] + 0x1F18`:
  - são 17 setas de 0x7C bytes;
  - o alvo ativo fica em +0x78, com a posição do alvo em +0x14/+0x18/+0x1C;
  - a cor fica em +0x20;
  - o flag de visível fica em +0x2D.

  Para cada seta visível há uma seta flutuando sobre o alvo. Quando o alvo
  está fora da vista, uma seta na borda da tela aponta a direção certa para a
  câmera 3D. As cores são as do jogo: amarelo, vermelho, verde do telefone e
  missão.
- **Os outros desenhos do HUD** são de tela e ficam como estão, mesmo que
  pensados para a vista de cima. O construtor lista os que dependem da
  posição no mundo, e cada um ou é refeito como as setas ou fica registrado
  como limitação.

### Névoa e céu

Opção escolhida pelo dono: a cidade até longe, e o retângulo de desenho
esticado só durante o desenho.

- **Retângulo de desenho maior, só no desenho.** O jogo decide o que desenha
  pelos retângulos da câmera de render (`cam+0x20..+0x2C` e `+0x78..+0x84`,
  gravados por `sub_0041E7A0`; a câmera de render é `player+0x14C`, cópia da
  câmera da lógica, camera_distance.md §1).
  - **Antes do desenho:** o 3D aumenta esses retângulos na câmera de render.
  - **Depois do desenho:** devolve os valores originais, no mesmo par de
    ganchos que o `--fps` usa (`sub_00461960` e a volta do desenho).
  - **O que a lógica vê:** a câmera da lógica (`player+0x90`) não é tocada, e
    o spawn e a remoção continuam usando o retângulo dela.
  - **Quanto esticar:** o fator é medido. Nos testes, sobe até deixar de
    aparecer coisa nova ou até bater no limite de 1500 tiles por camada do
    renderizador de blocos. O valor escolhido fica registrado.
  - **Se der diferença:** se o replay mostrar qualquer tick diferente, o
    esticamento sai, o modo fica como na opção 2, e isso fica registrado.
- **Duas névoas:**
  - **A da cidade** fica longe. A distância é escolhida pelo ritmo de quadros
    a 4K e 120 FPS, e o alvo inicial é 40 blocos.
  - **Carros, pessoas e objetos** aparecem e somem com fade. O fade se apoia
    no retângulo efetivamente desenhado no quadro, medido na direção em que a
    câmera olha, para não surgirem de repente quando entram no retângulo.
- **Cor:** a cor da névoa e do céu vem da luz ambiente do nível: dia, noite e
  chuva.

### Opções

- `--3d` na linha de comando, `mode3d=on` no `gta2-macos.ini` e um item na
  janela de opções da F10. A chave `view` já é a distância da câmera.
- Uma tecla liga e desliga durante o jogo. Vale F9, se o GTA 2 não a usar; o
  construtor confere.
- Desligado, nenhum gancho do 3D faz nada além de testar uma variável.

## Validação

- **Lógica intacta:** com `tools/compare_gta2_replay.py`, o replay de andar e
  o de dirigir, com e sem 3D, têm que dar 0 ticks diferentes.
- **Cidade correta:** um teste (`tests/`) monta a malha a partir de um `.gmp`
  do usuário (wil, ste, bil) e confere contagens e casos de rampa.
  - Em execução, a câmera do 3D é posta exatamente na vista de cima do jogo.
  - A imagem 3D é comparada com o 2D do próprio jogo no mesmo quadro. Têm
    que bater nas bordas dos blocos e nos tiles.
  - A diferença é medida e registrada, e as diferenças que sobrarem são
    explicadas.
- **Sprites:** na mesma vista de cima, os sprites capturados caem onde o jogo
  os desenha.
- **Ritmo:** a 1080p, 1440p e 4K, a 60 e a 120 FPS, sem cair o ritmo de 30
  ticks.
- **Memória e estabilidade:** `leaks` plano e um teste de 40 minutos com o 3D
  ligado, sem som (`GTA_AUDIO_MUTE=1`).
- **A olho:** capturas a pé, no carro, à noite, na chuva e numa cutscene
  entram na documentação.

## O que fica com o construtor

- Conferir no lift cada endereço da referência citado aqui.
- Achar no estilo em memória onde ficam os pixels dos tiles e a paleta de
  cada um.
- Achar a regra de dono das faces laterais e a geometria das rampas, segundo o
  formato de mapa do GTA 2, validando pelo 2D do jogo.
- Decidir como o `d3d_metal.m` sabe em que fase está (mundo, sprite, HUD):
  pela entrada e saída dos ganchos ou pelo site da chamada.
- Achar o tipo de cada sprite e o estado da animação dos tiles.
- Os números exatos da câmera e da névoa, ajustados olhando o jogo e
  registrados.
- A organização dos arquivos (`gta2_view3d.m`, `gta2_view3d_map.c`, ...) e
  dos testes.
