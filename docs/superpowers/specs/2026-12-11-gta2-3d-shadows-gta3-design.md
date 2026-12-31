# GTA 2 em 3D: as sombras do GTA III embaixo dos carros e das pessoas

Data: 11 de dezembro de 2026.

Estado: aprovado pelo dono em 11 de dezembro de 2026. Ele escolheu a opção (a) com a sombra da pessoa reta embaixo.

Esta é uma mudança pequena: um design curto.

## Intenção

Embaixo de cada carro do 3D há um retângulo preto, duro, a 35% de opacidade. É um resto da primeira versão, quando os carros eram caixas. Ele fica em `draw_sprites`, em `src/macos/gta2_view3d.m:1479-1485`, e:
- é do tamanho do sprite do GTA 2;
- passa do modelo;
- não acompanha a rampa;
- sobe com o carro no pulo.

As pessoas não têm sombra.

O dono achou "muito estranho" e pediu sombras "mais reais", no espírito de deixar tudo "mais próximo do GTA 3". Isso vem da pesquisa de 11 de dezembro de 2026, em `.superpowers/sdd/shadows-research/shadows.md`.

## Objetivos

1. Embaixo de cada carro desenhado com modelo do GTA III entra a sombra do próprio GTA III. A textura é `shad_car`, do `models/particle.txd` do disco do dono, uma mancha suave arredondada. Ela:
   - é girada com o carro;
   - tem o tamanho da caixa do modelo, com a folga que o GTA III usa;
   - fica deitada no chão do mapa embaixo do carro, não na altura do carro.
2. Embaixo de cada pessoa desenhada com modelo do GTA III entra a mancha `shad_ped`, **reta embaixo dos pés** (decisão do dono). Ela não é deslocada por sol nenhum.
3. A sombra acompanha o chão: os quatro cantos ficam na altura do chão do mapa naquele ponto (`v3d_ground_z`), então ela inclina numa rampa. Ela é desenhada com teste de profundidade e sem gravar profundidade, logo acima do chão, para não piscar.
4. **Carro no ar:** a sombra fica no chão embaixo dele. Se não há chão até 2 níveis abaixo, não há sombra.
5. **Opacidade:** a textura vezes a força de sombra do GTA III ao meio-dia (150 de 255, `timecyc.dat` do disco). O GTA 2 não tem hora do dia.
6. **A opção:** isto segue a opção "3D effects" (`fx3d`).
   - Com "GTA III", entram as sombras do GTA III.
   - Com "sprites", fica o retângulo de hoje.
   - Os carros em caixa ("3D cars" em "boxes") também ficam com o retângulo de hoje.

## Fora do escopo

- **Sombra calculada em tempo real:** o GTA III não tem, o GTA 2 não tem direção de sol, e custaria fps em 4K.
- **Escurecer o pé das paredes e os cantos:** é a opção (c), para depois.
- **Sombra para os objetos de rua:** pode vir com o plano dos objetos de rua, usando o mesmo caminho.
- **Sombra dos prédios.**
- **Qualquer mudança na lógica do jogo.**

## Anti-objetivos

- **Nenhuma sombra dupla:** a sombra do GTA III e o retângulo nunca aparecem juntos.
- **Nenhuma sombra flutuando ou cortada pelo chão** numa rampa.
- **Nenhuma sombra sem dono:** um carro em caixa, ou uma pessoa que ficou sprite, mantém o que tem hoje.
- **Sem cache velho, nada some:** se a pasta não tem as duas texturas, o carro fica sem a mancha nova e com o retângulo de hoje. O log diz uma vez: "convert again for GTA III shadows".
- **Repetições:** 0 ticks diferentes.
- **Memória:** `leaks` estável.
- **Velocidade:** fps igual, dentro do ruído, a 1080p e 4K com 120 fps.

## Abordagens consideradas

Vêm da pesquisa:

- **(a) As manchas do GTA III**, escolhida. É o método do próprio GTA III. O custo de GPU é desprezível.
- **(b) Sombra calculada em tempo real**, recusada. O GTA III não tem, não há direção de luz nos dados, e são 0,5 a 1,8 ms por quadro em 4K, estimados.
- **(c) Escurecer os cantos**, deixada para depois.

## Como funciona

- **O conversor dos carros** (`tools/gta3_xbox_cars.py`, v2) passa a gravar também `shad_car` e `shad_ped` no `textures.bin`, pelo nome, como já faz com as texturas de partícula do fogo. O formato não muda.
- **O lado C** procura as duas pelo nome ao abrir a pasta.
- **O desenho fica num arquivo só,** `src/macos/gta2_view3d_shadow.m`, chamado em `draw_sprites`:
  - antes dos modelos;
  - para cada carro com `model[i]` desenhado como GTA III;
  - para cada pessoa desenhada como modelo.

  Os quatro cantos de cada sombra são calculados por uma função em C puro, com teste.
- **O retângulo de hoje** continua sendo desenhado só quando o carro não ganhou a sombra nova.

## Verificações

- Testes em C puro para os cantos da sombra:
  - os 4 cantos com o giro do carro;
  - no plano e numa rampa;
  - a sombra ausente quando não há chão.
- Teste do conversor: a pasta tem `shad_car` e `shad_ped`.
- Capturas antes e depois:
  - uma rua de wil com carros e pessoas;
  - um carro numa rampa;
  - um carro no ar, se a rota tiver um pulo.
- Repetições de caminhada, direção e fogo, com a opção ligada e desligada: 0 ticks diferentes.
- `leaks` igual com e sem.
- fps a 1080p e 4K: 3 rodadas alternadas com "3D effects" em GTA III contra sprites.

## Decisões minhas (o dono pode vetar)

1. **A sombra segue "3D effects",** sem opção nova, porque é um efeito.
2. **O tamanho da sombra do carro** é a caixa do modelo mais a folga do GTA III. A folga é medida e documentada; não sai de dados do GTA 2.
3. **A força é a do meio-dia do GTA III (150)**, fixa.
4. **A pasta dos carros precisa ser convertida de novo.** Faço isso na instalação.
