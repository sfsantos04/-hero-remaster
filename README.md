# H.E.R.O. remaster iOS — disassembly + arte moderna sobre o ROM original

Porte do **H.E.R.O.** (Activision, 1984, Atari 2600) para iPhone. O jogo roda o
**cartucho original** num núcleo 6507+RIOT+TIA escrito em C (``core/hero.c``);
o renderer (``core/render.c``) troca a apresentação por arte moderna: caverna
de rocha texturizada com luz nas arestas, sprites ilustrados, feixe de laser com
brilho e HUD novo (POWER dourado, dinamites, vidas, score, nível).

O disassembly público (Omegamatrix) foi extraído e conferido byte a byte contra
o ROM que o operador enviou (sha1 ``282f94817401e3725c622b73a0c05685ce761783``).

## O que veio do ROM (com prova)

| dado | fonte | prova |
|---|---|---|
| disassembly completo | ``ref/hero.asm`` (milnak/atari-vcs-disassembly, Third Party/H.E.R.O. - Omegamatrix) | 1474/1474 bytes de dados conferidos contra o ROM (banco 0 em 0x0000, banco 1 em 0x1000) |
| sprites 8 px (herói, morcego, aranha, criatura, dinamite, explosão, sobrevivente, luz, vidas, POWER) + dígitos 0-9 | ``tools/extract_hero.py`` → ``tools/hero_tables.json`` | 337/337 bytes conferidos contra o ROM |
| tabelas de nível (PF0/PF1/PF2, Mid/TopBot PF1/PF2, BreakableWallTab, screen_start/end, last_room, cores, placar por energia, SelectLevelTab, InitializeTab, rise_table) | ``tools/hero_tables.json`` | idem |
| regras de jogo, colisões, placar, energia, níveis | executados pelo próprio código 6502 do ROM | ``core/hero_test.c``: 14/14 |

Endereços de RAM usados pelo HUD moderno (extraídos do asm):
``$AB`` = barra de energia 0..81 (``$51``), ``$B2`` = contagem de dinamite (6),
``$B3`` = vidas (4 → 3 ícones), ``$B7-$B9`` = placar BCD, ``$F5`` = nível,
``$AD`` = 0 em jogo / !=0 na intro.

## Núcleo (``core/hero.c``)

- CPU 6502/6507 ciclo a ciclo (tick por ciclo de barramento; ``-Werror``).
- RIOT (TIM64T/TIM8T/TIM1T/T1024T, SWCHA/SWCHB, INPT4), RAM 128 B espelhada na pilha.
- Bankswitch **F8** (8 KB): hotspot em ``$1FF8/$1FF9`` em leitura e escrita.
- TIA por color clock: playfield 40 bits (reflect/score/priority), P0/P1 com NUSIZ
  (cópias/escala), REFP, VDEL (shuffle P0↔P1/BL), M0/M1/BL, colisões
  (CXM0P..CXPPMM, ``$06/$07`` etc.), ``WSYNC``, ``RESPx``/``HMOVE`` com a tabela
  ``CompleteMotion`` do Stella 2.8.1.
- Vídeo 160×192 em ``fb[262][160]`` + camadas por pixel (``fb_mask``, ``fb_g0/g1``,
  ``fb_p0x/p1x``) para o renderer; áudio no canal TIA (porte de
  AudioChannel/Audio do Stella, como no projeto megamania-ios).

## Renderer moderno (``core/render.c``)

- Fundo escuro com vinheta e granulado; campo 160×192 escalado para 1080 px.
- Paredes: máscara PF do TIA com bordas orgânicas (warp por ruído), textura de
  rocha gerada por IA (``assets/raw/rock.jpg``), brilho quente nas arestas de cima,
  sombra embaixo e vinheta.
- Sprites: quads extraídos das máscaras P0/P1 do frame; o padrão de linhas GRP é
  casado com as tabelas do ROM (``core/rom_sprites.h``) e vira o asset
  correspondente (herói, morcego, aranha, cobra, sobrevivente, dinamite,
  explosão, lampião). Quads sem casamento com altura ≥18 linhas são o herói.
- Laser: quando o jogo está em partida e o botão está pressionado (``$F3 != $FD``),
  desenha um feixe do cano até a primeira parede (raycast na máscara PF) com núcleo
  claro, halo vermelho e faíscas animadas no impacto.
- HUD no rodapé: rótulo POWER + barra dourada (energia ``$AB``/81, ponta vermelha),
  ícones de vidas (``$B3-1``) e dinamites (``$B2-1``), SCORE BCD e LEVEL no topo.
