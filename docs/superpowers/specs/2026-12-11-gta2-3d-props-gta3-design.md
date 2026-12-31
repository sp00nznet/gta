# GTA 2 em 3D, modo B: objetos de rua com os modelos do GTA III

Data: 11 de dezembro de 2026.

Estado: aprovado pelo dono em 11 de dezembro de 2026. O dono escolheu cinco coisas em 11 de dezembro de 2026:
- as duas frentes, a mobília feita de ladrilhos e os objetos soltos;
- a abordagem 1;
- a ordem: postes e semáforos, depois árvores, depois objetos soltos;
- em ste e bil, a etapa 1 troca só os postes que cabem;
- uma árvore a cada 2×2 ladrilhos da copa; em 11 de dezembro de 2026 o dono trocou a grade fixa por uma árvore por copa do GTA 2, no centro dela.

Em 11 de dezembro de 2026 o dono acrescentou à etapa 3 as armas, os power-ups, as fichas, as caveiras, a mina, o óleo e a sombra dos objetos.

Em 12 de dezembro de 2026, depois da revisão final, o dono escolheu "3D pendurado" para os postes que ainda ficavam como ladrilhos 2D (os altos e os pendurados que o encaixe recusa): a cabeça do poste do GTA III (`lamppost1`, `doublestreetlght1` ou, nos 7 postes altos de wil 737, `streetlamp2`) fica pendurada no lugar exato do poste do GTA 2, sem poste novo, e o poste do próprio GTA 2 continua como está. Em ste 96 e bil 576 penduram-se duas cabeças, como no ladrilho. Plano: tarefa 11.

Em 12 de dezembro de 2026, depois da revisão da tarefa 11, o dono escolheu "Embaixo da viga" para os 451 ladrilhos de poste que ainda ficavam 2D por estarem pintados num bloco sólido ou numa viga (wil 58, ste 25, bil 368; 314 deles são bil 576 nas vigas sobre a rua): a cabeça do GTA III fica pendurada embaixo da viga ou do bloco e ilumina a rua, como as luzes de pórtico do GTA III, e o poste pintado no alto do bloco vira o alto liso do bloco, sem tampa, de modo que nenhum poste 2D fica. Onde não cabe nada embaixo (uma tampa ou rampa aberta, o alto da própria coluna do poste do GTA 2, um bloco transparente sobre o chão) a cabeça fica embaixo do alto do bloco. Plano: tarefa 12.

## Intenção

No 3D do GTA 2, carros e pessoas já são desenhados com os modelos do GTA III de Xbox do dono:
- `2026-12-10-gta2-3d-cars-gta3-design.md`;
- `2026-12-10-gta2-3d-peds-gta3-design.md`.

O resto da rua continua com cara de jogo visto de cima, como mostrou a pesquisa
(`.superpowers/sdd/objects-research/gta2-objects.md`):
- **Mobília feita de ladrilhos.** Quase toda a mobília de rua do GTA 2 são ladrilhos do mapa. A cabeça do poste, a luminária no fio e a copa da árvore são ladrilhos vistos de cima. Ficam na tampa de um bloco vazio, um andar acima da calçada. No 3D eles aparecem como cartões chatos flutuando no ar. Só o ladrilho 203 de Downtown, o poste de braço, aparece cerca de 820 vezes.
- **Objetos soltos.** São poucos: telefones de parede, cones, e as lixeiras, caixas, barris, hidrantes e bancos que as missões colocam. No 3D eles ficam em pé como cartões da imagem vista de cima.

O dono quer "tudo mais próximo do GTA 3". Ele pediu as duas frentes, começando pelos postes.

## Objetivos

As etapas seguem a ordem que o dono escolheu. Cada etapa é testável sozinha.

