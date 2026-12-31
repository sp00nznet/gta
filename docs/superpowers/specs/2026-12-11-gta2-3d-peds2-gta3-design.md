# GTA 2 em 3D, modo B: pessoas, etapa 2 (todo estado do boneco em 3D)

Data: 11 de dezembro de 2026.

Estado: abordagem aprovada pelo dono em 11 de dezembro de 2026 ("pode ser esse feito q vc propos se der faca eles em paralelo"):
- quatro partes, cada uma com seu plano e suas capturas, nesta ordem: carros, quedas e mortes, combate, polícia especial;
- antes de cada parte, uma rodada no jogo confirma o que ainda é suposição;
- o que puder correr em paralelo, corre em paralelo.

Documento aprovado pelo dono em 11 de dezembro de 2026 ("pode ser assim"). Em 11 de dezembro de 2026 o dono escolheu: estado sem nome → última pose 3D conhecida; motorista do lado oposto ao volante → desliza com `CAR_shuffle`.

## Intenção

A etapa 1 (`2026-12-10-gta2-3d-peds-gta3-design.md`) desenhou as pessoas do GTA 2 com os modelos do GTA III do disco de Xbox do dono, mas só andando, correndo e paradas. Todo o resto ainda é o sprite do GTA 2: entrar e sair do carro, roubar carro, atirar, socar, cair, morrer. O dono pediu, com estas palavras: "todas as animações e coisas devem ser 3D", "a morte dos bonecos tem que parecer os de 3D", e "tudo que não funcionar que era 2D, faça uma adaptação para funcionar 3D usando as coisas lá do GTA 3". Também pediu o motorista visível e o roubo de carro com a porta do GTA III abrindo.

A pesquisa está em `.superpowers/sdd/peds2-research/peds2.md`, com o endereço de cada leitura.

## Objetivos

1. **Nenhum estado de boneco fica sprite** quando "3D people" está em GTA III. Os 22 estados de animação do GTA 2 ganham uma animação do GTA III.
2. **Carros:** a porta do carro do GTA III abre e fecha com a porta do GTA 2. Quem entra, sai ou rouba usa as animações de carro do GTA III. O motorista e até 3 passageiros aparecem sentados.
3. **Quedas e mortes:** atropelado, derrubado, caindo para frente ou para trás, deitado, morto e levantando. O corpo morto fica no chão como modelo.
4. **Combate:** mirar, atirar e socar com a parte de cima do corpo, sobre as pernas andando ou paradas, e a arma do GTA III na mão direita.
5. **Polícia especial:** SWAT, FBI e exército com os modelos `swat`, `fbi` e `army` do GTA III, sem confundir com gangues.

## Restrições (do dono, valem para tudo)

- macOS ARM64 e Metal só; nada de Vulkan, MoltenVK, Wine, Rosetta; sem dependências novas.
- Só desenho: nenhuma escrita na memória do jogo; física, colisão, IA, missões e scripts não mudam. O replay mostra 0 ticks diferentes com a opção ligada e desligada.
- GTA 1 e os Londons não mudam.
- Nenhum arquivo do jogo no repositório. Tudo sai do disco do dono para a pasta local, como na etapa 1.
- Tudo opcional: com "3D people" em sprites, fica como hoje.
- Sem stub, sem retorno falso, sem esconder problema. Um estado que não pode ser desenhado direito é contado no log.
- Testes em silêncio (`GTA_AUDIO_MUTE=1`), sem vazamento de memória (`leaks` igual com a opção ligada e desligada) e sem alocação por quadro.

## Abordagem

As três que considerei:
1. **Mapear cada estado do GTA 2 para uma animação do GTA III, com a fase lida do jogo** (escolhida). O quadro e o contador do GTA 2 (`Char+0x68`, `Char+0x70`) dizem em que ponto da ação o boneco está. A animação do GTA III é posicionada nesse ponto, sem correr solta. Assim a animação nunca adianta nem atrasa em relação ao jogo.
2. **Animações do GTA III correndo soltas a partir da troca de estado.** É mais simples, mas sai de sincronia: a porta do GTA 2 abre em uns 8 ticks, enquanto `CAR_open` mais `CAR_getin` do GTA III levam 1,5 s.
3. **Pose montada à mão a partir do quadro do sprite.** Isso inventa movimento que não existe em lugar nenhum. Descartada.

O dono aprovou a divisão em quatro partes. A ordem segue o pedido dele: carros primeiro.

## A divisão do trabalho, e o que corre em paralelo

### Parte 0: a base, três frentes em paralelo

Estas três frentes mexem em arquivos diferentes, então correm ao mesmo tempo:

- **0a. Rodada de rastreio no jogo** (só leitura, log). Um único roteiro em wil:
  - andar até um carro, entrar, dirigir e sair;
  - roubar um carro com motorista;
  - deixar um policial roubar o carro do jogador;
  - socar e atirar com cada arma;
  - ser atropelado e morrer;
  - subir para 4, 5 e 6 estrelas de procurado.

  O log registra, a cada tick:
  - do Char: `+0x6C/+0x68/+0x70/+0x0C/+0x10`;
  - do boneco: `+0x278/+0x27C/+0x154/+0x24C/+0x16C/+0x21C/+0x216/+0x238/+0x240`;
  - as quatro portas do carro;
  - o lugar do boneco em relação ao carro;
  - o tipo da arma, ao lado do que o HUD mostra.

  A rodada nomeia os estados 5 a 9, 11, 12, 15 a 18 e 21, o lado da porta do motorista, os números das armas e quem é SWAT, FBI e exército.
- **0b. Conversores:**
  - o de pessoas passa a exportar todas as animações que o mapeamento usa, não só as 4 de cada grupo;
  - o cache de carros vai para a versão 3, que guarda `ped_frontseat`, `ped_backseat` e as dobradiças das portas;
  - um papel novo lê as armas: `models/Generic/weapons.dff` com as texturas de `models/generic.txd` e, onde faltarem, de `models/misc.txd`.

  Tudo isso é Python e testes de Python.
- **0c. O motor de poses** (C, `gta2_peds3d.c`), com testes de unidade:
  - animação de uma vez, posicionada por fase (0..1), além da animação em repetição;
  - segurar o último quadro, para deitado e morto;
  - máscara por osso: as pernas e a cintura vêm da animação de baixo, e os 9 ossos de cima vêm da animação parcial;
  - o movimento da raiz: nas animações de carro, ancorado à porta e ao banco do modelo; na queda e na morte, o lateral é descartado e o corpo fica onde o GTA 2 diz (decisão 10).

### Partes A a D: em ordem, cada uma depois da sua parte da base

- **A. Carros** (depende de 0a para o lado da porta, de 0b para os bancos e de 0c para a fase):
  - a porta do GTA III gira pela dobradiça, com o ângulo = máximo × quadro da porta do GTA 2 / 4, suavizado entre os ticks;
  - o boneco na porta usa `CAR_open_*`, `CAR_getin_*`, `CAR_getout_*`, `CAR_close_*`, `CAR_pullout_*` e `CAR_jacked*`, pela fase;
  - o motorista (`car+0x54`) e os passageiros (`ped+0x16C == car`, por uma passada na lista de bonecos) ficam sentados com `CAR_sit`/`CAR_sitp` no banco do modelo. O motorista fica no banco da frente espelhado;
  - um boneco preso ao carro usa a escala do carro, não 0,1888, para caber no carro;
  - o boneco sentado é desenhado na passada sólida, antes dos vidros.
- **B. Quedas e mortes** (depende de 0a e 0c):
  - atropelado/derrubado → `KD_*` ou `FALL_*`;
  - caindo para frente/para trás → `KO_shot_front` ou `KO_shot_stom`/`KD_back`;
  - deitado e morto → o último quadro seguro;
  - levantando → `Getup`/`Getup_front`;
  - eletrocutado → `handsCOWER`, porque o GTA III não tem animação de choque.

  A direção da queda vem do próprio estado do GTA 2, que já diz frente ou costas. A altura do corpo deitado vem da raiz da animação, não dos pés.
- **C. Combate** (depende de 0a para os números das armas, de 0b para as armas e de 0c para a máscara):
  - mirar e atirar com a animação da arma, tirada de `data/weapon.dat`, só no tronco, sobre andar ou parado;
  - socar com `FIGHTppunch`/`FIGHTpunch`;
  - a arma do GTA III presa na mão direita (`SRhand`);
  - para o GTA 2 sem par no GTA III, a mais parecida, escolhida com imagem: a arma elétrica usa `colt45` e o bastão elétrico usa `bat`, e o documento lista essas trocas.
- **D. Polícia especial** (depende só de 0a; mexe na tabela e no leitor da tabela, então pode correr junto com A):
  - a chave da tabela ganha o campo `ped+0x240` (`occ=`), para que o esquadrão de 4 estrelas não vire a gangue Zaibatsu;
  - SWAT → `swat`, FBI → `fbi`, exército → `army`, médico → `medic`, bombeiro → `fireman`.

## Fora do escopo

- **Clarão do tiro, balas e sangue:** são o item "tiros, sangue e faíscas" da fila.
- **Volante girando:** não há onde ler a direção do volante; só a taxa de giro entre ticks.
- **Os nomes das gangues do GTA 2:** os registros de gangue não guardam o nome. Os pares de gangue continuam os palpites marcados da etapa 1.
- **Mais de 3 passageiros:** um ônibus do GTA 2 leva até 30, e o modelo do GTA III só tem os bancos para 3 mais o motorista.
- A física, a colisão e a lógica do jogo, o GTA 1 e os Londons.

