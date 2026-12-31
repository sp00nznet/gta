# GTA 2 em 3D, modo C: controles e câmera do GTA III

Data: 11 de dezembro de 2026.

Estado: aprovado pelo dono em 2026-12-11 (todas as recomendações).

## Intenção

No 3D do GTA 2 (F9), a cidade, os carros, as pessoas e os objetos já se parecem com o GTA III. O jeito de jogar, não. Hoje:
- **A câmera** é uma câmera de perseguição fixa (`src/macos/gta2_view3d_cam.c`). Fica 4 blocos atrás e 1,5 acima do boneco, a uns 17° para baixo, e de carro 5 a 7 atrás e 2 acima. O campo de visão é de 60°. Ela sempre gira para ficar atrás do rumo do boneco, e o jogador não tem como mexer nela.
- **Os controles** são os do GTA 2, de "tanque": cima anda para a frente do boneco, esquerda e direita giram o boneco no lugar.

O dono quer que o 3D "pareça o GTA III" também nas mãos. Isso quer dizer:
- a câmera girada com o mouse ou o analógico direito;
- olhar para trás;
- trocar a distância da câmera;
- a pé, empurrar para um lado da tela e o boneco ir para lá.

A pesquisa está em `.superpowers/sdd/controls-research/controls.md`, com o endereço de cada leitura.

O ponto delicado é o último. Andar "para onde a câmera aponta" não existe no GTA 2. Fazer isso sem mexer na lógica pede uma tradução, a cada tick, do que o jogador quer para as teclas do próprio GTA 2. A seção "O que muda, exatamente" diz o que é mudado e por que continua sendo a lógica original.

## Objetivos

1. **A câmera do GTA III no 3D:**
   - **A pé:** uma câmera "de corda", que segue o boneco à distância e só gira quando ele se afasta dela. Ela não corre atrás do rumo.
   - **De carro:** atrás do carro, como hoje, mais olhar para a esquerda, para a direita e para trás enquanto a tecla está segurada.
   - **Girar a câmera** com o mouse e com o analógico direito. De carro, ela volta para trás sozinha.
   - **Centralizar** a câmera atrás do boneco com um botão.
   - **Trocar a distância** com um botão: perto, médio e longe.
2. **A pé, andar para o lado da tela.** As setas, o WASD e o analógico esquerdo dizem uma direção na tela. O boneco vira com o giro do próprio GTA 2 e anda para lá.
3. **De carro, nada a traduzir.** O carro do GTA III também é guiado em relação ao carro: virar, acelerar e frear. As teclas passam como hoje.
4. **Tudo numa opção nova, "3D controls"** (GTA III ou GTA 2). Com "GTA 2", o 3D fica exatamente como hoje.

## Restrições

As restrições do projeto, iguais às dos planos anteriores:
- "Priorizar exclusivamente macOS ARM64 e Apple Silicon."
- "Utilizar Metal como API gráfica nativa."
- "Não introduzir dependências desnecessárias."
- "Preservar a lógica original do jogo."
- "Não alterar física, colisões, scripts, missões, IA ou comportamento original inadvertidamente."
- "Não prejudicar GTA 1, GTA London 1969 ou GTA London 1961."
- "Isolar funcionalidades específicas do GTA 2 quando necessário."
- "Não mascarar problemas com stubs, hacks ou retornos artificiais."
- "Não considerar uma funcionalidade concluída apenas porque compilou."
- "Todos os efeitos devem ser opcionais."

Para este item valem três regras a mais:
- **Nenhuma escrita na memória do jogo.** O jogo só recebe teclas pelo mesmo caminho de um teclado (`hle_input_key`). Só teclas que o GTA 2 já usa, e nunca uma combinação que um teclado não faria.
- **O `screen.c` auditado não muda.** O que o host precisa dele já existe: o gancho de teclas, o movimento do mouse acumulado e o modo relativo.
- **Só no 3D.** Com F9 em 2D, os controles são os do GTA 2, sempre.

