# GTA 2 em 3D, modo B: céu, clima e noite com o `timecyc.dat` do GTA III

Data: 11 de dezembro de 2026.

Estado: aprovado pelo dono em 2026-12-11 (todas as recomendações).

O dono juntou céu, clima e noite num item só: os três saem da mesma tabela do GTA III, o `timecyc.dat`.

## Intenção

No 3D do GTA 2, carros, pessoas, objetos de rua e sombras já vêm do disco de Xbox do GTA III do dono:
- `2026-12-10-gta2-3d-cars-gta3-design.md`;
- `2026-12-10-gta2-3d-peds-gta3-design.md` e `2026-12-11-gta2-3d-peds2-gta3-design.md`;
- `2026-12-11-gta2-3d-props-gta3-design.md`;
- `2026-12-11-gta2-3d-shadows-gta3-design.md`.

Acima da cidade, porém, não há nada. A pesquisa (`.superpowers/sdd/sky-research/sky.md`) mostrou:
- **Não há céu.** O "céu" é a cor com que a tela é limpa (`g_sky`, `src/macos/gta2_view3d.m:2486`). Não há gradiente, nuvem, sol, lua nem estrela.
- **A mesma cor é a da neblina.** `g_sky = k_sky × ambiente do jogo` (`gta2_view3d.m:665-680`), com neblina linear de 20 a 40 blocos.
- **A câmera vê pouco céu.** Ela olha uns 18 a 20° para baixo, com 30° de meio campo de visão. No alto da tela sobra uma faixa de uns 10° acima do horizonte, e só em lugar aberto. Na rua, prédios e neblina tapam.
- **A noite não existe.** Postes não acendem, carros não têm farol, o semáforo não muda de cor no 3D. Os objetos já guardam as luzes do `2dfx` do GTA III na pasta, sem uso, "para a etapa da noite" (decisão 6 do plano dos objetos).
- **A sombra é fixa.** A força é 150 de 255, a do meio-dia do GTA III, porque "o GTA 2 não tem hora do dia" (plano das sombras, objetivo 5).

O dono quer "tudo mais próximo do GTA 3" e que "nada fique 2D no 3D". O céu, a noite e o clima do GTA III fazem parte disso.

O problema central é honesto e fica à vista em todo o documento: **o GTA 2 não tem relógio nem clima.** O GTA III tem as duas coisas, e o `timecyc.dat` é uma tabela por hora e por clima. Alguém tem que dizer que horas são.

## Objetivos

1. **Um módulo do céu**, em C puro e testado, que recebe a hora (0 a 24, com fração) e o clima (de, para e a mistura entre eles), e devolve tudo o que o desenho precisa: céu de cima e de baixo, ambiente, luz direta, cor e distância da neblina, cores e tamanhos do sol e das coronas, brilho das coronas, força da sombra, força da luz no chão e cores das nuvens. Os valores saem só do `timecyc.dat` do disco do dono, misturados entre as horas e entre os climas como o GTA III faz.
2. **O céu do GTA III** no lugar da cor única: o gradiente de cima para baixo e a neblina na cor de baixo, como no GTA III.
3. **A cidade escurece com a hora, sem escurecer duas vezes.** Ladrilhos, carros, pessoas e objetos levam só a diferença entre a luz da hora e a luz que o próprio jogo já deu (ver "O tom").
4. **Postes acesos à noite:** a corona do GTA III em cada luz `2dfx` dos objetos colocados, e a poça de luz no chão.
5. **O semáforo com a cor certa,** lida do jogo, se o plano dos objetos desenhar o `trafficlight1` (tarefa 9 dele).
6. **Faróis à noite,** com corona e o facho no chão, se a regra passar pela rodada de leitura (ver etapa 5). O GTA 2 não deixa ler se o farol está aceso, e isso está escrito sem rodeio.
7. **A sombra segue a hora:** a força passa a ser a coluna `Shdw` da hora e do clima, e não mais 150 fixo. Ao meio-dia ensolarado continua 150.
8. **Clima, só visual e opcional:** nublado, chuva e neblina, com céu, tom e neblina do `timecyc.dat`, e na chuva as gotas e os respingos do `particle.txd`. O padrão é ensolarado, que é o GTA 2 de hoje sem chuva.
9. **Sol, lua e nuvens** na faixa de céu que aparece, por último.
10. **A opção do usuário: "3D sky",** com "GTA III" e "classic". Com "classic", o 3D fica exatamente como hoje.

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

E as do dono para este item:
- **Só desenho.** O 3D só lê a memória do jogo. As repetições gravadas dão 0 ticks diferentes com a opção ligada, desligada e em cada clima.
- **O clima é visual e opcional.** O GTA 2 não tem clima, então a chuva não molha nada do jogo: nem pneu, nem pessoa, nem missão.
- **Nada do disco no repositório.** Tudo sai do disco do dono para uma pasta local.
- Os testes do jogo rodam em silêncio (`GTA_AUDIO_MUTE=1`) e passam pelo slot da máquina. Os commits não levam atribuição de ferramenta. Os arquivos instalados do dono em `build-macos/bin` só são trocados na instalação final.

