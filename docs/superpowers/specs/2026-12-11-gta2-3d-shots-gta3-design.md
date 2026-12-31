# GTA 2 em 3D, modo B: tiros, sangue e faíscas, lança-chamas e arma elétrica no estilo do GTA III

Data: 11 de dezembro de 2026.

Estado: aprovado pelo dono em 2026-12-11 (todas as recomendações).

## Intenção

O 3D do GTA 2 já desenha carros, pessoas, fogo, fumaça, explosões, objetos de rua e sombras com o que sai do disco de Xbox do GTA III do dono:
- `2026-12-10-gta2-3d-fire-wrecks-gta3-design.md` (fogo, fumaça e explosões);
- `2026-12-11-gta2-3d-peds2-gta3-design.md` (pessoas, etapa 2, com a arma na mão na parte C);
- `2026-12-11-gta2-3d-props-gta3-design.md` e `2026-12-11-gta2-3d-shadows-gta3-design.md`.

O que o jogador mais vê numa partida de GTA 2 ainda é 2D: o tiro. Cada partícula de arma é um sprite de tipo 8 que o 3D põe em pé de frente para a câmera, com a direção perdida:
- a bala vira um cisco vertical de 6×16 pixels;
- os pontinhos de impacto viram poeira;
- o jato do lança-chamas vira uma fila de gotas laranja chapadas, em pé (`work/fire/flame3/tick01070.png`);
- a arma elétrica vira 16 cartões roxos por tick.

O dono disse: "nada fica 2D na vista 3D; adapte com o que o GTA III tem". A pesquisa está em `.superpowers/sdd/fx2-research/fx2.md`, com o endereço de cada leitura.

## Objetivos

1. **Lança-chamas:** cada partícula do jato do GTA 2 vira uma chama do GTA III, somando luz, no lugar, no tamanho e na idade que o jogo dá.
2. **Arma elétrica:** cada pedaço do raio do GTA 2 vira uma fita de luz deitada ao longo da direção do próprio pedaço, com texturas do GTA III (o disco não tem raio; ver "O que o disco não tem").
3. **Bala:** a bala do GTA 2 vira um traço de luz (tracer) ao longo da direção dela, não um cisco.
4. **Faíscas de impacto:** os pontinhos que o GTA 2 solta onde a bala acaba viram faíscas do GTA III, esticadas ao longo do próprio movimento.
5. **Clarão do tiro:** um clarão do GTA III (`gunflash1..4`) por tiro, no cano da arma 3D da parte C das pessoas. Depende da abordagem escolhida.
6. **Sangue:** só depois que a etapa 0 mostrar o que o GTA 2 desenha (hoje ninguém viu sangue num log). O que se faz em cada caso está na etapa 5.
7. **A opção:** tudo segue "3D effects" (`fx3d=gta3|sprites`). Com "sprites", ou sem as texturas na pasta, fica exatamente como hoje.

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

E as regras de trabalho:
- Só desenho: a memória do jogo é lida, nunca escrita. O replay dá 0 ticks diferentes com a opção ligada e desligada.
- **Nunca o `rand` do jogo.** Todo valor "aleatório" do desenho (qual dos quatro clarões, um pequeno giro) sai de um hash do endereço do sprite e do tick, como o `hash01` que o fogo já usa em `gta2_view3d_fx.m`.
- Conjuntos fixos, sem alocar por quadro e sem vazar (`leaks` estável).
- Testes em silêncio (`GTA_AUDIO_MUTE=1`), pelo slot da máquina; os arquivos do dono em `build-macos/bin` só são trocados na instalação final.

## O que não pode acontecer (anti-objetivos)