1. **O conversor de objetos.** `tools/gta3_xbox_props.py convert <iso> build-macos/bin/gta3-props` lê do disco do dono os objetos de rua do GTA III e grava uma pasta local. Para cada objeto, a pasta guarda:
   - o modelo inteiro e, quando existir, o amassado ou caído;
   - o sombreado pré-calculado (prelight);
   - as texturas;
   - a caixa do modelo;
   - as luzes do `2dfx` do IDE, guardadas agora para a etapa da noite e ainda não usadas.

   Nada disso vai para o repositório.
2. **Etapa 1, postes e semáforos.** Onde o mapa tem o ladrilho de um poste numa tampa flutuante, esse ladrilho deixa de ser desenhado. No lugar entra um poste do GTA III em pé, com o pé no chão do mapa e a lâmpada no lugar onde estava a lâmpada do ladrilho.
   - **Unidade.** O poste é um grupo de ladrilhos, não um ladrilho. Em wil, 786 dos 820 ladrilhos 203 formam par com um 203 vizinho na mesma altura, com o mesmo giro e um deles espelhado. O par é um poste só, cerca de 410 postes.
   - **Giro.** Vem do giro e do espelho do grupo.
   - **ste e bil (decisão do dono).** Lá as luminárias ficam de 3 a 5 andares acima do chão, metade sobre a rua, presas a postes que o GTA 2 desenha como pilhas de lados "flat". Os postes do GTA III têm no máximo uns 2,3 blocos. Pela regra de não esticar e de não pôr pé na rua, a etapa 1 troca ali só os postes que cabem. Os altos ficam ladrilhos, e o log conta quantos.
   - **Semáforo.** Entra pelo mesmo caminho, se o GTA 2 tiver um ladrilho de semáforo. Ver "O que fica para o construtor".
3. **Etapa 2, árvores.** É o mesmo caminho para as copas: wil 856, ste 526, bil 219, e as que o construtor achar. As copas formam manchas contínuas de ladrilhos, um nível acima do chão.
   - **Quantas (decisão do dono, 2026-12-11, trocou a grade fixa).** Uma árvore do GTA III (`veg_tree*`, `pinetree*`) por copa do GTA 2. O desenho do ladrilho de copa é um quarto de copa, com o centro no canto de baixo à direita do ladrilho (u 1, v 1). O espelho e o giro da face levam esse ponto a um dos quatro cantos do bloco: é o canto da copa daquele ladrilho. Uma copa é um canto de bloco que pelo menos 2 ladrilhos da mancha têm como canto da copa; eles ficam entre os 4 blocos em volta dele. Nos mapas reais as copas têm 4 ladrilhos (algumas de ste, 3 ou 2) e nenhuma tem 1: wil 72 copas, ste 364, bil 119. A grade fixa (x e y pares) foi medida antes e descartada: só cerca de um quarto das copas cai no centro de uma célula dela, e as árvores ficavam até um bloco fora das copas.
   - **O tronco.** Fica no canto comum aos ladrilhos da copa (o centro da copa), no chão do bloco a sudeste desse canto.
   - **Ladrilho solto.** Um ladrilho cujo canto da copa nenhum outro ladrilho da mancha divide não é de copa nenhuma. A mancha dele fica toda como ladrilho (decisão 12), e o log conta essas manchas à parte.
   - **Altura.** As árvores não passam pela regra de altura dos postes. A copa do GTA 2 marca onde há árvore, não a altura dela. A regra do pé (não na rua, não em bloco sólido) vale.
   - **Os ladrilhos de copa.** Os da mancha deixam de ser desenhados só onde a mancha inteira foi trocada. Uma mancha em que alguma árvore não entrou fica toda como ladrilho, sem mistura.