## O que não pode acontecer (anti-objetivos)

- **Escurecer duas vezes.** Uma cidade que o GTA 2 já deixa escura não fica mais escura porque a hora também é noite.
- **Clarear o que o jogo escureceu.** O 3D nunca clareia ladrilhos acima do que o jogo deu. Se a hora pedida é mais clara que a cidade, o céu segue a hora e a cidade fica como o jogo a deixa, e o log diz uma vez.
- **Luz sem dono.** Nenhuma corona fora de uma luz `2dfx` de um objeto colocado, de um ponto de farol do modelo do carro ou de uma lâmpada do semáforo. Nenhuma luz inventada num prédio.
- **Corona através da parede.** A corona tem teste de profundidade no seu ponto.
- **Chuva dentro de casa.** Com a câmera embaixo de um bloco com tampa, não cai gota.
- **Faixa na linha do horizonte.** O prédio que some na neblina some na cor do céu de baixo, sem faixa clara ou escura.
- **Cair o fps.** Em wil a 1080p, com a máquina livre, a média não cai mais de 10% contra "classic". Coronas e gotas vão por instâncias, com teto de quantidade.
- **Mudar o jogo.** A hora e o clima do 3D nunca são escritos na memória do jogo, e nada do jogo depende deles.
- **Vazar memória.** `leaks` estável, sem alocação por quadro.

## O que se sabe

A fonte é a pesquisa de 11 de dezembro de 2026, `.superpowers/sdd/sky-research/sky.md`, mais `.superpowers/sdd/objects-research/gta3-props.md` para as luzes. H indica fato lido no código; "disco" indica fato medido no disco; "re3, lembrado" indica regra do GTA III lembrada do re3 e não conferida, que o construtor confirma antes de usar.

### No GTA 2 (H)

- **A luz da cena** é um número de 0 a 1, `gta2_light_ambient()` (`src/macos/gta2_lighting.c:146-157`, d3ddll `[0x00E10838]`). O jogo põe 1,0 no começo da fase e, a cada quadro em que a iluminação está ligada (`[0x595011]`), o ambiente da fase.
- **A luz lida até hoje foi 1,00 em wil, ste e bil** (`docs/macos.md`, "No night level was reached"). Não se sabe se a rodada tinha a iluminação do jogo ligada. Ou seja: hoje, nas três cidades da história, o jogo diz "dia claro".
  > Correção (11 de dezembro de 2026, rodada de leitura da tarefa 1, `.superpowers/sdd/sky-research/trace-findings.md`): com a iluminação do jogo ligada (o padrão; o host não grava `Screen\lighting`, e o jogo lê 1 quando falta) a luz da cena é **0,30** em wil, ste e bil (0,10 no primeiro segundo), igual ao ambiente da fase `[[0x6633C8]]`; só com a iluminação desligada fica 1,00. O 1,00 de antes foi lido no começo do quadro (`gta2_view3d_draw_begin`), depois que o HUD devolve 1,0 a cada quadro (`sub_004C6DA0`, chamado em 0x004CA450) e antes de o desenho do mundo pôr o ambiente da fase (`sub_00472110`). A luz certa se lê no fim do mundo (`gta2_view3d_draw_end`).
- **O 3D escurece a cidade** pela média das cores de vértice que o jogo dá aos ladrilhos (`g_tint`, `gta2_view3d.m:186-215`). Os carros e as pessoas levam o sombreado do sprite do jogo, e os objetos levam `g_tint`. **Tudo o que o jogo escurece já chega escuro ao 3D.**
- **As luzes do jogo** (faróis, postes do mapa, fogo, explosões) ficam numa lista de registros de 44 bytes em `0x00E459E0`, com a contagem em `0x00E43E38`. O 2D já usa essa lista para a luz por pixel (`--lighting pixel`). Não se sabe:
  - se a lista se enche quando a luz da cena é 1,0 (d3ddll só aplica as luzes abaixo de 255);
  - se a posição é do mundo ou relativa à câmera (`gta2_view3d.m` cita `x - camx` em `sub_0046BBF0`);
  - qual função põe os faróis nela.
  > Correção (11 de dezembro de 2026, `.superpowers/sdd/sky-research/trace-findings.md`): a lista se enche a cada quadro sempre que a iluminação do jogo está ligada, com qualquer luz da cena (24 a 29 luzes nas três cidades; o enchimento só testa `[0x595011]`, 0x00472406), e fica vazia com ela desligada. As posições são do mundo (blocos), não relativas à câmera. Cada semáforo põe nela uma luz na posição da caixa, na cor da barra. Os faróis não foram rastreados (a pesquisa dos detalhes dos carros os substitui).