- **Ler partícula como objeto.** O `+8` de um sprite de tipo 8 nunca é lido como objeto.
- **Trocar a partícula errada.** O ponto ambiente `0x10` (cerca de 84 por segundo, em todo log) e as faíscas do fogo `0x03..0x11` ficam do GTA 2. Os intervalos novos são exatos, tirados do log, sem margem.
- **Efeito sem fonte.** Nada aparece onde o GTA 2 não tem um tiro, um impacto, um jato ou uma morte. Cada efeito novo nasce de algo que o jogo desenhou ou de um estado que o jogo guarda.
- **Clarão duplicado.** Se a etapa 0 mostrar que o quadro de tiro do sprite da pessoa do GTA 2 já tem clarão, a pessoa que continua sprite não ganha um segundo.
- **Sangue que brilha.** Nada que deve escurecer (sangue, fumaça do impacto) é somado à luz.
- **Cair o fps.** A arma elétrica solta 16 sprites por tick e a escopeta várias balas de uma vez: o teto é o dos 120 fps em 1080p, como nos planos anteriores.
- **Arquivos do jogo no git.** Nenhum.

## O que se sabe

H = lido no código, num log ou no disco. M = código mais imagem, ou raciocínio. L = lembrança do GTA III ou do re3, a conferir.

### As partículas de arma do GTA 2 (seção 1 da pesquisa)

Todas são sprites de tipo 8, quadro = BASE + deslocamento, com BASE = `MEM16(MEM32(0x665B40)+0x8CA4)` (305 nas três cidades, H). O 3D já guarda o deslocamento (`fx_rel`, `gta2_view3d.m:2643`).

| O quê | Deslocamento | Vida e tamanho | Certeza |
|---|---|---|---|
| jato do lança-chamas | `0x49..0x58` (`0x49` só no tick em que nasce) | 12 ticks, de 0,245 a 0,545 bloco; imagens de 4×32 a 16×28 | H, `work/fire/flame3` |
| arma elétrica | `0xAF..0xBE` | 4 ticks, cerca de 0,27 bloco; um por tick de disparo, ângulo ao acaso pelo próprio jogo | H, `work/fire/flame2` |
| bala | `0xC5` ao nascer, `0xC6..0xC8` vistos | 3 ticks, de 0,13 a 0,32 bloco | H, `work/fire/flame1` |
| pontinhos de impacto | `0x7F..0x82` | 6 ticks, 4×4 pixels, cerca de 6 por bala | H que vêm com o tiro; M que são do impacto |
| sangue | `0xC0..0xC5` | nunca visto | L, e choca com a bala: `0xC5` é o quadro da bala ao nascer (H) |
| clarão do tiro | nenhum | | L: o GTA 2 não tem partícula de clarão |

> **Correção (11 de dezembro de 2026, depois da etapa 0).** Duas linhas desta tabela estavam erradas. O rastreio
> `GTA2_3D_CHECK=shots` (achados 1, 2, 6 e 8 em `.superpowers/sdd/fx2-research/shots-findings.md`, conferidos na revisão
> `.superpowers/sdd/2026-12-11-gta2-3d-shots-gta3/task-1-review.md`) mostrou:
> - **`0xC6..0xC8` não é a bala:** é o **clarão do tiro do GTA 2**. Fica parado 3 ticks, a 0,304 bloco na frente de quem
>   atira, um por tiro. O `0xC5` nunca é desenhado.
> - **O GTA 2 tem, sim, partícula de clarão:** é essa mesma.
> - **A bala em voo é um objeto de código** (sprite de tipo 4) de tipo 254 (metralhadoras) ou 265 (pistolas). Anda 0,1875
>   bloco por tick e nasce no tick do clarão. A pistola dupla solta duas balas por clarão.
> - **O sangue `0xC0..0xC5` nunca aparece:** caso (c).
>
> As decisões deste documento não mudam. O que muda nas etapas 2 e 4 está em "Resultado da etapa 0", logo abaixo, e no
> plano revisto: o traço segue o objeto da bala, e o clarão do GTA III toma o lugar da partícula `c6..c8`, um por
> partícula, nunca um por bala.

- **A direção já existe.** O sprite tem o ângulo em `+0x00` e os cantos `corner[4][3]`, girados por ele. Hoje `fx_take` só guarda o comprimento das bordas (`gta2_view3d.m:1440-1441`) e joga a direção fora. Qual borda é o eixo longo da imagem é M, a confirmar na etapa 0.
- **A mesma partícula de um tick para o outro** é o mesmo endereço de sprite (o rastreio do fogo já conta por endereço, `gta2_view3d.m:2653`). Isso dá o movimento de uma partícula sem ler nada novo. Que o endereço não troca no meio da vida é M.
- **O que o 3D não lê:** quem atirou, quando uma pessoa é atingida, e o estado de recarga. A parte 0a das pessoas (`peds2`) nomeia os estados de queda e o número da arma.

