# GTA 2 em 3D, modo B: carros queimados, carros em chamas e fogo no estilo do GTA III

Data: 10 de dezembro de 2026. Estado: aprovado pelo dono em 10 de dezembro de 2026. As
abordagens (A para o carro queimado, A para o fogo) foram escolhidas por ele em
10 de dezembro de 2026.

## Intenção

Os carros do GTA 2 já são desenhados com os modelos do GTA III de Xbox do dono
(`2026-12-10-gta2-3d-cars-gta3-design.md`). Mas um carro que explodiu continua
desenhado inteiro e novo: o GTA 2 troca o sprite pelo da carcaça, e o modelo
3D não sabe disso. A fumaça, o fogo e as explosões são sprites do GTA 2 em pé.
A explosão grande, que o GTA 2 monta com quatro pedaços, sai partida.

O dono pediu "carros queimados e pegando fogo", "mais próximo do GTA 3". Isto
junta dois itens da ordem aprovada, "efeitos" e "caixas e carros queimados",
na parte que toca carros e fogo. O resto dos efeitos (sangue, tiros, água,
raios) fica para depois.

## Objetivos

1. **Carro destruído (abordagem A):** desde o instante da explosão, o carro é
   desenhado com o próprio modelo do GTA III carbonizado, como no GTA III:
   - pintura quase preta;
   - texturas escurecidas;
   - sem reflexo;
   - com as peças amassadas do modelo (`_dam`).
2. **Carro danificado:** quando o GTA 2 diz que o carro está fumegando ou em
   chamas, o modelo troca peças inteiras por amassadas, como o GTA III faz com
   carros batidos.
3. **Fogo, fumaça e explosão (abordagem A):** cada partícula do GTA 2 de fogo,
   fumaça ou explosão é desenhada com a textura de partícula do GTA III, no
   mesmo lugar e no mesmo momento.
   - O fogo e a explosão somam luz, como no GTA III.
   - A fumaça é translúcida.
   - A explosão grande do GTA 2 (quatro pedaços) vira uma explosão só, inteira.
4. **Fogo no motor:** o carro em chamas solta fogo do motor e o carro
   fumegando solta fumaça do capô, nos pontos do modelo do GTA III. São
   partículas só de desenho, como no GTA III.
5. **Pessoa em chamas:** as chamas que o GTA 2 prende na pessoa usam a textura
   de fogo do GTA III.
6. **A opção do usuário:** "3D effects", com os valores "GTA III" ou "sprites".
   - Fica no F10 e no ini (`fx3d=gta3|sprites`).
   - O carbonizado e as peças amassadas seguem a opção "3D cars": vêm junto
     com os modelos.

## Fora do escopo

- Os outros efeitos: sangue, tiros, faíscas, água, raios, rastro de pneu e
  lança-chamas. Ficam como estão.
- Amassados por lado, que dependem da máscara de estragos do GTA 2, ainda não
  entendida.
- Peças que caem (porta, capô).
- A luz do fogo iluminando a rua: isso é parte da "noite".
- Qualquer mudança na lógica, física, colisão, IA ou missões, no GTA 1 e nos
  Londons.

## O que não pode acontecer (anti-objetivos)

- **Fogo duplicado ou fumaça sem fonte:** o efeito do GTA III só aparece onde
  o GTA 2 tem o efeito dele, ou no carro que o GTA 2 diz estar em chamas. Nada
  inventado fora disso.
- **Escrita na memória do jogo:** nenhuma. O replay com tudo ligado e desligado
  tem que dar 0 ticks diferentes.
- **Vazamento de memória:** nenhum. As partículas de desenho usam um conjunto
  fixo, sem alocar a cada quadro.
- **A opção desligada:** com ela desligada, ou sem a pasta convertida, tudo
  fica como antes.
- **Os 120 fps:** não podem cair de forma visível, nem com uma explosão grande
  na tela.
- **Arquivos do jogo no git:** nenhum.

## Restrições