Também valem as regras de trabalho:
- Os testes do jogo rodam em silêncio (`GTA_AUDIO_MUTE=1`) e passam pelo slot da máquina.
- Os commits não levam atribuição de ferramenta.
- Os arquivos instalados do dono em `build-macos/bin` só são trocados na instalação final.

## O que se sabe

A marca H indica fato lido no código ou num log que já existe. M indica código mais raciocínio. L indica página da web ou memória, a conferir.

### Como a tecla chega ao jogo (H)

- **As teclas físicas.** O SDL entrega a tecla ao `screen.c` do win32hle.
  - Primeiro passa por `hle_screen_key_hook`. Se o host fica com a tecla, o jogo nunca a vê. É assim que F9 e F10 funcionam hoje (`gta_menu.c`).
  - Depois vira `WM_KEYDOWN`/`WM_KEYUP` por `hle_input_key`.
- **O controle (`gta_pad.c`)** vira essas mesmas teclas:
  - o analógico esquerdo vira duas teclas por eixo, liga em 12000 e desliga em 8000;
  - **o analógico direito não é lido**;
  - os gatilhos são Special 2 e Special 3.
- **O GTA 2 não tem entrada analógica.** ~~O `DirectInput8Create` é recusado de propósito, e o jogo usa o seu caminho Win32.~~ Corrigido pela etapa 0 (abaixo): o teclado chega pelo DirectInput do win32hle.
- **As 12 teclas viram bits.** O jogo guarda as 12 teclas configuradas (`sub_0044BF30`, código em `[0x5E8F5C + 4i]`). Quando uma tecla configurada chega, ele liga ou desliga o bit dela na máscara de `[0x5ECAC8+4]` (`sub_0045ED10`, `sub_0045ED30`).
- **A máscara chega ao jogador uma vez por tick** em `player+4`. `sub_004A4AE0` a abre nos bytes `player+0x78..+0x83`: frente, trás, esquerda, direita, ataque, carro, pulo/freio de mão, arma anterior, próxima arma e os três especiais.
  - É o que `gta2_replay.c` já grava como "actions".
  - O objeto `0x5ECAC8` é também o gravador de demos do próprio GTA 2. Isso confirma que toda a entrada do jogo é essa máscara.
- **As teclas de roteiro.** `GTA2_TICK_KEYS` põe teclas no topo de `sub_00445A20`, a cada tick, na thread do jogo, também por `hle_input_key`. Elas entram por baixo do gancho de teclas, que não as vê.

### O que as teclas fazem, medido (H, `work/fire/p4/ticks.log`)

- **A pé, esquerda e direita giram o boneco no lugar.** A posição não muda.
  - O giro sobe em 20, 40 e depois 48 unidades de Ang16 por tick: 5°, 10° e depois 12°.
  - Ele para no tick em que a tecla é solta, sem embalo.
  - Um quarto de volta leva 8 ticks. Meia-volta leva 16 ticks, uns 0,53 s.
- **Cima anda 1/16 de bloco por tick** no rumo, sem aceleração.
- **A tecla que entra no tick t age no tick t+1.** Ao soltar, o tick t ainda gira um passo.
- **De carro:** cima acelera, baixo freia e dá ré, esquerda e direita viram, espaço é o freio de mão. É guiado em relação ao carro, como no GTA III.

### O que a etapa 0 mostrou (H, 11 de dezembro de 2026, `work/c0/`, notas em `.superpowers/sdd/controls-research/stage0.md`)

