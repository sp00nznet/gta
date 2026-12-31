# GTA 2 em 3D: a água do GTA III

Data: 11 de dezembro de 2026.

Estado: aprovado pelo dono em 2026-12-11 (todas as recomendações).

Esta é uma mudança pequena: um design curto.

## Intenção

No GTA 2, a água é o chão do mapa. A especificação do formato (GBH v8.2) diz: "At the floor of the map (z=0), blocks can have a lid but no sides, and cannot be slopes. They are automatically treated as water". Quem cai ali se afoga.

O desenho dessa água é o ladrilho 608, animado pela tabela ANIM do próprio mapa:
- wil: 11 quadros, 2 quadros do jogo cada;
- ste: 12 quadros, 5 cada;
- bil: 12 quadros, 3 cada.

O 3D desenha esses ladrilhos hoje como uma tampa opaca a 1 bloco de altura, com o quadro do jogo (`g_anim`), a luz da tampa e a cor média do jogo. É a água do 2D deitada: chapada, sem brilho, sem movimento além dos quadros.

O dono quer "tudo mais próximo do GTA 3". A pesquisa está em `.superpowers/sdd/ao-water-research/notes.md`.

## O que se sabe

- **No mapa.** As tampas do chão (z=0) são:
  - wil: 5063, das quais 4942 com o ladrilho 608;
  - ste: 6204, das quais 5084;
  - bil: 2691, das quais 2607.

  O resto são outros ladrilhos (wil 332 e 836; ste 572, 670 e 546; bil 938 e 559). Nenhuma tem lado.
- **Sombra no mapa.** A maior parte da água está a céu aberto (wil 3952). O resto está sob píer, ponte ou margem, às vezes com luz de tampa 2.
- **A margem.** Fica quase sempre 1 bloco acima: a rua em z 2, a água em z 1.
- **O 608 fora do chão.** Ele também aparece fora de z=0: ste em z 1 a 4 (497 tampas), bil em z 1 e 2 (266). São espelhos d'água e rios altos. Para o jogo não são água.
- **Embaixo da água não há nada:** z=0 é o fundo do mapa.
- **No disco do GTA III do dono** (`models/particle.txd`):
  - `water_old`: 128×128, BC1, sem alfa;
  - `wake_old`, `waterspray1..3`, `splash1..5`, `coronareflect` e `reflection01`.

  Não há `waterclear256` no disco: essa textura é do Vice City. O `support_water*` do `generic.txd` é pilar de píer, não água. O `timecyc.dat` do GTA III não tem coluna de cor de água que se possa confirmar.
- **A água do GTA III** (de memória, não conferido no disco): uma malha plana com `water_old` correndo devagar, ondas pequenas perto da câmera e nenhum reflexo de verdade.

## Objetivos

1. **Água do GTA III.** As tampas de água passam a ser desenhadas com `water_old`. São as do chão (z=0) cujo ladrilho tem animação no mapa. A textura:
   - é presa ao mundo (x, y), não ao bloco, então não tem emenda entre blocos;
   - corre devagar pelo relógio da tela;
   - fica na mesma altura e no mesmo lugar da tampa de hoje.
2. **A luz é a do GTA 2.** A água recebe a luz da tampa (0-3), a cor média do jogo e a névoa, como as outras tampas. Sob uma ponte, ela escurece como hoje.
3. **Opaca.** Embaixo da água não há fundo nos dados. Transparência mostraria o vazio, ou um fundo inventado.
4. **É opcional.** Com "tiles", a água é o ladrilho animado de hoje.

## Restrições

- Só visual: as repetições têm 0 ticks diferentes.
- Só macOS ARM64 e Metal, sem dependência nova.
- GTA 1 e Londres ficam intocados.
- Nenhum arquivo do jogo no repositório. A textura vem do disco do dono, pelo conversor.
- A regra do dono sobre técnicas sem informação no motor.

## Abordagens consideradas

- **(a) Manter o ladrilho do GTA 2 e só pôr um brilho para o céu** (não escolhida) (Fresnel para a cor do céu, `g_sky`). É barato e usa dados que existem. Mas continua sendo a água do GTA 2.
- **(b) A textura do GTA III, opaca, correndo, com a luz do GTA 2. Escolhida pelo dono.** É a água do GTA III, só com dados que existem. O custo de GPU é igual ao de hoje.
- **(c) A (b) com reflexo.** (não escolhida) Há dois jeitos corretos, porque a água é um plano reto em z=1 e a normal é exata:
  - **Espelho planar:** desenhar a cidade espelhada em z=1, em meia resolução. É exato, mas custa um segundo passe da cidade, que é a maior parte da GPU. Em 4K/120 já estamos em 113-114 fps.
  - **Reflexo de tela (SSR):** precisa de quatro coisas:
    - a profundidade guardada e legível (hoje `DontCare`, só alvo de desenho);
    - uma cópia da cor da cidade antes da água;
    - um passo de 16 a 32 amostras por pixel de água;
    - um fundo para o que não está na tela.

    Com a câmera do GTA 2, olhando de cima, as fachadas da margem quase sempre estão fora da tela. O SSR cairia quase todo no fundo (a cor do céu).

  O GTA III não tem nenhum dos dois na água.