- **O estado do farol do carro não é legível** (`gta2_view3d_cars.m:36-50`: "no lights ... none was found readable").
- **O motorista do carro** é legível, `car+0x54` (plano das pessoas, etapa 2).
- **O semáforo** não é ladrilho. O jogo o faz como objeto de código: tipo 170, a caixa (sprite 548), e tipo 255, a barra da lâmpada, com os quadros **549 vermelho, 550 verde, 551 amarelo** (`config/gta2-gta3-props.txt`, achado da tarefa 3 dos objetos). A tarefa 9 dos objetos decide se ele vira `trafficlight1`.
  > Correção (11 de dezembro de 2026, `.superpowers/sdd/sky-research/trace-findings.md`): cada barra tem uma caixa só, a 0,094 bloco, com o mesmo rumo, a corrida toda. Barras viradas para lados opostos mostram sempre o mesmo quadro; barras cruzadas (90 graus) diferem. O ciclo: 100 ticks verde, 24 amarelo, 402 vermelho.
- **O relógio do jogo:** o contador de ticks `0x005E5BF8` (`TICK_VA`) já é lido pelo 3D. Ele para quando o jogo para.

### No disco do GTA III (disco)

- **`data/timecyc.dat`:** 22 216 bytes, 4 climas na ordem SUNNY, CLOUDY, RAINY, FOGGY, cada um com 24 linhas de hora, 40 números por linha. As colunas: Amb (3), Dir (3), SkyTop (3), SkyBot (3), SunCore (3), SunCorona (3), SunSz, SprSz, SprBght, Shdw, LightShd, TreeShd, FarClp, FogSt, LightOnGround, LowClouds (3), TopCloud (3), BottomCloud (3) e 4 números sem nome (água, palpite da pesquisa, não usados aqui).
  > Correção (11 de dezembro de 2026, re3 `Timecycle.cpp`, `CTimeCycle::Initialise`; `.superpowers/sdd/sky-research/trace-findings.md`): os 4 últimos números são a cor do borrão de movimento (R, G, B, A), não água. A ordem das outras 36 colunas confere.
- **Exemplos do ensolarado:**
  - meio-dia: Amb 85 85 85, Dir 255 255 255, céu 90 200 255 em cima e 255 255 255 embaixo, SprBght 0,3, Shdw 150, LightShd 0, FarClp 2000, FogSt 10;
  - meia-noite: Amb 74 74 46, Dir 100 100 105, céu 0 0 5 em cima e 5 5 5 embaixo, SprBght 1,0, Shdw 200, LightShd 100;
  - LightShd (a força da poça de luz no chão) é 0 das 8h às 18h, 40 às 19h e chega a 100 de madrugada.
- **Os outros climas:** nublado com céu cinza 170/180 e FarClp 1150; chuva com céu 80/70, FarClp 650 e ambiente de 17 36 48 à meia-noite; neblina com céu 180 cinza, FarClp de 150 a 250 e FogSt negativo.
- **`models/particle.txd`:** `cloud1-3`, `cloudhilit`, `cloudmasked`, `coronamoon`, `corona`, `coronastar`, `coronaheadlightline`, `pointlight`, `headlight`, `lamp_shad_64`, `shad_exp`, `raindrop1-4`, `rainsmall`, `splash1-5`, `carsplash_01-04`. O céu do GTA III não é textura, é um gradiente.
- **`data/particle.cfg`:** as linhas de `RAINDROP`, `RAINDROP_SMALL`, `RAIN_SPLASH`, `RAIN_SPLASH_BIGGROW` e `RAIN_SPLASHUP`, com tamanho, duração e textura.
- **As luzes `2dfx`** dos objetos (já na pasta dos objetos): posição, cor, textura de corona (`coronastar` em todas), textura de sombra (`shad_exp` em todas), distância da corona, alcance, tamanho da corona e da poça, força da poça, tipo de pisca. O tipo 1 é "acesa só à noite" (864 luzes), o 0 é "sempre acesa" (143) e o 12 é o do semáforo, cuja cor o código escolhe. O `trafficlight1` tem 6 lâmpadas, duas cabeças de três.
- **Os pontos de farol e de lanterna** de cada carro já estão na pasta dos carros (`gta2_cars3d.h:65-66`, um lado, espelhado em x).

## A decisão do dono: o que é "hora do dia" no GTA 2, e o que muda o clima

O GTA 2 não tem relógio. A única coisa parecida é a luz da cena, um número só por fase, e nas três cidades da história ela lê 1,00. Então "a hora" vem de um destes lugares (as quatro fontes entram, como o dono decidiu, e o padrão é a h1):