- **O caminho real da tecla é o DirectInput.** O `DirectInput8Create` é respondido pelo `dinput.c` do win32hle (a recusa em `gta2_main.c` não está instalada). O teclado chega como códigos DIK: `sub_0044C0F0` lê **um** evento por chamada e o compara com as teclas configuradas de `ext` 0. A seta para cima é guardada como **0xC8 com ext 0**, nunca 0x48 com ext 1.
- **As teclas padrão**, iguais às guardadas: C8, D0, CB, CD, 1D, 1C, 39, 2C, 2D, 0F, 38, 36 (cima, baixo, esquerda, direita, Ctrl esquerdo, Enter, espaço, Z, X, Tab, Alt esquerdo, Shift direito).
- **A ordem dos bits:** a tecla i acende o bit i, nessa ordem, cada uma sozinha.
- **Duas teclas mudadas no mesmo tick chegam com um tick de diferença.** Cima e esquerda juntas no tick 100: cima aparece na linha 101, esquerda na 102. O jogo lê um evento de teclado por tick.
- **O mouse não chega ao jogo.** 252 itens de mouse, clique e roda nos ticks 50 a 400: 0 ticks diferentes em 830. A divisão de `gta2_replay_tick` também é neutra: 0 diferentes em 830 contra o replay-walk de uma build anterior.
- **Andar e virar:** o giro sobe 20, 40 e 48 também andando, e o passo continua 1/16 de bloco. O raio do arco é 0,30 bloco. Até virar 90° o boneco anda uns 0,58 bloco (corda de 0,50). O limite de 60° (240) para segurar "cima" fica: abaixo dele cada passo tem pelo menos metade do comprimento na direção desejada, e o desvio lateral é de no máximo 0,18 bloco.
- **A pausa é F6, não Esc.** F6 põe `[[0x5EB4FC]+0]` em 2 (escrito em 0x0045A6E6, de volta a 1 em 0x0045BA69) e o tick do mundo para. Esc abre a pergunta de sair com o mundo rodando, e a palavra fica 1.
- **Teclas fixas do jogo entre W A S D Q E R C Home e Caps Lock:** só C e Home, e só com `do_debug_keys` ligado no registro (`[0x5EAD87]`). As outras não são usadas pelo jogo.

### A câmera do jogo e a do 3D (H)

- **A câmera do jogo** (`player+0x14C`) decide o que o jogo desenha e cria. A do 3D só lê essa câmera e nunca a muda. Girar a câmera 3D não muda o jogo.
- **O que ela enxerga.** Ela vê o que cabe no retângulo alargado 4 vezes, centrado no jogador, até a neblina de 20 a 40 blocos.
- **Os modos 2 e 3** (morte, prisão e cenas) seguem a câmera auxiliar do jogo. Ficam como hoje.
- **A escala.** Um boneco do GTA III tem 0,34 bloco de altura. A câmera a pé de hoje fica a 12 alturas de boneco para trás, e o ponto de giro da colisão fica 1 bloco acima, três alturas de boneco. Uma câmera "perto" do GTA III precisa de um ponto de giro na altura da cabeça, uns 0,4 bloco.
- **O espelho.** Os testes `test_no_mirror` e `test_behind_every_ang16` vêm da correção da "câmera espelhada" (`5e1fa2a`). Eles valem para qualquer giro novo.

### O GTA III (L)

As fontes são a página "Controls for GTA III" do grandtheftwiki e a memória.
- **A pé:**
  - o analógico esquerdo anda em relação à câmera;
  - o analógico direito olha em volta;
  - o clique do direito olha para trás;
  - Black centraliza a câmera e White troca a câmera;
  - RT atira, LT mira, X pula, A corre e Y entra no carro.
- **De carro:**
  - o analógico esquerdo vira o carro, RT acelera e LT freia;
  - o direito olha para os lados, e o clique dele olha para trás;
  - B é o freio de mão.
- **No PC:** WASD, `C` ou Home troca a câmera, e Caps Lock ou o botão do meio olha para trás. De carro, Q e E olham para os lados.
- **A câmera a pé** é uma corda preguiçosa. Segurar "esquerda" faz o boneco andar num círculo largo em volta dela.

O dono tem o disco e é quem julga o "parece".

## Abordagens consideradas