4. **Etapa 3, objetos soltos.** Cada sprite de objeto (tipo 4 ou 5) é ligado ao seu modelo do GTA III pelo número do modelo no jogo (`obj+0x18`):
   - cone → `trafficcone`;
   - lixeira → `bin1` ou `wastebin`;
   - caixa → `woodenbox` ou `cardboardbox*`;
   - tambor de óleo → `barrel*`;
   - hidrante → `fire_hydrant`;
   - banco → `parkbench1`;
   - barreira → `roadworkbarrier1` ou `strtbarrier01`;
   - telefone → `phonebooth1`, que é um telefone de parede.

   Quando o GTA 2 troca o tipo do objeto por estar caindo, deitado ou quebrado:
   - **Com versão amassada no disco:** usa o atômico amassado do GTA III.
   - **Sem versão amassada:** cone, lixeira, hidrante, barril, caixas e barreira de obra têm um atômico só. Nesse caso o estado "deitado" deita o modelo inteiro, girado 90° para o lado da direção do sprite. O jogo diz que ele está deitado e o sprite diz para onde, então nada é inventado além do eixo do tombo.
   - **"Caindo":** é o mesmo tombo, pela fração do quadro de queda do GTA 2.
   - **Quebrado** (lascas de caixa): usa o amassado ou fica escondido (`hide`), por linha da tabela.

   Se não houver par na tabela, o objeto continua como está hoje.

   **Coletáveis e chão (decisão do dono, 11 de dezembro de 2026, "pode ser assim, com o radar junto").** Antes ficavam como sprite. Agora entram na etapa 3, pelo mesmo caminho do número do modelo:
   - **Armas no chão** → o modelo da arma do GTA III (`default.ide`: `colt45`, `uzi`, `ak47`, `m16`, `shotgun`, `rocketla`, `flame`, `molotov`, `grenade`, `sniper`...). Arma do GTA 2 sem par exato usa a mais parecida, escolhida a olho com imagem e escrita na tabela.
   - **Power-ups** → os ícones do GTA III (`health`, `bodyarmour`, `adrenaline`, `bribe`, `bonus`, `info`...). Power-up sem par usa `bonus`, e o documento lista quais.
   - **Fichas "GTA2"** → `package1`.
   - **Caveiras de matança** → `killfrenzy`.
   - Esses quatro giram no lugar e flutuam um pouco, como no GTA III. O giro é só desenho, pelo relógio da tela, e não toca o jogo.
   - **Mina** → o modelo de mina do GTA III (id 1324).
   - **Óleo** → o próprio desenho do GTA 2 deitado no chão, como decalque, em vez de cartão em pé. O GTA III não tem mancha de óleo, e o desenho de cima já é a mancha certa.
   - **Sombra:** os objetos 3D desta etapa ganham a sombra do chão do plano das sombras (`shad_ped`, do tamanho da caixa do modelo), menos o óleo. Segue a opção de efeitos, como as outras sombras.
5. **A opção do usuário: "3D objects".** Os valores são "GTA III" e "tiles".
   - Fica no F10 e no ini (`props3d=gta3|tiles`).
   - Com "tiles", o 3D fica exatamente como hoje.
   - A opção é só do GTA 2.

## Fora do escopo

- **O que continua sprite:** só o que não tiver par na tabela, contado no log. Armas, power-ups, fichas, caveiras, mina e óleo saíram desta lista em 11 de dezembro de 2026 (ver a etapa 3).
- **Para outro plano:** as setas e os marcadores de missão (`arrow.DFF`, `zonecylb`) e o radar do GTA III (`hud.txd`). Vêm depois das pessoas, etapa 2.
- **O que continua ladrilho:**
  - fios e cabos;
  - cercas, grades e passarelas, que são lados "flat" de blocos;
  - postes de alta tensão;
  - qualquer ladrilho que não esteja na tabela.
- **O que fica para a etapa da noite:**
  - luz acesa, coronas e sombras de luz;
  - o semáforo mudando de cor (ver o construtor).
- **Fora de qualquer mudança:** a lógica, a física, a colisão, a IA e as missões do jogo, o GTA 1 e os Londons. O poste do GTA III não ganha colisão: é só desenho, como os carros e as pessoas.
- **O que não entra no disco:** objetos que não existem no disco do dono. Nada é desenhado à mão ou inventado.

## O que não pode acontecer (anti-objetivos)