- **(h1) Da luz da cidade do GTA 2.** Luz 1,0 é meio-dia; luz menor é uma hora da tarde ou da noite com o mesmo brilho no `timecyc.dat`.
  > Nota (12 de dezembro de 2026, revisão K11 do plano, a partir de `.superpowers/sdd/sky-research/trace-findings.md`): com a iluminação do jogo ligada (o padrão), as cidades da história leem 0,30, não 1,00. As frases "nas três cidades da história ela lê 1,00" (acima), "Luz 1,0 dá 12h" (etapa 2) e "com a luz em 1,0" (decisão 6) partem do valor antigo.
  > - O plano mede a luz do jogo como `a = min(1, luz da cena ÷ 0,30)`, lida no fim do mundo. A h1, o `E` da etapa 3 e o céu "classic" usam `a`.
  > - Assim a cidade da história continua sendo dia na h1, como a decisão do dono supõe, e uma hora de noite (h2 a h4) a escurece uma vez. Uma fase mais escura que 0,30 conta como mais tarde.
  > - Com a luz crua de 0,30, a h1 daria meia-noite em toda cidade, e `E` seria 1 sempre: a noite nunca escureceria a cidade.
  > - A decisão 6 fica: a lista de luzes se enche, mas as poças continuam vindo do `2dfx`.
  > - "A cor da água" em "Fora do escopo" são, na verdade, a cor do borrão de movimento (nota da tarefa 1 acima). O borrão também fica fora.
  > - Confirmados no re3 pela tarefa 1:
  >   - o gradiente vai do horizonte até meia tela acima, e acima disso fica só SkyTop;
  >   - a lua brilha mais às 3h, das 0h às 6h;
  >   - as estrelas existem, 11 `coronastar` em forma de "R" mais uma grande, das 22h às 6h. O plano as desenha com a forma do "R" feita por nós.
  - A favor: não inventa relógio, fica igual ao 2D.
  - Contra: hoje, nas cidades da história, é meio-dia para sempre. Nada de noite, poste aceso ou farol. Só mudaria se a rodada de leitura achar fases escuras.
- **(h2) Um relógio próprio do 3D,** que anda com os ticks do jogo (para quando o jogo para) e dá a volta em 24 horas como o do GTA III.
  - A favor: o GTA III inteiro: tarde, pôr do sol, noite com postes e faróis, madrugada.
  - Contra: é uma hora que o GTA 2 não tem. Para ter noite numa cidade que o jogo acende como dia, o 3D tem que escurecer a cidade (abordagem 1, escolhida pelo dono).
- **(h3) O relógio do Mac.**
  - A favor: sem menu, previsível, fácil de testar mudando a hora do sistema.
  - Contra: quem joga às 15h nunca vê noite, e quem joga às 3h nunca vê dia. Também precisa escurecer a cidade.
- **(h4) Uma hora fixa escolhida no menu.**
  - A favor: o dono controla, sem surpresa, fácil de capturar.
  - Contra: parada; a noite só existe se escolhida.

E o clima, que o GTA 2 também não tem:
- **(c1) Muda sozinho com o tempo,** como no GTA III. (não escolhido)
  - A favor: vivo, sem menu.
  - Contra: arbitrário, pode esconder o visual do 2D com chuva na hora errada, difícil de capturar. A sequência de climas do GTA III fica no código do jogo, não num arquivo de dados (re3, lembrado). Para usar a dele, o construtor teria que achá-la no executável do disco (`default.xbe`) com endereço confirmado; se não achar, a sequência é uma tabela nossa, escrita no documento, sorteada com semente fixa pelos ticks.
  > Nota (11 de dezembro de 2026, re3 `Weather.cpp`, `.superpowers/sdd/sky-research/trace-findings.md`): confirmado, a sequência é uma lista de 64 climas no código, um passo por hora do jogo.
- **(c2) Segue o relógio real.** (não escolhido) Sem rede e sem dependência nova, não há clima real para seguir. Só a hora pode vir do relógio; o clima ficaria em c1 ou c3.
- **(c3) Escolhido no menu:** ensolarado, nublado, chuva, neblina. (escolhido pelo dono)
  - A favor: opcional de verdade, determinístico, segue o padrão das opções que já existem.
  - Contra: parado, a menos que o menu tenha também a entrada "muda sozinho" (c1).

**Decisão do dono:** o menu com as duas escolhas, hora e clima.
- **Hora:** escolha no menu entre o relógio do 3D correndo com o jogo (h2), o relógio do Mac (h3) e uma hora fixa (h4). O padrão é a luz do próprio GTA 2 (h1), que nas cidades da história é sempre dia. Não foi escolhido usar sempre o relógio do Mac, nem sempre um relógio do 3D.
- **Clima:** escolhido no menu (c3), com sol como padrão. Não muda sozinho com o tempo (c1).
- **O padrão é hora h1 e clima ensolarado,** que deixa o 3D com o céu do GTA III mas sem inventar nada. Quem quer noite escolhe h2, h3 ou h4.

## Abordagens consideradas

1. **Uma fonte de hora e de clima trocável, com o `timecyc.dat` dirigindo tudo, e a cidade escurecida só pela diferença com a luz que o jogo já deu (escolhida pelo dono).**
   - O módulo do céu não sabe de onde vem a hora. A fonte é a escolhida pelo dono no menu.
   - O tom aplica `min(1, luz da hora ÷ luz do jogo)`. Numa cidade já escura à noite, o fator é 1 e nada escurece de novo. Numa cidade clara com hora de noite, o fator é o da noite do GTA III.
   - Custo: uma regra de tom a calibrar a olho e um fator a mais no shader.
2. **A hora sempre tirada da luz do GTA 2 (h1 e nada mais).** (não escolhida)
   - Fiel e simples, sem regra de tom: o jogo já escurece tudo.
   - Mas nas três cidades da história é meio-dia para sempre. A noite, os postes e os faróis nunca aparecem. Não cumpre "nada fica 2D" para a noite.
