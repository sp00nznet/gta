# GTA 2 em 3D, modo B: setas e marcadores de missão do GTA III, com o radar junto

Data: 11 de dezembro de 2026.

Estado: aprovado pelo dono em 2026-12-11 (todas as recomendações).

O dono já pediu este item ao aprovar a etapa 3 dos objetos: "pode ser assim, com o radar junto".

## Intenção

No 3D do GTA 2, carros, pessoas, fogo, objetos de rua e sombras já usam os modelos do GTA III de Xbox do dono. As setas de missão ainda são o desenho caseiro da primeira versão (`src/macos/gta2_view3d_arrow.c`):
- **Alvo na tela:** uma pirâmide com haste quadrada, 48 vértices, cores chapadas, 1,2 bloco acima do alvo, balançando 0,1 bloco uma vez por segundo.
- **Alvo fora da tela:** um triângulo 2D na borda da tela, em espaço de recorte. A pesquisa de "o que ainda é 2D" conta esse triângulo como quase sempre visível (381 de 453 quadros em wil) e não coberto (`.superpowers/sdd/still-2d-research/inventory.md`, item 9).

A regra do dono é "nada fica 2D no 3D; adapte com as coisas do GTA III". O GTA III marca um alvo com três coisas:
- a seta `arrow.DFF` girando sobre ele;
- o cilindro translúcido `zonecylb` no chão de um lugar;
- o radar no canto da tela, com o alvo como ponto e, se longe, preso na borda.

O GTA 2 não tem radar nem cilindro. Tem só a seta, com cores diferentes.

A pesquisa está em `.superpowers/sdd/hud-research/hud.md`.

## Objetivos

1. **A seta do GTA III.** Sobre todo alvo na tela, `arrow.DFF` do disco do dono entra no lugar da pirâmide caseira. Ela tem:
   - as mesmas cores de hoje, tiradas dos próprios sprites da seta do jogo;
   - o mesmo fantasma atrás das paredes;
   - o mesmo balanço, mais um giro em torno da vertical.
2. **O cilindro do GTA III.** Embaixo de um alvo que é um lugar (não um carro, uma pessoa ou um objeto), `zonecylb` fica em pé no chão do mapa, na cor da seta, translúcido como no GTA III.
3. **O radar do GTA III.** Um disco no canto da tela, com as texturas de `hud.txd`:
   - **O fundo:** o mapa do GTA 2, feito dos dados do próprio GTA 2 (ver "O mapa do radar"), girando com a câmera;
   - **O centro:** `radar_centre`, apontando para onde o jogador olha;
   - **O norte:** `radar_north`, na borda;
   - **Os pontos:** um ponto por seta mostrada, na cor da seta. Um alvo fora do alcance fica preso na borda.
4. **Nada de triângulo na borda.** Com o radar ligado, o triângulo 2D da borda da tela não é mais desenhado: o radar mostra o alvo, como no GTA III. Com o radar desligado, o triângulo fica como hoje.
5. **As opções.** Duas, no F10 e no ini, só do GTA 2 e só no 3D:
   - "3D markers": `marks3d=gta3|simple`. "simple" é a seta caseira de hoje, sem cilindro.
   - "Radar": `radar=gta3|off`.

## Restrições

As do dono, iguais às dos planos anteriores:
- "Priorizar exclusivamente macOS ARM64 e Apple Silicon." Metal como API gráfica. Nenhuma dependência nova.
- "Preservar a lógica original do jogo." Só desenho: nenhuma escrita na memória do jogo. Com as opções ligadas ou desligadas, as repetições dão 0 ticks diferentes.
- "Não prejudicar GTA 1, GTA London 1969 ou GTA London 1961." Nada aqui roda fora do GTA 2.
- "Não distribuir executáveis, assets ou outros arquivos proprietários do jogo." Tudo sai do disco do dono para uma pasta local, como nos outros conversores.
- "Todos os efeitos devem ser opcionais."
- "Não mascarar problemas com stubs, hacks ou retornos artificiais." Quando a pasta falta ou um tipo de alvo é desconhecido, o desenho volta ao de hoje e o log diz por quê.
- "Não aplicar técnicas de renderização 3D que dependam de informações inexistentes no motor original sem antes definir uma implementação tecnicamente correta." Isto pesa no radar: o GTA 2 não tem mapa de radar, nem ícones de lojas, nem classificação dos alvos por tipo de missão. O documento diz de onde vem cada coisa desenhada.

