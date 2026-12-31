# GTA 2 em 3D, modo B: as pessoas com os modelos do GTA III do usuário (etapa 1)

Data: 10 de dezembro de 2026. Estado: aprovado pelo dono em 10 de dezembro de 2026 (etapas, abordagem 1).

## Intenção

- **O que existe hoje:** no modo A, cada pessoa do GTA 2 é um quadro em pé,
  virado para a câmera, com o sprite que o jogo desenha visto de cima. Uma
  pessoa vista de lado em 3D, desenhada vista de cima, fica estranha.
- **O que o modo B já fez:** os carros viraram os modelos 3D do GTA III de
  Xbox do dono (`2026-12-10-gta2-3d-cars-gta3-design.md`).
- **O que o dono pediu:**
  - As pessoas viram os bonecos 3D do GTA III, com esqueleto e as animações
    do GTA III: civis, policiais, gangues e o jogador.
  - "Deixa tudo mais próximo do GTA 3".
- **Por etapas:** o dono escolheu fazer isto por etapas, em 10 de dezembro de
  2026.
  - **Etapa 1 (este documento):** o boneco anda, corre e fica parado conforme
    o movimento dele no jogo.
  - **Etapa 2 (desenho próprio, depois):** depende de saber o que significa
    cada um dos 22 estados de animação do GTA 2. São eles que dizem quando a
    pessoa cai, morre, soca, atira, entra no carro ou pega fogo.

A ordem que o dono aprovou para o resto da visão 3D é: pessoas, objetos da
rua, efeitos, caixas e carros queimados, noite. Carros queimados e carros em
chamas foram pedidos junto com esta etapa e terão desenho próprio.

## Objetivos

- **Na etapa 1**, toda pessoa do GTA 2 que está andando, correndo ou parada é
  desenhada com um modelo do GTA III, com esqueleto e com a animação do
  GTA III que corresponde ao que ela faz.
  - **Andar e correr:** a animação toca na velocidade em que a pessoa se move
    no jogo, para o pé não escorregar.
  - **Parado:** a animação de parado do GTA III.
  - **Troca de animação:** com transição suave (mistura curta), como no
    GTA III.
- **O lugar** é o que o jogo dá: a mesma posição e a mesma direção do GTA 2.
  O tamanho é proporcional ao dos carros 3D, para pessoa e carro terem a
  proporção do GTA III.
- **Quem vira o quê:**
  - o jogador vira o `player` do GTA III;
  - os policiais viram policiais;
  - as gangues viram gangues do GTA III;
  - os civis viram civis variados, homens e mulheres.
  - Duas pessoas iguais no GTA 2 podem sair com modelos diferentes, pela
    variedade.
- **A luz e a névoa** são as do lugar, como nos carros.
- **A opção do usuário:** "3D people", com os valores "GTA III models" ou
  "sprites".
  - Fica no F10, junto de "3D cars", e na chave do `gta2-macos.ini`.
  - Sem a pasta convertida, o jogo usa os sprites e diz isso uma vez no log.

## Fora do escopo (não-objetivos) da etapa 1

- **Cair, morrer, ficar caído, socar, atirar, entrar e sair do carro, pegar
  fogo e levar choque.** Nesses estados, a pessoa continua como hoje (o
  sprite em pé). Isso é contado no log. Fica para a etapa 2.
- **Motorista e passageiros visíveis dentro dos carros 3D:** etapa 2.
- **Armas na mão:** etapa 2.
- **Ragdoll e física.**
- Qualquer mudança na lógica, física, colisão, IA ou missões.
- O GTA 1 e os Londons.

## O que não pode acontecer (anti-objetivos)

- **Pose errada:** uma pessoa morta ou caída desenhada em pé, andando. Na
  dúvida, o sprite do modo A é melhor que uma pose errada.
- **Arquivos do jogo no git:** nenhum arquivo do jogo, convertido ou não, no
  repositório ou em releases.
- **Escrita na memória do jogo:** nenhuma. O replay com os bonecos ligados e
  desligados tem que dar 0 ticks diferentes, a pé e dirigindo.
- **Vazamento de memória:** nenhum. O `leaks` tem que dar a mesma contagem com
  os bonecos ligados e desligados.