- **Poste no meio da rua.** O poste do GTA III fica onde o carro do GTA 2 passa por dentro. Se o pé do poste cairia numa célula de rua (tipo de chão estrada), ou dentro de um bloco sólido, o ladrilho fica como está e o log diz por quê.
- **Poste flutuando, afundado ou atravessando parede.** O pé fica na tampa do chão da coluna, medida pelo mapa.
- **Ladrilho escondido sem nada no lugar.** O ladrilho só deixa de ser desenhado onde o objeto é desenhado de fato. Se a pasta falta, o modelo falta ou a GPU falha, o ladrilho volta.
- **Objeto duplicado.** Ninguém pode ver ao mesmo tempo o cartão e o modelo do mesmo poste ou cone.
- **Cair o fps.** O teto é o anti-objetivo dos 120 fps em 1080p, como nos planos anteriores. São centenas de postes por cidade, então o desenho tem que ser por instâncias e cortado por distância.
- **Mudar o jogo.** Com a opção ligada ou desligada, as repetições gravadas têm que dar 0 ticks diferentes. O 3D só lê a memória do jogo, nunca escreve.
- **Vazar memória.** `leaks` tem que ficar estável num teste de 30 minutos com troca de cidade.
- **Ler partícula como objeto.** O sprite de tipo 8 (partícula) não é objeto, e o seu `+8` nunca é lido como um.

## Restrições

As restrições do projeto, iguais às dos planos anteriores:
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

Também valem as regras de trabalho:
- Os testes do jogo rodam em silêncio (`GTA_AUDIO_MUTE=1`) e passam pelo slot da máquina.
- Os commits não levam atribuição de ferramenta.
- Os arquivos instalados do dono em `build-macos/bin` só são trocados na instalação final.

## O que se sabe

A fonte é a pesquisa de 11 de dezembro de 2026, nos arquivos `.superpowers/sdd/objects-research/gta2-objects.md` e `gta3-props.md`. A marca H indica fato lido no código ou nos dados; M indica código mais imagens ou raciocínio; "disco" indica fato medido no disco.

### Mobília de ladrilho (H nas contagens, M no que as imagens mostram)

Uma "tampa flutuante" é um bloco acima do chão da coluna que atende a quatro condições:
- os quatro lados têm o ladrilho 0;
- tem tampa;
- a rampa é 0;
- o tipo de chão é ar.

| Cidade | Tampas flutuantes | Mais usados |
|---|---|---|
| wil | 2465 | 203 (820, poste de braço), 737 (301, luminária no fio), 856 (288, copa), 146, 750 (fios) |
| ste | 5700 | 526 (1449, copa), 892, 891, 55 (luminária vista de cima), 96 |
| bil | 4205 | 886, 219 (copa), 830 (luminária vista de cima), 831 |

- **Exemplo em wil (184,2):** no z1 fica a calçada (tampa 64), no z2 um lado flat 194 e no z3 a tampa 203 com giro 1.
- **Luzes do mapa:** as luzes do mapa (LGHT) ficam em cima desses ladrilhos de poste.
- **O 3D já tem o que precisa:** a malha da cidade (`gta2_view3d_map.c`, `v3d_chunk_faces`) já monta cada face com o número do ladrilho, o tipo (tampa ou lado) e os cantos, que dão o giro. A malha é refeita por pedaço de 16×16 quando o hash do pedaço muda (`v3d_chunk_hash`).

### Objetos soltos (H)

- **Do sprite ao objeto.** O jogo lê o objeto em `sprite+8` quando o tipo do sprite (`sprite+0x30`) é 4, 5 ou 1.
  - Posição, altura e direção são do próprio sprite (`+0x14/+0x18/+0x1C` e o ângulo em `+0`).
  - O modelo fica em `obj+0x18`.
  - A queda e a quebra trocam o modelo do mesmo objeto. O cone, por exemplo, vai de 3 para 155 (caindo) e depois para 53 (deitado). A tabela completa está na seção 4 da pesquisa.