E as regras de trabalho: testes em silêncio (`GTA_AUDIO_MUTE=1`) pelo slot da máquina; commits sem atribuição de ferramenta; os arquivos instalados em `build-macos/bin` só mudam na instalação final.

## O que se sabe

Marcas: H = lido no código, nos dados ou no disco; M = inferido; U = não verificado.

### As setas do jogo (H)

- **Onde.** O gerente do HUD fica em `[0x672F40]`. Tem 17 setas em `+0x1F18`, de 0x7C bytes cada.
- **Campos de cada seta:**
  - dois alvos, em `+0x30` e `+0x54`, e o ativo em `[a+0x78]`;
  - a cor em `+0x20`: 1 amarelo, 2 vermelho, 3 verde, 4 missão, 5 piscando;
  - o quadro do sprite em `+0x24`;
  - o byte de visível em `+0x2D`.
- **Campos de cada alvo:**
  - o tipo em `+0x10` (0 = vazio);
  - a posição em `+0x14/+0x18/+0x1C`, em Q14 e em blocos, escrita a cada tick por `sub_004C7CF0`.
- **O que o 3D já faz:** `draw_arrows` em `gta2_view3d.m` lê tudo isso a cada quadro, sem escrever nada.
  - As cores vêm dos texels dos sprites da seta que o jogo desenha (`v3d_arrow_colour`).
  - Os triângulos 2D da seta são tirados da imagem só quando o 3D desenhou aquela seta no quadro (`g_arrow_drawn`, `arrow_tri`).
  - Quando o jogo esconde o HUD (`[0x5EAD64]`), não há seta.
- **O que a seta não diz.** Não há campo de "telefone", "missão", "matança" ou "entrega". O único "tipo" que o desenho vê é a cor. Pelos logs: as três primeiras setas do nível são as das gangues (cor 4, alvo de tipo 5), e os telefones usam 1 a 3.

### A tabela dos tipos de alvo (H no código; U em qual número é qual)

`sub_004C7CF0` confere `tipo <= 6` e salta por uma tabela de 7 endereços em `0x4C7E24`. O código traduzido lê essa tabela da memória do jogo (`MEM32(eax * 4 + 0x4C7E24)`, `src/recomp/gen_gta2/recomp_0021.c`), então ela está lá em tempo de execução. Os destinos que a tradução conhece são cinco:

| Destino | O que lê | Classe (M) |
|---|---|---|
| `0x4C7D0A` | `[t+0xC]` por `sub_00461DB0`, depois `[+0x2C4]` | jogador ou pessoa |
| `0x4C7D60` | `[t+0]` por `sub_00433B40`, a posição dele mesmo | pessoa ou sprite (U) |
| `0x4C7DA2` | `[t+4]` por `sub_004215B0`, depois o sprite do carro `[+0x50]` | carro |
| `0x4C7DC1` | `[t+8]` por `sub_004828B0`, depois o sprite do objeto | objeto |
| `0x4C7DF9` | nada: guarda as coordenadas | lugar |

- **Qual número vai para qual destino:** não está decodificado. A leitura do `gta2.exe` feita na pesquisa não imprimiu nada.
- **Logs do repositório:** só os tipos 4 e 5 aparecem, em 683 linhas.
- **O tipo 5 é posto por `sub_004C7CC0`,** que guarda a posição e escreve 5. Ela é chamada pelo script da seta de missão (`0x4CA657`, em `sub_004CA610`). Então o tipo 5 é muito provavelmente um lugar (M).

### O disco do GTA III (H, medido)

- **`models/Generic/arrow.DFF`:**
  - 138 vértices e 52 triângulos;
  - sem UV, sem prelight, sem textura;
  - um material branco, que o GTA III pinta por cor de material;
  - eixo longo em Z, cerca de 1,11 unidade.
- **`models/Generic/zonecylb.DFF`:**
  - 40 vértices e 20 triângulos;
  - material branco com alfa 76, textura `zonewhite64`;
  - raio de cerca de 0,5 unidade, altura de 0 a 1,67.
