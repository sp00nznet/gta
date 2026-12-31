# GTA 2 em 3D, modo B: os carros com os modelos do GTA III do usuário

Data: 10 de dezembro de 2026. Estado: aprovado pelo dono em 10 de dezembro de 2026, com o pedido "deixa tudo mais próximo do GTA 3" (ver "Mais próximo do GTA 3").

## Intenção

O modo A (`2026-12-07-gta2-3d-view-design.md`) já mostra o GTA 2 em 3D com a
câmera atrás do jogador. Nele, cada carro é uma caixa de 0,3 bloco de altura
com o sprite do jogo no teto. O dono achou que os carros "não ficaram bons em
3D". Ele quer o modo B, e quer começar pelos carros: cada carro do GTA 2
desenhado com um modelo 3D de verdade, tirado da cópia dele do **GTA III de
Xbox**.

As pessoas (com esqueleto e animações) ficam para uma segunda fase, com
desenho próprio. Os controles e a física do GTA 3 são o modo C, também
separado.

O dono confirmou, em 10 de dezembro de 2026, que tem o disco original. A
imagem do disco está na pasta do projeto, em
`Grand Theft Auto III (Australia)/Grand Theft Auto III (Australia).iso`, e
fica fora do git (`.git/info/exclude`).

## Objetivos

- Cada carro do GTA 2 que tem um equivalente razoável no GTA III é
  desenhado com o modelo do GTA III:
  - a carroceria;
  - as rodas;
  - as texturas da cópia do usuário.
- O carro 3D é encaixado onde o jogo põe o carro dele:
  - na mesma posição e direção;
  - no tamanho do carro do GTA 2.

  Assim, o que se vê bate com as colisões do jogo original.
- **A cor do carro** vem da pintura que o GTA 2 escolheu para aquele carro.
  As partes que o GTA III pinta com a cor primária e a secundária do carro
  recebem essa cor.
- **A luz do lugar** escurece e tinge o carro como hoje escurece a caixa: a
  cor dos vértices que o jogo manda para o sprite.
- **Carros sem equivalente** continuam como caixa com o sprite e aparecem
  numa lista na documentação. Por exemplo, os veículos que só existem no
  GTA 2.
- **A opção do usuário:**
  - Carros com modelos do GTA III, ou carros como caixas.
  - Fica no menu F10, junto da opção "3D view", e numa chave do
    `gta2-macos.ini`.
  - Os modelos só são usados quando a pasta convertida existe. Sem ela, o
    jogo usa as caixas e diz isso uma vez no log.

## Fora do escopo (não-objetivos)

- As pessoas e os objetos: continuam como no modo A.
- **Partes móveis e estados do carro:**
  - portas que abrem;
  - capô e porta-malas;
  - amassados por peça;
  - vidros quebrando;
  - faróis acesos.

  O modelo usa só as peças "inteiras" (`_ok`). As peças "amassadas"
  (`_dam`) e o modelo de longe (`_vlo`) não são desenhados.
- Qualquer mudança na lógica, física, colisão, IA ou missões.
- O GTA 1 e os Londons.

## O que não pode acontecer (anti-objetivos)

- Nenhum arquivo do jogo, convertido ou não, no repositório ou em releases.
  Isso vale para modelos, texturas e a imagem do disco.
- Nenhuma escrita na memória do jogo. O replay do jogo com os modelos ligados
  e desligados tem que dar 0 ticks diferentes, a pé e dirigindo.
- Nenhum vazamento de memória. O `leaks` tem que dar a mesma contagem com os
  modelos ligados e desligados, salvo as raízes do próprio sistema (XPC), já
  conhecidas.
- Com a opção desligada, ou sem a pasta convertida, o modo A fica
  exatamente como é hoje.
- O GTA 1 continua compilando e abrindo.
- Nenhuma dependência nova.
  - O LZO original é GPL, então não entra.
  - O leitor de LZO e o de RenderWare do Xbox são escritos do zero, a partir
    da descrição dos formatos.

## Restrições

As mesmas do modo A (macOS ARM64, Metal, testes silenciosos com
`GTA_AUDIO_MUTE=1`, commits em inglês sem coautor de ferramenta, a trava
compartilhada `work/scripts/slot.sh` para builds e execuções), mais estas:

