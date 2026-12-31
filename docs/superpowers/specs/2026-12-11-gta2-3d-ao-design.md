# GTA 2 em 3D: escurecer os cantos da cidade (oclusão de ambiente)

Data: 11 de dezembro de 2026.

Estado: aprovado pelo dono em 2026-12-11 (todas as recomendações).

Esta é uma mudança pequena: um design curto. É a opção (c) do plano das sombras, deixada para depois.

## Intenção

No 3D do GTA 2, a cidade tem luz chapada:
- cada tampa tem o nível de luz do mapa (bits 10-11 da palavra da tampa, 0 a 3);
- cada lado tem um tom fixo por direção (`g_side_shade`, em `src/macos/gta2_view3d.m`);
- tudo é multiplicado pela cor média que o jogo dá aos seus ladrilhos (`g_tint`).

Não há nada no pé das paredes nem nos cantos de dentro. Por isso a rua parece colada nos prédios, e não encostada neles. O GTA III escurece esses lugares no sombreado pré-calculado dos seus modelos (o prelight, `.superpowers/sdd/objects-research/gta3-props.md`).

A pesquisa está em `.superpowers/sdd/ao-water-research/notes.md`.

## Objetivos

1. **Onde duas faces do mapa fazem um canto côncavo, o canto escurece.** Os casos são:
   - o chão encostado numa parede;
   - a parede no ponto em que encontra o chão;
   - duas paredes num canto de dentro.

   O escuro some em poucos décimos de bloco a partir da aresta.
2. **Só com dados que existem:** os blocos do mapa, os mesmos que `block_faces` lê. Nada vem da tela nem é estimado.
3. **Custo de GPU desprezível.** As arestas são marcadas quando o pedaço do mapa é montado. A tela só faz uma conta por pixel.
4. **Sem escuro dobrado.** Numa tampa que o mapa já escureceu, vale o mais escuro dos dois, não o produto.
5. **É opcional.** Desligado, o 3D fica exatamente como hoje.

## Restrições

- Só visual: as repetições têm 0 ticks diferentes.
- Só macOS ARM64 e Metal, sem dependência nova.
- GTA 1 e Londres ficam intocados.
- Nenhum arquivo do jogo no repositório.
- A regra do dono: nenhuma técnica que dependa de informação que o motor não tem, sem antes definir uma implementação correta.

## O que se sabe

- **O vértice tem espaço livre.** O vértice da cidade (`v3d_vert_t`) leva em `info` o ladrilho, a luz, o tipo e o bit flat (bits 0-15, `face_info`). Os bits 16-31 estão livres.
- **A regra "bloco sólido = tipo de chão 1-3" não serve.** Em wil, 29051 blocos de tipo "ar" têm lados com ladrilho e sem o bit flat. São os andares de baixo dos prédios. A regra tem que olhar as faces: um lado não plano é parede. Isso vale para ste (25430) e bil (27736) também.
- **O mapa quase nunca escurece o pé das paredes.** Das tampas abertas encostadas numa parede um nível acima, estas têm nível de luz maior que 0:
  - wil: 9% (520 de 5718);
  - ste: 7%;
  - bil: 4%.

  O escuro novo traz informação nova. O escuro dobrado é a minoria, e a regra do objetivo 4 cuida dele.
- **O AO do 2D não serve aqui.** O `--ao` do 2D existe, mas fica desligado no 3D. A profundidade do 3D hoje é só alvo de desenho (`MTLStoreActionDontCare`, sem leitura).

## Abordagens consideradas

- **(1) AO por vértice, no estilo voxel.** (não escolhida) Cada canto de face conta os vizinhos sólidos (0 a 3), e a GPU interpola. Os dados são exatos. Mas o escuro se espalha pela face inteira, um bloco, mais ou menos o comprimento de um carro. Fica uma mancha larga, não um canto.
- **(2) Marcas de aresta por face, escolhida pelo dono.** Ao montar o pedaço, cada face ganha 8 bits: quais das suas 4 arestas e quais dos seus 4 cantos encostam numa face côncava. O fragmento escurece dentro de um raio fixo da aresta marcada, com queda suave. Os dados são exatos, o custo de GPU são umas contas, e o escuro fica justo no canto.
- **(3) SSAO na profundidade do 3D.** (não escolhida) Exige guardar e ler a profundidade, reconstruir as normais e fazer um passo de tela em 4K. Já estamos a 113-114 fps em wil a 4K/120. A SSAO tem halos nas bordas e ruído. Ela pega também os modelos do GTA III, que já têm prelight e mancha de sombra, e escurece de novo. A técnica é correta, mas custa mais e se parece menos com o GTA III.

## Como funciona (em etapas testáveis)

### Etapa 1: as marcas, em C puro