- **`zonewhite64`** é BC3 64×64 e fica em `models/particle.txd`, não em `hud.txd`.
- **`models/hud.txd`:**
  - `radardisc` (BC3 64×64), `radar_centre`, `radar_north` e `radar_copcar` (BC3 16×16);
  - 17 ícones BC1 16×16: rostos dos chefes, `radar_save`, `radar_spray`, `radar_bomb`, `radar_weapon`;
  - ícones de arma e miras.
- **`radar00.txd`..`radar63.txd`** em `models/gta3.img`: 64 ladrilhos BC1 128×128, numa grade 8×8. São Liberty City.
- **O que o disco não tem:** as regras do radar (giro, alcance, forma dos pontos, ponto preso na borda), a escala do cilindro, o giro e o pulso da seta. Tudo isso está no código do GTA III, não no disco. O que este documento diz sobre elas é lembrança do GTA III (M) e é escolha de desenho, marcada como tal.

### O HUD do GTA 2 e o filtro de HUD (H)

- **A correção.** A pesquisa achou que o "HUD size" e o "HUD filter" do F10 (`docs/macos.md`, seção do GTA 1, `--hud`, `--hud-filter`) teriam de conviver com o radar. Isso não vale: esse caminho é só do GTA 1.
  - Ele fica em `src/macos/gta1_present.m` (`hud_scale`) e em `main.c`.
  - Ele reconhece o HUD pela diferença entre o quadro e a cidade.
  - Ele não roda no GTA 2.
- **O HUD do GTA 2** é desenhado pelo próprio jogo, por cima do passe 3D. O tamanho e o lugar dele mudam por dois caminhos, em `src/macos/gta2_widescreen.c`:
  - `--ui-scale` (0,5 a 1,5), que multiplica a escala do HUD (`cam+0xA8`) e leva cada parte para a borda real;
  - `--widescreen`, que ancora as partes nas bordas reais.
- **A tabela de âncoras** (`k_anchor`) diz o lado de cada parte, não a altura:
  - na esquerda, a arma, a munição e o pager;
  - na direita, os corações, as vidas, o dinheiro e o multiplicador;
  - no centro, o nível de procurado e as mensagens.
- **Como o radar convive com isso:**
  - **O lugar.** O radar é desenhado no fim do passe 3D, em espaço de tela, como o triângulo da borda hoje. O HUD do jogo vem depois e fica por cima dele: uma mensagem do jogo nunca é coberta pelo radar.
  - **O tamanho.** O radar segue `gta2_ui_scale_get()` e as bordas reais da tela, como o HUD com `--widescreen`.
  - **Os efeitos de imagem.** Por ser desenhado no passe 3D, os efeitos de imagem (preset, bloom, SMAA, LUT) passam por cima dele, como passam hoje pelo triângulo da borda. O HUD do jogo continua fora deles.

### O que o 3D já tem para o mapa (H)

- **O mapa inteiro.** O 3D tem o mapa do jogo, 256×256 colunas (`v3d_dmap_from_guest`), e monta a malha de toda a cidade em pedaços de 16×16. São todos os `NCHUNK`, refeitos quando o hash de um pedaço muda.
- **O que cada face guarda:** o ladrilho, a luz e o tipo de chão do bloco (0 ar, 1 estrada, 2 calçada, 3 campo).
- **As texturas:** o atlas de ladrilhos do estilo, `g_atlas`.
- **A câmera:** `g_cam.yaw` e a posição do jogador, `g_cam.tgt`.
- **O que o jogo considera a tela:** o retângulo de vista da câmera de render, `+0x78..+0x84`, escrito por `sub_0041E7A0`. Ele cresce com o zoom do jogo (`+0xA4`), que sobe com a velocidade.

## Abordagens consideradas

O cilindro e a seta são iguais nas três abordagens. O que muda é o radar, e o ponto difícil é **de onde vem o mapa do radar**. Os ladrilhos de radar do GTA III são de Liberty City e não servem.

1. **Marcadores só, sem radar.** (não escolhida)
   - É a etapa pequena e segura: um conversor, a seta e o cilindro.
   - Não atende o "com o radar junto" do dono.
   - O triângulo 2D da borda continua.