- **Para que serve o conversor:** só para ler a cópia do próprio usuário.
  A documentação diz isso e não ensina a obter o jogo.
- **Onde ficam os dados de entrada e saída:**
  - A imagem do disco é lida sem ser modificada.
  - O resultado vai para uma pasta local, fora do git.
- **Licenças:** os formatos são descritos com base na documentação pública
  da comunidade (GTAMods/grandtheftwiki, rwtools do aap). Se algum código for
  consultado, respeitar a licença dele e atribuir.

## Abordagens consideradas

1. **Conversor que roda uma vez, gerando uma pasta local (escolhida pelo
   dono).**
   - Uma ferramenta no repositório lê a imagem do Xbox, descomprime os
     arquivos (LZO) e lê os modelos e texturas no formato RenderWare do Xbox.
   - Ela grava os carros num formato simples, próprio do projeto, numa pasta
     local.
   - O jogo só carrega essa pasta.
   - **Vantagens:**
     - o jogo não ganha código de conversão;
     - abre rápido;
     - os erros de leitura aparecem na conversão, não no meio do jogo.
2. **O jogo lê a imagem do Xbox a cada abertura.** Descartada: abre mais
   devagar, põe o conversor dentro do jogo, e um erro de leitura apareceria
   durante a partida.
3. **Ferramentas prontas (librw, rwtools) para converter para o formato de
   PC.** Descartada: dependência grande em C++ e um passo manual fora do
   projeto, contra "não introduzir dependências desnecessárias".

## Como funciona (o que o dono decidiu)

### O conversor

- **Entrada:** o caminho da imagem do Xbox. O formato do disco é XDVDFS, com
  a assinatura `MICROSOFT*XBOX*MEDIA` no setor 32.
- **De onde lê:**
  - `models/gta3.dir` e `models/gta3.img`: os `.dff` e `.txd` dos carros;
  - `models/Generic/wheels.DFF`: as rodas;
  - `data/default.ide`: a seção `cars`, com o modelo de roda e a escala da
    roda de cada carro;
  - `data/carcols.dat`.
- **Compressão:** os arquivos do Xbox dentro do `.img` vêm comprimidos com
  LZO1X. Cada arquivo começa com o número `0x67A3A1CE`, seguido de blocos,
  cada um com o tamanho comprimido e o tamanho descomprimido.
  - O formato exato do cabeçalho é verificado pelo construtor nos próprios
    arquivos.
  - O resultado de cada um tem que ser um RenderWare válido, que comece pelo
    chunk de clump `0x10` ou de dicionário de texturas `0x16`.
- **Modelos:** lidos com a hierarquia de frames, a geometria nativa do Xbox
  (vértices, normais, UVs, cores, triângulos por material) e os materiais (cor
  e textura).
- **Texturas:** vêm como DXT/BC ou como cores comprimidas/"swizzled" do
  Xbox. Saem num formato que o Metal do Apple Silicon lê direto, com mipmaps:
  - DXT/BC mantido como BC;
  - o resto convertido para BGRA8.
- **Saída:** uma pasta local com um índice e um arquivo por carro, no formato
  próprio do projeto.
  - **O índice:** lista os carros, a versão do formato e o hash da imagem de
    origem.
  - **Cada carro:** as malhas por peça, já no espaço do carro, com os
    materiais marcados como "cor primária", "cor secundária" ou "fixa"; os
    pontos das rodas; e as texturas.
- **A pasta padrão:** fica ao lado das outras configurações do jogo no Mac,
  e pode ser escolhida no `gta2-macos.ini`.
- **Na linha de comando:** roda uma vez, mostra o que converteu e o que
  pulou, e sai com erro claro se a imagem não for a esperada.

### A tabela de correspondência

- **O que é:** um arquivo de configuração no repositório. Só nomes, nenhum
  dado do jogo.
- **O que liga:** cada modelo de carro do GTA 2 a um modelo do GTA III ou a
  "nenhum" (fica caixa).
- **Quem preenche:** o construtor, pela semelhança de tipo e função. Por
  exemplo:
  - táxi com táxi;
  - polícia com polícia;
  - ambulância, bombeiros, ônibus;
  - tanque com o Rhino;
  - o caminhão de sorvete com o Mr Whoopee;
  - esportivos com esportivos;
  - picapes com picapes.