As mesmas dos carros do modo B: macOS ARM64 e Metal, testes silenciosos,
commits em inglês por etapa sem coautor de ferramenta, a trava
`work/scripts/slot.sh`, o conversor só para a cópia do dono e sem código GPL.

## O que se sabe

A pesquisa está em `.superpowers/sdd/peds-research/gta2-car-fire-state.md`.
H quer dizer lido no código traduzido; M quer dizer leitura indireta.

### O dano do carro (H)

- **Onde fica:** a palavra de 16 bits em `carro+0x74`, de 0 a 32000.
  - O valor `0x7D01` quer dizer destruído. A explosão (`sub_00426FA0`) grava
    esse valor e `sub_0040F890` o testa.
  - O carro vem do sprite: `[sprite+8]`.
- **O estágio de dano:** o byte em `carro+0x8C`.
  - Vale 3 a partir de 16000 de dano: fumaça.
  - Vale 4 a partir de 25000: fogo.
  - Os nomes "fumaça" e "fogo" são leitura M, vinda das partículas.
- **Cinquenta ticks depois da explosão,** o GTA 2:
  - troca o sprite pelo da carcaça (os modelos 72 a 81, "Wreck 0..9");
  - limpa a cor;
  - prende um emissor de fogo sem fim.
- **O número do modelo** (`carro+0x84`) não muda. A chave do carro 3D continua
  dando o modelo dele.

### As partículas (H para a fórmula, M para os nomes)

- São sprites do tipo 8. Cada uma tem quadro = BASE + deslocamento, onde BASE
  vem de `MEM16(MEM32(0x665B40)+0x8CA4)` (305 em `wil.sty`).
- Os intervalos de deslocamento:

| Deslocamento | O que é |
|---|---|
| `0x60..0x6E` | fumaça |
| `0x93..0xA2` | fogo, de chama a nuvem escura (estágio 4 e carcaça em chamas) |
| `0x14..0x24` | bola de fogo da explosão |
| `0x29..0x37` | explosão pequena |
| `0x25..0x28` e `0x38..0x48` | explosão grande, em quatro pedaços de 128×128 |

- **Os emissores** são objetos invisíveis (objeto `0x71`, tipo de sprite 1) presos
  ao carro.

### Chamas na pessoa (H)

- O bit `0x1000000` de `pessoa+0x21C` quer dizer que a pessoa está em chamas.
- Um objeto do tipo `0xC5` (tipo de sprite 4, 8 quadros) é preso ao sprite
  dela.
- O primeiro quadro desse tipo vem de
  `MEM16(MEM32(MEM32(0x665B40)+0xC5*4+0x87F4)+0x1E)`.

### No disco do GTA III

- `particle.txd` (já lido pelo conversor, que tira dele o `reflection01`) tem
  as texturas de partícula do GTA III: fumaça, fogo e explosão.
- Os modelos de carro trazem as peças amassadas (`_dam`) ao lado das inteiras
  (`_ok`). Hoje o conversor as descarta.

## Abordagens consideradas

**Carro queimado:**
- **A. Modelo próprio carbonizado e amassado (escolhida pelo dono):** como no
  GTA III. Custa uma versão nova da pasta convertida, para incluir as peças
  amassadas.
- **B. Só escurecer o modelo inteiro:** mais rápido, menos parecido com o
  GTA III.
- **C. Manter a carcaça do GTA 2 como caixa:** descartada, porque é o que o
  dono acha estranho.

**Fogo e fumaça:**
- **A. Partículas do GTA III no lugar das do GTA 2, mais fogo no motor
  (escolhida pelo dono).**
- **B. Manter os sprites do GTA 2,** só consertando a explosão partida e o
  brilho: longe do GTA III.

## Como funciona

### O conversor (versão 2 da pasta dos carros)

- **Peças amassadas:** grava as peças `_dam` de cada carro junto com a peça
  `_ok` correspondente, marcadas como "amassada de X".
  - O formato sobe para a versão 2. O jogo também lê a 1, sem amassados (ver
    a decisão 3).
  - Se a pasta passar de 14 MB para bem mais, o número vai para a
    documentação.