2. **Marcadores e radar com o mapa visto de cima feito do próprio GTA 2 (escolhida pelo dono).**
   - O fundo do radar é a cidade do GTA 2 vista de cima. A malha que o 3D já tem é desenhada uma vez por mapa, com câmera ortográfica, numa textura.
   - É, ao pé da letra, a imagem que o GTA 2 mostra de cima, com os seus ladrilhos, só que pequena. Nada é inventado: nem cor, nem regra de classe.
   - A moldura, o centro, o norte e os pontos são do GTA III.
   - O mapa tem a cara do GTA 2, mais detalhado e mais colorido que o do GTA III.
3. **Marcadores e radar com o mapa em cores do GTA III por classe de chão.** (não escolhida)
   - Cada coluna ganha uma cor chapada pela classe do bloco de cima: estrada, calçada, campo ou prédio.
   - As cores são medidas nos ladrilhos `radarNN` do disco (as cores dominantes de estrada, quarteirão, parque e água em Liberty City).
   - Fica com a cara do GTA III.
   - Exige duas regras que o GTA 2 não dá:
     - **"Prédio".** O telhado do GTA 2 é em geral calçada. Seria preciso uma regra de altura, por exemplo "a tampa mais alta está 2 ou mais blocos acima da rua vizinha". Isso é inferência.
     - **"Água".** Não há tipo de chão água. A água é ladrilho, e o construtor teria de achar quais ladrilhos são água em cada estilo.
   - A ligação cor do GTA III → classe é escolhida a olho.

Descartada também: **portar o minimapa do projeto de referência** (GTA 2 Recompiled, citado em `docs/gta2-remaster-audit.md`). O código dele não está neste repositório. O estado e a licença do minimapa não foram verificados. E ele não diz mais sobre o mapa do que o 3D já lê.

**Decisão do dono: a 2.** Ela cumpre o pedido do radar sem inventar dado nenhum. A 3 não foi escolhida; se um dia for pedida, pode vir como um terceiro valor da opção (`radar=gta3-colours`), usando a mesma moldura e os mesmos pontos.

## Como funciona (abordagem 2)

São seis etapas, cada uma testável sozinha. A etapa 0 vem antes de tudo. As etapas 1 a 3 são os marcadores e não dependem do radar. As etapas 4 e 5 são o radar.

### Etapa 0: a classe de cada tipo de alvo, lida do jogo

Nenhum número de tipo fica escrito no código.
- **A leitura.** A cada nível, o 3D lê os 7 endereços da tabela em `0x4C7E24`, na memória do jogo, só leitura. Cada endereço é comparado com os cinco destinos conhecidos da tabela acima e vira uma classe: pessoa, carro, objeto, lugar.
- **Endereço desconhecido.** A classe fica "desconhecida", e um alvo dessa classe ganha a seta mas não o cilindro. O log diz uma vez qual tipo e qual endereço.
- **O log de abertura** imprime a tabela inteira (`tipo 4 → 0x4C7D0A, pessoa`). É assim que o documento ganha os nomes dos tipos sem palpite.
- **Um teste de unidade** confere a classificação a partir de uma tabela de números.

Por que ler a tabela em vez de decodificá-la uma vez e escrever no código:
- custa 7 leituras por nível;
- vale para qualquer `gta2.exe` que a tradução aceite;
- e, se um dia um tipo apontar para outro lugar, o cilindro simplesmente não aparece, em vez de aparecer debaixo de um carro.

#### Resultado da etapa 0 (11 de dezembro de 2026)

A tabela lida do jogo em wil (`[3d] marks: target types: ...`), a mesma em todas as rodadas:

| Tipo | Destino | Classe |
|---|---|---|
| 0 (vazio) | `0x4C7E1D` | desconhecida (fora dos cinco; o tipo 0 é o alvo vazio e nunca é classificado) |
| 1 | `0x4C7DF9` | lugar |
| 2 | `0x4C7D60` | pessoa ou sprite |
| 3 | `0x4C7DA2` | carro |
| 4 | `0x4C7DC1` | objeto |
| 5 | `0x4C7DF9` | lugar |
| 6 | `0x4C7D0A` | pessoa |