### No disco do GTA III (`models/particle.txd`, 155 texturas, H)

- **Tiro:** `gunflash1..4` 32×32 BC1; `streek` 64×64 BC1; `white` 16×16 BC1; `coronastar` 128 BC1; `bullethitsmoke` 64×64 BC3; `gunshell` 32×32 BC3.
- **Sangue:** `blood` 16×16 BC1; `bloodsplat2` 64×64 BC3; `bloodpool_64` 64×64 BC3.
- **Fogo:** `flame01..45` 64×64 BC1. A pasta já guarda `flame01, 05, 09, 13, 17, 21` no papel `flame` (`tools/gta3_xbox_cars.py:96`), usado pela pessoa em chamas.
- BC1 aqui é sem alfa: o preto só some se a textura **somar** luz. BC3 tem alfa.

### O que o disco não tem

- **Não há textura de faísca.** Não existe `spark` no `particle.txd`. O GTA III desenha faíscas com `white` e `streek` somando luz (L). Usar `streek` e `white` é o que o próprio GTA III faz, então é honesto.
- **Não há raio.** O GTA III não tem arma elétrica nem textura de raio. Qualquer raio feito com o disco é uma **escolha de desenho**, não uma cópia, e o documento diz isso. A escolha honesta:
  - a forma é a do GTA 2: cada fita fica onde e para onde o pedaço do GTA 2 está, e os 16 pedaços por tick já formam o zigue-zague do jogo;
  - a luz é do GTA III: `streek` com um ponto de `coronastar`, somando luz;
  - a cor é a do GTA 2: a cor média do quadro do raio, medida uma vez na imagem que o jogo carregou (o atlas), e escrita no log. Nenhuma cor é inventada.

### O limite dos papéis da pasta (H)

- A pasta dos carros guarda as texturas de efeito em papéis fixos: `G3C_FX_ROLES` 4 e `G3C_MAX_FX_TEX` 8 (`gta2_cars3d.h:19-20`). Crescer isso muda o formato e a versão da pasta.
- As sombras já mostraram outro caminho: `shad_car` e `shad_ped` entram no `textures.bin` **pelo nome, sem linha de índice**, e o lado C as acha pelo nome ao abrir (`gta2_view3d_cars.m:217-218`). O formato não mudou.

## Resultado da etapa 0 (11 de dezembro de 2026)

O rastreio `GTA2_3D_CHECK=shots` rodou em wil (parede, pessoas, atropelamento, lança-chamas e arma elétrica). Os achados,
com cada log citado, estão em `.superpowers/sdd/fx2-research/shots-findings.md` (evidência em `work/shots/`, não
versionada). Muda o que a tabela acima supunha:

- **`0xC5..0xC8` não é a bala: é o clarão do tiro do GTA 2.** Não se move: fica 3 ticks (`c6`, `c7`, `c8`; o `c5` nunca é
  desenhado), a 0,304 bloco na frente de quem atira, no ângulo dele; um por tiro, inclusive na escopeta. Imagens 6×16,
  6×16 e 16×16 (um risco laranja e depois um estouro amarelo, no atlas). Intervalo exato: **`0xC6..0xC8`**.
- **A bala em voo é um objeto de código (sprite de tipo 4), não uma partícula:** tipo 254 na metralhadora (e na com
  silenciador), 265 na pistola (e na dupla), imagem 2×3, 0,1875 bloco por tick em linha reta, nascendo a 0,309 ou 0,435
  bloco na frente de quem atira. Os balins da escopeta não foram vistos.
- **Faíscas: `0x7F..0x82`**, 6 ticks, 6 por bala (24 por tiro de escopeta), nascem onde a bala acabou (mediana 0,06 bloco) e
  se movem. Também nascem quando um carro raspa: são as faíscas do GTA 2 em geral.
