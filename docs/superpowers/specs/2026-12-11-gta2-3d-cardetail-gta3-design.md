# GTA 2 em 3D, modo B: detalhes do carro (luzes, portas, amassados) com os modelos do GTA III

Data: 11 de dezembro de 2026.

Estado: aprovado pelo dono em 2026-12-11 (todas as recomendações).

## Intenção

Os carros do 3D já são os modelos do GTA III do disco de Xbox do dono (`2026-12-10-gta2-3d-cars-gta3-design.md`). Ficou de fora a "segunda imagem" do carro: o desenho que o GTA 2 põe por cima do sprite, com faróis, luz de freio, sirene, portas e amassados. Na visão 2D tudo isso aparece. No 3D, nada aparece num modelo do GTA III. O inventário do que ainda é 2D (`.superpowers/sdd/still-2d-research/inventory.md`, item 10) chama isso de regressão, porque se nota em toda perseguição de polícia.

Até hoje se achava que o estado das luzes não podia ser lido. O comentário em `gta2_view3d_cars.m:49-53` e a pesquisa do céu dizem isso. A pesquisa nova mostra o contrário: o próprio executável dá nome a cada bit. Ela está em `.superpowers/sdd/cardetail-research/cardetail.md`, com o endereço de cada leitura. A marca H indica fato lido no código ou nos dados; M indica código mais raciocínio.

## O que se sabe

- **A máscara de deltas, `car+8` (H).** São 32 bits, e é exatamente o que o 2D desenha sobre o carro (`gta2_hd.c:347-358`). Os bits abaixo de 22 são o delta de mesmo número, do lado esquerdo do carro. Os bits de 22 a 31 são os deltas 5 a 14 espelhados, do lado direito. Cada bit é ligado ou desligado por uma função pequena do carro, com uma constante:

  | bit | o que é | quem escreve |
  |---|---|---|
  | 0, 1, 2, 3 | amassado traseiro direito, traseiro esquerdo, dianteiro esquerdo, dianteiro direito | `sub_00422F00`, um caso por canto |
  | 4 | para-brisa | o mesmo, caso 4 |
  | 5 / 22 | luz de freio esquerda / direita | `sub_004213D0` liga, `sub_00421430` desliga |
  | 6 / 23 | farol esquerdo / direito aceso, em todo modelo (também no de farol escamoteável) | `sub_00425590` liga, `sub_00423C30` no escamoteável, `sub_00425650` desliga |
  | 11 / 28 | primeiro quadro do farol escamoteável subindo, não luz acesa (CARI `+0x0D & 2`); nos outros modelos, quadro 1 das portas 2 e 3 | `sub_00425590` liga; `sub_00423C30` passa 11→12→13→14→6 e 28→29→30→31→23 |
  | 7–10, 24–27, 11–14, 28–31 | quadros das portas 0, 1, 2 e 3 | o tique da porta (peds2) |
  | 15 / 16 | 16: fase B da sirene. 15 tem quatro escritores: a fase A da sirene; a luz de teto com os faróis (CARI `+0x0C & 0x04`); a luz de táxi livre a cada tique (`+0x0C & 0x20`, motor ligado e `[car+4] == 0`); e um decalque, **não luz** (`+0x0C & 0x40`, modelo diferente de 19, ligado uma vez na criação do carro: a antena da van de TV, modelo 67) | `0x00422BD0`, `0x00422AA0`, `0x00425636`, `sub_00423B50`, `0x00426C32` |
  | 17 / 18 | luz de emergência traseira direita / esquerda | `0x004229E0`, `0x00422920` |

  **Correção de 11 de dezembro de 2026 (rodada de rastreio da Task 1;** `.superpowers/sdd/cardetail-research/trace-findings.md`**).** A tabela acima já está corrigida; o que ela dizia antes:
  - o farol aceso é 6/23 em todo modelo. Antes a linha 11/28 dizia "farol esquerdo / direito do carro de farol escamoteável (CARI `+0x0D` bit 2)". Na verdade 11/28 são só o primeiro quadro do farol subindo: `sub_00423C30` chega a 6/23 em uns 12 tiques. A flag é `+0x0D & 2` (o valor 2), e em wil só o modelo 46 a tem;
  - o bit 15 tem quatro escritores. Antes a linha dizia "o 15 é também a luz do táxi junto com os faróis". O táxi liga o 15 pela flag `0x20`, a cada tique; a luz de teto `0x04` vale para outros modelos (o cavalo mecânico 63). O decalque (`0x40`, modelo 67: o delta 15 tem 340 pixels) não é luz e entra em `V3D_CARLIGHT_NOT_LIGHT[]`, junto com os bits 11 a 20 do modelo 19. Cuidado: o tique da sirene também cita o modelo 67, então o 15 dele pode ser ao mesmo tempo o decalque e a fase A da sirene; o 16 (fase B) continua luz. Isso não foi visto, porque nenhuma van de TV ligou a sirene na rodada;
  - a frente do carro fica embaixo na imagem do GTA 2. O delta 5 (freio) ocupa as primeiras linhas, e o delta 6 (farol) as últimas, em x maior que a metade da imagem, que é o lado esquerdo. Isso confirma o lado. Antes isso não estava escrito.

