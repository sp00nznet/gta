# GTA 2 no tablet Android do dono, com Vulkan: desenho e etapas

Data: 12 de dezembro de 2026.

Estado: proposto. As regras A1 a A8 do controlador já valem e estão copiadas em "Restrições".

## Intenção

O dono pediu: "Quero conseguir jogar esse GTA 2 3D funcionando no Android com o meu [tablet]... Vulkan para poder funcionar com Android... vai testando sozinho, cria os scripts sozinho para testar, porque eu não vou conseguir."

Hoje o GTA 2 recompilado roda nativo no macOS ARM64, com Direct3D e o 3D sobre Metal. Este desenho leva o mesmo jogo ao tablet do dono, em etapas. Cada etapa termina jogável e é verificada por scripts nossos, por adb, sem o dono rodar nada.

Pesquisa usada (só leitura, já feita):
- `.superpowers/sdd/gta2-android-research/pipeline.md`: como os outros ports Android do dono (resistance-recomp, pes13-recomp) compilam, empacotam, mandam dados e testam neste mesmo tablet.
- `.superpowers/sdd/gta2-android-research/portability.md`: o que no GTA 2 é portável, o que é só do macOS, o bloqueio de `RECOMP_MEM_BASE` e o caminho em etapas.

## O aparelho

| Item | Valor |
|---|---|
| Modelo | Lenovo TB390FU, serial adb `HND2UPL6`, SM8735P (Snapdragon 8s Gen 4) |
| Sistema | Android 16 (SDK 36), kernel 6.6, páginas de **4 KB**, espaço de usuário de **39 bits** (512 GiB) |
| GPU | Adreno 825, Vulkan 1.3.284, BC1-3, dynamic rendering, push constants de 256 B |
| Tela | 2190x3504 retrato nativo, 3504x2190 em paisagem, 360 dpi |
| Memória | 11,8 GB de RAM, 157 GB livres em `/data` |
| Fontes | `/system/fonts` tem `DroidSans.ttf`, `DroidSans-Bold.ttf`, `NotoSerif-*.ttf`, `DroidSansMono.ttf`, `Roboto-Regular.ttf` (lido por adb em 2026-12-12) |

## O que se sabe

- **A tradução compila para Android como está (H).** `gen_gta2`, `gen_dmavideo` e `gen_d3ddll` só incluem `recomp_types.h`, `recomp_funcs.h`, `<math.h>` e `<string.h>`. Não há asm, `__APPLE__` nem `long double`.
- **O win32hle já é portável (H).** Tudo é C sobre SDL2 e POSIX, menos `d3d_metal.m`. Ele já roda em Linux de 64 bits. O Direct3D por software (`d3d_raster.c`, em faixas por núcleo) não precisa de GPU, e o `gta2_main.c` já tem o interruptor `GTA2_SOFTWARE_D3D=1`.
- **O bloqueio (H).** `RECOMP_MEM_BASE=0x100000000000` (16 TiB) fica acima do espaço de 39 bits do tablet. `guest_mem.c` reserva os 4 GB do jogo exatamente nessa base, com `MAP_FIXED_NOREPLACE` no Linux, e chama `hle_fatal` se não conseguir. Só a base precisa mudar no Android. Isso pede recompilar a tradução, não traduzir de novo: o valor só aparece em `CMakeLists.txt` e em `guest_mem.c`.
- **A receita Android do pcrecomp não resolve a base (H).** `ports/recipes/build_android.sh` e `android.Dockerfile` servem o SkiFree, que é uma decompilação sem memória de convidado. Eles usam Gradle e SDL2 2.32.10, e não têm nada sobre `RECOMP_MEM_BASE`. O que se aproveita da receita é só a escolha do SDL2 2.32.x.
- **O que é só do Mac (H).**
  - Os 15 arquivos `.m` do host e o `d3d_metal.m` preparado (Metal, MetalFX, AppKit).
  - `mach_vm_read_overwrite` em `gta2_diagnostics.c`, `gta2_replay.c` e `gta2_hd.c`. O quarto uso fica em `gta2_view3d.m`.
  - CommonCrypto em `gta2_hd.c`.
  - `hle_exe_path`, que no Android devolve `/system/bin/app_process64`. Por isso o ini e tudo que fica "ao lado do programa" se perdem.
  - Fontes: `hle_font_file` não procura em `/system/fonts`.