- **Eixo:** a borda do canto 0 ao canto 3 é sempre o lado longo da imagem e aponta no ângulo do sprite (clarão, jato,
  raio e bala).
- **Endereço:** uma partícula guarda o endereço a vida toda; o endereço é reusado logo e entre tipos (clarão, faísca e
  bala dividem o mesmo conjunto de sprites); quando reusado, recomeça no deslocamento de nascimento do novo tipo.
- **Quem atirou:** nenhuma palavra do sprite nem do objeto da bala guarda a pessoa. A regra de proximidade deu ao
  jogador 100% dos tiros dele (só o jogador atirou nas rodadas), acima dos 90%: sem parada.
- **Clarão no sprite da pessoa:** os quadros de tiro da pessoa não têm clarão (`G3SH_SPRITE_FLASH` = 0); o clarão do GTA 2
  é a partícula `c6..c8`. O clarão do GTA III deve tomar o lugar dela, não somar outro.
- **BASE** 305 em wil, ste e bil (os logs do fogo já diziam).
- **Sangue: caso (c).** Pessoas mortas a tiro e atropeladas, nenhuma partícula fora das conhecidas, e as capturas
  mostram o corpo sem poça. O GTA 2 não desenha sangue; pela decisão 2 do dono, não entra sangue.

Consequência para as etapas 2 e 4: o traço da bala precisa do objeto de tipo 4 (a etapa 2 lia o lugar errado), e o
clarão é a troca da partícula `c6..c8`, não um efeito novo por bala. O plano é revisto antes das tarefas 3 a 7.

## Abordagens consideradas

1. **Só trocar a pele das partículas do GTA 2.** (não escolhida) Cada sprite de arma reconhecido vira um quadro do GTA III no lugar dele: chama, fita, traço, faísca. Nada nasce que o GTA 2 não desenhou.
   - Prós: a menor mudança; o tempo e o lugar são os do jogo; impossível inventar efeito.
   - Contras: sem clarão do tiro (o GTA 2 não tem), sem fumacinha no impacto, sangue só se o GTA 2 tiver partícula de sangue. O tiro fica "textura do GTA III sobre o movimento do GTA 2".
2. **Trocar a pele mais poucos extras presos a um acontecimento do jogo (escolhida pelo dono).** A 1, mais:
   - um clarão por tiro, quando aparece uma bala nova (o endereço que o 3D ainda não viu), no cano da arma 3D da pessoa que atirou;
   - uma fumacinha `bullethitsmoke` por impacto, no primeiro pontinho de cada grupo;
   - o sangue que a etapa 0 permitir (ver a etapa 5).

   Cada extra tem uma fonte no jogo, como o fogo do motor do plano do fogo, que nasce do estágio do carro. Nenhum extra tem física própria: não há gravidade nem velocidade inventadas.
   - Prós: perto do GTA III onde mais se vê (o clarão), sem quebrar a regra de "efeito sem fonte".
   - Contras: um pequeno conjunto fixo de efeitos de desenho; precisa da parte C das pessoas para o cano; a ligação "bala → quem atirou" é uma regra de proximidade, contada no log.
3. **O sistema de partículas do GTA III inteiro.** (não escolhida) Rajadas de faíscas com velocidade ao acaso e gravidade, cápsulas (`gunshell`) voando, jato de sangue a cada pessoa atingida, poça crescendo.
   - Prós: o mais parecido com o GTA III.
   - Contras: inventa movimento que o GTA 2 não tem; "pessoa atingida" não é lido hoje e não tem endereço achado; é a que mais arrisca "efeito sem fonte" e o fps. Só faria sentido depois de uma pesquisa nova sobre o acerto.

Decisão do dono: a 2. A 1 é a 2 sem a etapa 4.

## Como funciona (abordagem 2)

### Etapa 0: o rastreio e o conversor, em paralelo

Mexem em arquivos diferentes, então correm juntas, como a parte 0 das pessoas.

**0a. Rastreio no jogo** (só leitura, `GTA2_3D_CHECK=shots`, ao lado do `fire` que já existe). Antes de rodar, o construtor lê o log da rodada 0a das pessoas, que já soca e atira com cada arma e é atropelada: o que estiver lá não roda de novo.