3. **O GTA III manda: o `timecyc.dat` substitui a luz do jogo.** (não escolhida)
   - O tom dos ladrilhos passa a ser o do `timecyc.dat`, e `g_tint` é jogado fora.
   - Joga fora a luz que o GTA 2 dá, escurece duas vezes uma fase escura e se afasta do 2D. É o maior risco.

Decisão do dono: a 1. Quando a hora é de noite e o GTA 2 desenha dia, o 3D escurece a cidade só o que falta; não foi escolhido deixar de escurecer e mudar só o céu, a neblina e as luzes.

## Como funciona (a abordagem 1, em etapas testáveis)

As etapas seguem esta ordem. Cada uma é testável sozinha. Os testes de unidade vão com cada etapa; as rodadas do jogo (capturas, repetições, fps, `leaks`) correm juntas uma vez, no fim do item (ver "Como saber que funcionou"), menos a rodada de leitura da etapa 0.

### Etapa 0: a rodada de leitura (só leitura, log)

Um roteiro em wil, ste e bil, com o log ligado, que responde ao que ainda é suposição:
- **A luz da cena por fase,** com a iluminação do jogo (`[0x595011]`) ligada e desligada. Inclui as fases bônus e de multijogador que o roteiro alcançar.
- **A lista de luzes do jogo:** quantos registros por quadro com luz 1,0; se a posição é do mundo ou relativa à câmera; e, para cada carro com motorista, se há uma luz à frente dele (o farol que o jogo acende).
- **O semáforo:** para cada objeto de tipo 255, o quadro (549, 550 ou 551) a cada tick, a caixa de tipo 170 a que ele pertence, e para que lado cada barra olha.
- **O motorista** (`car+0x54`) de cada carro perto da câmera.

### Etapa 1: o conversor (`gta3-sky`)

- **Script.** `tools/gta3_xbox_sky.py convert <iso> build-macos/bin/gta3-sky`, no mesmo padrão dos carros, das pessoas e dos objetos: uma pasta própria, `index.txt` com o hash do disco, `textures.bin` no formato já usado, gravação atômica (`.tmp` e depois renomeia). Nada vai para o repositório.
- **O que entra:**
  - o `timecyc.dat` lido em números: 4 climas × 24 horas × 40 colunas, num arquivo próprio, pequeno e com versão. Os 4 números sem nome são guardados e não usados;
  - as linhas de chuva do `particle.cfg`;
  - as texturas da lista acima, pelo nome.
- **O leitor do lado C** usa o leitor único de `textures.bin` que o plano dos objetos criou (tarefa 2 dele).
- **Teste em Python** com um disco de mentira: um `timecyc.dat` sintético de 96 linhas volta igual; uma linha com 39 números é erro com o número da linha; uma textura que falta é dita, não pulada.

### Etapa 2: o módulo do céu e o céu desenhado

- **O módulo** (`src/macos/gta2_sky.c`, C puro) recebe hora, clima de, clima para e a mistura, e devolve o estado da etapa. A mistura entre duas horas é linear pelos minutos; a mistura entre dois climas é linear pela fração, como o GTA III (re3, lembrado).
- **As fontes de hora e de clima** ficam no mesmo arquivo, separadas, uma função por fonte:
  - h1: a hora com o mesmo brilho que a luz do jogo, no lado da tarde e da noite (12h a 24h) do clima ensolarado. O brilho de uma linha é a luminância de Amb + Dir. Pela linha do disco, a meia-noite ensolarada tem cerca de 0,50 do brilho do meio-dia (conta minha). Luz 1,0 dá 12h;
  - h2: a hora anda com os ticks do jogo, a uma velocidade escrita no documento;
  - h3: a hora do Mac;
  - h4: a hora do menu.
  As quatro fontes de hora são feitas (decisão do dono), e o clima do menu.
- **O céu.** Um desenho de tela inteira, antes da cidade, na profundidade 1, no lugar da cor única: a cor de baixo na linha do horizonte, a de cima no alto da tela. O horizonte é calculado da câmera. O GTA III faz o gradiente na tela, do horizonte ao alto (re3, lembrado), e isso também serve para a faixa estreita do GTA 2.
- **A neblina** passa a ter a cor do céu de baixo. A distância é o maior de dois termos:
  - a neblina de hoje, de 20 a 40 blocos, que esconde o fim da distância de desenho e não sai;
  - a neblina do GTA III, de FogSt a FarClp, convertida de metros para blocos pela escala das pessoas e dos objetos (0,1888 bloco por metro). No ensolarado (2000 m, cerca de 377 blocos) ela quase não aparece até 40 blocos. Na neblina (150 a 250 m, 28 a 47 blocos, com FogSt negativo) ela fecha a cidade mais cedo.
- **Teste em C:** a mistura entre horas e entre climas; os valores do meio-dia ensolarado de um `timecyc.dat` sintético; a hora da fonte h1 para luz 1,0 e para uma luz menor; o termo de neblina convertido.

### Etapa 3: o tom da cidade e a sombra