- **Quem pode mudar:** o dono pode editar o arquivo.
- **De onde vem o número do carro:** o número do modelo do GTA 2 vem da
  memória do jogo, pelo ponteiro do carro que o modo A já lê. O campo exato
  é achado no código do jogo e citado.

### No jogo

- Na pré-passagem do modo A, cada carro que tem modelo convertido é
  desenhado com ele, no lugar da caixa.
- **Encaixe:**
  - centro e direção: os mesmos do carro do GTA 2 (os cantos que o modo A
    já lê);
  - escala: uniforme, para que o comprimento do modelo bata com o comprimento
    do carro do GTA 2. A altura segue essa escala e não é mais o 0,3
    inventado;
  - posição vertical: as rodas encostam no chão do bloco onde o carro está.
- **Cor:** a pintura do carro no GTA 2 vira a cor primária. Como o GTA 2 usa
  "remaps" de paleta, o construtor decide como tirar uma cor representativa
  do remap, por exemplo a cor dominante do teto no sprite já capturado, e
  documenta. A cor secundária pode vir do mesmo jeito ou de `carcols.dat`.
- **Luz:** a carroceria recebe o mesmo multiplicador de luz que a caixa
  recebe hoje, mais uma iluminação simples por normal, para o volume
  aparecer. A névoa e o céu são os do modo A.
- **O que continua do modo A:**
  - **A segunda imagem do carro** (o overlay do sprite: faróis, sirenes,
    estragos): continua como hoje, numa camada sobre o teto do modelo, se
    couber. Senão fica registrada como limitação.
  - **A sombra:** continua.
- **Por que nada disso mexe no jogo:** o modelo é escolhido pelo número do
  carro e pela pasta convertida, e o jogo continua decidindo tudo: posição,
  direção, sprite e estado.

### Opção e honestidade

- Opção "3D cars": "GTA III models" ou "boxes".
  - Fica no F10, ao lado de "3D view", e na chave do ini.
  - Só existe no GTA 2.
- Sem a pasta, ou com a pasta de outra versão, o jogo diz uma vez no log
  `[3d] cars: ...` e desenha as caixas.
- Um carro sem correspondência vira caixa, contado no log de 5 em 5
  segundos.

## Verificações que o construtor tem que mostrar

- **Testes de unidade (CTest)** para:
  - o descompressor LZO, com blocos sintéticos e um arquivo da imagem;
  - o leitor XDVDFS;
  - o leitor de RenderWare do Xbox (contagem de vértices e triângulos de um
    carro conhecido, frames, materiais);
  - o formato de saída (escreve e lê de volta igual).
- **O conversor:** rodado na imagem do dono, com a lista do que converteu.
- **Imagens do jogo com `--3d`:** carros no trânsito, conferidos no olho,
  com escala, direção, cor e rodas no chão.
- **Replay:** com os modelos ligados e desligados, a pé e dirigindo, 0 ticks
  diferentes.
- **`leaks`:** com os modelos ligados e desligados.
- **Todos os alvos compilam:** GTA1 incluído, e a suíte inteira passa.

## Decisões tomadas na revisão do desenho (chamadas minhas, o dono pode vetar)

1. **A chave da tabela:**
   - A tabela usa o número do modelo de carro do GTA 2, se ele for achado no
     código do jogo. Achar esse campo é o primeiro passo da implementação.
   - Se não for achado, ou se dois modelos dividirem o mesmo sprite, a chave
     passa a ser o número do sprite base do carro, que o modo A já lê. A
     troca fica registrada.
2. **Só esta cópia:**
   - O conversor só precisa aceitar esta imagem, o GTA III de Xbox
     "(Australia)".
   - Outra imagem: o conversor tenta. Se a assinatura do XDVDFS, do LZO ou do
     RenderWare não bater, ele para com um erro claro.
   - Se o hash da imagem no índice não bater com a imagem atual, o jogo só
     avisa no log e usa a pasta mesmo assim. A conversão é refeita só quando o
     usuário rodar o conversor de novo.