- **O que liga o C portável ao Metal (H, `nm` dos objetos do Mac, 2026-12-12).** São 51 símbolos, definidos nos `.m` e usados pelo C:
  - por `gta2_main.c`: `gta2_present_*`, `hle_metal_*`, `hle_d3d_metal_enable` e os `gta2_view3d_*_start/_exit`;
  - por `gta2_lighting.c`: `hle_metal_lights`, `hle_metal_lit_prim` e `hle_metal_pixel_lights`;
  - por `gta2_controls3d_host.c`: `gta2_view3d_cam_yaw` e `gta2_view3d_drawn`;
  - pela tradução: os ganchos `gta2_view3d_*` e `gta2_world_drawn`.
- **O caminho dos outros ports funciona neste tablet (H).** É NDK r30 com CMake e Ninja, sem Gradle: `javac`, `d8`, `aapt2`, `zipalign -P 16` e `apksigner`, com a chave de depuração. Os dados vão para `files/` do app por `run-as` e tar. A entrada é de teste por arquivo (`pad.txt`), os logs vão para o logcat e para um arquivo, e as capturas saem por `screencap`.

## Objetivos

1. **Etapa 0, este plano.**
   - O GTA 2 em 2D abre no tablet pelo Direct3D por software do win32hle sobre SDL2.
   - Chega ao menu e entra num jogo.
   - É jogável com controle (e com teclado, se houver um), com som.
2. **Etapas seguintes.**
   - Toque, filmes Bink e pausa/retomada.
   - Direct3D sobre Vulkan.
   - O 3D sobre Vulkan.
   - Os efeitos de imagem e um upscaler.
3. **Teste automático.** Cada etapa é verificada por scripts em `tools/android/`, por adb, com evidência gravada: capturas, log e uma linha PASS/FAIL.

## Não-objetivos

- Play Store, chave de release, outros aparelhos ou ABIs (x86_64, 32 bits).
- Vulkan, MoltenVK ou qualquer mudança de comportamento no Mac.
- GLES como caminho de desenho do jogo. O renderizador interno do SDL2 no Android (GLES2) só apresenta o quadro na etapa 0.
- O refactor que tiraria a lógica sem GPU dos `.m` do Mac. Ele fica para o plano da etapa 3 (A3).
- Rede multijogador testada no tablet.
- Root, armazenamento compartilhado e permissões de armazenamento.

## Restrições (decisões do controlador, obrigatórias)

- **A1, isolamento.**
  - Vulkan só no alvo Android. O Mac continua só Metal, com comportamento idêntico.
  - O código do Android fica em arquivos novos (`src/android/`, `android/` para a casca do app, `tools/android/` para os scripts), mais ramos `if(ANDROID)` no CMake.
  - Um arquivo compartilhado só muda por blocos `#ifdef __ANDROID__`, ou por uma troca que deixa o caminho do Mac equivalente byte a byte em comportamento.
  - O portão do Mac passa depois de toda tarefa que toque um arquivo compartilhado: `cmake --build build-macos -j8` com todos os alvos, `gta1` incluído, mais `ctest --test-dir build-macos`.
  - GTA 1 e London não podem ser prejudicados.
- **A2, etapas.**
  - **Etapa 0:** o 2D abre pelo Direct3D por software sobre SDL2, chega ao menu e a um jogo, é jogável com controle (e com teclado, se houver) e tem som.
  - **Etapa 1:** toque, Bink e pausa/retomada.
  - **Etapa 2:** Direct3D sobre Vulkan.
  - **Etapa 3:** o 3D sobre Vulkan.
  - **Etapa 4:** efeitos de imagem e upscaler.
  - Este desenho cobre todas as etapas em resumo. O plano cobre só a etapa 0.