- Intro (``$AD != 0``): título "H.E.R.O." + "MOVE TO START".

Arte: ``scripts/gen_art.py`` (Pollinations/FLUX) baixa os sprites com fundo verde;
``scripts/prep_art.py`` faz o keying por flood-fill de borda, mantém o maior
componente, encaixa nas caixas e emite ``assets/bin/*.rgba`` + ``manifest.h``;
glifos do HUD são fatiados da DejaVuSans-Bold. Fallback procedural a partir dos
bitmaps do ROM se faltar arte.

## App iOS (``App/``, Swift + UIKit/CoreAnimation)

- ``HeroView``: renderiza o buffer RGBA 1080×1920 a 60 fps (CADisplayLink),
  lê os assets ``*.rgba`` do bundle e o ROM ``hero.a26`` do bundle (ou de
  Documents/hero.a26 — Arquivos › HERO, com UIFileSharingEnabled).
- Toque: arrastar na metade esquerda = direção (8 vias por limiar); toque na
  metade direita = laser (``INPT4``). Piloto automático até o primeiro toque
  (segura "cima" para entrar no jogo e depois alterna direção/tiro) para as
  capturas do simulador.
- Compartilhado com o CLI Linux: ``core/snap.c`` gera o mesmo frame em PPM.

## O que é aproximação / limitação conhecida (não é byte-exato)

- **Posicionamento fino do TIA**: modelo de ``RESPx`` (x = (hpos-72)+5, ou 3 em
  HBLANK) e ``HMOVE`` pela tabela CompleteMotion do Stella 2.8.1, sem os atrasos
  de fila do TIA moderno. O frame renderizado bate em estrutura com capturas
  reais (paredes, HUD, sprites), mas **não houve diff quadro a quadro contra o
  Stella**. Sintoma observado: o herói aparece deslocado para a direita na
  tela e o teste de colisão P1×PF fica sempre ativo, o que prende o herói nas
  "trilhas" verticais do jogo ao subir; movimento horizontal fica limitado.
  Isto é o primeiro ponto a corrigir (comparar ``fb_mask`` com o Stella).
- **Identificação de sprites** por casamento de padrão GRP: inimigos/objetos cujo
  gráfico é gerado em tempo de execução (tiras de nível) caem na heurística de
  altura e podem sair com o asset errado.
- **Laser**: o ROM desenha só um flash curto; o feixe longo até a parede é
  invenção visual do renderer (a colisão/lógica continua a do ROM).
- **Arte**: sprites de IA (FLUX) com keying automático; o sprite de dinamite
  saiu parecido com um sinalizador; o morcego/cobra/aranha só aparecem quando o
  nível os desenha. HUD/nível/score são redesenhados por glifos, não os do ROM.
- **Som**: o núcleo gera amostras (14 kHz, 1 por scanline), mas o app ainda não
  toca áudio (sem AVAudioPlayer).
- **Modos de jogo**: só o jogo 1 (variação padrão do boot). SELECT/RESET não
  estão mapeados na interface.
- **Rom não versionado** (``.gitignore``); no CI vem do segredo
  ``HERO_ROM_B64`` (base64 do ``hero.a26``).

## Rodar localmente (Linux)

```bash
# tabelas + verificação contra o ROM
python3 tools/extract_hero.py && python3 tools/gen_sprites_header.py

# testes do núcleo (usa ref/full/hero.a26)
gcc -std=c99 -Wall -Wextra -Werror -O2 -Icore -Iassets/bin \
  -o hero_test core/hero.c core/render.c core/appglue.c core/hero_test.c && ./hero_test

# preview com o renderer moderno
gcc -std=c99 -O2 -Icore -Iassets/bin -o snap core/hero.c core/render.c core/snap.c
./snap ref/full/hero.a26 420 "reset:5:10,up:20:120" out.ppm

# arte (se assets/raw existir)
python3 scripts/prep_art.py
```

## Build iOS (CI)

``.github/workflows/ios.yml``: job ``core`` (extração + testes C no Ubuntu) e job
``ipa`` (macos-15: xcodegen, build iphoneos → IPA sem assinatura, build simulador,
boot, capturas em ``docs/sim/``, release ``build-<run>`` com IPA + PNGs).

Antes do primeiro push:
1. Criar o repositório público (sem README) no GitHub.
2. Adicionar o segredo ``HERO_ROM_B64`` = ``base64 -w0 ref/full/hero.a26``.
3. ``git push`` na branch ``main``.

Instalação no aparelho: Sideloadly, SideStore ou ESign.