- **O que os mapas colocam.** ste tem 10 cones no MOBJ. Os scripts colocam telefones (cerca de 15 por cidade), fichas e power-ups. As missões colocam o resto. Na tela aparecem de 0 a 5 por quadro.
- **Como o 3D desenha hoje.** Desenha todo objeto como cartão em pé (`spr_geom` em `gta2_view3d.m`) e não lê o modelo.

### No disco do GTA III

- **Onde estão.** Os objetos de rua estão em `data/maps/generic.ide`, ids 1310–1408, mais alguns nos IDEs de área.
  - Postes: `lamppost1/2/3`, `lampost_coast`, `Streetlamp1/2`, `doublestreetlght1` e `bollardlight`.
  - Semáforo: `trafficlight1`.
  - Lixeiras: `bin1`, `wastebin`, `dump1`, `dumpster01`.
  - Telefone de parede: `phonebooth1`.
  - Barris e caixas: `barrel1-4`, `cardboardbox*`, `woodenbox`.
  - Obra: `trafficcone`, `strtbarrier01`, `roadworkbarrier1`.
  - Bancos: `parkbench1`.
  - Rua: `fire_hydrant`, `parkingmeter`, `postbox1`, `newsstand1`.
  - Árvores: `veg_tree*`, `pinetree*`.
- **O leitor.** O leitor atual (`tools/gta3_xbox/rw.py`, `txd.py`) lê os 330 modelos de `generic.ide` sem falha.
- **Os atômicos.** Num objeto com 2 atômicos, o `_L1` é a versão amassada ou caída, não um LOD. O `lamppost2` é a exceção: o `_L1` é o LOD de longe e o `_L2` é o amassado. A regra que vale para todo o disco: "o primeiro atômico cuja distância no IDE não é maior que a anterior é o amassado".
- **Geometria e materiais.**
  - A geometria é nativa do Xbox, com prelight, sem normais.
  - Cada atômico vai no seu próprio espaço. A cadeia de frames é ignorada.
  - O specular dos materiais é 0,05, então a regra dos carros de "specular > 0 vira reflexo" não vale aqui.
  - As texturas são procuradas no TXD do próprio objeto e depois em `generic.txd`.
- **A origem.** A origem do modelo fica em geral no meio da altura, então o pé se acha pelo fundo da caixa.
- **As luzes.** Ficam no `2dfx` do IDE, com 1128 luzes. Cada uma tem posição, cor e corona. Para cada poste, a luz dá o ponto exato da lâmpada.
- **O tamanho.** Cerca de 95 candidatos, 15,7 mil vértices, de 1 a 1,5 MB de pasta.

## Abordagens consideradas

1. **Tabela por ladrilho, montada junto com a malha do mapa (escolhida).**
   - Na montagem de cada pedaço da malha, a face de tampa flutuante cujo ladrilho está na tabela da cidade não entra na malha. Ela vira uma posição de objeto: célula, altura, giro e o objeto da tabela.
   - A cada quadro, os objetos perto da câmera são desenhados por instâncias.
   - Os objetos soltos usam uma segunda tabela, pelo modelo do jogo.
   - Custo por quadro quase nulo. Usa o mapa que o jogo tem na memória, então segue o jogo se o mapa mudar.
2. **Arquivo de posições gerado antes por uma ferramenta.**
   - O jogo fica mais simples.
   - O mapa passa a ser lido em dois lugares, e o arquivo fica errado se algo mudar o mapa durante o jogo.
3. **Procurar os ladrilhos a cada quadro.**
   - Não ganha nada sobre a 1 e gasta fps.

O dono escolheu a 1 em 11 de dezembro de 2026.

## Como funciona

### O conversor (`gta3-props`)