- **A opção desligada:** com ela desligada, ou sem a pasta convertida, a visão
  fica exatamente como antes.
- **Os 120 fps:** o modo A segurava 120 fps (cidade "ste" em 4K: 117,3). Os
  bonecos não podem derrubar a medição de 120 fps de forma visível. O número
  medido vai para a documentação.
- **Dependências e o GTA 1:** nenhuma dependência nova, e o GTA 1 continua
  compilando e abrindo.

## Restrições

São as mesmas dos carros do modo B:
- macOS ARM64 e Metal;
- testes silenciosos com `GTA_AUDIO_MUTE=1`;
- commits em inglês, por etapa, sem coautor de ferramenta;
- a trava compartilhada `work/scripts/slot.sh` para builds e execuções;
- o conversor só lê a cópia do próprio dono, e a saída fica numa pasta local
  fora do git;
- os formatos vêm da documentação pública da comunidade (GTAMods, descrições
  do librw e do re3), sem copiar código GPL.

## O que já se sabe

A pesquisa está em `.superpowers/sdd/peds-research/`: `gta2-ped-state.md` e
`gta3-ped-data.md`.

**No disco do GTA III:**
- 78 modelos de pessoas, mais o `player`. Os modelos são:
  - geometria nativa do Xbox, que o leitor dos carros já lê;
  - um corpo com skin de 16 ossos, com até 4 pesos por vértice;
  - cabeça e mãos rígidas, presas aos ossos.
- O Skin PLG do Xbox está decodificado e conferido nos 80 modelos.
- `anim/ped.ifp`, no formato ANPK, tem 236 animações, com rotação por osso e
  translação só na raiz.
- A tabela "grupo de animação → nome da animação" está no código do jogo, não
  em arquivo. Os nomes existem no `ped.ifp`. Exemplos:
  - `man` usa `walk_civi`, `run_civi` e `idle_stance`;
  - `woman` usa `woman_walknorm`, `woman_run` e `woman_idlestance`.
- Texturas e malhas somam uns 5 MB.

**No GTA 2:**
- **O que se lê com certeza (H):**
  - a pessoa vem do sprite: tipo 3, `[sprite+8]` é o dono da animação, e
    `[dono+0x7C]` é a pessoa;
  - a posição: `pessoa+0x1AC/0x1B0/0x1B4`, em Q14;
  - a direção: `MEM16([pessoa+0x168]+0x40)`, em Ang16;
  - o carro em que está: `pessoa+0x16C`;
  - a cor da roupa: `pessoa+0x244`, onde 0xFF quer dizer nenhuma;
  - a pessoa escondida: `pessoa+0x21C`, bit 0x2000000;
  - o estado de animação, de 0 a 21: `dono+0x6C`;
  - o quadro: `dono+0x68`.
- **Leitura média (M):** pelo código de `sub_00497DF0`, o estado 0 parece
  andar, o 1 correr, e o 2 e o 3 parado. Ainda não foi confirmado com o jogo
  rodando.
- **O que não se sabe:** o tipo da pessoa (policial, gangue, civil), a arma e a
  vida.

## Abordagens consideradas

1. **Por etapas, primeiro andar, correr e parado (escolhida pelo dono).**
   - Desenha o boneco 3D só nos estados confirmados como andar, correr e
     parado. Nos outros, mantém o sprite.
   - **Vantagem:** os bonecos aparecem logo, sem pose errada.
   - **Custo:** por enquanto, alguns momentos (queda, morte, soco) continuam
     com o sprite.
2. **Tudo de uma vez.**
   - Espera identificar os 22 estados e liga todas as animações juntas.
   - Descartada pelo dono: os bonecos demoram mais para aparecer.
3. **Boneco 3D parado, sem esqueleto.** Descartada: fica longe do GTA III, que
   é o pedido.

## Como funciona

### O conversor

- **A ferramenta:** uma nova `tools/gta3_xbox_peds.py`, em Python só com a
  biblioteca padrão, como a dos carros. Ela usa os módulos de
  `tools/gta3_xbox/` (XDVDFS, IMG, LZO, RenderWare, TXD) e ganha dois leitores
  novos:
  - o do Skin PLG do Xbox;
  - o do ANPK (`.ifp`).