- **Pontos do motor:** grava, por carro, o ponto do motor e o do escapamento.
  - Vêm dos pontos (dummies) do modelo, se existirem.
  - Senão, vêm da caixa do modelo: o motor na frente, no meio e no alto; o
    escapamento atrás.
  - O ponto do motor também vale para o carro fumegando: a fumaça sai do capô.
- **Texturas de partícula:** grava no conjunto comum as do `particle.txd` que
  o desenho usa: fumaça, fogo e explosão. Os nomes exatos são escolhidos pelo
  construtor, olhando o disco.

### No jogo: carro

- **De onde vem o estado:** a cada quadro, para cada carro 3D, lê o dano
  (`carro+0x74`) e o estágio (`carro+0x8C`).
- **Peças amassadas:**
  - **Estágio 3 (fumaça):** capô e para-choque da frente.
  - **Estágio 4 (fogo):** todas as peças que têm versão amassada.
  - **Destruído:** todas, e o carro carbonizado.
- **O carbonizado:**
  - pintura primária e secundária perto do preto;
  - texturas multiplicadas por um cinza escuro;
  - sem reflexo.
  - Os valores ficam com o construtor, conferidos no olho contra o GTA III.
- **Carcaças postas pelo jogo:** os modelos 72 a 81 do GTA 2 já nascem
  carcaça. A tabela dos carros liga cada um a um modelo do GTA III, desenhado
  sempre carbonizado e amassado.
- **A segunda imagem do sprite** continua não sendo desenhada sobre os
  modelos.

### No jogo: partículas

- **O que se reconhece:** um sprite do tipo 8 cujo deslocamento cai num dos
  intervalos de fogo, fumaça ou explosão, ou um sprite de chama `0xC5`.
- **Como é desenhado:**
  - Em vez do quadro do GTA 2, entra um quadro de frente para a câmera com a
    textura do GTA III.
  - A posição é a do sprite.
  - O tamanho vem do tamanho do sprite do GTA 2 na escala da 3D.
  - A fase dentro do intervalo, ou seja a idade da partícula, decide:
    - a textura, para o fogo que vira fumaça;
    - a transparência;
    - um pequeno crescimento.
- **A explosão grande:** os quatro pedaços que caem num mesmo quadro e num
  mesmo ponto viram uma explosão inteira do GTA III no centro deles.
- **O que não é reconhecido** continua como hoje.

### No jogo: fogo e fumaça do motor

- **Um conjunto fixo de partículas de desenho:** as que nascem no ponto do
  motor (ou do capô) do modelo, quando o carro:
  - está no estágio 3: fumaça;
  - está no estágio 4: fogo e fumaça;
  - está destruído: fogo, enquanto o GTA 2 mantém o emissor dele.
- **O tempo:** usa o tempo do jogo (`v3d_game_time`), então para quando o jogo
  pausa.
- **Nada disso entra no jogo:** é só desenho.

### Opção e honestidade

- "3D effects" no F10 e no ini. O log diz uma vez o que foi achado (a BASE das
  partículas, as texturas).
- O log conta, de 5 em 5 segundos:
  - as partículas trocadas;
  - as não reconhecidas;
  - as partículas de motor vivas.

## Verificações que o construtor tem que mostrar

- **Testes de unidade:**
  - a classificação dos intervalos (fogo, fumaça, explosão, outro), com uma
    BASE de exemplo;
  - o agrupamento dos quatro pedaços da explosão;
  - o formato versão 2, que tem que ler de volta igual ao que escreveu, com as
    peças `_dam`;
  - a escolha de peças por estágio;
  - o conjunto fixo de partículas, que não pode passar do limite nem vazar.
- **O registro do jogo rodando:**
  - o quadro das partículas de tipo 8, junto com `carro+0x8C` e `carro+0x74`,
    durante um carro pegando fogo, para confirmar os nomes "fumaça" e "fogo";
  - a BASE nas três cidades.