## Como saber que funcionou

Para cada parte:
- capturas antes e depois, olhadas por quem fez:
  - **A:** entrar, sair, roubar, porta abrindo e motorista visível pelo vidro;
  - **B:** atropelado, morto no chão e levantando;
  - **C:** atirando com cada arma e socando;
  - **D:** SWAT, FBI e exército;
- replay com a opção ligada e desligada: 0 ticks diferentes;
- `leaks` igual;
- fps em wil a 1080p e 4K com `--fps 120`, comparando "GTA III" com "sprites";
- build de tudo, GTA 1 incluído, e o `ctest` completo antes de cada commit.

## Decisões minhas (o dono pode vetar)

1. **Fase lida do jogo, nunca animação solta,** nas ações de uma vez. É o que mantém o 3D em sincronia com o jogo.
2. **Um estado que a rodada 0a não conseguir nomear fica na última pose 3D conhecida** (decisão do dono, 11 de dezembro de 2026). Por exemplo, deitado se ele caiu. Não volta a sprite e não ganha movimento inventado; o log conta quantas vezes acontece.
2b. **Motorista do lado oposto ao volante** (decisão do dono, 11 de dezembro de 2026): se a porta do GTA 2 por onde o motorista entra fica do lado oposto ao volante do modelo do GTA III, ele entra por essa porta e desliza até o volante com `CAR_shuffle`, como o GTA III faz.
3. **O boneco preso ao carro usa a escala do carro.** Sem isso, o boneco e o banco podem diferir em até 40%.
4. **A porta abre no máximo uns 70°,** ajustado a olho com captura, porque o valor exato do GTA III não está no disco.
5. **Só os 3 primeiros passageiros** aparecem. Os outros continuam dentro do carro sem desenho, como hoje.
6. **A opção é a mesma "3D people".** As portas e os sentados aparecem só quando "3D people" e "3D cars" estão ambos em GTA III. Uma opção nova só acrescentaria um caso para testar.
   - Quem entra num carro sem porta ou banco do GTA III (barco, tanque, modelo sem porta, ou "3D cars" em sprites) usa a mesma animação de entrar, ancorada no ponto da porta do GTA 2 (lista de portas do CARI). O boneco some quando o jogo o põe dentro do carro, como hoje. Assim nada volta a ser sprite.
7. **A rodada 0a é uma só, antes da parte A,** e cobre as quatro partes:
   - Ela é dirigida pelo roteiro de teclas que já existe, mais os códigos de trapaça do próprio jogo (como `GODOFGTA`, já usado nos testes).
   - Nenhuma escrita na memória do jogo, nem em build de teste.
   - Para as estrelas, o roteiro ataca policiais.
   - Se um cenário não for alcançado pelo roteiro, peço ao dono uma partida curta com o log ligado.
   - O roteiro também procura uma ambulância e um caminhão de bombeiros, chamados para um ferido e para um fogo.
8. **Quando a rodada contradiz este documento,** o construtor ajusta a tabela estado → animação com o que foi visto e anota a decisão. Ele só para e me chama se o próprio caminho do carro (porta, entrar, sentar) estiver errado.
9. **A escala muda em mistura,** no mesmo tempo da mistura entre animações (0,2 s), de 0,1888 até a escala do carro, para não dar um pulo de tamanho na porta.
10. **O corpo morto deita no lugar do GTA 2.** O deslocamento lateral da raiz nas animações de queda e morte é descartado, como na etapa 1, e a altura vem da raiz da animação. O corpo termina exatamente onde o jogo o põe.
11. **A arma aparece na mão sempre que o boneco está armado** (bit 0x800), com as animações de andar, correr e ficar parado armado do GTA III. É como o GTA III faz.
12. **Médico e bombeiro:** se a rodada 0a os achar, entram na parte D. Se não, ficam como a tabela da etapa 1 os desenha hoje, e o documento diz isso.
13. **Desempenho:** uma parte falha se, em wil a 1080p com a máquina livre, a média cair mais de 10% contra "sprites". O conserto esperado é parar de desenhar passageiros e armas longe da câmera, a partir do fim da neblina.

## O que fica para o construtor

- Medir o deslocamento do banco até a cintura em `CAR_sit`, para o boneco sentar no banco.
- Escolher o sinal do giro de cada porta, com captura.
- Escolher o tempo de mistura entre um estado e o seguinte (a etapa 1 usa 0,2 s).
- Fechar a tabela estado → animação com os nomes que a rodada 0a confirmar.