- **O tipo 4 não é pessoa nem carro: é objeto.** Em jogo, os alvos de tipo 4 são os das setas dos telefones (cores 1 a 3), parados nas células dos orelhões, aos pares nos telefones duplos.
- **O tipo 5 é lugar,** como se supunha: são as três setas das gangues (cor 4).
- Nenhuma missão foi aceita na rodada; ver o audit.

### Etapa 1: o conversor (`gta3-marks`)

- **O script.** `tools/gta3_xbox_marks.py convert <iso> build-macos/bin/gta3-marks` é o quarto conversor. Usa o pacote `tools/gta3_xbox` sem leitor novo e o mesmo escritor atômico dos outros três: uma pasta própria, `index.txt` com o hash do disco e `textures.bin` no formato de hoje.
- **O que entra:**
  - os modelos `arrow` e `zonecylb`;
  - de `particle.txd`, a textura `zonewhite64`;
  - de `hud.txd`, as texturas `radardisc`, `radar_centre` e `radar_north`.
- **Normais.** A seta não tem normais nem prelight. O conversor calcula a normal de cada face a partir da geometria, para a seta ter o sombreado por face que a caseira tem hoje. Isso é conta sobre o modelo, não dado inventado.
- **Nada vai para o repositório.**
- **Testes:**
  - em Python, com um disco de mentira;
  - a conversão real do disco do dono numa pasta temporária, nunca em `build-macos/bin` antes da instalação.

### Etapa 2: a seta `arrow.DFF`

- **Substituição.** Em `draw_arrows`, para um alvo na tela, o modelo entra onde hoje entra `v3d_arrow_3d`. A posição, a cor (`v3d_arrow_colour`), o fantasma atrás das paredes e a regra de tirar os triângulos 2D (`g_arrow_drawn`) não mudam.
- **Forma.**
  - A ponta fica para baixo, a `V3D_ARROW_LIFT` do alvo.
  - O balanço é o de hoje.
  - O giro em torno da vertical é de uma volta a cada 2 segundos, pelo relógio da tela (`g_game_t`). É só desenho.
- **Tamanho.** A seta tem o comprimento da caseira (0,9 bloco), não a escala do mundo. Na escala das pessoas (0,1888 bloco por unidade) ela teria 0,2 bloco e sumiria. Ela é um sinal, não um objeto da rua. O `max(1, d/20)` de hoje continua.
- **Cor.** A cor do material é a da seta, a mesma regra do GTA III de pintar o material branco. A cabeça e a haste da caseira tinham duas cores, a da cabeça vinda da sobreposição das cores 1 a 3. `arrow.DFF` tem um material só. O construtor confere com imagem se a cabeça é separável pelos vértices. Se não for, a seta inteira leva a cor da cabeça, que é a que o jogo pinta por cima.
- **Falha.** Se a pasta falta, ou o modelo falta, ou o buffer falha, fica a seta caseira, com uma linha no log. A caseira é o valor "simple" da opção, não um remendo: está pronta e testada.

### Etapa 3: o cilindro `zonecylb`

- **Quando.** Um alvo na tela cuja classe (etapa 0) é "lugar" ganha o cilindro. Pessoa, carro, objeto e "desconhecido" não ganham.
- **Onde.** O pé fica no chão do mapa embaixo do alvo (`v3d_ground_z`). A seta continua por cima.
- **Tamanho.** A escala é uniforme, sem esticar: raio de 0,5 bloco, uma célula do mapa. Com isso a altura é a do modelo, 1,67 bloco. O construtor confere com captura. Se ficar alto demais, a escala uniforme desce até a altura de um andar. Isso é escolha de desenho (ver "Decisões").
- **Cor e alfa.** A cor é a da seta. O alfa é o do material (76/255) vezes a textura `zonewhite64`.
- **Desenho.** O cilindro vai na passada translúcida, com teste de profundidade e sem gravar profundidade, depois do opaco, com as duas faces.
- **Seta que pisca.** Na cor 5, o cilindro pisca junto, pela mesma fase.

### Etapa 4: o mapa do radar

