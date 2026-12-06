# BaffaNes

A Nintendo Entertainment System (NES, NTSC) emulator in C++ with SDL2: the 2A03 CPU (6502 core without decimal mode, plus the APU), the 2C02 PPU, two controllers and the cartridge mappers most games use.

It grew out of the Atari 2600 emulator of the Baffa-6502 project and uses the same 6502 core, built here as the 2A03 (`NES_CPU`: no BCD).

## Build

```
make            # with SDL2 (sdl2-config must be in the PATH)
make SDL=0      # headless: only --nowindow with --frames/--shot
```

## Run

```
./bin/baffanes roms/baffademo.nes
./bin/baffanes game.nes --scale 4
./bin/baffanes game.nes --nowindow --frames 300 --shot 300 frame.bmp --input "120:start,130:-"
```

| option | |
|---|---|
| `--scale N` | window scale (default 3; the window keeps the 8:7 pixel aspect) |
| `--shot N FILE` | save frame N as a BMP |
| `--frames N` | quit after N frames |
| `--nowindow` | no window and no sound (for tests) |
| `--input LIST` | buttons of controller 1 from a frame on, e.g. `60:start,70:-,90:a+right` |
| `--trace` | CPU trace on stderr |

Battery-backed games keep their PRG RAM in a `.sav` file next to the ROM.

## Controls

| | controller 1 | controller 2 |
|---|---|---|
| D-pad | arrows | W A S D |
| A / B | X / Z | K / J |
| Select / Start | Right Shift / Enter | U / I |

SDL game controllers work as controllers 1 and 2. F2 reset, F9 power off and on, F11 pause, F12 screenshot, Esc quit.

## Hardware

| | |
|---|---|
| CPU | 2A03 at 1.789773 MHz: all official and unofficial 6502 opcodes, no decimal mode, page-crossing and branch cycles, interrupts polled before the last cycle of an instruction (an NMI enabled by the last write of an instruction, CLI and PLP take effect one instruction later) |
| memory | 2K RAM mirrored to $1FFF, PPU registers mirrored to $3FFF, APU and I/O at $4000-$4017, cartridge from $4020; unmapped reads return the last bus value |
| PPU | 341 dots x 262 lines, three dots per CPU cycle, the PPU runs up to the cycle of each register access. Scrolling with the internal v/t/x/w registers; each visible line is drawn at its start, so splits made with $2005/$2006 between lines work. Sprite 0 hit at its dot, the sprite overflow flag with the hardware bug, 8x16 sprites, left column masks, grayscale and color emphasis, the read race at the start of vblank, odd frames one dot shorter |
| APU | two pulse channels (envelope, sweep, length), triangle (linear counter), noise, DMC (samples read from the bus, IRQ), frame counter in 4 and 5 step modes with the frame IRQ, non-linear mixer, output filtered down to 44.1 kHz |
| OAM DMA | $4014: 256 bytes, the CPU waits 513 or 514 cycles |
| controllers | $4016/$4017 with strobe; after eight reads they return 1 |

## Mappers

| | |
|---|---|
| 0 | NROM (16K or 32K PRG) |
| 1 | MMC1 / SxROM (PRG modes, 4K/8K CHR, mirroring, SUROM 512K), consecutive-cycle writes ignored |
| 2 | UxROM |
| 3 | CNROM |
| 4 | MMC3 / TxROM: PRG and CHR banks, mirroring, scanline IRQ counted on the rising edges of PPU A12 (background, sprite and $2006/$2007 addresses) |
| 7 | AxROM (single-screen mirroring) |
| 11 | Color Dreams |
| 66 | GxROM |

CHR RAM is used when the file has no CHR ROM; iNES and NES 2.0 headers, trainers and four-screen nametables are read.

## Tests

`roms/baffademo.nes` is a small demo cartridge made for the emulator (`roms/baffademo.asm`, built with `python3 tools/mkdemo.py`): a ball moved with the D-pad over a title screen, A beep, B noise, Select color scheme, Start scrolling.

```
sh tests/run_tests.sh                    # unit tests of the mappers and the demo cartridge
sh tests/run_tests.sh nes-test-roms      # also the public test ROMs
```

With the test ROMs of https://github.com/christopherpow/nes-test-roms:

| test | result |
|---|---|
| nestest (CPU, official and unofficial opcodes) | passed |
| instr_test-v5 official_only, instr_timing, branch_timing_tests, cpu_timing_test6 | passed |
| ppu_vbl_nmi 01-06, 08-10 | passed (07 nmi_on_timing fails) |
| sprite_hit_tests (all 11), sprite_overflow_tests 1, 2, 4, 5 | passed (3 timing fails) |
| blargg_ppu_tests palette_ram, sprite_ram, vram_access; oam_read | passed |
| mmc3_test_2 1, 2, 3, 5 | passed (4 scanline_timing fails) |
| apu_test 1-8 | passed |
| cpu_interrupts_v2 1-cli_latency | fails (#5) |

## Files

| | |
|---|---|
| `src/6502.cpp` | 6502 core, built as the 2A03 (`NES_CPU` in `include/6502.h`) |
| `src/ppu.cpp` | PPU 2C02 |
| `src/apu.cpp` | APU |
| `src/cart.cpp` | iNES loader and mappers |
| `src/nes.cpp` | the console: memory map, timing, interrupts, DMA, controllers, palette |
| `src/main.cpp` | SDL2 front end and options |
| `tests/` | `cart_test.cpp` (mappers), `nes_test.cpp` (test ROMs, the demo), `run_tests.sh` |
| `tools/` | `asm6502.py` (assembler, needs `pip install py65`), `mkdemo.py` (builds the demo cartridge) |

## License

GNU General Public License v2 or later. Copyright (C) 2026 Augusto Baffa (baffa-6502.baffasoft.com.br). The 6502 core is based on MoarNES by Mike Chambers (GPL v2).