- **O tom.** Por canal, `T = (Amb + Dir) da hora ÷ (Amb + Dir) do meio-dia ensolarado`. Com a luz do jogo `a`, o fator a mais é `E = min(1, T ÷ a)`.
  - Com h1, `E` é 1 sempre: o jogo já fez tudo, e o 3D muda só o céu.
  - Com a = 1 e meia-noite ensolarada, `E` fica perto de 0,51 0,51 0,44: mais escuro e um pouco azul.
  - Numa fase que o jogo já escurece até o mesmo ponto, `E` é 1 e nada escurece de novo.
- **Onde `E` entra:** num uniforme só, multiplicado no shader dos ladrilhos (junto de `g_tint`), dos carros, das pessoas e dos objetos. Não entra no céu, nas coronas, nas poças de luz nem nos faróis.
- **A sombra.** A força passa a ser a coluna `Shdw` da hora e do clima, no lugar de 150. O dado diz que a sombra fica mais forte de noite (200 à meia-noite); o plano segue o dado.
- **Teste em C:** `E` para a = 1 ao meio-dia (1, nada muda), a = 1 à meia-noite, a = 0,5 à meia-noite (perto de 1) e a = 0,5 ao meio-dia (1, nunca clareia).

### Etapa 4: a noite dos objetos (postes, coronas, poças e semáforo)

- **Aceso ou apagado.**
  - Tipo 0: sempre aceso.
  - Tipo 1 ("só à noite"): o GTA III acende por uma faixa de horas no código (re3, lembrado). O construtor confirma a faixa no re3. Se não puder confirmar, a regra sai dos dados: aceso quando LightShd da hora é maior que 0, o que no ensolarado vai de umas 19h a umas 8h.
    > Correção (11 de dezembro de 2026, re3 `Coronas.cpp`, `CEntity::ProcessLightsForEntity`; `.superpowers/sdd/sky-research/trace-findings.md`): confirmado no re3, "só à noite" é hora > 18 ou hora < 7 (acesa das 19h às 6h59). A alternativa por LightShd não é necessária.
  - Os tipos de pisca (2 a 11, 13 e 14) seguem o relógio da tela, com o ritmo do re3 confirmado pelo construtor. Sem confirmação, ficam acesos fixos e o documento diz.
    > Correção (11 de dezembro de 2026, `.superpowers/sdd/sky-research/trace-findings.md`): ritmos confirmados no re3 (pisca 1, 2 e 3: 512, 1024 e 2048 ms acesa e apagada, com atraso de 128, 256 e 512 ms por luz do modelo; tremula pelo byte aleatório do objeto). A tabela está nos achados.
- **A corona.** Um cartão aditivo virado para a câmera, com a textura que o `2dfx` nomeia (`coronastar`), na posição da luz já levada pelo encaixe do objeto. O tamanho é o da corona × SprSz, o brilho é SprBght, a cor é a do `2dfx`, e ela some até a distância da corona (metros convertidos). Tem teste de profundidade no seu ponto. Vai por instâncias, um desenho para todas.
  > Correção (11 de dezembro de 2026, re3 `Coronas.cpp`; `.superpowers/sdd/sky-research/trace-findings.md`): no GTA III a corona de uma luz `2dfx` usa o tamanho e a cor do `2dfx` como estão (sem SprSz e sem SprBght); acesa inteira até metade da distância da corona e some em linha reta até ela. SprSz e SprBght entram na corona do semáforo (1,75 × SprSz; cor × SprBght × 0,7).
- **A poça no chão.** Para luzes com alcance e tamanho de poça maiores que 0, a textura de sombra do `2dfx` (`shad_exp`) deitada no chão, aditiva, na cor da luz, do tamanho da poça, com força = força do `2dfx` × LightShd ÷ 100. Ela usa o caminho do módulo das sombras, que já deita a mancha no chão de cada bloco com rampa, com uma segunda fila aditiva.
  > Correção (11 de dezembro de 2026, re3 `Coronas.cpp`; `.superpowers/sdd/sky-research/trace-findings.md`): no GTA III a força da poça é cor × SprBght × força do `2dfx` ÷ 255, não × LightShd ÷ 100. A poça do semáforo é cor × LightOnGround ÷ 8, a qualquer hora.
- **O semáforo** (só se a tarefa 9 dos objetos desenhar o `trafficlight1`):
  - a cor vem do quadro da barra de tipo 255 do jogo, a cada quadro: 549 vermelho, 550 verde, 551 amarelo;
  - em cada cabeça do `trafficlight1`, acende só a lâmpada daquela cor. Qual das três alturas é qual cor, o construtor decide olhando a textura do modelo, e escreve;
  - a corona do semáforo fica acesa a qualquer hora, porque o jogo mostra a cor a qualquer hora. À noite ganha a poça;
  - se a rodada de leitura mostrar duas barras com cores diferentes para os dois lados, cada cabeça segue a barra do seu lado.
  - Se a tarefa 9 deixar o semáforo como sprite, a cor já está no sprite e esta parte não tem o que fazer; o documento diz.
- **Teste em C:** aceso ou apagado por tipo e hora; quadro 549/550/551 para a lâmpada; o tamanho e a força da poça.

### Etapa 5: os faróis

