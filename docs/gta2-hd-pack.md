# Proposta de pack HD para GTA2

Status: **tiles, sprites, fontes e deltas integrados no host macOS**
(`--hd-pack`, `src/macos/gta2_hd.c`, `tools/gta2_hd_pack.py`, formato
compilado v3). Sprites com remap (pedestres, inclusive o do jogador) recebem
HD dentro da cidade desde a correção do registro na carga do distrito; ver
"Pack HD: cobertura" na auditoria. Deltas valem na paleta padrão e nos remaps exportados
(`delta/SSSS/NN/remap-RRR`); um carro num remap sem esses deltas no pack fica
original. O estilo é reconhecido pelo PALX, não pelo SPRG (compartilhado
pelos três distritos). As imagens do pack em memória têm um teto (LRU,
256 MB por padrão, `GTA2_HD_BUDGET_MB`). A
integração e sua validação estão nas seções "Pack HD" de
[gta2-remaster-audit.md](gta2-remaster-audit.md). O restante deste documento
é a proposta original do formato v1.

## Ponto de troca revisado

A identidade deve ser capturada no jogo, antes de PALX transformar a
paleta virtual em física. A imagem pode ser substituída depois, no limite
do upload nativo. Fazer tudo em `gbh_RegisterTexture` perde informação.

| Captura no gta2.exe | Identidade disponível |
|---|---|
| `0x004C3083`, registro de tiles | Estilo, índice do tile, paleta virtual |
| `0x004C27D3`, sprites padrão | Índice absoluto SPRX; converter por SPRB/FONB para o ID do manifesto |
| `0x004C2885`, matriz de remaps | Categoria, índice relativo, remap e paleta virtual |
| `0x004C2A94`, instâncias user | Sprite de origem; manter a proveniência de cada instância |

O estilo corrente está em `[0x670684]`. Sua abertura deve vincular nome e
SHA256 do STY a uma geração de vida útil. Nome, ID e hashes vêm do arquivo;
ponteiros relocados servem apenas como chaves temporárias.

No DLL, com base `0x00E00000`, `gbh_RegisterTexture` (`0x00E03C50`)
guarda o retângulo indexado, sem upload imediato. `sub_00E02810` escolhe
slots quadrados por tamanho; `sub_00E061D0` converte os índices e envia a
imagem. As páginas 256×256 do STY são armazenamento de origem, **não um
atlas GPU indivisível**. Tiles são recortes 64×64 com pitch 256; sprites
usam os retângulos SPRX. O LRU reutiliza superfícies.

`gbh_LockTexture` (`0x00E03F70`) invalida o cache; `gbh_AssignPalette`
(`0x00E03FC0`) troca a paleta e pode invalidá-lo. Há alterações de ponteiro,
dimensões e pixels entre lock/unlock. Logo, a tabela futura precisa conter
`handle + geração -> origem + variante + recorte + geração do conteúdo`.
Ao perder a proveniência, deve voltar à imagem original. Free e troca de
estilo encerram a geração; recursos nativos em voo aguardam a GPU terminar.

PALX é muitos-para-um: uma paleta física não identifica unicamente um
remap. `gbh_RegisterPalette` (`0x00E03D20`) ainda altera o buffer recebido;
não calcular o hash do original depois dessa chamada. O hash do manifesto
é dos dados de disco. `gbh_Convert16BitGraphic` (`0x00E02780`) converte
imagens 16-bit e não é o caminho de upload dos índices STY.

Esses endereços foram conferidos no lift e nos bytes dos binários locais:

- gta2.exe SHA256 `420af867036b1a66ef94c54b8db2e7e654da359031987c6602bcfa74972e089f`.
- d3ddll.dll SHA256 `c2567d616617039caa2dd609568aaa51c9dbaa6f994a2d241df7e68b7a815666`.

O levantamento completo, incluindo deltas e buffers temporários, está em
[Trabalho paralelo](gta2-remaster-audit.md). A revisão é estática;
o ponto de substituição ainda precisa de instrumentação em execução.

## Formato proposto: exact-appearance-v1

Um diretório contém `pack.json`, `textures/` e a licença do autor. PNGs
ficam fora do repositório. Um único pack ativo inicialmente; nenhuma
prioridade implícita entre packs ou regra por prefixo de ID.