O roteiro, em wil, com as teclas da `work/fire/fire.sh` (`x` troca de arma, `ctrl` ataca) e `GODOFGTA`:
- atirar com pistola, metralhadora e escopeta numa parede e numa pessoa;
- atropelar uma pessoa;
- o lança-chamas e a arma elétrica numa pessoa.

O log registra, por sprite de tipo 8 fora dos intervalos já conhecidos:
- endereço, deslocamento, tamanho da imagem, posição, ângulo e os quatro cantos, a cada tick da vida;
- a pessoa mais perto, com o estado dela (os campos da rodada 0a das pessoas).

Perguntas que a rodada fecha:
- **Sangue:** existe partícula de sangue? Em que deslocamentos (sem pegar o `0xC5` da bala)? Ou o sangue está no próprio quadro de pessoa morta do GTA 2 (a poça desenhada no sprite)? Ou o GTA 2 não desenha sangue?
- **Impacto:** os `0x7F..0x82` nascem onde a bala acabou? Movem-se?
- **Eixo:** qual borda dos cantos é o eixo longo da imagem, em bala, jato e raio.
- **Endereço:** uma partícula guarda o mesmo endereço a vida toda? Quando o endereço é reusado, o deslocamento volta ao do nascimento?
- **Clarão no sprite:** o quadro de tiro da pessoa do GTA 2 tem clarão desenhado? É olhado no atlas, com imagem.
- **Quem atirou:** a bala guarda o atirador em algum campo? Se não, vale a regra de proximidade da etapa 4.

A rodada também confirma que a BASE é 305 nas três cidades.

**0b. Conversor** (`tools/gta3_xbox_cars.py`, Python e testes de Python). Uma lista nova, `SHOT_TEXTURES`, entra no `textures.bin` **pelo nome**, sem linha de índice, como as sombras:
- `gunflash1..4`, `streek`, `white`, `coronastar`;
- `bullethitsmoke`, `bloodsplat2`, `bloodpool_64`.

O formato e a versão da pasta não mudam. Os papéis fixos não crescem. O resumo do conversor diz quais nomes achou e quais faltaram.

### Os dois modos de mistura

- **Soma de luz** (`SRCALPHA, ONE`, o pipeline do fogo que já existe): para toda textura BC1. O preto soma zero e some; a transparência da fita é a cor do vértice.
- **Translúcido** (`SRCALPHA, INVSRCALPHA`, o da fumaça): para o que escurece, sempre BC3 com alfa (`bullethitsmoke`, `bloodsplat2`, `bloodpool_64`).
- **Regra:** textura BC1 só entra em soma de luz. Por isso o `blood` (BC1) não é usado: somado, o sangue brilharia. Um teste do conversor confere o formato de cada nome contra o modo da tabela.

### As formas de quadro

O desenho de efeitos hoje só faz quadros de frente para a câmera. Entram duas formas novas, em C puro e com teste:
- **Fita:** um quadro ao longo de um eixo do mundo (de A a B), com a largura virada para a câmera em volta desse eixo. Serve para o traço da bala, as faíscas e o raio.
- **Decalque no chão:** um quadro deitado, com os quatro cantos na altura do chão do mapa (a função das sombras, `v3d_ground_z`), logo acima dele. Serve para a poça de sangue, se a etapa 5 a permitir.

`v3d_fx_sprite_t` ganha o eixo do sprite (a borda longa dos cantos, normalizada), calculado em `fx_take`. Nenhuma leitura nova do jogo.

### O rastreio por endereço

- Uma tabela fixa (por exemplo 1024 entradas, como a do fogo) guarda, por endereço de sprite de arma, a última posição e o tick.
- Ela dá:
  - o movimento de um tick (a direção da faísca e o comprimento do traço);
  - o "nasceu agora" (endereço novo, ou deslocamento de volta ao do nascimento).
- É esvaziada quando a fase ou a vista recomeçam (`reset`), como o conjunto do fogo do motor.
- A 120 fps o desenho interpola a posição do sprite entre ticks. A fita usa a posição interpolada e o movimento do último tick, então não pisca.