- **Script.** `tools/gta3_xbox_props.py` usa o pacote `tools/gta3_xbox` sem leitor novo. Tem o mesmo padrão dos carros e das pessoas: uma pasta própria, um `index.txt` com o hash do disco, `textures.bin` no formato já usado e um arquivo por objeto.
- **O que entra.** A lista vem dos nomes em `tools/gta3_xbox/propnames.txt`, gerada da pesquisa e conferida por teste.
- **Por objeto, o arquivo guarda:**
  - o atômico inteiro;
  - o atômico amassado, quando houver, pela regra das distâncias;
  - a caixa;
  - o ponto do pé, que é o fundo da caixa;
  - as luzes do `2dfx` com posição, cor e tamanho da corona;
  - o sombreado pré-calculado;
  - os materiais, com reflexo zero.
- **Formato.** É um formato próprio, pequeno, com versão. O formato dos carros não leva luzes.
- **Leitor de texturas.** O leitor de `textures.bin` hoje está copiado no lado C dos carros e das pessoas. Ele passa a ser um só, num arquivo comum, antes do terceiro uso.

### A tabela (`config/gta2-gta3-props.txt`)

**Seção por estilo.** Uma linha por ladrilho, por exemplo `wil 203 pair lamppost1 lamp`. A linha diz:
- o estilo e o ladrilho;
- o agrupamento: `one` (o ladrilho sozinho é o objeto), `pair` (o par espelhado vizinho é um objeto) ou `patch` (a mancha de copa, uma árvore por copa do GTA 2);
- o objeto do GTA III;
- o encaixe: `lamp` (a lâmpada do objeto vai sobre a lâmpada do grupo; um poste de dois braços como `lamppost2` encaixa as duas luzes nas duas lâmpadas do par) ou `trunk` (o tronco vai no centro da copa, o canto comum aos ladrilhos dela);
- os lados "flat" a esconder na coluna embaixo, quando o objeto entra (`below 194`), se forem o poste do próprio GTA 2;
- um ajuste fino opcional de giro e posição.

Os números de ladrilho são de cada estilo (`wil.sty`, `ste.sty`, `bil.sty`), então a seção é por estilo, não por mapa. O 3D escolhe a seção pelo estilo que o jogo carregou. Os mapas de bônus e multijogador que usam o mesmo estilo recebem a mesma seção, protegidos pelas mesmas regras de pé. As capturas obrigatórias são dos três mapas da história, e o log de montagem conta trocas e recusas em qualquer mapa.

**Seção de objetos soltos.** Uma linha por modelo do GTA 2, por exemplo `3 trafficcone`, `155 trafficcone falling` e `53 trafficcone lying`. A palavra do estado é uma de:
- `whole`, o padrão;
- `damaged`, o atômico amassado;
- `falling`, tombando pela fração da queda;
- `lying`, deitado 90°;
- `hide`.
- Um modelo sem linha continua como hoje.
- Um modelo listado como `hide` não é desenhado. Serve para a lasca de uma caixa quebrada, se o amassado do GTA III já mostra a caixa quebrada. A decisão é por linha, com imagem.

**Teste.** Um teste confere a tabela contra os nomes do disco. Todo nome tem que existir.

### No jogo: mobília de ladrilho

1. Na montagem de um pedaço da malha, quando a opção está em "GTA III", cada tampa flutuante passa pela tabela do estilo. Se o ladrilho está na tabela, a face é guardada numa lista de posições, em vez de entrar na malha.
   - **Agrupamento.** Junta as faces em grupos (`pair` ou `patch`). Um grupo pode cruzar a borda de um pedaço de 16×16.
   - **Dono do grupo.** É o pedaço da sua menor célula (menor y, depois menor x). Quando um pedaço é refeito, os grupos que tocam nele são refeitos também.
   - **Par incompleto.** Um `pair` sem vizinho é um poste sozinho, com o encaixe de uma lâmpada.