- **A3:** mover a lógica sem GPU dos `.m` para C compartilhado fica para o plano da etapa 3, porque o 3D do Mac ainda está sendo corrigido nesta semana.
- **A4, dados.**
  - Os dados vêm das cópias do dono: `gta2-game/extracted`, `gta2.exe` e as DLLs traduzidas.
  - Um script manda tudo para o diretório interno do app, como no resistance. Nunca vão para o APK nem para o git.
  - Pacote: `io.github.gta2recomp`.
  - O ini do Android é gerado pelo script de envio, com padrões de tablet: a resolução nativa escalada, 60 fps e sem MetalFX.
- **A5, a bancada de teste é nossa, em `tools/android/`.**
  - Scripts para compilar, empacotar e instalar, mandar dados, abrir, seguir o log, capturar a tela, injetar o controle por arquivo e parar.
  - Um script de fumaça que abre o jogo, espera o menu, entra num jogo por entrada scriptada, anda por alguns segundos e guarda capturas e log como evidência, com uma linha PASS/FAIL tirada de marcadores do log.
  - Tudo é automatizável por adb.
- **A6, sem stub nem gambiarra.** O que só existe no Mac (pacotes HD por CommonCrypto, a apresentação por AppKit, MetalFX) sai do Android com uma linha de log clara, ou ganha uma implementação portável de verdade. Nunca um retorno falso.
- **A7, `RECOMP_MEM_BASE`.** Uma base dentro dos 39 bits, justificada pela reserva de `guest_mem.c`. Pede recompilar a tradução, não traduzir de novo.
- **A8, testes neste item.**
  - Rodar no tablet é permitido em toda tarefa cuja entrega precise disso, por pouco tempo, pelo slot (`zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "WHAT (recomp-new-worl): ~N min" CMD`). O slot pede o Mac na tomada.
  - No tablet o jogo roda com som, porque o som é entrega da etapa 0. `GTA_AUDIO_MUTE=1` continua valendo para os testes do Mac.
- **Commits:** em inglês, no estilo do repositório ("GTA2 on Android, stage 0: ..."), sem linha de atribuição. Nada de `git stash`.

## Abordagens consideradas

### Para o Vulkan (etapas 2 e 3)

1. **Um conjunto de arquivos Vulkan só do Android, espelhando o Metal arquivo por arquivo (recomendado).**
   - `d3d_vulkan.c` espelha `d3d_metal.m`, `gta2_present_vk.c` espelha `gta2_metal_present.m` com `gta2_present_hle.m`, e `gta2_view3d_vk.c` e os módulos espelham `gta2_view3d*.m`.
   - Tudo fica sobre um pequeno ajudante em C, com a forma do Metal, sobre Vulkan 1.3:
     - um encoder com pipeline, bytes (push constants), buffer e textura (push descriptors) e draw;
     - passes com load e store (dynamic rendering);
     - um anel de buffers por quadro;
     - textura com upload e mipmaps;
     - blit e compute;
     - avisos de término por timeline semaphores.
   - No Adreno 825 a correspondência é quase 1 para 1. Os shaders são reescritos uma vez em GLSL 450 e compilados no Mac na hora do build (`glslangValidator`, já em `/opt/homebrew/bin`) para SPIR-V embutido em cabeçalhos C. O aparelho nunca compila shader.
   - Por que: o Mac não muda (A1). As mudanças diárias do 3D no Mac continuam fáceis de repetir no Android, porque os arquivos são paralelos.