O GTA 2 não deixa ler se o farol do carro está aceso. Há dois caminhos, nesta ordem:
1. **A lista de luzes do jogo,** se a etapa 0 mostrar que o jogo põe uma luz à frente de cada carro que acende o farol. Aí o farol do 3D acende quando essa luz existe. É o dado do próprio jogo.
2. **A regra do GTA III,** se a lista não servir: carro com motorista acende à noite (re3, lembrado; o construtor confirma a regra e a faixa de horas). O motorista é lido em `car+0x54`, e a hora é a do módulo do céu. Fica escrito que um carro do GTA 2 com motorista sempre acende à noite, mesmo que o jogo, por dentro, não pense em farol.

Se nenhum dos dois passar, não há farol, e o documento diz por quê (a nota do controlador no fim diz que a pergunta sobre a regra dos faróis deixou de ser necessária).

- **O desenho:** a corona nos pontos de farol do modelo (espelhados) e a corona vermelha nas lanternas, com as texturas do `particle.txd`. No chão, a textura `headlight` deitada à frente do carro, aditiva, pelo mesmo caminho das poças.
- **O que não entra:** luz de freio e de ré (o estado não é legível) e sirene.

### Etapa 6: o clima

- **O céu, o tom e a neblina** de cada clima já saem do módulo (etapas 2 e 3).
- **A chuva:**
  - gotas `raindrop1-4` e `rainsmall` como riscos aditivos em volta da câmera, com o tamanho do `particle.cfg`;
  - respingos `splash1-5` deitados no chão perto da câmera;
  - um teto de quantidade, escrito no documento;
  - com a câmera embaixo de um bloco com tampa, não cai gota;
  - a quantidade de gotas no GTA III é do código, não dos dados (re3, lembrado). Aqui ela é escolhida a olho com captura e escrita no documento.
- **Nublado e neblina:** só céu, tom e neblina, sem partícula.
- **A troca de clima** mistura os dois climas em alguns segundos, como o GTA III, seguindo o clima escolhido no menu (c3).
  > Correção (11 de dezembro de 2026, re3 `Weather.cpp`, `CWeather::Update`; `.superpowers/sdd/sky-research/trace-findings.md`): no GTA III a troca mistura os dois climas pelos minutos ÷ 60, ou seja, uma hora do jogo, 60 segundos reais (1000 ms por minuto do jogo). Uma troca mais curta no menu é escolha nossa e fica escrita.

### Etapa 7: sol, lua e nuvens

Vêm por último porque aparecem só na faixa de céu do alto da tela, e só em lugar aberto.
- **O sol:** `corona` com SunCore e SunCorona, do tamanho SunSz. A direção é a do sol fixo dos carros (`(-0.4, -0.3, 0.85)`, `gta2_view3d_cars.m`), com a altura pela hora. A sombra continua reta embaixo (decisão do dono no plano das sombras).
- **A lua:** `coronamoon` do lado oposto, à noite.
- **As nuvens:** `cloud1-3` num anel longe da câmera, nas cores de nuvem baixa, de cima e de baixo da hora.
- **Estrelas:** só se o construtor confirmar no re3 que o GTA III as desenha. O disco não tem textura própria para elas.

### A opção e a honestidade

- **"3D sky"** no F10, `sky3d=gta3|classic` no ini e `--sky3d` na ferramenta de auditoria. Com "classic", nada do que está acima roda, e o céu é a cor única de hoje. A opção é só do GTA 2.
- **A hora e o clima** no F10 e no ini (`sky3d_time=`, `sky3d_weather=`), com as entradas decididas pelo dono: hora (luz do GTA 2 como padrão, relógio do 3D, relógio do Mac, hora fixa) e clima (ensolarado como padrão, nublado, chuva, neblina).
- **Para captura e teste:** `GTA2_3D_SKY=<hora>,<clima>` fixa os dois e passa por cima do menu.
- **O log de abertura** diz a pasta, as horas, os climas e as texturas achadas. Sem pasta, o log diz "convert again for GTA III sky", e o 3D fica "classic".
- **O log por quadro,** com `GTA2_3D_CHECK=sky`, a cada 5 s: a hora, o clima, a mistura, `a`, `E`, quantas coronas, poças, faróis e gotas.
- **Sem textura, sem aquele pedaço.** Uma textura que falta tira só o pedaço dela (por exemplo, sem `raindrop`, sem chuva), com uma linha no log.

## Fora do escopo

- **Rua molhada e reflexos** (o `wetReflection` do `2dfx` e o brilho da chuva no asfalto).
- **Luz de fogo, explosão e tiro no chão** pela lista de luzes do jogo. Pode vir depois, pelo mesmo caminho das poças, com o item dos efeitos.
- **A cor da água** (os 4 números sem nome do `timecyc.dat`). A água do GTA 2 é ladrilho.
- **As malhas de luz de bairro do GTA III** (`comlights*`, `sublightsb`). São da cidade do GTA III, não do GTA 2.
- **Janela acesa nos prédios.** O GTA 2 não diz quais janelas são janelas.
- **Furacão e "extra ensolarado".** Existem no código do GTA III, mas não no `timecyc.dat` do disco.
- **Olhar para cima.** A câmera não muda. O céu é o que a câmera de hoje vê.
- **Qualquer mudança na lógica do jogo,** o 2D (inclusive `--lighting pixel`), o GTA 1 e os Londons.