### Etapa 1: lança-chamas e arma elétrica

Os dados já estão inteiros nos logs (H), por isso vêm primeiro.

- **Lança-chamas** (`0x49..0x58`):
  - um quadro de frente para a câmera, como o GTA III faz com as chamas, somando luz;
  - a textura sai do papel `flame` que a pasta já tem, pela idade (o deslocamento dentro do intervalo). Por isso o lança-chamas funciona até com a pasta atual, sem converter de novo;
  - o tamanho é o dos cantos do GTA 2 (de 0,245 a 0,545 bloco), com o crescimento e o desbotamento do fogo;
  - a bola de fogo no fim do jato já é do intervalo de explosão e já é desenhada pelo plano do fogo.
- **Arma elétrica** (`0xAF..0xBE`):
  - cada sprite vira uma fita de `streek` ao longo do próprio eixo, do comprimento dos cantos, somando luz, na cor média do quadro do GTA 2;
  - um ponto pequeno de `coronastar` no meio de cada fita, mais fraco;
  - a idade (4 ticks) apaga a fita.
- **Sem as texturas novas na pasta:** o lança-chamas funciona, a arma elétrica fica o sprite de hoje, e o log diz uma vez "convert again for GTA III shots".

### Etapa 2: bala e faíscas

- **Bala** (os deslocamentos que a etapa 0 confirmar, hoje `0xC5..0xC8`): uma fita de `streek` somando luz, do ponto do tick anterior até o ponto atual da bala. No tick em que nasce, sem ponto anterior, o comprimento é o da própria imagem. Largura fina, fixa, escolhida a olho (de 0,03 a 0,06 bloco).
- **Faíscas** (`0x7F..0x82`, se a etapa 0 confirmar que são do impacto): cada pontinho vira uma fita curta de `white`/`streek` esticada ao longo do movimento do último tick, somando luz. O pontinho parado vira um ponto de `white`. O movimento é o do GTA 2: nenhuma gravidade é acrescentada.

### Etapa 3: fumacinha do impacto (da abordagem 2)

- Quando nasce o primeiro pontinho de impacto de uma bala (o grupo é: pontinhos novos no mesmo tick a menos de 0,25 bloco um do outro), nasce uma `bullethitsmoke` translúcida no ponto, de cerca de 0,5 s, crescendo e sumindo.
- Ela vive num conjunto fixo novo, no padrão do `g3fx_pool_t` (`gta2_fx3d.h`), com o tempo do jogo: para quando o jogo pausa.

### Etapa 4: clarão do tiro (da abordagem 2), junto com a parte C das pessoas

A parte C das pessoas é dona da arma na mão e da animação de tiro. Este item é dono do clarão, como a parte C já escreveu no seu "Fora do escopo". O combinado:

- **O que a parte C expõe:** uma função de leitura, por exemplo `gta2_view3d_peds_muzzle(ped, pos, dir)`, que devolve 1 quando a pessoa foi desenhada neste quadro com a arma do GTA III na mão, com a ponta do cano no mundo e a direção dele.
  - A ponta do cano vem do disco: o deslocamento do tiro por arma em `data/weapon.dat` (L, a conferir; a parte C já lê esse arquivo para as animações) ou, se não houver, a frente da caixa do modelo da arma ao longo do eixo dela (H).
  - O conversor de armas guarda esse ponto. Se a parte C já estiver fechada, é uma linha nova no papel `weapon` da pasta dos carros.
- **Quando:** uma bala nova (endereço novo) é um tiro. Na escopeta, várias balas no mesmo tick perto da mesma pessoa dão um clarão só.
- **De quem:** se a etapa 0 achar o atirador na bala, é ele. Se não, é a pessoa desenhada com arma mais perto da primeira posição da bala, a menos de 0,75 bloco e atrás dela na direção da bala. Os tiros sem dono achado são contados no log.
- **Onde:**
  - pessoa 3D com arma na mão: no cano;
  - pessoa que é sprite, ou tiro sem dono (carro armado): na primeira posição da bala, que é onde o GTA 2 a põe ao sair da arma (M). Se a etapa 0 mostrar clarão no quadro de tiro do sprite, a pessoa sprite não ganha clarão.