2. Cada posição é resolvida assim:
   - **Lâmpada do ladrilho.** O ponto da lâmpada no ladrilho é medido uma vez por ladrilho, no desenho, e vai na tabela. Ele é girado pelo giro da face.
   - **Lâmpada do modelo.** O ponto da lâmpada do objeto é a primeira luz `2dfx` dele. O modelo é girado para que o braço aponte como o braço do ladrilho e transladado para que a lâmpada caia sobre a do ladrilho.
   - **O pé.** Fica na altura da tampa do chão da coluna onde o pé cai, medida no mapa.
   - **Quando o poste não entra.** O pé cairia numa célula de estrada, num bloco sólido ou fora do mapa, ou a altura não fecha (o poste ficaria mais de 1 bloco menor ou maior que o vão). Nesses casos a face volta para a malha, e a contagem do motivo vai para o log.
3. A escala é a dos carros e das pessoas. Cada objeto tem o seu tamanho real do GTA III, sem esticar para caber. Quando a altura não fecha, ele não entra, como acima.
4. **Desenho.** Os objetos visíveis são desenhados por instâncias, um desenho por modelo, e cortados por distância.
   - **A luz** segue a regra dos modelos de carro do 3D: o prelight do GTA III mais o ambiente, com o mesmo fator dos carros. O resultado é multiplicado pelo tom da cena, que já escurece a cidade como os carros, e pelo nível de luz da tampa do chão onde está o pé.
     - O prelight sozinho seria escuro demais: a média medida fica entre 46 e 110 em 255.
     - Os objetos não têm normais, então não há termo de sol.
   - A transparência segue as regras da malha. As partes com alfa da textura são cortadas ou misturadas como nos carros.
5. **Quando a malha é refeita.** Quando um pedaço da malha é refeito porque o hash mudou, as posições dele são refeitas juntas.

### No jogo: objetos soltos (etapa 3)

- **A leitura.** Para cada sprite de tipo 4 ou 5 no desenho, a função de leitura lê `obj = [sprite+8]` e `modelo = [obj+0x18]`, com a mesma checagem de leitura dos carros e das pessoas. Nada é escrito.
- **A troca pelo modelo.** O modelo é procurado na tabela. Com par, o cartão não é desenhado e o modelo do GTA III entra no lugar e na direção do sprite. O pé fica na altura do sprite, que é o chão do objeto.
- **Sem par ou com falha.** Se o modelo não tem par, se o modelo do GTA III falta ou se a GPU falha, fica o cartão de hoje.
- **O estado.** É lido a cada quadro, pelo modelo. O cone que está caindo ou deitado usa o atômico amassado do GTA III.

### Opção e honestidade

- **A opção.** É "3D objects" no F10, `props3d=gta3|tiles` no ini e `--props3d` na ferramenta de auditoria. Com "tiles", nada do que está acima roda.
- **O log de abertura.** A abertura da pasta diz quantos objetos, quantas texturas, a tabela e quantas linhas.
- **O log da montagem.** Por cidade, a montagem diz quantas tampas foram trocadas, quantas ficaram e por qual motivo.
- **O log por quadro.** No modo de checagem, diz quantos objetos são modelos e quantos são cartões, com o motivo, no padrão de carros e pessoas.

## Verificações que o construtor tem que mostrar

- Testes de unidade em C puro para:
  - a decisão por tampa: trocar, ou manter com o motivo;
  - a conta do encaixe, com giro e pé, para os 4 giros e os espelhos;
  - o agrupamento em pares, incluindo pares que cruzam a borda de um pedaço e o par incompleto;
  - as copas das manchas (uma árvore por canto de copa, o ladrilho solto), com a regra de "mancha inteira ou nada";
  - os estados `falling` e `lying` de um objeto solto;
  - a regra do atômico amassado;
  - a leitura da tabela.
- **Conversor:**
  - testes em Python com um disco de mentira;
  - a conversão real a partir do disco do dono, numa pasta temporária, nunca em `build-macos/bin` antes da instalação.
- **Repetições:** caminhada e direção, e a rota dos cones em ste para a etapa 3. Com a opção ligada e desligada, 0 ticks diferentes.
- **Desempenho:** fps em wil, ste e bil, a 1080p e 4K com `--fps 120`, "GTA III" contra "tiles". Três rodadas alternadas por opção.
- **Memória:** `leaks` estável em 30 minutos com troca de cidade e a opção alternada.
- **Capturas antes e depois, olhadas por quem fez:**
  - uma rua de wil com postes de braço e luminárias no fio;
  - uma esquina de ste;
  - uma de bil.

  Nenhum poste no meio da rua, flutuando ou duplicado.