```json
{
  "format": "gta2-hd-pack",
  "format_version": 1,
  "profile": "exact-appearance-v1",
  "pack": {
    "id": "org.example.gta2.demo",
    "revision": 1,
    "title": "Exemplo de estrutura",
    "author": "Autor do pack",
    "license": "Licença aplicável às imagens do pack"
  },
  "source_manifest": {
    "schema": "gta2-assets",
    "schema_version": 1,
    "styles": [
      {
        "name": "bil",
        "source_sha256": "a5d64811ae4de3f4b5bbbe1f20bc905d40727186ced4e24907c9c8bbd750d77a"
      }
    ]
  },
  "entries": [
    {
      "asset_id": "gta2/sty/bil/tile/0001/default",
      "original_sha256": "c1f9578316458c2f7b80661ead61c475bfdd5aa263e225ef637354a00e18f774",
      "image": {
        "path": "textures/bil/tile/0001.png",
        "sha256": "<SHA256 dos bytes do PNG fornecido>",
        "scale": 2
      }
    }
  ]
}
```

O hash de PNG acima é um marcador explicativo. Havia em
`work/codex-hd-pack-review/sample-pack/` um exemplo sintético com arquivo e
hash reais. Ele foi apagado em 3 de dezembro de 2026, na limpeza das pastas de
teste. Para refazê-lo, basta um PNG qualquer: `image.sha256` é o SHA-256 dos
bytes do PNG. O exemplo demonstrava o contrato, sem pretender ser arte HD
utilizável.

Todos os campos mostrados são obrigatórios; campos desconhecidos são erro
na v1. `revision` é inteiro positivo; hashes são SHA256 hex minúsculo de
64 caracteres. IDs de pack usam letras ASCII minúsculas, números, ponto,
hífen e underscore, até 128 caracteres; são metadados, não caminhos.
`entries` é uma lista não vazia, com um registro por `asset_id` exato.
`styles` contém nomes únicos, exatamente os estilos usados nas entradas.

### Perfil opcional `font-restyle-v1`

`font-restyle-v1` usa o mesmo invólucro, hashes, escalas e regras de caminho,
mas permite uma imagem de tipo `font` ter a própria cobertura alpha. É para
tipografia redesenhada, não para tiles, sprites ou deltas: esses continuam
sujeitos à cobertura original. O índice compilado marca cada glifo desse
perfil; o runtime toma seu alpha novo só quando o descritor de origem não foi
composto nem modificado pelo jogo. Se perder essa identidade, usa o original.

`tools/gta2_font_pack.py` é um gerador local desse perfil. Ele renderiza uma
fonte CoreText instalada no macOS dentro da célula, baseline e altura de cada
glifo do STY, e reproduz as cores de preenchimento e contorno/sombra que
encontrar na fonte original. A fonte instalada e as imagens resultantes não
entram no repositório. Os acentuados (glifos 95–143) também são redesenhados,
na ordem lida dos próprios glifos.

### Compatibilidade com o manifesto

O vínculo é `schema_version + estilo/source_sha256 + asset_id/original_sha256`.
Não usar o hash do JSON inteiro: exportar PNGs, escolher outra pasta ou
incluir remaps muda o documento sem mudar o STY.

O consumidor resolve cada ID no manifesto gerado por `tools/gta2_assets.py`.
`original_sha256` nesse manifesto é SHA256 de `LE16(w) || LE16(h) || índices
compactos || paleta BGRA original de 1024 bytes`. Não é o hash do PNG nem
do retângulo convertido em RAM. Dimensões, categoria e paleta são obtidas do
registro resolvido, sem cópias editáveis no pack.

Exemplos de IDs existentes no esquema do manifesto:

- `gta2/sty/bil/tile/0001/default`.
- `gta2/sty/bil/sprite/car/0001/default`.
- `gta2/sty/bil/sprite/car/0001/remap-000`.
- `gta2/sty/bil/font/00/0001/default`.

Remaps só são elegíveis quando existe o registro de asset correspondente,
por exemplo após exportação com `--remap car:0`. O catálogo de paletas de
remap sozinho não basta. `default` corresponde apenas à aparência default;
não é curinga para qualquer paleta. A disponibilidade de uma paleta no
arquivo também não prova que todo modelo de carro a usa em execução.

### Imagens e aparência

- PNG RGBA8, sem animação, sem perfil ICC ou transformação de cor embutida.
  A proposta mantém valores de cor no domínio numérico legado UNORM;
  não acrescenta decodificação sRGB automática só às texturas HD. Gamma,
  luz, blending e teste de alpha continuam no caminho original.
- `scale` inteiro em `{2, 4, 8}`. Tamanho obrigatório `w*scale × h*scale`,
  sem corte, margem, trim, pivot novo ou alteração de métricas de fonte.