- **A luz quebra junto com o amassado (H).** O farol só acende se o canto da frente daquele lado não está amassado. A luz de freio e a de emergência traseira seguem a mesma regra com o canto de trás. O amassado do canto também apaga a luz. Assim a máscara já diz o que está quebrado.
- **O lado (H).** A porta 0 usa o delta 7, sem espelho, e fica do lado esquerdo do carro (rastreio da etapa 2 das pessoas, 4 modelos). Portanto o delta sem espelho é o lado esquerdo, que no GTA III é o −x.
- **O que move os bits (H nos endereços, M nos nomes).** O byte `car+0xA4` guarda as intenções: 0x01 freio, 0x02 faróis, 0x04 sirene, 0x08 pisca-alerta (o alarme do carro, 50 piscadas) e 0x10 uma piscada.
  - O freio é refeito a cada tique, pela entrada de freio do motorista.
  - Os faróis seguem o motor (`car+0x9C`): acendem quando o carro liga, de dia ou de noite. O GTA 2 não tem relógio.
  - A pintura (`sub_00425F20`) zera os amassados. Por isso nada pode ser guardado de um quadro para o outro.
- **Onde fica a sirene no desenho do GTA 2 (H).** Os pixels de cada delta estão no estilo em memória (`style+0x54`), e `gta2_hd.c:384-420` já os percorre. O centro dos pixels do delta 15, 16, 17 ou 18 dá o lugar da luz no carro, e a paleta do carro dá a cor.
- **O lado do GTA III (H, cache instalado).**
  - Pares `_ok`/`_dam` por número de carros: portas da frente 50, para-brisa 49, para-lamas da frente cerca de 45, para-choque da frente 44, capô 43, para-choque de trás 38, porta-malas 32, portas de trás 24, para-lamas de trás 5 ou 6.
  - Sete nomes do disco não formam par hoje: o porta-malas do bobcat, o para-lama do bus, o para-choque de trás do esperant e do panlant, a porta de trás direita do peren, o capô do fbicar e o para-brisa do rhino. Num deles, o `_dam` nunca seria desenhado.
  - Todos os 52 carros têm os pontos `headlights` e `taillights`.
  - `particle.txd` tem `corona`, `coronastar`, `coronaheadlightline` e `headlight`.
- **O GTA III, pelo re3 (M, o construtor confere):**
  - coronas nos pontos de farol e de lanterna, com o freio mais forte;
  - nenhuma corona numa luz quebrada;
  - as coronas da sirene em pontos escritos no código, não nos dados do disco;
  - o amassado troca o `_ok` pelo `_dam` peça por peça;
  - nenhuma seta de direção. O GTA 2 também não tem.

## Objetivos