- **O que lê do disco:**
  - os `.dff` e `.txd` das pessoas da seção `peds` do `data/default.ide`;
  - o `player`;
  - `anim/ped.ifp`.
- **A saída:** uma pasta local `gta3-peds/`, ao lado do ini, como
  `gta3-cars/`, com:
  - um índice, com a versão do formato e o hash da imagem;
  - as texturas;
  - um arquivo por modelo:
    - a malha do corpo com pesos e índices de osso;
    - as partes rígidas, com o osso de cada uma;
    - o esqueleto: pais, pose de repouso e matrizes inversas;
  - um arquivo de animações, só com as usadas pela etapa 1 (andar, correr,
    parado e "sprint" de cada grupo), com os quadros-chave como estão no
    `.ifp`.
- **Pessoas sem modelo no disco:** as que não têm `.dff` (`null`,
  `special01..04`) são puladas e listadas.

### A tabela de correspondência

- **O que é:** um arquivo `config/gta2-gta3-peds.txt` no repositório. Só nomes
  e números, nenhum dado do jogo.
- **A chave:** a cor da roupa da pessoa no GTA 2 (`pessoa+0x244`). É o único
  campo legível que separa policial, gangue e civil.
  - O que cada valor significa, e se ela basta, é conferido com o jogo rodando
    no primeiro passo da implementação. Se não bastar, a troca de chave fica
    registrada.
- **O valor:** uma lista de modelos do GTA III. Cada pessoa recebe um da
  lista, sempre o mesmo enquanto ela existir. A escolha é estável, por ela.
- **O jogador:** sempre o `player`.
- **O grupo de animação** de cada modelo vem do `default.ide`. A tabela "grupo
  → nomes de animação" da etapa 1 também fica num arquivo do repositório, só
  com nomes.

### No jogo

- **Onde entra:** na mesma pré-passagem em que os carros 3D entram.
- **Quando a pessoa vira boneco:** quando a opção está ligada, a pasta existe
  e o estado de animação dela é de andar, correr ou parado.
  - Nos outros casos fica o sprite, contado no log de 5 em 5 segundos, com o
    estado.
  - Escondida ou dentro de um carro, não é desenhada, como hoje.
- **A animação:**
  - O estado diz qual animação toca: andar, correr ou parado.
  - A velocidade de reprodução vem do deslocamento da pessoa entre ticks,
    comparado ao passo da animação.
  - A translação da raiz no chão é descartada, porque quem move a pessoa é o
    jogo. O sobe-e-desce fica.
  - O relógio é o tempo do jogo (`v3d_game_time`), então com o jogo pausado o
    boneco para.
- **O esqueleto:** calculado na CPU, com até 16 matrizes por pessoa. O skin é
  aplicado na GPU, no shader de vértices do Metal.
- **A luz:** a mesma dos carros (cor do lugar, uma luz direcional, névoa).
- **A sombra:** continua como no modo A.

### Opção e honestidade

- **A opção:** "3D people", com "GTA III models" ou "sprites". Fica no F10 e no
  ini (`peds3d=gta3|sprites`, `peds3d_dir`). Só existe no GTA 2.
- **Sem a pasta, ou com a pasta de outra versão:** o jogo escreve uma vez
  `[3d] peds: ...` e usa os sprites.

## Verificações que o construtor tem que mostrar

- **Testes de unidade (CTest e os testes Python das ferramentas):**
  - o leitor do Skin PLG, com as contagens do `cop`;
  - o leitor do ANPK, com o número de animações e os quadros de `walk_civi`;
  - o formato de saída, que tem que ler de volta igual ao que escreveu;
  - a pose de repouso, onde osso vezes inversa tem que dar a identidade;
  - a convenção do quaternion: o primeiro quadro de `idle_stance` tem que bater
    com a pose do `.dff`;
  - a frente do boneco, como o `test_heading` dos carros.
- **O registro do jogo rodando, no primeiro passo:**
  - o estado, o quadro, a cor da roupa e a velocidade de pessoas andando,
    correndo e paradas, para confirmar os estados 0, 1, 2 e 3;
  - as cores de roupa de policiais, gangues e civis.