- Alpha binário, exatamente a máscara de índices diferentes de zero do
  asset original, ampliada por vizinho mais próximo. Sem transparência
  parcial ou buracos novos. Essa máscara não muda o modo de desenho:
  no caminho opaco, índice zero continua com a semântica opaca original;
  no caminho com color key/alpha, respeita a cobertura original.
- Sem materiais, emissivos, normal maps, alteração de geometria ou atlas
  definido pelo autor. A primeira versão só substitui cor com identidade
  comprovada; preservar ordem de desenho e amostragem por estado original.

O backend futuro deve manter dimensões e UVs lógicos. Se um retângulo
original usa slot quadrado de lado `S`, uma opção é criar um recurso nativo
de lado `S*scale`, escalando também recorte e padding. Assim a extensão UV
normalizada permanece consistente. Outro empacotamento exige transformação
de UV explícita. Bordas duplicadas, recortes e convenções de meio texel
precisam de comparação visual antes de fixar a implementação.
Nunca passar RGBA ao ponteiro guest que espera índices de 8 bits/pitch 256,
nem aumentar largura/altura guest para obter resolução HD.

### Estados que a primeira versão não substitui

O compositor de deltas (`sub_0044AEA0`, lookup `sub_004BF230`, aplicação
`sub_004C0290`/`sub_004C02D0`) combina dano, espelhamento e remap. Cada PNG
`delta/...` do manifesto representa base mais **um** delta armazenado;
não representa todas as combinações.

**Atualização (implementado):** uma entrada `delta/SSSS/NN` do pack é a
imagem HD do sprite com aquele delta, na paleta padrão. Dela só se usam os
pixels que o delta escreve. O host refaz qualquer combinação que o jogo
compõe, com os runs do próprio estilo em memória e a versão espelhada nos
bits a partir de 22. Antes de usar o HD, confere o resultado contra os
originais ×1 (o formato compilado v3 os inclui). Ordem diferente ou delta
ausente no pack: aparência original. Detalhes em
[gta2-remaster-audit.md](gta2-remaster-audit.md), "Pack HD: deltas".

**Remaps (implementado):** `tools/gta2_assets.py --remap car:N` também exporta
cada delta dos carros naquele remap, como `delta/SSSS/NN/remap-NNN`, com
variante `delta:NN:remap:N`, o número do remap e a paleta virtual. No pack, a
entrada é o sprite com aquele delta, na paleta do remap. O compilado ganha a
linha `deltar ESTILO SPRITE DELTA REMAP CHAVE L A ESCALA SHA rgba orig`. A
chave é a paleta virtual, a mesma que o cache de composição do jogo guarda
em +0x12. O host usa o sprite e os deltas daquele remap e confere tudo contra
os originais ×1 na paleta do remap.

Tiles animados podem usar o ID do frame original apenas quando a origem
estiver comprovada. As 32 posições adicionais do runtime, além dos 992
tiles de disco locais, não ganham IDs artificiais. Buffers de trabalho,
recortes de fontes e sprites user só usam HD quando sua origem e recorte
exatos forem rastreados; qualquer mutação desconhecida invalida a associação.

### Validação e limites propostos

Um validador futuro deve rejeitar o pack inteiro antes de ativá-lo quando
houver estrutura inválida, ID duplicado/desconhecido, estilo ou hash
incompatível, dimensões/alpha incorretos ou arquivo malformado. Pack esparso
é permitido: assets não declarados e estados não suportados usam o original.

Paths são relativos ao diretório do pack, ASCII minúsculo com `/`, únicos
também após case folding; sem caminho absoluto, `..`, segmentos vazios,
backslash, URL ou symlink. Resolver e verificar contenção antes de ler.
Conferir hash do arquivo, assinatura/CRC PNG, dimensões e limites antes de
alocar; depois decodificar e verificar formato e máscara. Não executar
scripts do pack. ZIP seria só transporte, fora deste contrato de carga.

Limites iniciais para revisão, **ainda sem medição**: 16 MiB de JSON,
16.384 entradas, lado de imagem até 4096, arquivo e imagem decodificada até
64 MiB cada, total de PNGs até 512 MiB. Cache GPU proposto de 256 MiB e
staging de 64 MiB, limitáveis pelo host, sem override do autor. Exceder o
cache provoca descarte/reupload seguro; não altera a identidade do asset.

Antes de integrar: validar um pack offline com casos negativos; rastrear
frontend/cidade, remaps, animação e invalidações; comparar pixels com pack
desligado e com substituição idêntica ampliada; testar dano e fontes;
medir memória, upload e GPU em 4K. Replay/ticks/RNG devem permanecer iguais.
Não há schema JSON nem carregador implementado nesta proposta.