1. **Amassados por lado.** Cada canto amassado no GTA 2 troca as peças daquele canto do modelo do GTA III pelo `_dam`. O para-brisa quebrado usa o `windscreen_hi_dam`.
2. **Faróis e luz de freio.** As coronas do GTA III acendem nos pontos `headlights` e `taillights` do modelo, lado por lado, exatamente quando o GTA 2 acende o farol ou o freio daquele lado. Uma luz quebrada no GTA 2 fica apagada no 3D. O pisca-alerta e o alarme piscam sozinhos, porque a máscara pisca.
3. **Sirene e luz de teto.** As luzes do teto (15 e 16) e as de emergência de trás (17 e 18) viram coronas, alternando como no GTA 2. A posição vem do desenho do GTA 2, e a cor vem dos pixels do delta.
4. **Portas:** a porta abrindo é da parte A das pessoas, etapa 2. Este item não a repete. Ele só garante que a porta que gira é a peça que a regra de amassados escolhe (`_ok` ou `_dam`).

## Restrições (do dono, valem para tudo)

- macOS ARM64 e Metal só; nenhuma dependência nova.
- Só desenho: nenhuma escrita na memória do jogo. O replay dá 0 ticks diferentes com a opção ligada e desligada.
- GTA 1 e os Londons não mudam.
- Nenhum arquivo do jogo no repositório: as texturas de corona saem do disco do dono para a pasta local, como as sombras.
- Tudo opcional: com "3D cars" em caixas, nada disto roda.
- Sem stub e sem retorno falso. O que não puder ser lido é contado no log.
- Nada de informação inventada sem um plano correto. A tabela de "O que se sabe" separa o que é lido do que seria escolha.
- Testes em silêncio (`GTA_AUDIO_MUTE=1`), pelo slot da máquina; `leaks` igual com a opção ligada e desligada; nenhuma alocação por quadro.

## Abordagens

1. **Ler a máscara `car+8` a cada quadro (recomendada).** Uma leitura de 4 bytes por carro, mais o byte de flags do CARI por modelo.
   - É o que o 2D desenha, então quebra de luz, pisca-alerta, alarme, alternância da sirene e pintura vêm junto, sem copiar lógica do jogo.
   - O único cuidado é o carro de farol escamoteável: o farol aceso dele também é 6/23, e os bits 11 a 14 e 28 a 31 são só o farol subindo, não luz (correção de 11 de dezembro, na tabela de bits).
2. **Ler as intenções (`car+0xA4`, `car+0x9C`, o tempo da sirene em `car+0xA5`) e refazer a regra.** Também é leitura pura. Mas o 3D teria que repetir a regra do jogo (luz quebrada pelo amassado, alternância, piscadas), e qualquer diferença faria o 3D discordar do 2D. Fica só para o rastreio.
3. **Deduzir do movimento** (freio quando a velocidade cai, farol quando escurece). Isso inventa um estado que o jogo tem e não usa. Descartada.

## O desenho recomendado, em etapas testáveis

### Etapa 0: rodada de rastreio (só leitura, log)

- **O roteiro:** um só, com o roteiro de teclas e os códigos do próprio jogo, como na rodada 0a das pessoas. Ele cobre:
  - dirigir, frear e parar;
  - bater de frente pela esquerda e por trás pela direita;
  - levar o carro à pintura;
  - uma perseguição de polícia, com a sirene;
  - um táxi;
  - um carro de farol escamoteável;
  - um carro estacionado com alarme.
- **O log, por tique e por carro:** `car+8`, `car+0xA4`, `car+0x9C` e as flags do CARI.
- **O que ela confirma:**
  - a tabela de bits acima;
  - o lado esquerdo;
  - que os faróis acendem com o motor;
  - quais modelos usam 15/16 e 17/18.
- Se ela contradiz este documento, o construtor ajusta a tabela e anota. Ele para e me chama só se a leitura da máscara em si estiver errada.

### Etapa 1: amassados

- **A regra.** É uma função pura em C, junto de `g3c_part_drawn`. Ela recebe o estado de hoje e os 5 bits de amassado. Uma peça usa o `_dam` se a regra de hoje mandar (fumaça, fogo, destroço) **ou** se um canto dela estiver amassado:

  | bit do GTA 2 | peças do GTA III (pelo começo do nome) |
  |---|---|
  | 2 dianteiro esquerdo | `wing_lf`, `bump_front`, `bonnet` |
  | 3 dianteiro direito | `wing_rf`, `bump_front`, `bonnet` |
  | 1 traseiro esquerdo | `wing_lr`, `bump_rear`, `boot` |
  | 0 traseiro direito | `wing_rr`, `bump_rear`, `boot` |
  | 4 para-brisa | `windscreen` |

  As portas seguem a decisão do dono: a porta de um lado usa o `_dam` quando os dois cantos daquele lado estão amassados (esquerdo: bits 2 e 1; direito: bits 3 e 0).
