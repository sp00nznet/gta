# GTA 2 em 3D, modo B: trens, cavalos mecânicos e reboques com o formato certo

Data: 11 de dezembro de 2026.

Estado: aprovado pelo dono em 2026-12-11 (todas as recomendações).

## Intenção

No 3D do GTA 2, os carros já são desenhados com os modelos do GTA III de Xbox do dono (`2026-12-10-gta2-3d-cars-gta3-design.md`). Na fila do dono, este item era "as caixas que sobraram". O dono pediu "trens, cabines e reboques com o formato certo".

A pesquisa (`.superpowers/sdd/vehicles2-research/vehicles2.md`) mostra que já não há caixas. As 83 chaves de `config/gta2-gta3-cars.txt` têm modelo, e nenhuma usa `none`. O que está errado é o formato dos substitutos:

| Chave | GTA 2 | Desenhado hoje como | O problema |
|---|---|---|---|
| 59 | vagão de passageiros | `coach` | um ônibus no trilho |
| 60 | locomotiva | `barracks` | um caminhão do exército puxando o trem |
| 61 | vagão plataforma | `flatbed` | um caminhão com cabine |
| 6 | vagão fechado | `securica` | um carro-forte |
| 63, 64 | cavalo mecânico (só a cabine) | `yankee` | um caminhão-baú curto, w/l −33% |
| 55, 65 | reboque-tanque, reboque-contêiner | `linerun` | um caminhão inteiro, com uma segunda cabine atrás da primeira |
| 66 | reboque transportador | `flatbed` | idem, com cabine |

Uma caixa só aparece hoje sem a pasta convertida, com "3D cars" em "boxes" ou quando o log de 5 s diz "drawn as a box" (`gta2_view3d_cars.m`, `model_of`). A primeira etapa confirma isso no jogo.

## O que se sabe

H indica fato lido no código ou nos dados, M indica leitura do disassembly, e "disco" indica medida no disco do dono. O endereço de cada fato está na pesquisa.

- **Cada peça é um carro comum (H, M).** O cavalo, o reboque, a locomotiva e cada vagão são objetos de carro do GTA 2, cada um com o seu sprite, os seus cantos e o seu número de modelo em `car+0x84`. O 3D já põe cada um no lugar e na direção pelos cantos (`v3d_car_place`) e já inclina nas rampas (`v3d_car_pitch`).
  - O trem do jogo guarda a locomotiva em `[trem+0xc]` e os vagões em `[trem+0x10+4i]`. O cavalo e o reboque são ligados por `car+0x64`.
  - O desenho não precisa de nenhuma dessas ligações. **Este item não lê nada novo da memória do jogo.**
- **Os tamanhos do GTA 2 (H, CARI, iguais em wil, ste e bil).** Vagões, locomotiva e reboques medem 2,0 × 0,62 a 0,66 bloco (w/l 0,31 a 0,33). Os cavalos medem 1,0 × 0,62 a 0,66 (w/l 0,63 a 0,66).
- **O que o disco tem (disco).**
  - **`train.dff`:** é o único trem, um vagão de metrô com 20,0 × 3,06 × 3,8 unidades (w/l 0,153). O chassi tem 2154 vértices. Há portas separadas (`door_lhs_hi`, `door_rhs_hi`) e nenhuma roda. O GTA III usa o mesmo vagão para a frente e para o resto do trem.
  - **O conversor não lê o trem hoje:** `tools/gta3_xbox_cars.py` pula todo tipo do IDE que não seja `car`.
  - **`linerun.dff`:** 8,73 × 3,22 × 3,75 unidades. A cabine e o baú rígido estão num modelo só, com 6 pontos de roda. Ao longo de y: cabine de 1,2 a 4,4, baú de −2,1 a 1,15, chassi até −4,3.
  - **O que o disco não tem:** reboque de estrada, tanque, contêiner, vagão de carga, vagão fechado e locomotiva. Os `trailer*.dff` são carrinhos de bagagem de aeroporto, de 4,29 × 1,42 unidades e deitados no eixo x.