## Como funciona (em etapas testáveis)

### Etapa 1: a textura no cache

- O conversor dos carros (`tools/gta3_xbox_cars.py`) passa a gravar também `water_old` no `textures.bin`, pelo nome, como faz com `shad_car` e o fogo. O formato não muda.
- Com um cache antigo, a água fica como hoje. O log diz uma vez: "convert again for GTA III water".
- Teste do conversor: a pasta tem `water_old`.

### Etapa 2: a classificação, em C puro

- Uma função diz se uma face é água: tampa em z=0, com ladrilho que tem animação no mapa. A tabela de animação é a do jogo, a mesma de `g_anim`.
- Ao montar o pedaço, `chunk_build` põe as faces de água numa 4ª faixa do buffer (`nwater`).
- Testes:
  - uma tampa z=0 animada é água;
  - uma tampa z=0 sem animação não é;
  - uma tampa 608 em z=3 não é.
- O teste do mapa imprime as contagens reais: wil 4942, ste 5084, bil 2607.

### Etapa 3: o desenho e a opção

- A faixa de água tem um pipeline próprio. O vértice é o mesmo, então a luz da tampa, a cor e a névoa saem do `info`. O fragmento amostra `water_old` em `(x, y) / ESCALA + velocidade × t`.
- A opção é "3D water", com os valores "GTA III" e "tiles", no F10 e no ini (`water3d=gta3|tiles`). Só o GTA 2 tem.

## Fora do escopo

- **Reflexo** (abordagem c). Pode virar uma etapa à parte, com opção própria, se o dono pedir e o fps medido deixar.
- **Ondas na malha.** A água do GTA 2 é plana para o jogo, e a onda cortaria as paredes da margem e os pilares.
- **Respingo, esteira e borrifo** (`splash*`, `wake_old`, `waterspray*`): são do item dos efeitos. O respingo do carro que cai é a partícula 0x84..0x92 do GTA 2.
- **Os outros ladrilhos do chão** (wil 332 e 836...) e o 608 fora do chão: ficam como hoje.
- **Luzes da cidade refletidas na água** (`coronareflect`): são do item da noite.
- **AO na água.**
- **Qualquer mudança na lógica do jogo.**

## Como saber que funcionou

O construtor mostra tudo de uma vez, no fim:
- Os testes das etapas 1 e 2, e as contagens dos mapas reais.
- Capturas antes e depois:
  - a costa de wil;
  - a água sob uma ponte ou píer, com luz de tampa 2;
  - um espelho d'água de ste em z 3 ou 4, que fica ladrilho;
  - um nível noturno, se a rota chegar a um.
- Um carro caindo na água, se a rota tiver: a água nova não muda nada no jogo.
- Repetições de caminhada (1037), direção (1483) e fogo (1661 e 1712), com "GTA III" e "tiles": 0 ticks diferentes.
- `leaks` igual com e sem.
- fps a 1080p e 4K com `--fps 120`, numa vista com bastante água: 3 rodadas alternadas.

## Decisões minhas (aceitas pelo dono)

1. **A abordagem (b), sem reflexo.** Decisão do dono: nenhum reflexo, como no GTA III.
2. **Água é só "z=0 e ladrilho animado".** É a água do jogo, pela especificação. O 608 dos telhados de ste e bil fica ladrilho, porque lá ninguém se afoga.
3. **A escala é uma repetição de `water_old` por bloco.** São 128 texels por bloco, o dobro da densidade dos ladrilhos de 64. A velocidade é um ciclo a cada 8 s. As duas ficam em constantes nomeadas.
4. **A água fica opaca,** porque não há fundo nos dados.
5. **Opção nova, "3D water"**, separada de "3D effects", porque é a superfície da cidade e não um efeito. Decisão do dono: opção nova "3D water", e não dentro de "3D effects".

## O que fica para o construtor

- Ver nas capturas o que são os outros ladrilhos do chão (wil 332 e 836, ste 572, 670 e 546, bil 938 e 559), e dizer se algum é água com outro desenho, como espuma de margem. Se for, ele entra na tabela como água, por nome e com captura.
- Conferir que a tabela de animação de `g_anim` marca o 608 nas três cidades na hora em que o pedaço é montado. Se ela só chega depois do primeiro quadro, ler a do mapa (chunk ANIM).
- Medir se a água a céu aberto, com `water_old` claro, precisa de um ajuste de tom para não brilhar mais que a rua. Se precisar, é uma constante, mostrada em captura.