- **Como:** um de `gunflash1..4` pelo hash (endereço, tick), de frente para a câmera, somando luz, por um tick do jogo (1/30 s).
- **Sem a parte C ainda:** o clarão sai na primeira posição da bala para todos. Quando a parte C chegar, passa para o cano sem mudar o resto.
- Lança-chamas e arma elétrica não têm clarão (L: o GTA III também não dá `gunflash` ao lança-chamas).

### Etapa 5: sangue, decidida pela etapa 0

Um dos três casos, escrito no documento quando a etapa 0 terminar:
- **(a) O GTA 2 tem partícula de sangue:** cada uma vira uma `bloodsplat2` translúcida, de frente para a câmera, escura, no lugar e no tamanho do GTA 2, pela idade. Os intervalos entram na tabela, sem o `0xC5` da bala.
- **(b) A poça está no quadro de pessoa morta do GTA 2:** quando a pessoa morta é desenhada como modelo (parte B das pessoas), o sprite some e a poça sumiria junto. Então entra uma `bloodpool_64` deitada no chão embaixo do corpo, crescendo até o tamanho da poça do sprite, enquanto o GTA 2 mostra o corpo. A fonte é o próprio estado "morto" do jogo.
- **(c) O GTA 2 não desenha sangue:** não entra sangue, e o documento diz isso. Decisão do dono: sem sangue do GTA III nesse caso, porque sangue sem fonte seria inventado.

### Opção e honestidade

- **A opção** é "3D effects" (`fx3d`), a mesma do fogo e das sombras. Com "sprites", nada do que está acima roda.
- **O log de abertura** diz, uma vez, quais texturas de tiro a pasta tem e a cor medida do raio.
- **A linha de 5 s** do efeito ganha: jatos, raios, balas, faíscas, clarões (com e sem cano), fumacinhas, sangue, e os tiros sem dono achado.

## Fora do escopo

- **A arma na mão e a animação de tiro:** parte C das pessoas.
- **A pessoa eletrocutada e a pessoa caindo:** parte B das pessoas.
- **O foguete em voo e o rastro dele** (`0xA3..0xAE`): ficam para o item do míssil (`missile` mais `smokeII`), na pesquisa do que ainda é 2D, seção 5.
- **O jato d'água** (`0x6F..0x7E`), nunca visto: fica para o item da água.
- **Destroços** (`0x59..0x5F`), nunca vistos.
- **Cápsulas voando** (`gunshell`): precisam de movimento inventado (gravidade, quique). Só com a abordagem 3.
- **Faíscas de carro raspando** e qualquer faísca que a etapa 0 não achar no GTA 2.
- **Furos de bala e manchas nas paredes, sangue no pneu** (`particleskidblood`): o primeiro o GTA 2 não tem; o segundo fica para as marcas de pneu.
- **A luz do clarão e do fogo iluminando a rua:** parte da noite.
- Qualquer mudança na lógica, física, colisão, IA ou missões, no GTA 1 e nos Londons.

## Como saber que funcionou

Por etapa, só testes que não rodam o jogo. O jogo roda uma vez para o item inteiro, no fim, numa rodada só.

**Testes de unidade** (C puro, `ctest`):
- a classificação: os intervalos novos exatos; `0x10`, `0x03..0x11`, `0x61..0x6E` e os do fogo continuam como estão;
- a fita: os quatro cantos ao longo de um eixo, virados para a câmera, inclusive com o eixo apontando para a câmera;
- o decalque no chão, se a etapa 5 o usar (as funções das sombras);
- o rastreio por endereço: mesma partícula, partícula nova, endereço reusado, `reset`;
- o grupo de impacto e o clarão único da escopeta;
- a escolha do dono do tiro pela regra de proximidade;
- o hash: o mesmo endereço e tick dão sempre o mesmo clarão;
- o conjunto fixo de fumacinhas: não passa do limite nem vaza.

**Conversor** (Python): disco de mentira com os nomes presentes e ausentes; o formato de cada nome contra o modo de mistura; a conversão real do disco do dono numa pasta temporária, nunca em `build-macos/bin` antes da instalação.