- **A escala (H, disco).**
  - **Hoje:** cada modelo é escalado de forma uniforme para o comprimento do carro do GTA 2 (`g3c_fit`). A largura e a altura seguem. Isso foi aprovado no desenho dos carros (decisão 3) e repetido nos objetos de rua ("sem esticar para caber"). A tabela aceita w/l até uns 25% fora, salvo as exceções marcadas.
  - **O trem pelo comprimento:** a escala dá 0,100 bloco por unidade. O vagão fica com 0,31 bloco de largura, onde o sprite tem 0,66, e 0,38 de altura. Para a largura bater, seria preciso **esticar 2,1× só na largura**.
  - **O trem pela escala do `coach` (0,175):** o vagão fica com a largura quase certa (0,54), mas com 3,5 blocos de comprimento, contra os 2,0 do sprite.

## Objetivos

1. **Trem:** os vagões de passageiros, a locomotiva e o vagão plataforma (59, 60, 61) parecem trem: o vagão do metrô do GTA III, na largura e no comprimento do sprite, sem esticar.
2. **Cavalo mecânico:** o cavalo (63, 64) é uma cabine de caminhão do GTA III sem baú.
3. **Reboques:** o tanque e o contêiner (55, 65) deixam de ser um caminhão com a sua própria cabine: viram o baú do `linerun` em escala uniforme (decisão do dono). O transportador (66) é uma plataforma sem cabine.
4. **Vagão fechado:** o vagão fechado (6) fica o `securica` de hoje (decisão do dono).
5. **Sem caixa:** nenhuma dessas chaves vira caixa só porque a pasta é de antes deste item.

## Restrições

Iguais às dos planos anteriores:
- macOS ARM64 e Metal só, sem dependências novas;
- só desenho: as repetições gravadas dão 0 ticks diferentes com "3D cars" em "GTA III models" e em "boxes";
- GTA 1 e os Londons não mudam;
- nenhum arquivo do jogo no repositório: os modelos derivados saem do disco do dono para a pasta local, como os outros;
- tudo opcional: com "3D cars" em "boxes", fica como hoje;
- sem stub e sem retorno falso;
- nada é inventado: nenhum triângulo ou textura que não venha do disco;
- testes em silêncio (`GTA_AUDIO_MUTE=1`), pelo slot da máquina, e `leaks` estável.

## Abordagens

1. **Esticar o trem na largura (a opção B da pesquisa).** (não escolhida)
   - **Como:** o conversor passa a aceitar o tipo `train`, e a tabela ganha um fator por eixo (`wide=2.1`), que `g3c_fit` aplica só em x.
   - **A favor:** é pouco código.
   - **Contra:** quebra a regra de escala uniforme que o dono aprovou. O vagão de metrô 2,1× mais largo, com a altura de 0,38 bloco, fica achatado como um tijolo, mais baixo que um ônibus.
   - **O que não resolve:** cavalos e reboques, a não ser que também sejam esticados.
2. **Recortar os modelos do disco e manter a escala uniforme (escolhida pelo dono).**
   - **Como:** o conversor ganha uma etapa de "modelos derivados", que só tira geometria de um modelo do disco, com planos e caixas medidos:
     - **o vagão encurtado:** sai do `train.dff`, sem vãos inteiros do meio (janela e porta que se repetem). As duas pontas se juntam sem costura, porque o corte tira um número inteiro de períodos.
     - **o vagão plataforma:** é o vagão encurtado só com o piso e o estrado.
     - **o cavalo:** é o `linerun` sem o baú, cortado logo atrás do primeiro eixo de trás.
   - **No jogo:** os derivados entram na pasta como carros comuns. O lado C quase não muda: a escala continua uniforme pelo comprimento, e a tabela só ganha uma reserva (`or=`).
   - **O que não resolve:** o tanque e o contêiner. No disco não existe caixa longa e estreita sem cabine, e eles dependem do baú do `linerun` em escala uniforme (decisão do dono).
   - **Honestidade:** o vagão encurtado é um vagão que o GTA III não tem: o mesmo metrô, com menos vãos. Cada triângulo e cada texel vêm do disco, e só o comprimento muda. Não é esticar: as proporções de cada peça ficam as do GTA III.