- **Imagens com `--3d`:**
  - na rua, com civis, policiais e gangues;
  - o jogador andando e correndo;
  - conferidas no olho: escala ao lado dos carros, direção, pé no chão e pé
    sem escorregar.
- **Replay:** 0 ticks diferentes, com os bonecos ligados e desligados.
- **`leaks`:** a mesma contagem com os bonecos ligados e desligados.
- **A tabela de fps:** a mesma medição da etapa 7 dos carros, com os bonecos.
- **Todos os alvos compilam:** GTA1 incluído, e a suíte inteira passa.

## Decisões minhas (o dono pode vetar)

1. **A chave da tabela** é a cor da roupa (`pessoa+0x244`), conferida no jogo
   rodando antes de tudo.
2. **Estado como portão:** só os estados confirmados como andar, correr e
   parado viram boneco. Na dúvida, fica o sprite. É o anti-objetivo da pose
   errada.
3. **Tamanho:** uma escala única para todas as pessoas, tirada da escala média
   com que os carros do GTA III foram encaixados nos carros do GTA 2. Assim
   pessoa e carro ficam na proporção do GTA III, e não na proporção do sprite
   do GTA 2. O valor vai para o log uma vez.
4. **Formato da pasta:** o mesmo estilo do `gta3-cars/` (índice com versão e
   hash, `textures.bin`), com arquivos próprios para pessoas e animações.
5. **Animações parciais** (só o tronco, por exemplo atirar): ficam para a
   etapa 2.
6. **Se a cor da roupa não separar policial, gangue e civil:**
   - O primeiro passo também lê os argumentos com que o construtor da pessoa
     (`sub_00435720`) é chamado, à procura de um campo de tipo de verdade.
   - Se nenhum dos dois servir, a etapa 1 sai com o jogador como `player` e
     todo o resto como civis variados. A limitação fica escrita.
   - Policiais e gangues entram assim que o tipo for achado, na etapa 2 se
     preciso.
7. **Estado e velocidade:**
   - O estado só decide se a pessoa vira boneco.
   - A animação vem da velocidade medida entre ticks: abaixo de um limite fica
     parada, depois anda, depois corre. Assim, uma pessoa no estado "andar"
     encostada numa parede fica parada, sem patinar. E uma no estado "parado"
     que se move anda.
   - Se o registro desmentir os estados 0 a 3, o portão passa a ser os estados
     que o registro mostrar como andar, correr ou parado.
   - Se nenhum ficar claro, a etapa 1 não liga os bonecos e volta para
     discussão.
8. **Pessoa armada:**
   - Uma pessoa armada (o conjunto de sprites `pessoa+0x26C` diferente de 0,
     se o registro confirmar que é arma) também vira boneco, sem a arma na mão.
     A arma entra na etapa 2.
   - Barrar os armados deixaria o jogador quase sempre como sprite.
9. **O sprite da pessoa desenhada como boneco:**
   - O modo A já captura o sprite e decide o que desenhar no lugar dele.
   - Para uma pessoa que vira boneco, o quadro em pé dela não é desenhado.
   - A seta de alvo e as marcas que usam o sprite continuam como estão.
10. **O jogador:** é a pessoa em `player+0x2C4`, a mesma que a câmera segue.
    Só ela usa o `player`.
11. **Quantidade e custo:**
    - O esqueleto de cada pessoa visível é calculado na CPU a cada quadro: são
      16 matrizes, barato mesmo com uma centena de pessoas.
    - O teto é o anti-objetivo dos 120 fps. Se a medição pedir, as pessoas
      muito longe voltam ao sprite.
12. **Quando começa:** depois da revisão final dos carros do modo B, porque mexe
   nos mesmos arquivos de desenho e usa a mesma trava da máquina. O conversor
   e os testes dele podem começar antes, porque não tocam no jogo.

## O que fica para o construtor

- O layout exato dos arquivos da pasta.
- Como guardar os quadros-chave: como estão no `.ifp`, ou reamostrados.
- O limite de velocidade entre andar e correr, se o estado não bastar.
- A duração da mistura entre animações.
- Os detalhes de desenho: pipelines, buffers e LOD de longe (por exemplo,
  voltar ao sprite muito longe, se medir que ajuda).
- A tabela inicial, com o motivo de cada escolha.