- **GTA 1:** compila e roda como antes.

## Decisões minhas (o dono pode vetar)

1. **O ponto de encaixe é a lâmpada, não o centro da célula.** O braço do poste de braço do GTA 2 sai da borda do ladrilho. Encaixar a lâmpada põe o poste na calçada como no desenho original.
2. **Quando o pé não cabe, o poste não entra.** Se o pé cairia na estrada ou num bloco sólido, o ladrilho fica. É melhor um cartão que um poste atravessado pelos carros.
3. **Um objeto do GTA III por ladrilho, escolhido a olho com imagem.**
   - Poste de braço → `lamppost1` ou `lamppost3`.
   - Luminária no fio → `doublestreetlght1` ou `Streetlamp*`.
   - Copa → a árvore de tamanho parecido.
4. **A seção da tabela é por cidade,** porque os números de ladrilho são de cada estilo.
5. **Entram na etapa 3 (mudado pelo dono em 11 de dezembro de 2026):** armas, power-ups, fichas, caveiras, mina e óleo. Antes não entravam.
6. **As luzes do `2dfx` já entram na pasta agora,** sem uso, para a etapa da noite não precisar converter de novo.
7. **A ordem das etapas segue a do dono.** Cada etapa termina com medição e capturas antes da próxima.
8. **O poste de braço de wil é o par espelhado de ladrilhos 203.** Ele vira um objeto só, e o encaixe e o modelo, de um ou de dois braços, são escolhidos olhando o par desenhado. A razão vem da contagem do revisor: 786 dos 820 ladrilhos formam pares.
9. **Objeto solto sem versão caída no disco.** Quando o estado é deitado, o modelo inteiro deita 90° para o lado da direção do sprite. Isso evita trocar o 3D pelo cartão no meio do tombo.
10. **A luz dos objetos segue a regra dos carros,** com prelight e ambiente, vezes o tom da cena e a luz do chão. O prelight sozinho deixaria os objetos quase pretos.
11. **A tabela é por estilo e vale para todo mapa daquele estilo.** As capturas obrigatórias são só dos mapas da história.
12. **Uma mancha de copa só troca inteira.** Assim não ficam metade ladrilho, metade árvore.

## O que fica para o construtor

- **Achar o semáforo do GTA 2.** Se for ladrilho comum, entra na etapa 1. Se for ladrilho animado (o estilo tem animações de ladrilho), o modelo do GTA III não mostra a cor sem ler o estado. Aí fica como ladrilho, e o semáforo vai para a etapa da noite, com uma linha no documento. Se não houver semáforo no GTA 2, isso também vai escrito.
- **Medir o ponto da lâmpada de cada ladrilho de poste**, pelo desenho.
- **Decidir quais lados "flat" embaixo de cada ladrilho de poste são o poste do GTA 2.** Por exemplo:
  - o 194 de wil (184,2);
  - os 832 embaixo do 886 de bil;
  - os 990 e 112 embaixo do 891 e do 892 de ste.

  Os que forem o poste vão para a tabela como `below`. Somem só quando o poste do GTA III entra.
- **Fechar a lista de ladrilhos de cada cidade.** Isso é feito olhando as folhas de ladrilhos, a partir dos mais usados da tabela acima.
- **Achar a célula do pé e a sua altura,** com a função de bloco do mapa (`v3d_block`).
- **Desenhar por instâncias** no padrão do Metal já usado, com a lista de instâncias refeita só quando a malha muda.
- **Confirmar os modelos dos objetos soltos em jogo** com o diagnóstico da seção 3.5 da pesquisa. Ele lê `obj+0x18` de sprites de tipo 4 e 5 perto dos cones de ste (51, 162).