**De onde vem o mapa.** É a malha da cidade que o 3D já tem, vista de cima. Não há mapa de radar no GTA 2. Os 64 ladrilhos de radar do GTA III são Liberty City.

- **O desenho.** Uma vez por mapa (pela chave `g_dmap_key`), todos os pedaços da malha são desenhados numa textura de 2048×2048 com mipmaps:
  - câmera ortográfica olhando reto para baixo, 8 pixels por bloco;
  - teste de profundidade, de modo que a tampa mais alta de cada coluna ganha;
  - sem neblina e sem o tom da cena: o mapa não escurece à noite, como o do GTA III;
  - com a luz de cada tampa, como a malha guarda.
- **As paredes.** Ficam de lado para a câmera e não aparecem.
- **Os ladrilhos animados** ficam no quadro do momento do desenho.
- **Quando um pedaço muda** (o hash muda, como numa porta de garagem), só aquele quadrado de 128×128 pixels é redesenhado.
- **Os objetos de rua.** Com "3D objects" em GTA III, os ladrilhos de poste trocados por modelos não estão na malha. O radar fica sem eles. É uma célula por poste, e o GTA III também não mostra postes no radar.
- **Fora do mapa:** preto opaco, pela cor de borda do amostrador.
- **Custo.** A textura ocupa cerca de 21 MB com os mipmaps. É feita uma vez por nível e solta na troca de nível.
- **Falha.** Se a textura ou o desenho falham, o radar não aparece e o triângulo da borda volta. O log diz.

### Etapa 5: o radar na tela

- **Onde.** No canto de baixo à esquerda, como no GTA III, e só se o HUD do GTA 2 não desenhar ali (ver "O que fica para o construtor").
  - O diâmetro é 20% da altura da tela vezes `--ui-scale`.
  - Fica preso à borda real da tela, também com `--widescreen`.
- **Quando.** Só quando o jogo mostra o HUD (`[0x5EAD64]` zero) e o 3D está ligado.
- **O fundo.** É um leque de 64 triângulos com a textura do mapa.
  - As coordenadas de textura de cada vértice são calculadas na CPU, pelo giro e pelo alcance.
  - O pipeline de sprites de hoje basta: não há shader novo.
  - Por cima vai a moldura `radardisc`. O GTA III usa essa imagem de 64×64 como um quarto do disco, espelhado quatro vezes (M); o construtor confirma olhando a imagem.
- **O giro.** O alto do radar é para onde a câmera olha (`g_cam.yaw`), como no GTA III.
- **O alcance.** O raio do disco é 1,5 vez a meia-largura do retângulo de vista do jogo (`cam+0x78..+0x84`). Assim o radar mostra um pouco além da tela e abre junto com o zoom do jogo quando o carro corre. O número vem do motor, não de uma escala escolhida.
- **O centro.** `radar_centre`, girado pela direção do jogador em relação ao alto do radar. A direção vem do sprite: a pessoa a pé ou o carro em que ela está.
- **O norte.** `radar_north` na borda, na direção de −y do mapa.
- **Os pontos.** Um ponto por seta que `draw_arrows` mostraria, na cor que `v3d_arrow_colour` dá; a cor 5 pisca igual.
  - A forma é um quadrado pequeno com borda escura.
  - O ponto vira triângulo para cima ou para baixo quando o alvo está mais de 1 bloco acima ou abaixo do jogador, como o GTA III faz (M).
  - Um alvo além do alcance fica preso na borda do disco.
- **E o triângulo da borda.** Com o radar desenhado no quadro, a seta de um alvo fora da tela não ganha mais o triângulo da borda. O ponto no radar é o desenho dela, e os triângulos 2D do jogo para essa seta saem, como hoje. Se o radar não foi desenhado no quadro, o triângulo da borda volta para aquela seta.
- **A ordem.** O radar é desenhado no fim do passe 3D, depois das setas, sem profundidade. O HUD do jogo vem por cima.

### Opções e honestidade

- **As opções.** "3D markers" (`marks3d=gta3|simple`) e "Radar" (`radar=gta3|off`) ficam no F10, no ini e na ferramenta de auditoria (`--marks3d`, `--radar`).
  - Com "simple" e "off", o 3D fica exatamente como hoje.
  - As duas são do GTA 2 e só agem com o 3D ligado.