2. **Uma abstração de GPU compartilhada pelos dois sistemas (rejeitada).** Ela obrigaria a reescrever os `.m` do Mac sobre a abstração. O Mac mudaria, o que fere A1, e isso no meio do trabalho diário no 3D.
3. **Desenhar o jogo por GLES através do SDL_Renderer ou do ANGLE (rejeitada).** O dono pediu Vulkan. O GLES2 do SDL não tem compute, MRT com alvo inteiro nem push constants, e o 3D precisa de todos eles.
4. **Traduzir MSL automaticamente para SPIR-V (impossível).** Não existe compilador MSL→SPIR-V de produção. O `spirv-cross` só vai no sentido contrário. Ele serve para conferir: o GLSL novo passado para MSL é comparado com o MSL de hoje.

### Para a etapa 0

- **A casca do app: o caminho manual do resistance (escolhido) contra o Gradle da receita do pcrecomp.** O manual já funciona nesta máquina e neste tablet, não baixa nada e gera um APK depurável, que o `run-as` exige. O Gradle baixaria um ecossistema e não traria nada que o GTA 2 use.
- **Os 51 símbolos do Metal: um arquivo Android "sem GPU" (escolhido) contra `#ifdef` espalhados em `gta2_main.c`.** O arquivo `src/android/gta2_android_nogpu.c` define cada símbolo com o comportamento que o Mac tem quando não há GPU (o caminho por software que o próprio Mac já tem).
  - Exemplos: `gta2_present_start` devolve -1 ("frames through memory"); `gta2_present_direct` devolve 0; `gta2_view3d_drawn` devolve 0; `hle_metal_fault` devolve 0, que quer dizer "não é uma trava preguiçosa".
  - Uma função que pede um recurso ausente registra uma linha clara e responde que não fez, como `gta2_present_load_lut` devolvendo -1. Nenhuma diz que fez o que não fez (A6).
  - A tradução chama os ganchos do 3D, e eles precisam existir. O `gta2_main.c` não muda: o Android o compila com `main` renomeado por definição do compilador.

## As etapas

| Etapa | Entrega | Marco verificável |
|---|---|---|
| **0** (este plano) | `libmain.so` com a tradução, o win32hle (Direct3D por software) e o C portável do host; APK; dados enviados; controle por arquivo; fumaça | `tools/android/smoke.sh` dá `SMOKE PASS`: menu alcançado, jogo iniciado, o boneco anda pelo controle, Esc do teclado abre a pergunta de sair, mixer aberto e um player ativo no `dumpsys audio`, capturas não pretas, nenhuma falha |
| **1** | Sobreposição de toque (um joystick virtual do SDL, como o TouchPad do resistance, com botões para F9/F10/Esc); ffmpeg mínimo do NDK para Bink; pausa e retomada (superfície perdida, áudio e relógio parados); menu F10 legível no tablet; voltar = Esc | fumaça com toque por `adb shell input`, um filme do jogo tocado com som, um ciclo de segundo plano e volta sem travar nem pular a lógica |
| **2** | 2a: o ajudante Vulkan e `d3d_vulkan.c` (o `d3d_gpu_t`), com os quadros descendo à memória e o apresentador do SDL mantido. 2b: apresentação direta pelo Vulkan (a janela é do Vulkan, `hle_screen_gl = 2`; o menu e a sobreposição compostos pelo host), mais os ganchos do GTA 2 (travas, texturas, `tri_hook`, `copy_texels`, `at_target`) | a fumaça em resolução nativa a 60 fps; comparação de quadros com o software (a mesma régua do Mac, 95% dentro de 16 níveis) |
| **3** | o 3D sobre Vulkan: primeiro o passe da cidade, depois os módulos na ordem aprovada pelo dono (carros, pessoas, objetos, efeitos e sombras, céu e noite, chuva, coronas, marcas e radar, água); os caches do GTA III enviados (27 MB). A decisão A3 é tomada no plano desta etapa | a verificação de cima (`GTA2_3D_CHECK=topdown`) e as repetições por tick iguais às do Mac |
| **4** | presets, bloom, LUT, Lanczos, FXAA/SMAA (do SMAA de referência em GLSL), luz por pixel, AO, aniso, sombras suaves, um upscaler no lugar do MetalFX (Snapdragon GSR ou FSR1, escolha do dono), pacotes HD | capturas comparadas com o Mac em cada efeito; fps medido |