3. **O encaixe (mais próximo do GTA 3):**
   - O modelo mantém as proporções do GTA III. A escala é uniforme e faz o
     comprimento do modelo bater com o comprimento do carro do GTA 2.
   - A largura e a altura seguem essa escala. Um carro pode ficar um pouco
     mais largo ou mais estreito que a colisão do GTA 2. Isso foi aceito pelo
     dono: a colisão continua a do jogo original, só o desenho muda.
   - A tabela pode ter um ajuste fino por carro: escala e virar 180°.
4. **A frente do carro:**
   - Vem da direção que o modo A já calcula, a mesma da caixa.
   - O eixo da frente do modelo do GTA III é +Y.
   - Se algum carro sair de costas, o "virar 180°" da tabela corrige.
5. **Rampas:**
   - O modelo inclina para a frente e para trás conforme a rampa do bloco sob
     o centro do carro. Não inclina para os lados.
   - No plano, ele fica nivelado na altura do bloco.
6. **Cores (mais próximo do GTA 3):**
   - O conversor marca como "cor primária" os materiais com a cor mágica do
     GTA III 60,255,0. Marca como "cor secundária" os com 255,0,175.
   - **De onde vem a cor:**
     - O jogo tira a cor dominante do teto no sprite que o GTA 2 desenhou
       naquele quadro.
     - Escolhe, entre os pares de cores que o `carcols.dat` do GTA III
       permite para aquele modelo, o par cuja cor primária é a mais próxima
       dessa cor.
     - Assim o carro tem as cores do GTA 3, e carros de cores diferentes no
       GTA 2 continuam diferentes.
     - Um modelo sem entrada no `carcols.dat` usa a cor do sprite direto.
7. **A segunda imagem do sprite (o overlay) não é desenhada sobre os
   modelos.**
   - Em seu lugar entra o que o GTA 3 faz:
     - os pontos de luz do modelo (faróis, lanternas, sirenes), quando o
       estado for legível;
     - o reflexo de ambiente da pintura (o "env map" dos materiais do GTA
       III).
   - **As luzes:** se o código do GTA 2 mostrar onde ficam as luzes do carro
     e as sirenes ligadas, o modelo acende "coronas" no estilo do GTA 3 nos
     pontos de luz dele. Se não mostrar, as luzes ficam registradas como
     limitação.
   - Estragos e carro queimado ficam registrados como limitação. O que dá
     para tentar é escurecer o carro queimado, se o GTA 2 marcar isso de um
     jeito legível.
   - Os carros que ficam como caixa continuam com o overlay.
8. **Texturas compartilhadas:** os `.txd` compartilhados entre carros entram
   num conjunto comum de texturas, sem cópia por carro. Isso inclui o
   `vehicle.txd` e as texturas genéricas que os modelos de carro usam.
9. **Rodas (mais próximo do GTA 3):**
   - Carros com pontos de roda (`wheel_*_dummy`) recebem o modelo de roda e a
     escala do `default.ide`.
   - **Elas giram** conforme a velocidade do carro, medida entre ticks.
   - **As da frente viram para os lados** conforme a taxa de mudança da
     direção do carro.
   - Isso é só desenho: nada é escrito no jogo.
   - Carros sem esses pontos ficam sem rodas extras.
10. **Luz (mais próximo do GTA 3):**
    - A carroceria usa a luz do modelo (a cor dos vértices do GTA III, se
      existir), mais uma luz direcional e o reflexo de ambiente, como no
      GTA III.
    - Tudo é multiplicado pela luz do lugar no GTA 2 e coberto pela névoa do
      modo A.

## O que fica para o construtor

- O formato exato da pasta de saída e do índice.
- Onde fica a pasta padrão.
- A linguagem do conversor: Python só com a biblioteca padrão, como as
  outras ferramentas em `tools/`, ou C, como o jogo.
- Como tirar a cor representativa do remap do GTA 2.
- Os detalhes de desenho: pipelines, buffers e LOD.
- A tabela de correspondência inicial, com o motivo de cada escolha.

## Quando

- O desenho e o plano podem ser feitos agora.
- A implementação começa depois que o modo A terminar (etapa 10 e revisão
  final), porque mexe no mesmo desenho 3D e usa a mesma trava da máquina.