- **O log de abertura** diz a pasta, os modelos, as texturas e a tabela de tipos lida.
- **O log a cada 5 segundos**, no padrão de `arrows_report`, conta:
  - setas como modelo e como caseira;
  - cilindros;
  - pontos no radar e pontos presos na borda;
  - triângulos da borda que sobraram e por quê.

## Fora do escopo

- **Ícones de lugar no radar:** salvar, pintura de carro, bombas, armas, e os rostos dos chefes. O GTA 2 tem lugares assim, mas o 3D não os lê hoje, e eles não estão na seta. Desenhá-los exigiria decodificar as zonas e os objetos de script. Fica para um plano próprio, se o dono quiser.
- **Pontos de trânsito e de polícia** (`radar_copcar`). O GTA 2 não marca ninguém. Mostrar a polícia no radar seria informação nova na tela, que ajuda a jogar. Fica fora, salvo pedido do dono.
- **Marcador por tipo de missão** (telefone, matança, entrega). A seta não guarda esse tipo. Só a cor é usada.
- **Mapa de distrito ou mapa de tela cheia.**
- **O radar no 2D, sem o 3D.** A regra do dono é sobre o 3D.
- **Os ícones de arma, o pager e as miras de `hud.txd`.** São o HUD do jogo, que continua o do GTA 2. Trocá-los seria outro item.
- **A abordagem 3** (cores do GTA III por classe), salvo escolha do dono.
- **O GTA 1, os Londons e o filtro de HUD do GTA 1.** Nada muda.
- **Qualquer mudança na lógica do jogo.**

## O que não pode acontecer (anti-objetivos)

- **Cilindro debaixo de carro ou de pessoa.** Só a classe "lugar", lida da tabela do jogo, ganha cilindro.
- **Seta ou ponto duplicado.** Uma seta nunca aparece como modelo e como triângulo 2D ao mesmo tempo. Um alvo nunca tem triângulo da borda e ponto no radar ao mesmo tempo.
- **Seta escondida sem nada no lugar.** Os triângulos 2D do jogo só saem quando o 3D desenhou a seta, o cilindro ou o ponto de fato.
- **Radar cobrindo o HUD do jogo.** O HUD do jogo é desenhado depois. O construtor ainda confere que o radar não fica embaixo de uma parte do HUD, nem com `--ui-scale 1.5`, nem com `--widescreen`.
- **Mapa errado.** O radar só mostra o mapa do nível carregado. Na troca de nível, a textura velha sai antes de o radar voltar.
- **Mudar o jogo.** 0 ticks diferentes nas repetições, com as opções ligadas e desligadas.
- **Vazar memória.** `leaks` estável em 30 minutos com troca de cidade e as opções alternadas.
- **Cair o fps.** Média em wil a 1080p e 4K com `--fps 120` dentro do ruído contra as opções desligadas. O mapa é feito uma vez por nível. Um quadro custa no máximo 17 setas (duas vezes, pelo fantasma), alguns cilindros e cerca de 200 vértices de radar.

## Como saber que funcionou

Os testes rodam uma vez para o item inteiro, depois da última etapa, como nos outros planos. Cada etapa só tem os testes de unidade dela.

- **Testes de unidade em C puro:**
  - a classe de cada tipo a partir da tabela, incluindo o endereço desconhecido;
  - a posição e o giro da seta;
  - o pé e a escala do cilindro;
  - do mundo para o radar: o giro, o alcance, o ponto preso na borda e as formas de altura;
  - as coordenadas de textura do leque;
  - o quadrado da textura a redesenhar quando um pedaço muda;
  - a regra "triângulo da borda ou ponto, nunca os dois".
- **Conversor:**
  - testes em Python com disco de mentira;
  - a conversão real do disco do dono numa pasta temporária.
- **Capturas antes e depois, olhadas por quem fez:**
  - em wil, uma seta de missão sobre um lugar, com cilindro;
  - uma seta sobre um carro, sem cilindro;
  - as setas verdes, vermelhas e amarelas dos telefones;
  - as setas das gangues;
  - a cor 5 piscando;
  - o radar a 1080p e a 4K, com `--widescreen` e com `--ui-scale 1.5`, com uma mensagem do pager na tela;
  - o radar com o carro correndo, para ver o alcance abrir;
  - o mapa do radar salvo em PNG ao lado da vista de cima do jogo no mesmo ponto.