Caminho crítico: 0, depois 2a, 2b e 3. As etapas 1 e 4 podem correr ao lado do Vulkan.

## Decisões da etapa 0

- **D1, base da memória: `RECOMP_MEM_BASE=0x2000000000ull` (128 GiB) só no Android.**
  - `guest_mem.c` reserva 4 GiB `PROT_NONE` com `MAP_NORESERVE`, e com `MAP_FIXED_NOREPLACE`, porque o bionic define `__linux__`. Se algo já ocupa a faixa, o jogo para com uma mensagem e nunca sobrescreve o mapeamento.
  - Num espaço de 39 bits (topo em `0x8000000000`), o kernel mapeia de cima para baixo a partir de logo abaixo da pilha. A aleatoriedade do ARM64 de 39 bits vai a no máximo 24 bits de páginas de 4 KB, ou seja, 64 GiB, e os mapeamentos começam acima de uns `0x6f00000000`.
  - O ART guarda a imagem de boot e o heap Java abaixo de 4 GiB, por causa das referências comprimidas.
  - A faixa [128 GiB, 132 GiB) fica longe dos dois, com uns 316 GiB de folga.
  - A base é alinhada a 4 GiB (logo também aos 64 KB de `GRAN`) e cabe num só `MOVZ #0x20, LSL #32`, como a do Mac. Também serve a kernels de 48 bits e de páginas de 16 KB.
  - Uma opção do CMake (`GTA2_ANDROID_MEM_BASE`, vazia = base escolhida em tempo de execução por `g_mem_base`) é a saída se um aparelho recusar a faixa.
  - A cola do Android reserva a memória antes de qualquer outra coisa do jogo e registra a linha de `/proc/self/maps` que a cobre.
- **D2, pacote, dados e ini.**
  - O pacote é `io.github.gta2recomp`. A atividade é `GTA2Activity`, um `SDLActivity` do SDL2 2.32.10.
  - Os dados ficam em `files/gta2/game/`: `gta2.exe`, `d3ddll.dll`, `Dmavideo.dll` e `data/`, uns 385 MB. A pasta `player/` só vai na primeira vez.
  - O ini é `files/gta2/gta2-android.ini`. O nome muda por `#ifdef __ANDROID__` em `gta_menu.c`.
  - `hle_exe_path` passa a valer `files/gta2/gta2`, por um patch preparado só do Android em `kernel32.c`, que lê `HLE_EXE_PATH`.
  - Padrões do ini:
    - `res=1752x1095`, a nativa em paisagem dividida por 2, mostrada em pixels inteiros (`scale=integer`);
    - `fps=60`, `widescreen=1`, `mode3d=off`;
    - `picture=Classic`, `aa=off`, `scaler=off`;
    - `fullscreen=1`.
  - Regra de desempenho: se a fumaça medir menos de 50 quadros por segundo andando, o padrão passa para `1168x730` (a nativa dividida por 3). Se ainda ficar abaixo, `fps=30`. A medida e a escolha ficam em `docs/android.md`.
- **D3, entrada de teste.**
  - Com `GTA2_PAD_FILE` no `env.txt`, a cola liga um controle virtual do SDL (`SDL_JoystickAttachVirtualEx`, tipo gamecontroller). O `gta_pad.c` o enxerga como um controle comum, então o teste exercita o mesmo caminho de um DualSense.
  - O estado vem de `files/pad.txt` (`SEQ BOTOES LX LY MS`). Ele é escrito por adb com troca atômica e volta ao neutro depois de `MS`.
  - O teclado do Android é testado por `adb shell input keyevent`. O acelerômetro nunca vira joystick (`SDL_HINT_ACCELEROMETER_AS_JOYSTICK=0`).