1. **Câmera do GTA III e, a pé, tradução da direção em teclas do GTA 2 a cada tick (escolhida pelo dono).**
   - A câmera é só desenho.
   - A pé, o host lê a direção que o jogador pede, o giro da câmera e o rumo do boneco (só lendo). Daí escolhe quais das teclas do próprio GTA 2 segurar naquele tick: cima, esquerda ou direita.
   - De carro, as teclas passam como hoje.
   - É a que dá a sensação do GTA III. O preço:
     - o boneco vira na velocidade do GTA 2, meia-volta em meio segundo, mais devagar que no GTA III;
     - um tradutor com teste próprio;
     - uma prova a mais nas repetições, a de que o jogo só recebeu teclas comuns.
2. **Só a câmera do GTA III, com os controles de tanque do GTA 2.** (não escolhida)
   - Nenhuma tecla traduzida. A prova é a de sempre (0 ticks diferentes).
   - Com a câmera girada, "cima" anda para o lado da tela, e não para dentro dela. Para isso não confundir, a câmera a pé teria que voltar para trás do boneco sozinha. Fica meio GTA III.
   - É exatamente a etapa 1 da abordagem 1.
3. **Virar o boneco na hora para a direção pedida,** escrevendo o rumo na memória ou remendando o código do boneco no lift.
   - Daria o giro do GTA III.
   - Muda a lógica: a taxa de giro, a colisão ao girar e o que a IA e os scripts leem do rumo. Também quebra a regra de nunca escrever na memória. Descartada.

Decisão do dono: a 1. Ela é a única que entrega o "andar para o lado da tela" sem tocar no jogo, e a etapa 1 dela já entrega a 2.

## Como funciona (abordagem 1)

### Etapa 0: rodada de confirmação, só leitura

Uma rodada curta em wil, com teclas por tick e o log de ticks, sem nada novo no jogo:
- **A ordem dos bits 0x020 a 0x800.** Cada tecla é apertada uma vez, e o log mostra o byte que acende.
- **O mouse no jogo.** Mouse movido, clicado e com a roda girada durante o jogo, contra a mesma repetição sem mouse: 0 ticks diferentes. Se der diferença, o mouse não entra para a câmera, e o documento diz isso.
- **Andar e virar juntos.** Cima segurado com esquerda: quanto o boneco anda até completar 90°. Isso fixa o ângulo a partir do qual o tradutor segura "cima".
- **As teclas configuradas.** A rodada lê de `0x5E8F5C` as teclas que o jogo usa. O host nunca toma uma tecla que o jogo usa.

### Etapa 1: a câmera do GTA III (só desenho)

`v3d_cam` ganha um segundo jeito, escolhido pela opção. O de hoje fica intacto para "GTA 2".

- **A pé, a corda:**
  - o olho guarda a sua distância horizontal do boneco;
  - quando o boneco se afasta, o olho é puxado pela linha entre os dois, e quando o boneco chega perto, o olho recua até a distância;
  - o giro da câmera é a direção do olho ao boneco, e ela nunca corre atrás do rumo do boneco;
  - o ponto de giro e de colisão fica na cabeça do boneco, uns 0,4 bloco;
  - a altura do olho sai do ângulo para baixo, com 15° de partida, ajustado com imagem.
- **De carro:**
  - o giro corre atrás do rumo do carro, como hoje, com o mesmo atraso;
  - o giro que o jogador der volta a zero em 0,5 s depois de 1,5 s sem mexer;
  - olhar para a esquerda, para a direita ou para trás soma 90°, −90° ou 180° enquanto a tecla está segurada.