- **Repetições:** caminhada e direção, com `marks3d` e `radar` ligados e desligados. 0 ticks diferentes.
- **Desempenho:** fps em wil, ste e bil, a 1080p e 4K com `--fps 120`, ligado contra desligado. Três rodadas alternadas por opção.
- **Memória:** `leaks` estável em 30 minutos com troca de cidade e as opções alternadas.
- **Build de tudo, GTA 1 incluído,** e o `ctest` completo antes de cada commit.

## Decisões minhas (aceitas pelo dono)

1. **O mapa do radar é a malha do GTA 2 vista de cima** (abordagem 2). É a única fonte que não inventa nada. Decisão do dono: é a cidade do GTA 2 vista de cima, e não as cores do GTA III por tipo de chão.
2. **A classe do alvo vem da tabela do jogo, lida a cada nível,** e não de números escritos no código. Tipo desconhecido ganha seta sem cilindro.
3. **O cilindro marca todo alvo de classe "lugar",** incluindo as três setas das gangues. O jogo mostra essas setas sempre. Decisão do dono: o cilindro marca também as setas de gangue, sem exclusão.
4. **A seta tem o tamanho da caseira, não a escala do mundo.** É um sinal.
5. **O cilindro tem uma célula de largura, sem esticar,** e o construtor ajusta a escala uniforme com captura.
6. **A seta gira uma volta a cada 2 s,** e o cilindro não pulsa. O pulso do GTA III está no código dele, não no disco; um giro simples basta para ler como GTA III.
7. **O radar gira com a câmera e fica no canto de baixo à esquerda,** como no GTA III, com 20% da altura da tela. Decisão do dono: esse canto, como no GTA III.
8. **O alcance do radar sai do retângulo de vista do jogo** (1,5 vez), e abre com a velocidade como a câmera do GTA 2.
9. **Pontos em forma de quadrado, com triângulo para cima ou para baixo por altura.** É o comportamento lembrado do GTA III (M). Se o dono preferir, ficam só quadrados.
10. **Com o radar ligado, o triângulo da borda some.** O radar é o equivalente do GTA III.
11. **O mapa não escurece à noite.**
12. **Duas opções separadas,** marcadores e radar. Quem quiser só a seta nova não é obrigado a ter o radar.
13. **O radar entra no passe 3D** e recebe os efeitos de imagem como o triângulo da borda recebe hoje. Tirá-lo dos efeitos exigiria um passe depois do presenter, que o HUD do GTA 2 não tem.

## O que fica para o construtor

- **Imprimir a tabela de `0x4C7E24`** numa rodada com o log ligado e escrever no documento qual tipo é qual. Confirmar com uma missão que o tipo 4 dos logs é pessoa ou carro.
- **Achar o eixo da ponta de `arrow.DFF`** e se os frames trazem giro. A pesquisa deixou isso aberto.
- **Ver se a cabeça da seta é separável** para levar a cor da sobreposição.
- **Olhar `radardisc`, `radar_centre` e `radar_north` em imagem:** se a moldura é um quarto espelhado, onde fica a ponta do centro, e se o alfa de `radardisc` é o furo do mapa.
- **Medir onde o HUD do GTA 2 desenha em altura,** com capturas em wil a 1080p. Por exemplo: pager com mensagem, procurado, respeito das gangues, a arma. Se o canto de baixo à esquerda tiver HUD, levar ao dono com captura antes de mudar o canto.
- **Confirmar o significado de `cam+0x78..+0x84`** (meia-largura em blocos ou em Q14) a partir de `sub_0041E7A0` e do comentário de `gta2_widescreen.c`.
- **Desenhar a textura do mapa reaproveitando os buffers dos pedaços,** sem montar de novo. Decidir entre um passe por nível e um por pedaço mudado.
- **Usar um buffer de vértices reaproveitado para as setas e o radar.** O `draw_arrows` de hoje cria um `MTLBuffer` por quadro (`newBufferWithBytes`), e os planos pedem sem alocação por quadro.