- **Carro virado.** Um carro com `flip` na tabela tem os cantos girados meia volta: o dianteiro esquerdo vira o traseiro direito. Nenhuma linha usa `flip` hoje, mas a regra cobre.
- **O conversor.** O conversor passa a parear pelo nome sem o número ou o espaço do fim. Isso cobre `boot_hi_dam01`, `wing_lf_hi_ok01`, `bump_rear_dam` e `door_rr_hi_dam\t`. O formato do cache não muda. Peça sem par continua como hoje: `_ok` sempre, `_dam` nunca. O log conta quantas.
- **A leitura.** `car+8` entra na mesma passada que já lê `car+0x74..0xA9` (`gta2_view3d.m:2647`), em `v3d_car_t`.

### Etapa 2: faróis e luz de freio

- **O conversor.** Guarda `corona` (e `coronastar`, se o construtor usar) do `particle.txd` pelo nome, sem linha no índice, como as sombras guardam `shad_car`. A versão não muda.
- **A escolha dos bits.**
  - Faróis: os bits 6 e 23 em todo modelo; os 11 a 14 e 28 a 31 do escamoteável são o farol subindo (correção de 11 de dezembro, acima).
  - Freio: os bits 5 e 22.
  - O CARI do modelo é lido uma vez por estilo carregado, em `[[0x670684]+0x5C][modelo]+0x0C/+0x0D`.
- **O lugar.** O lado esquerdo usa o ponto do modelo com o x negativo, e o direito com o x positivo. Os pontos passam pelo mesmo encaixe do carro (`g3c_fit`, rampa e altura).
- **O desenho.** Uma corona é um quadrado virado para a câmera, aditivo, com teste de profundidade e sem gravar profundidade. Todas são desenhadas numa chamada só, depois das partes sólidas.
  - O farol é branco e o freio é vermelho, com o tamanho ajustado a olho contra o GTA III.
  - A corona segue a névoa e o sumiço do carro na borda da tela.
  - O brilho segue a decisão do dono: fraco de dia e forte no escuro.
- **O módulo.** O desenho das coronas vira um módulo pequeno próprio. A etapa da noite vai usá-lo para os postes.

### Etapa 3: sirene, luz de teto e luzes de emergência de trás

- **O ponto de cada delta.** Para cada modelo com delta 15, 16, 17 ou 18, o centro dos pixels daquele delta no desenho do GTA 2 vira um ponto no espaço do modelo pelo encaixe inverso. Isso é medido uma vez por modelo.
  - A altura é o topo da malha sólida do modelo naquele x,y. Também é medida uma vez, na CPU.
  - A cor é a média dos pixels mais claros do delta, pela paleta do carro.
- **O desenho.** A corona acende quando o bit está ligado, então a alternância é a do jogo.
- **Quando não dá.** Se o delta não puder ser lido, não há corona daquele delta, e o log diz o modelo. Não há ponto inventado.
- **Os bits que não são luz.** Os bits 11 a 20 do modelo 19, e os que o comando de script `0x0047D1E0` escreve, são um mostrador, não uma luz. O bit 15 de um modelo com decalque de teto (CARI `+0x0C & 0x40`, modelo diferente de 19; em wil o 67) é o decalque, também não luz (correção de 11 de dezembro, acima). Eles ficam fora e são contados no log.

## Fora do escopo

- **A porta abrindo e as pessoas na porta:** é a parte A das pessoas, etapa 2. Este item não lê `car+0x0C`.
- **O feixe do farol no chão, as poças de luz e a luz que a sirene joga na rua:** ficam com a etapa do céu, do tempo e da noite. Ela também lê a lista de luzes dinâmicas do jogo.
- **Inventado, então fora:**
  - lanterna acesa à noite sem freio;
  - setas;
  - luz de ré;
  - capô ou porta-malas balançando;
  - para-choque ou porta caindo.
  
  O GTA 2 não tem nada disso.