- **Girar a câmera:**
  - **o mouse:** com o modo C ativo, sempre (decisão do dono: não só com o botão direito apertado), o host pede o modo relativo (`hle_input_relative_hook(1)`). O cursor some, e o movimento acumulado (`hle_input_raw`) gira a câmera e muda o ângulo para baixo. O menu F10 solta o mouse como já solta hoje.
  - **o analógico direito:** é lido em `gta_pad.c`, com zona morta de 8000. O eixo X gira e o Y muda o ângulo para baixo.
  - **O ângulo para baixo** fica entre 0° e 60°. O olho nunca desce abaixo do ponto de giro, a regra de hoje.
- **As distâncias.** A pé: perto 1,2, médio 2 e longe 4 blocos, onde longe é a de hoje. De carro: 3, 5 a 7 (a de hoje, pela velocidade) e 9. Os números são de partida, ajustados com imagem.
  - Não há vista de cima: a vista de cima do GTA 2 é o próprio 2D, no F9.
- **As teclas da câmera.** O host só fica com elas quando o modo C está ativo e só se o jogo não usa a tecla. Isso é conferido na tabela de teclas do jogo, e um conflito vai para o log.

  | Ação | Teclado e mouse | Controle |
  |---|---|---|
  | girar | mouse | analógico direito |
  | olhar para trás | Caps Lock, botão do meio | clique do direito (R3) |
  | olhar para os lados (carro) | Q, E | analógico direito (gira e volta) |
  | centralizar | R | clique do esquerdo (L3) |
  | trocar distância | C, Home | Back/View |

- **Quando a câmera não recebe giro.** No modo 2 e 3, na pausa e quando o alvo pula 3 blocos ou mais (o "snap"), ela fica como hoje e zera o giro do jogador.

Esta etapa sozinha já é a abordagem 2. Com os controles de tanque, "cima" continua sendo a frente do boneco.

### Etapa 2: a pé, a direção da tela vira teclas do GTA 2

- **Quando o tradutor age.** Só quando todas estas condições valem no tick; fora delas, ele solta as suas teclas e o jogo recebe as teclas físicas como hoje:
  - a opção está em "GTA III" e o 3D foi desenhado;
  - o modo de controle `player+0x68` é 0;
  - o boneco do jogador existe e não está num carro (`[ped+0x16C] == 0`);
  - o relógio do mundo andou;
  - o menu está fechado.
- **A intenção:**
  - setas e WASD dão 8 direções na tela;
  - o analógico esquerdo dá o ângulo dele, ligado acima de 12000 e desligado abaixo de 8000, como as teclas de hoje;
  - o direcional dá 8 direções.

  Com o tradutor ativo, o gancho de teclas fica com as setas e o WASD, e `gta_pad.c` não manda as setas do analógico. Assim a mesma tecla nunca chega duas vezes.
- **No tick**, no mesmo gancho de `gta2_replay_tick`, na thread do jogo:
  1. Lê o rumo do boneco `a = [ped+0x168]+0x40`, só lendo, com leitura checada.
  2. Calcula o rumo pedido: o giro da câmera mais o ângulo da intenção, passado para Ang16 pelo inverso de `v3d_heading_of_ang16`. O erro `e` é a diferença, entre −720 e 720.
  3. **Gira com previsão de um tick.** O tradutor sabe há quantos ticks segura o giro, então sabe o passo que vem (20, 40 ou 48). Segura direita se `e < 0` e esquerda se `e > 0`. Solta quando o passo que ainda vai acontecer deixa o erro dentro de meio passo (24 unidades, 6°). Nunca segura as duas.
  4. **Anda.** Segura cima quando `|e|` está abaixo de 60° (240 unidades, o número final sai da etapa 0). Acima disso, só gira no lugar.
  5. **Nunca segura baixo.** Pedir "para a câmera" faz o boneco dar meia-volta, como no GTA III, em vez de andar de costas.
  6. **Intenção zero** solta as três teclas.