3. **Só mexer na tabela (a opção A da pesquisa).** (não escolhida; fica só como reserva)
   - **Como:** troca substitutos e `scale=`, sem código.
   - **O que dá:** não muda o formato de nada, então não atende o pedido. Fica como o estado de reserva das outras duas.

Decisão do dono: a 2. Ela dá trem com cara de trem sem quebrar a regra de escala. O único ponto em que o formato certo exigiria esticar era o reboque fechado, e o dono decidiu não esticar (ver "Decisões do dono" abaixo).

**Decisões do dono (todas as recomendações):**
1. **Abordagem:** a 2 (recortar, sem esticar). Não foi escolhido esticar o vagão 2,1× na largura.
2. **Tanque e contêiner (55, 65):** o baú do `linerun`, sem a cabine, em escala uniforme, ocupando uns 1,1 dos 2,0 blocos a partir do engate (a escolha (c)). Correção (medida no disco, 2026-12-11): o baú do `linerun` (5,09 de comprimento, na escala da cabine, 6,86 = 1 bloco) ocupa 0,74 dos 2,0 blocos (escala 0,371), não os "uns 1,1"; o baú mantém a escala real da cabine. Não foram escolhidos deixar como hoje, com o `linerun` inteiro e a segunda cabine (a), nem esticar o baú só no comprimento, cerca de 1,8× (b).
3. **Vagão fechado (6):** fica o `securica` de hoje. Não foram escolhidos o vagão de passageiros encurtado, com janelas (a), nem o vagão plataforma (b).

## Como funciona (abordagem 2)

### Etapa 0: confirmar e medir (sem mudar nada)

- **Uma rodada com o log**, em cada cidade onde houver trem e caminhão articulado. A linha de 5 s tem que dizer 0 caixas para as chaves 6, 55, 59 a 61 e 63 a 66, e as capturas "antes" mostram trem e caminhão de lado e de cima. Se aparecer caixa, o motivo da linha (`no entry`, `none`, `missing`) entra no documento antes da etapa 1.
- **Uma leitura do disco**, só leitura e com `python3 -I`. A leitura mede e grava os números, com comentário, na lista de derivados:
  - **No `train.dff`:**
    - o período dos vãos que se repetem: o deslocamento em y para o qual os vértices do meio, com posição e UV, coincidem com eles mesmos;
    - onde esse período começa e acaba;
    - a altura do piso;
    - em que vãos ficam as portas.
  - **No `linerun.dff`:**
    - onde fica o limite entre a cabine e o baú;
    - a altura do topo do chassi;
    - se o baú está no `chassis_hi` ou numa peça própria;
    - o y de cada um dos 6 pontos de roda;
    - se a frente do baú é modelada.

### Etapa 1: o conversor de derivados

- **O conversor:** `tools/gta3_xbox_cars.py` passa a ler também a entrada `train` (id 124) do `default.ide`, sem rodas. Hoje ele pula esse tipo.
  - O `train` cru não vai para a tabela.
  - As peças `*_lo` e `chassis_vlo` caem, como nos carros. As portas ficam como peças comuns.
- **A lista de derivados:** fica num arquivo de texto em `tools/gta3_xbox/`, só com nomes e números. Cada linha tem o nome novo, o modelo de origem e as operações. As operações são duas:
  - **apagar uma caixa:** apaga uma caixa alinhada aos eixos. Os triângulos que cruzam uma face são cortados nela, com a posição, o UV e a cor do vértice interpolados, e a parte de dentro sai;
  - **fechar uma fatia:** depois de apagar uma fatia em y que atravessa o modelo inteiro, tudo que está atrás anda para a frente pela largura da fatia.