- **Vidros quebrando além do para-brisa:** o GTA 2 só marca o para-brisa.
- **Carros que ficam caixa:** continuam com a segunda imagem do GTA 2, como hoje.
- **O resto:** a física, a colisão, a IA e as missões, o GTA 1 e os Londons.

## Como saber que funcionou

Os testes de unidade rodam a cada etapa. O jogo roda **uma vez para o item todo**, depois da etapa 3, num lote só.

- **Testes de unidade em C puro:**
  - a regra de amassados para cada bit, para a união com o estado de hoje e para o `flip`;
  - a escolha dos bits de farol, normal e escamoteável;
  - o lado de cada ponto;
  - o ponto de um delta com um desenho de mentira.
- **Testes em Python:** o pareamento tolerante, com os sete nomes do disco num modelo de mentira.
- **No jogo, num lote:**
  - **capturas antes e depois:** um carro amassado de cada lado; um carro freando; os faróis acesos; um farol quebrado; uma viatura com a sirene nas duas fases; um táxi; um alarme piscando;
  - **replay** com "3D cars" em GTA III e em caixas: 0 ticks diferentes;
  - **`leaks`** igual;
  - **fps** em wil a 1080p e 4K com `--fps 120`, contra o build anterior: a média não pode cair mais de 5%;
  - **build** de tudo, GTA 1 incluído, e o `ctest` completo.

## Decisões minhas (aceitas pelo dono)

1. **A máscara `car+8` é a fonte,** não as intenções de `car+0xA4`: o 3D mostra o que o 2D mostraria.
2. **Nada é guardado entre quadros.** A pintura conserta o carro na hora, como no jogo.
3. **O para-choque, o capô e o porta-malas amassam com qualquer canto do seu lado (frente ou trás).** O para-lama amassa só com o seu canto.
4. **As lanternas só acendem com o freio** (ou com o pisca, que é o mesmo bit). Acender lanterna à noite sem freio seria inventar.
5. **A posição da sirene vem do desenho do GTA 2,** não dos números do código do GTA III, que não estão nos dados do disco.
6. **Nenhuma opção nova.** Tudo segue "3D cars" em GTA III. O carro em caixa continua com a segunda imagem.
7. **A corona usa um teste de profundidade simples.** É diferente da amostra de profundidade na tela do GTA III. Se uma corona aparecer cortada atrás do vidro, o construtor troca e anota.

**Decisões do dono (todas as recomendações):**

1. **Faróis de dia.** No GTA 2 eles acendem com o motor, a qualquer hora. Decisão do dono: a corona acende sempre que o bit liga, fraca de dia e forte no escuro. Não foram escolhidos acender como no GTA 2, sem diferença (a), nem só no escuro (b).
2. **Porta amassada.** O GTA 2 só marca cantos. Decisão do dono: a porta amassa quando os dois cantos daquele lado estão amassados. Não foram escolhidos nunca amassar por canto (a), nem amassar com o canto da frente (c).
3. **Porta abrindo com "3D people" em sprites.** A decisão 6 das pessoas exige as duas opções. Decisão do dono: fica assim, a porta só abre com "3D cars" e "3D people" ligados. Não foi escolhido abrir sempre que "3D cars" estiver em GTA III (b).

## O que fica para o construtor

- Rodar a etapa 0 e fechar a tabela de bits com o que ela mostrar.
- O tamanho e o brilho de cada corona, ajustados a olho contra capturas do GTA III. Se usar `coronaheadlightline`, também.
- O caminho da cor dos pixels de um delta pela paleta do carro, reaproveitando o de `gta2_hd.c` ou o de `v3d_roof_rgb`.
- O topo da malha num x,y, para a altura da sirene, uma vez por modelo.
- Combinar com a parte A das pessoas: a porta que gira tem que ser a peça que `g3c_part_drawn` escolhe, com o nome `door_*` e o par certo.