- **As outras teclas não mudam:** ataque, carro, pulo, armas e especiais.
- **Na troca de estado** (entrar no carro, F9, menu, opção desligada, perda de foco), o tradutor solta tudo o que segurou. Depois aperta as teclas físicas de movimento que estiverem seguradas, como teclas comuns. Nenhuma tecla fica presa.
- **O log.** `[3d] controls:` diz cada vez que o tradutor liga ou desliga. `GTA2_3D_CTRL_LOG=1` dá uma linha por tick com a intenção, o giro, `a`, o rumo pedido, `e` e as teclas.
- **Para os testes.** `GTA2_TICK_KEYS` aceita nomes de intenção (`mc-up`, `mc-left`, ... e as diagonais) e `host-camyaw=GRAUS`, que põe a câmera num giro dado. Assim a etapa é repetível por roteiro.

### Etapa 3: o controle

- **O analógico esquerdo vira intenção a pé**, pelo ângulo, e continua duas teclas por eixo de carro.
- **O analógico direito, R3, L3 e Back** fazem o que diz a tabela da etapa 1.
- **O resto dos botões fica no mapa do GTA 2 de hoje**, e não o mapa do Xbox do GTA III. Decisão do dono: botões do GTA 2 mais o analógico direito para a câmera.

### O que muda, exatamente, e por que ainda é a lógica original

**O que muda.** Com o tradutor ativo, a pé, a mão do jogador não escolhe mais cada tecla de movimento. Escolhe uma direção, e o host decide, uma vez por tick, quais das teclas cima, esquerda e direita o GTA 2 recebe. É a mesma espécie de coisa que `gta_pad.c` já faz ao transformar um analógico em setas, e que a tela de controles do próprio GTA 2 faz ao trocar uma tecla.

**O que não muda:**
- nenhum byte do jogo é escrito;
- o código do jogo é o mesmo;
- o giro, a velocidade, a colisão, a IA, os scripts e as missões são os do GTA 2;
- o jogo recebe as teclas pelo mesmo caminho de um teclado, no máximo uma troca por tecla por tick, e nunca esquerda com direita ou cima com baixo.

Toda sequência de teclas que o tradutor produz é uma que uma pessoa poderia ter digitado. O jogo não tem como saber a diferença.

**O que não é original, dito com franqueza:**
- **O jeito de jogar.** O boneco vira na velocidade do GTA 2 (meia-volta em 0,53 s), não anda de lado e dá meia-volta em vez de andar de costas.
- **As escolhas do tradutor dependem do giro da câmera,** que se move pelo tempo do desenho. A mesma mão pode dar teclas um pouco diferentes em duas partidas. O jogo continua determinístico, porque a entrada dele são as teclas. Mas uma partida no modo C se repete pelas teclas gravadas, não pelos movimentos da mão.

Por isso a prova (abaixo) é feita pelas teclas.

**A armadilha da volta.** Se a câmera corresse atrás do rumo, como hoje, segurar "esquerda" giraria a direção pedida junto com o boneco, e ele rodaria em círculo sem fim. Por isso, no modo C a câmera a pé é a corda, com giro próprio. Um teste de unidade fixa isso.

### Opção e honestidade

- **A opção.** É "3D controls" no F10, com "GTA III" e "GTA 2". No ini é `[game] controls3d=gta3|gta2`, e na linha de comando `--controls3d`. O padrão é "GTA 2". A opção é só do GTA 2.
- **Com "GTA 2",** nenhum código novo roda: a câmera de hoje e as teclas de hoje.
- **No modo de auditoria** (`GTA2_SCRIPTED_INPUT_ONLY=1`), as teclas físicas continuam fora. O tradutor só recebe intenções do roteiro.
- **O log de abertura** diz quais teclas o host tomou para a câmera e quais ficaram com o jogo por conflito.

## Fora do escopo