## Como saber que funcionou

Os testes de unidade e de Python correm com cada etapa. O resto corre uma vez, no fim do item, num lote só pelo slot da máquina:
- **Testes em C puro:** a mistura de horas e de climas, as fontes de hora, o fator `E` (os quatro casos da etapa 3), a neblina convertida, aceso ou apagado por tipo e hora, a lâmpada do semáforo por quadro, a regra do farol e a força das poças.
- **Testes em Python:** o conversor com o disco de mentira, e a conversão real do disco do dono numa pasta temporária, nunca em `build-macos/bin` antes da instalação.
- **Capturas antes e depois,** olhadas por quem fez, com `GTA2_3D_SKY`:
  - wil ao meio-dia, às 19h, à meia-noite e às 6h, ensolarado: céu, tom, postes acesos, poças e faróis;
  - uma esquina com semáforo nas três cores;
  - ste com chuva, com neblina e nublado;
  - bil à meia-noite;
  - um prédio sumindo na neblina sem faixa no horizonte;
  - a câmera embaixo de uma tampa, na chuva.
- **Repetições:** caminhada e direção com "3D sky" em GTA III (cada clima e o relógio andando), em "classic" e com o 3D desligado, com F9 e a opção alternada: 0 ticks diferentes.
- **Desempenho:** fps em wil, ste e bil a 1080p e 4K com `--fps 120`, meia-noite com chuva contra "classic", três rodadas alternadas. Falha se a média em wil a 1080p cair mais de 10%.
- **Memória:** `leaks` estável em 30 minutos, com troca de cidade, de hora e de clima.
- **GTA 1:** compila e roda como antes. O `ctest` completo passa antes de cada commit.

## Decisões minhas (aceitas pelo dono)

1. **A regra da diferença** (`E = min(1, T ÷ a)`). É o que evita escurecer duas vezes e o que impede o 3D de clarear o que o jogo escureceu.
2. **O brilho de uma hora é a luminância de Amb + Dir.** O Amb do GTA III quase não muda entre o dia (85) e a noite (74); quem cai é o Dir (255 para 100). Só o Amb não daria noite. O valor final é calibrado a olho com captura.
3. **Um fator só, `E`, para ladrilhos e modelos.** Separar ambiente e sol nos modelos deixaria os carros mais escuros que a rua de baixo.
4. **A neblina de hoje fica como piso.** Os 20 a 40 blocos escondem o fim da distância de desenho; o clima só pode fechar mais.
5. **A conversão de metros para blocos** é a escala das pessoas e dos objetos (0,1888).
6. **As poças de luz vêm do `2dfx` do GTA III,** não da lista de luzes do jogo, porque nas cidades da história, com a luz em 1,0, não se sabe se a lista se enche. Se a etapa 0 mostrar que ela se enche, a troca fica para depois, com o fogo e as explosões.
7. **Pasta própria (`gta3-sky`),** com o conversor no mesmo padrão. Os dados do céu não são de carro nem de objeto.
8. **O semáforo fica aceso a qualquer hora,** porque o jogo mostra a cor a qualquer hora.
9. **O sol do céu vem da direção do sol fixo dos carros.** Assim o sol que se vê bate com o lado claro dos carros.
10. **A quantidade de chuva é escolhida a olho** e escrita, porque o GTA III a guarda no código e não nos dados.
11. **Sol, lua e nuvens por último,** porque quase não aparecem com a câmera de hoje.
12. **Um farol só acende com motorista,** pela lista do jogo ou pela regra do GTA III, nunca para todo carro.

## O que fica para o construtor

- **A etapa 0 inteira,** e corrigir este documento com o que ela achar: a luz de cada fase com a iluminação ligada, a lista de luzes, o farol, o semáforo e o motorista.
- **Confirmar no re3 o que está marcado "re3, lembrado":** a mistura de horas e climas, o gradiente na tela, a faixa de horas do "só à noite", os ritmos de pisca, a regra do farol, a sequência de climas e as estrelas. O que não puder confirmar segue a alternativa escrita na etapa, e o documento diz qual.
- **A ordem das colunas** do `timecyc.dat`, contando as 40 de uma linha contra o cabeçalho de 18 nomes, com teste.
- **Escolher a cor de cada altura** das lâmpadas do `trafficlight1`, olhando a textura.
- **A velocidade do relógio de h2.**
- **A segunda fila do módulo das sombras,** aditiva, para poças e fachos, sem mexer na fila de hoje.
- **Calibrar a olho, com captura:** o brilho da regra `E`, a quantidade e o teto da chuva, o tamanho do anel de nuvens e a altura do sol.

> Nota do controlador (11 de dezembro de 2026): a pesquisa dos detalhes dos carros (.superpowers/sdd/cardetail-research/cardetail.md) achou que o estado dos faróis PODE ser lido: os bits 6/23 (ou 11/28 com faróis escamoteáveis) da máscara em car+8. Isso substitui a premissa "não legível" deste documento, e a pergunta 3 (regra do GTA III para faróis) deixa de ser necessária.