- **D4, evidência por estado do jogo.**
  - `GTA2_STATE_LOG`, o log JSON de `gta2_diagnostics.c` com uma amostra por segundo, dá menu, jogo, posição, ações seguradas e pergunta de sair.
  - As leituras checadas usam `process_vm_readv(getpid())` no lugar de `mach_vm_read_overwrite`. Ele devolve EFAULT em página não legível.
  - A fumaça reaproveita `observations()` de `tools/audit_gta2_macos.py`, sem duplicar a régua.
- **D5, o que fica de fora na etapa 0, com log.**
  - **3D:** os itens 3D, Picture, Anti-aliasing e Resampling somem do F10 no Android. F9 e `mode3d=on` registram `[3d] the 3D view needs Vulkan (Android stage 3)...`.
  - **Pacotes HD:** `gta2_hd_start` recusa com `[hd] HD packs need Direct3D on the GPU (Android stage 4): not loaded`. O resto de `gta2_hd.c` compila de verdade: SHA-256 portável e leitura checada.
  - **Bink:** compila sem ffmpeg. O `bink.c` do win32hle já encerra cada filme na hora quando não há decodificador, e a cola registra isso.
  - **MetalFX:** não existe no Android, e o seletor some do menu.
- **D6, log.** O stdout e o stderr vão por um pipe para o logcat (tag `GTA2`) e para `files/log/gta2-last.log`. A execução anterior fica em `gta2-prev.log`.
- **D7, pilha.** O jogo roda numa pthread de 64 MB. A pilha do `SDLThread` é a padrão do Java, e o Mac dá 8 MB ao `main`.

## Riscos

1. **A faixa da memória ocupada em algum boot.** A reserva falha com mensagem clara. A saída é `GTA2_ANDROID_MEM_BASE` vazio (mais lento) ou outra base, medindo antes.
2. **Desempenho do rasterizador por software nos núcleos do tablet.** No Mac são 6,8 ms a 1080p. Aqui se espera de 2 a 3 vezes mais. A regra de D2 decide a resolução pela medida.
3. **`process_vm_readv` barrado pelo seccomp dos apps.** Ele está na lista do bionic, mas, se for barrado, o app morre com SIGSYS no autoteste da cola. A alternativa sem syscall nova é o truque de `write()` num pipe, que devolve EFAULT para página ilegível.
4. **Dois dispositivos de áudio do SDL ao mesmo tempo** (o mixer e o `dsound.c`). Backends antigos do SDL no Android só aceitavam um. Na etapa 0 os filmes não tocam, e o risco volta na etapa 1.
5. **SDL2 de verdade no Android contra sdl2-compat sobre SDL3 no Mac.** Diferenças de comportamento são possíveis em janela, teclado e controle. A fumaça cobre o caminho principal.
6. **O menu F10 pequeno** (fonte de 16 px numa tela de 2190 px de altura). É legível de perto, e a etapa 1 escala o menu.
7. **Segundo plano** (superfície do GLES perdida, relógio do jogo andando). O SDL bloqueia o laço na pausa, mas a etapa 0 não testa isso. É da etapa 1.
8. **Build e disco.** São 41 MB de C traduzido. A primeira compilação do NDK é lenta, e o script recusa com menos de 6 GB livres. A worktree não tem `src/recomp/`, que é ignorado pelo git: ela é copiada da pasta principal.

## O que fica para quem constrói

- O corpo de cada arquivo novo, dentro das assinaturas, dos marcadores de log e dos valores fixados no plano.
- O mecanismo exato para `<SDL2/SDL.h>` e `<SDL2/SDL_ttf.h>` resolverem no build do NDK.
- Os tempos de espera da fumaça, dentro dos limites do plano.
- A escolha da fonte do Android para cada face, dentro da lista de `/system/fonts` fixada no plano.
- Decisões do dono que não bloqueiam a etapa 0:
  - A3, no plano da etapa 3;
  - o caminho da apresentação na 2b;
  - o upscaler da etapa 4;
  - o desenho dos botões de toque na etapa 1.