- **Mira automática** (R1 do GTA III). Escolher um alvo e virar o boneco para ele seria o host jogando pelo jogador. Não é lógica do GTA 2. O boneco atira para onde está virado, como no GTA 2.
- **Correr** (A do GTA III). O GTA 2 não tem tecla de correr.
- **Andar de lado.** O GTA 2 não tem.
- **Giro mais rápido que o do GTA 2.** Pediria a abordagem 3.
- **Primeira pessoa e mira de franco-atirador.**
- **Vista de cima no 3D.** O 2D já é ela.
- **Jogo em rede.** O tradutor só produz teclas, então deve funcionar, mas não é testado neste item.
- **O 2D, o GTA 1 e os Londons.**

## O que não pode acontecer (anti-objetivos)

- **Tecla presa.** Depois de qualquer troca (carro, F9, menu, foco, opção), nenhuma tecla que o tradutor segurou fica segurada.
- **Boneco rodando.** Com a intenção parada, o boneco para de girar em no máximo 2 ticks. Ele nunca alterna esquerda e direita no mesmo rumo.
- **Imagem espelhada ou olho na frente.** Em todo giro de órbita, a direita da tela é a direita do mundo. De carro, depois da volta, o olho fica atrás.
- **Câmera dentro da parede.** A câmera perto, numa viela, não atravessa parede, e o olho não fica abaixo do ponto de giro.
- **Tecla tomada do jogo.** Uma tecla que o jogador configurou no GTA 2 nunca é tomada pela câmera.
- **Mudar o jogo com a opção em "GTA 2".** As repetições dão 0 ticks diferentes.
- **Escrever na memória do jogo.**
- **Mouse preso no menu.** O F10 e as telas do jogo soltam o mouse.
- **Cair o fps.** A câmera e o tradutor são contas por quadro e por tick. A média em wil a 1080p não pode cair mais de 2% contra "GTA 2".

## Como saber que funcionou

Os testes rodam uma vez para o item inteiro, depois da última etapa, como nos outros planos. Cada etapa só tem os testes de unidade dela.

- **Testes de unidade em C puro:**
  - **Câmera:**
    - a corda: distância, puxar e recuar, e "esquerda segurada faz um círculo largo, não um giro no lugar";
    - o giro do jogador e a volta de carro;
    - olhar para trás e para os lados;
    - a pausa segura a câmera, e o "snap" zera o giro;
    - a colisão com o ponto de giro na cabeça;
    - `test_no_mirror` e o olho atrás repetidos com a órbita a cada 45°.
  - **Tradutor**, contra um modelo do giro medido (20, 40, 48 e um tick de atraso):
    - de todo rumo para todo rumo pedido, em passos de 5 unidades, chega ao erro de 6° no número de ticks esperado, sem trocar de lado depois de chegar;
    - nunca esquerda com direita e nunca baixo;
    - a regra dos 60° para andar;
    - a intenção zero solta tudo;
    - toda troca de estado solta tudo;
    - a conversão de direção para Ang16 é o inverso exato de `v3d_heading_of_ang16`.
  - **Teclas:** nenhuma tecla duplicada entre o físico, o controle e o tradutor.
- **Repetições.** O tradutor muda as teclas que o jogo recebe, então "0 ticks diferentes com a opção ligada e desligada" só vale onde ele não age. A prova é em três partes:
  1. **Onde ele não age.** `replay-walk` e `classic-driving` com `controls3d=gta3` contra `gta2`, com F9 apertado seis vezes: 0 ticks diferentes. As teclas de roteiro são cima, esquerda e assim por diante, comuns, e passam por baixo do tradutor. Isso prova que a câmera e o tradutor parado não tocam o jogo.
  2. **O mouse.** A repetição da etapa 0, com mouse e sem mouse: 0 ticks diferentes.
  3. **Onde ele age, a equivalência:**
     - uma caminhada em wil por intenções e giros de câmera de roteiro, no modo C, gravando as "actions" por tick;
     - um conversor (`tools/`) transforma as actions num roteiro `GTA2_TICK_KEYS` de teclas comuns, com o tick de atraso medido;
     - esse roteiro roda com o modo C desligado, e os dois logs de ticks têm que ser iguais: posição, rumo, dinheiro, actions e o `rand`, 0 ticks diferentes;
     - antes disso, uma prova de controle: uma sessão de teclas comuns passada pelo mesmo conversor também dá 0 diferentes.

     Isso mostra que tudo o que o jogo fez no modo C ele faria com aquelas teclas digitadas.