- **Imagens com `--3d`,** conferidas no olho, de:
  - um carro fumegando;
  - um carro em chamas;
  - a explosão;
  - a carcaça carbonizada.

  Se não houver replay que leve a isso, o construtor grava um, com o jogador
  atirando num carro.
- **Replay:** 0 ticks diferentes, com tudo ligado e desligado.
- **`leaks`:** a mesma contagem.
- **A tabela de fps,** com uma explosão na tela.
- **Todos os alvos compilam,** GTA 1 incluído.

## Decisões minhas (o dono pode vetar)

1. **O carbonizado começa no instante da explosão,** pelo dano igual a
   `0x7D01`, como no GTA III. Não espera os 50 ticks do GTA 2.
2. **As peças por estágio:**
   - **Fumaça:** só a frente amassada.
   - **Fogo e destruído:** tudo amassado.
   - O GTA 2 não diz que lado bateu de um jeito que já se entenda.
3. **A versão 2 da pasta é a nova, mas a 1 continua valendo.** Com uma pasta
   versão 1, o jogo:
   - desenha os carros sem amassados;
   - tira o ponto do motor da caixa do modelo;
   - deixa as partículas como sprites.

   O log diz uma vez para rodar o conversor de novo. Assim, quem esquece de
   converter não perde os carros 3D.
4. **As carcaças 72 a 81:**
   - Ganham modelos do GTA III na tabela, sedãs comuns escolhidos pelo
     construtor, sempre carbonizados, em vez de ficarem caixa.
   - A chave continua sendo `carro+0x84`. Um carro que explodiu tem a chave
     dele, então mantém o próprio modelo. Só um carro cuja própria chave é 72 a
     81 usa essas linhas.
5. **O primeiro passo da implementação é o registro com o jogo rodando**
   (partículas, estágio, dano, BASE, os quatro pedaços da explosão). É ele que
   decide:
   - se o estágio 3 é fumaça e o 4 é fogo;
   - se um carro no estágio 4 explode sozinho;
   - como agrupar os quatro pedaços.

   O efeito de motor segue o que as partículas do próprio carro mostram. Se o
   registro desmentir os nomes, a ligação "estágio → efeito" troca junto.
6. **As partículas de motor:**
   - Nascem a cada quadro a partir do estado dos carros desenhados naquele
     quadro.
   - Cada uma tem vida curta (cerca de 1 s) e termina de sumir sozinha se o
     carro sair da tela.
   - O conjunto é fixo (por exemplo 512). Quando enche, a mais velha é
     trocada, e isso é contado no log.
   - Isso vale mesmo que haja muitos carros queimando sem parar.
7. **O tamanho das partículas** é o mesmo dos quadros em pé de hoje: os pixels
   do sprite divididos pelos pixels por bloco do modo A.
8. **A fase vira textura** por uma tabela fixa, por intervalo, decidida pelo
   construtor. O conversor exporta as texturas que essa tabela usa.
9. **A frente amassada (estágio 3):** as peças do GTA III chamadas `bonnet` e
   `bump_front`, quando o modelo tem a versão `_dam` delas. Quando não tem,
   aquela peça fica inteira.
10. **Pessoa em chamas** não depende dos bonecos 3D. A chama do GTA III entra
    no lugar do sprite de chama, com o boneco ou com o sprite da pessoa.
11. **Quando começa:** depois da revisão final dos carros do modo B. Ordem com
   as pessoas:
   - **Primeiro, o conversor:** tanto o das pessoas quanto a versão 2 do dos
     carros podem andar antes, porque não tocam no jogo.
   - **No jogo:** primeiro os carros (que já existem e só ganham estados),
     depois as pessoas.

## O que fica para o construtor

- Os nomes exatos das texturas do `particle.txd` e quais usar em cada fase.
- As curvas de tamanho, transparência e cor das partículas.
- Os valores do carbonizado.
- O tamanho do conjunto fixo de partículas de motor.
- Como achar o ponto do motor quando o modelo não tem dummy.
- O layout exato da versão 2.