**A rodada do item**, uma vez, com o roteiro da etapa 0:
- capturas antes e depois com `--3d`, olhadas por quem fez: o jato do lança-chamas, o raio, uma rajada de metralhadora numa parede, um tiro de pistola de perto (com o clarão no cano), e o sangue, se houver;
- replay com "3D effects" ligado e desligado: 0 ticks diferentes;
- `leaks` igual com e sem;
- fps em wil a 1080p e 4K com `--fps 120`, três rodadas alternadas "GTA III" contra "sprites", com a arma elétrica disparando sem parar;
- build de tudo, GTA 1 incluído, e o `ctest` completo antes de cada commit.

## Decisões minhas (aceitas pelo dono)

1. **A etapa 0 vem antes de tudo,** e a parte de sangue só é desenhada depois dela. O sangue nunca apareceu num log; desenhar sem saber seria inventar.
2. **As texturas novas entram pelo nome, como as sombras,** sem papel novo e sem versão nova da pasta. Pasta velha: o lança-chamas funciona (papel `flame`), o resto fica sprite, e o log pede para converter de novo uma vez.
3. **BC1 só soma luz; o que escurece é BC3.** Por isso `blood` (BC1) fica de fora e o sangue usa `bloodsplat2` e `bloodpool_64`.
4. **O raio é uma escolha de desenho, dita como tal:** a forma do GTA 2, as texturas do GTA III (`streek` e `coronastar`) e a cor medida do quadro do GTA 2.
5. **Nenhuma física inventada.** Faíscas, balas e jatos se movem como o GTA 2 os move. Gravidade e cápsulas só com a abordagem 3.
6. **O clarão dura um tick do jogo** e escolhe uma das quatro texturas pelo hash do endereço e do tick, nunca pelo `rand` do jogo.
7. **O clarão sai na primeira posição da bala até a parte C chegar,** e depois no cano. Assim a etapa 4 não espera a parte C para ser útil.
8. **A ordem das etapas:** 0, depois 1 (lança-chamas e raio, dados já certos), 2 (bala e faíscas), 3 (fumacinha), 4 (clarão), 5 (sangue).
9. **Sem opção nova:** tudo segue "3D effects". Uma opção por efeito só multiplicaria os casos de teste.
10. **Os intervalos são os vistos, sem margem.** A pesquisa sugeria `0xC6..0xCC` para a bala e `0x7F..0x83` para as faíscas; só entra o que a etapa 0 mostrar, porque um intervalo largo pega partícula alheia.

Decisões do dono (todas as recomendações):
1. **Abordagem:** a 2 (a pele do GTA III mais clarão no cano, fumacinha no impacto e sangue, presos a um acontecimento do jogo). Não foram escolhidas a 1 (só a pele) nem a 3 (o sistema de partículas inteiro).
2. **Se a etapa 0 mostrar que o GTA 2 não desenha sangue:** fica sem sangue, nada inventado. Não entra sangue do GTA III preso ao estado "atingido" ou "morto".
3. **O raio da arma elétrica:** `streek` e `coronastar` do GTA III na cor do GTA 2. Não foi escolhido o raio do GTA 2 deitado como fita 3D.

## O que fica para o construtor

- Fechar os intervalos de bala, faísca e sangue com o log da etapa 0, e escrever no documento o caso de sangue (a, b ou c).
- Confirmar qual borda dos cantos é o eixo longo, em bala, jato e raio.
- As curvas de tamanho, transparência e cor: largura da fita da bala e da faísca, crescimento da chama do jato, brilho do `coronastar`, vida da fumacinha. A olho, contra o GTA III do dono.
- Medir a cor média do quadro do raio no atlas e escrever o valor no log.
- Combinar com a parte C a função do cano e onde o ponto do cano fica guardado. Conferir no disco se `data/weapon.dat` tem o deslocamento do tiro.
- O tamanho da tabela de endereços e do conjunto de fumacinhas.
- Se a regra de proximidade do dono do tiro errar muito no log, parar e me chamar antes de seguir.