- Em `src/macos/gta2_view3d_map.c`, `v3d_face_t` ganha o campo `uint8_t ao`: bits 0-3 para as arestas, bits 4-7 para os cantos, na ordem dos cantos da face.
- `block_faces` preenche o campo pela regra da parede: um vizinho é parede quando é um bloco cheio (tipo de chão 1-3, código 0, 62 ou 63) ou quando tem, voltado para a face, um lado com ladrilho e sem o bit flat.
  - **Tampa.** A aresta `e` é marcada quando o bloco vizinho por `e`, um nível acima, é parede voltada para ela. O canto é marcado quando um dos dois vizinhos em diagonal, um nível acima, é parede.
  - **Lado.** A aresta de baixo é marcada quando há chão encostado nela: o bloco à frente, um nível abaixo, tem tampa com ladrilho na altura do pé. As arestas verticais são marcadas quando há parede perpendicular no mesmo nível.
  - **Faces planas** (cercas, placas), **diagonais e meio-blocos (45-61)** não recebem nem dão marca nesta etapa. O log conta quantas faces ficaram de fora.
  - **Rampas (1-44).** A tampa recebe pela mesma regra. Os lados de rampa não recebem.
- Testes em mapas sintéticos:
  - uma parede sobre o chão;
  - um canto de dentro;
  - uma cerca plana, que não marca;
  - um prédio de blocos "ar" com paredes, que marca;
  - uma marca através da divisa de dois pedaços.

### Etapa 2: o desenho e a opção

- `face_info` grava `ao` nos bits 16-23, e um índice de canto nos bits 24-25. O índice dá ao fragmento a posição dentro da face (0..1 em s e t), independente do giro do ladrilho.
- No `v3d_vs`, a luz da tampa passa a ser `min(lid[light], ao)`. No lado, `side[kind] * ao`. O `ao` é a queda: 1 longe da aresta, e a força só dentro do raio.
- O fator fica separado no shader, como "luz de ambiente". O item da noite soma as luzes do mapa fora dele.
- **Pedaços vizinhos.** Quando o hash de um pedaço muda (uma porta, um bloco destruído), os 8 vizinhos também são remontados, porque as marcas atravessam a divisa.
- **A opção.** É a do `--ao FORÇA[:RAIO]`, que hoje fica desligada no 3D: no 3D ela passa a valer para isto. "Remastered" liga a 0,6. Com `--ao 0`, o 3D fica como hoje.
- A verificação de cima para baixo (`GTA2_3D_CHECK=topdown`) desenha sem AO, para continuar comparável com o jogo.

## Fora do escopo

- **SSAO** e qualquer oclusão vinda da tela.
- **Escuro embaixo dos carros, pessoas e objetos:** já são as manchas de sombra e o prelight do GTA III.
- **Sombra de prédio e direção de sol:** o GTA 2 não tem.
- **Diagonais, meio-blocos e lados de rampa:** ficam para depois, se a captura pedir.
- **A água:** não recebe AO (ver o design da água).
- **Qualquer mudança na lógica do jogo.**

## Como saber que funcionou

O construtor mostra tudo de uma vez, no fim:
- Os testes em C puro da etapa 1, mais as contagens dos mapas reais (faces marcadas e faces de fora por cidade), impressas pelo teste do mapa.
- Capturas antes e depois:
  - uma rua de wil com prédios dos dois lados;
  - um beco de ste com tampas de luz 2 e 3, para ver que não há escuro dobrado;
  - a igreja de bil;
  - um nível noturno, se a rota chegar a um.
- Repetições de caminhada (1037 ticks), direção (1483) e fogo (1661 e 1712), com `--ao 0` e `--ao 0.6`: 0 ticks diferentes.
- `leaks` igual com e sem.
- fps a 1080p e 4K com `--fps 120`: 3 rodadas alternadas, com e sem.
- O tempo de montagem da cidade inteira (wil, ste, bil), com e sem as marcas.

## Decisões minhas (aceitas pelo dono)

1. **A abordagem (2).**
2. **Usar o `--ao` que já existe**, sem opção nova no F10. Decisão do dono: a opção de sombra nos cantos que já existe, que o perfil Remastered liga; não há item novo no F10.
3. **O raio padrão é 0,35 bloco e a força 0,6**, a mesma do preset. Ajustáveis pelo `--ao`.
4. **Numa tampa, vale o mais escuro dos dois (luz do mapa ou AO).** Num lado, os dois se multiplicam, porque o tom do lado é fixo e não vem do mapa. Decisão do dono: no chão já escurecido pelo mapa fica o mais escuro dos dois, e não a multiplicação.
5. **Faces planas não fazem canto:** cerca não escurece o chão.

## O que fica para o construtor

- A ordem exata dos cantos de cada tipo de face. As paredes vão de baixo-a para cima-a, as tampas de NW a SW. O índice de canto nos bits 24-25 sai daí.
- Medir quanto a remontagem dos 8 vizinhos custa no tick em que o mapa muda. Se passar de 1 ms, espalhar pelo `v3d_sweep`.
- Confirmar nas capturas que o raio de 0,35 não marca a beira da calçada. As guias do GTA 2 são desenho, não altura, então não deveriam marcar.