- **Capturas e vídeo curto, olhados por quem fez:**
  - a pé, empurrando para os quatro lados da tela com a câmera girada;
  - de carro, olhando para trás e para os lados;
  - a câmera perto numa viela de wil;
  - a troca de distância.
- **Jogar.** O dono joga com teclado e mouse e com controle. O "parece o GTA III" é dele.
- **Desempenho:** fps em wil a 1080p e 4K com `--fps 120`, "GTA III" contra "GTA 2". Três rodadas alternadas.
- **Memória:** `leaks` estável em 30 minutos com a opção alternada.
- **Build de tudo, GTA 1 incluído,** e o `ctest` completo antes de cada commit.

## Decisões minhas (aceitas pelo dono)

1. **A pé, câmera de corda, não de perseguição.** É o que o GTA III faz, e é o que evita o boneco rodando em círculo.
2. **De carro, a câmera volta para trás sozinha** 1,5 s depois do último giro. O carro do GTA III não tem órbita livre, só olhar para os lados. A volta junta as duas coisas.
3. **Nunca segurar baixo a pé.** Pedir "para a câmera" dá meia-volta, como no GTA III.
4. **"Cima" só com o erro abaixo de 60°.** Acima disso o boneco gira no lugar, para não andar em arco para dentro de um carro. O número final sai da etapa 0.
5. **O tradutor age no tick, na thread do jogo,** no mesmo ponto das teclas de roteiro, com previsão de um tick. Ele decide pelo estado que o jogo vai usar, não pelo quadro.
6. **As distâncias de partida:** a pé 1,2, 2 e 4 blocos; de carro 3, a de hoje e 9. O ângulo de partida é 15°. Tudo é ajustado com imagem.
7. **Sem vista de cima no ciclo de distâncias.** O 2D do F9 já é a vista de cima do GTA 2.
8. **As teclas da câmera:** Caps Lock e o botão do meio olham para trás, Q e E olham para os lados, R centraliza, e C e Home trocam a distância. No controle: R3, L3 e Back. O host só as toma se o jogo não as usa.
9. **O mouse só é preso enquanto o modo C está ativo no 3D,** e é solto no menu, no 2D e na pausa. Decisão do dono: enquanto o modo está ligado, o mouse controla a câmera sempre, com o cursor escondido.
10. **Sem mira automática nem correr.** Não existem no GTA 2, e fazê-las seria inventar jogo.
11. **A opção é uma só, "3D controls",** para a câmera e o tradutor. Decisão do dono: o boneco anda para onde a câmera aponta, pelo tradutor da etapa 2 (a etapa 1 sozinha, só a câmera, não foi a escolhida).

## O que fica para o construtor

- Fazer a rodada da etapa 0 e corrigir este documento com o que ela mostrar: a ordem dos bits, o mouse, o arco e as teclas configuradas.
- Ler a tabela de teclas do jogo (`0x5E8F5C`, `0x5E8F1C`) em tempo de execução para saber quais teclas físicas são "movimento" e quais o host pode tomar.
- Ligar o modo relativo do mouse pelo `hle_input_relative_hook` sem mudar o `screen.c`. Confirmar que o F10 solta o mouse.
- Ajustar com imagem as distâncias, o ângulo e a sensibilidade do mouse e do analógico. A sensibilidade e o inverter Y ficam no ini.
- Medir com o log do tradutor quantos ticks leva cada giro na cidade real e comparar com o modelo do teste.
- Escrever o conversor de "actions" para `GTA2_TICK_KEYS` e a prova de controle dele.
- Documentar em `docs/macos.md` a opção, as teclas e a prova.