- **O que vale para todas as peças:** as operações valem igual para a peça inteira, a amassada (`_ok`/`_dam`) e os extras. Uma peça que some inteira cai. Os pontos (rodas, motor, e os bancos e dobradiças do cache v3 das pessoas) caem se ficam na parte apagada e andam se ficam atrás da fatia. A caixa do modelo é medida de novo.
- **Os derivados:**
  - **`train_s`:** o `train` sem k períodos inteiros do meio. O k é escolhido para o comprimento ficar o mais perto de 11,4 unidades, que é a escala do `coach` (0,175 bloco por unidade), com w/l dentro dos 25% de 0,33, ou seja, entre uns 7,5 e 12 unidades. Com 11,4, o w/l é 0,27 (−19%) e a altura fica em 0,67 bloco.
  - **`train_flat`:** o `train_s` sem tudo que fica acima do piso.
  - **`linerun_cab`:** o `linerun` sem o baú, numa caixa acima do topo do chassi e atrás da cabine, e sem tudo que fica atrás do primeiro eixo de trás. O alvo é um w/l dentro de 25% de 0,63, ou seja, 4,1 a 6,9 unidades de comprimento. Se o primeiro eixo de trás cair fora dessa faixa, vale o eixo, e o desvio vai para o comentário da tabela.
  - **`linerun_box`:** pela decisão do dono (baú em escala uniforme). É o `linerun` sem a cabine e sem as rodas da frente.
- **Quando a conta não fecha:** se não houver período (o vagão não se repete), o derivado não é escrito. O resumo diz por quê, e a tabela usa a reserva. Nada é forçado.
- **A pasta:** o formato do cache não muda, porque um derivado é um carro comum. A lista de nomes que o teste confere ganha os derivados, marcados como derivados.

### Etapa 2: a tabela e a reserva

- **A reserva:** a tabela ganha o campo `or=<nome>`. Se o primeiro modelo falta na pasta, entra o segundo, e o log diz uma vez `key N -> train_s not in the cache; using coach`. Uma pasta de antes deste item desenha os substitutos de hoje, e não caixas. É a única mudança em C: o leitor da tabela e `model_of`.
- **As linhas novas:**
  - `59 train_s or=coach`
  - `60 train_s or=barracks`
  - `61 train_flat or=flatbed`
  - `63` e `64 linerun_cab or=yankee`
  - `66 train_flat or=flatbed`
  - `55` e `65`: `linerun_box`, com `or=` o substituto de hoje.
  - `6`: fica como hoje (`securica`), sem linha nova.

  Cada linha leva no comentário o w/l contra o do GTA 2, como as outras.
- **Sem fator por eixo:** o dono não escolheu esticar o baú, então o fator só de comprimento (`long=<f>`) não entra em `g3c_fit`, e a escala continua uniforme em todas as linhas.

### No jogo

Nada muda no caminho do desenho:
- **o lugar e o tamanho:** cantos, direção, inclinação na rampa, encaixe pelo comprimento e chão pela caixa (o trem não tem rodas);
- **a sombra:** a sombra de bolha pela caixa;
- **a opção:** é a mesma "3D cars". Não há opção nova.

O trem não tem cor de pintura, então a cor do teto do sprite não muda nada nele.

## Fora do escopo

- **Trilhos e estações em 3D:** os `railtrax*`. O mapa é o do GTA 2.
- **Porta do vagão abrindo e pessoas sentadas no trem:** quem entra no trem segue a regra das pessoas, etapa 2, para veículo sem banco do GTA III.
- **Faróis e luzes do trem:** são da etapa da noite.
- **A ligação entre o cavalo e o reboque:** a barra, o engate e o reboque articulado como modelo só. As peças já chegam separadas.
- **O caminhão-baú, o guincho e o tanque:** o 7 (`mule`), o 58 (`bobcat`) e o 54 (`rhino`) não são cavalo nem reboque, e ficam como estão.
- **Os carros em cima do transportador:** são sprites próprios. Só se olha a altura deles (ver o construtor).
- **Física, colisão, IA, scripts:** não mudam, nem o GTA 1 e os Londons.

## Como saber que funcionou

Testes de unidade rodam a cada etapa. A bateria pesada roda **uma vez, no fim do item**:

- **Python (conversor), com malhas sintéticas:**
  - o corte de um triângulo por um plano, com UV e cor interpolados;
  - apagar uma caixa;
  - fechar uma fatia, com os pontos andando ou caindo;
  - achar o período de uma malha que se repete, e o caso sem período, que não escreve o derivado;
  - a peça que some inteira.
- **C:** `or=` lido e aplicado (sem `long=`, porque a escala é uniforme em todas as linhas). A tabela real lida sem erro, com todo nome na lista. A reserva entra quando o derivado falta.
- **Conversão real** do disco do dono numa pasta temporária, nunca em `build-macos/bin` antes da instalação. O resumo mostra vértices, triângulos, caixa e w/l de cada derivado.
- **Repetições:** caminhada, direção e uma rota que passa por trem e caminhão. Com "GTA III models" e "boxes", 0 ticks diferentes.
- **`leaks`:** igual com a opção ligada e desligada.
- **fps:** em wil, a 1080p, contra hoje. São poucos veículos, então não se espera mudança.
- **Capturas antes e depois, olhadas por quem fez:**
  - um trem parado na estação e outro numa curva e numa rampa;
  - o caminhão articulado de lado e de cima;
  - o transportador com carros;
  - uma pasta antiga, que tem que mostrar os substitutos de hoje.

  Nenhuma costura visível no vagão encurtado, nenhum buraco mostrando o lado de dentro de uma malha, e o trem não atravessa o teto de túnel nem de ponte.
- **Tudo compila,** GTA 1 incluído, e o `ctest` completo passa.

## Decisões minhas (aceitas pelo dono)

1. **Recortar, não esticar,** no trem e no cavalo. Só se tira geometria do disco, e a escala continua uniforme.
2. **Só se tiram vãos inteiros** do período medido. Assim a junta é igual dos dois lados, inclusive por dentro do vagão. Sem período, o derivado não sai e fica a reserva.
3. **O alvo do vagão é a escala do `coach` (0,175),** dentro da faixa de 25% do w/l. O trem fica no tamanho dos maiores veículos de rua e perto da escala das pessoas (0,1888).
4. **A locomotiva (60) é o mesmo vagão encurtado.** O GTA III não tem locomotiva, e o próprio GTA III usa o mesmo vagão na frente. O comentário da tabela diz "o mais próximo".
5. **O vagão plataforma (61) e o transportador (66) são o vagão encurtado sem o que fica acima do piso.** No disco é a única plataforma com o w/l certo em escala uniforme. O carrinho de bagagem (`trailer.dff`) também tem w/l 0,33, mas ficaria 2,7× maior que a escala dos carros e precisaria de giro de 90°. Fica como comparação por captura para o 66, não como escolha.
6. **O cavalo (63, 64) é o `linerun` sem baú,** e não o `barracks` ou o `flatbed` sem carroceria, porque o `linerun` é o caminhão de cara mais "semi" do disco. A troca é por linha de tabela, se a captura mostrar melhor.
7. **`or=` com o substituto de hoje em toda linha nova.** Uma pasta antiga nunca vira caixa.
8. **Nenhuma leitura nova da memória do jogo e nenhuma opção nova.** Tudo segue "3D cars".
9. **Decisão do dono:** as chaves 55 e 65 usam o baú do `linerun` em escala uniforme, e a chave 6 fica como hoje.

## O que fica para o construtor

- **Medir na etapa 0:** o período dos vãos, o piso do vagão, o limite e o chassi do `linerun`, e os eixos. Os números vão para a lista com a medida que os deu.
- **Cortar por caixa:** a parte de fora de uma caixa não é convexa. O corte é feito plano a plano, guardando o que fica fora de algum plano.
- **Ver se um trem chega ao estado de carcaça.** Se chegar, o ponto de fumaça cai na regra da caixa e sai um metrô fumegando. O documento diz o que se viu.
- **Ver a junta entre o cavalo e o reboque.** O sprite do reboque pode cobrir a traseira do cavalo. Se os modelos se atravessarem de forma visível, a captura registra isso como limite. Não há ajuste sem informação do jogo.
- **Ver a altura dos carros em cima do transportador** contra o piso do `train_flat`. Eles vêm de sprites próprios, então o registro é de limite, não de conserto.
- **Escolher os nomes finais** dos derivados e o formato da lista de derivados.
