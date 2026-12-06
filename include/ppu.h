//
// ppu.h
//
////// BEGIN LICENSE NOTICE//////
//
//baffanes - Nintendo Entertainment System (NES) emulator
//
//Copyright(C) 2026 Augusto Baffa, (baffa-6502.baffasoft.com.br)
//
//This program is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation; either version 2 of the License, or (at your option) any later version.
//
//This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.See the GNU General Public License for more details.
//
//You should have received a copy of the GNU General Public License along with this program; if not, write to the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110 - 1301, USA.
//
////// END LICENSE NOTICE//////
//
//
// PPU 2C02 (NTSC): 341 dots x 262 lines, 3 dots per CPU cycle.
//   lines 0-239 visible, 240 idle, 241-260 vertical blank (NMI at 241, dot 1),
//   261 pre-render. Odd frames are one dot shorter while rendering is on.
// Scrolling follows the internal registers v, t, x and w ("loopy"): dot 256
// increments the vertical position, dot 257 copies the horizontal bits of t,
// dots 280-304 of the pre-render line copy the vertical bits.
// Each visible line is drawn at its dot 1 from v (as fetched by the hardware
// at the end of the line before), with the sprites evaluated for that line;
// sprite 0 hit is set at the dot of the first overlapping opaque pixel.
//
#ifndef PPU_H
#define PPU_H

#include <stdint.h>

class Cartridge;

class Ppu {
public:
	Cartridge *cart = nullptr;

	void reset();
	void run_to(uint64_t dot);		// emulate up to this dot (3 per CPU cycle)
	uint64_t clock() const { return dots; }

	uint8_t read_reg(uint8_t reg);		// $2000-$2007 (reg = addr & 7)
	uint8_t peek_reg(uint8_t reg) const;
	void write_reg(uint8_t reg, uint8_t val);
	void oam_dma_write(uint8_t val) { oam[oam_addr++] = val; }

	bool nmi_pending = false;		// edge for the CPU NMI
	uint64_t nmi_dot = 0;			// dot of that edge
	bool frame_ready = false;
	uint64_t frame_count = 0;
	uint8_t frame[240][256];		// 6-bit colors (grey mode applied)
	uint8_t emphasis[240];			// PPUMASK bits 5-7 (R, G, B) of each line

	int line() const { return scanline; }
	int dot_in_line() const { return dot; }

private:
	uint64_t dots = 0;
	int scanline = 261, dot = 0;
	bool odd = false;

	uint8_t ctrl = 0, mask = 0, status = 0, oam_addr = 0;
	uint8_t oam[256];
	uint16_t v = 0, t = 0;
	uint8_t x = 0;
	bool w = false;
	uint8_t read_buffer = 0, io_latch = 0;
	uint8_t vram[0x1000];			// 2K on the console, 4K for four-screen carts
	uint8_t palette[32];
	int sprite0_dot = -1;			// dot where sprite 0 hit happens on this line
	int overflow_dot = -1;			// dot where the sprite overflow flag is set
	bool suppress_vbl = false;		// $2002 read on the very dot the flag is set
	bool a12_level = false;			// PPU address line A12 (MMC3 scanline counter)
	uint64_t a12_low_since = 0;

	bool rendering() const { return (mask & 0x18) != 0; }
	uint16_t nt_addr(uint16_t addr) const;
	uint8_t mem_read(uint16_t addr) const;
	void mem_write(uint16_t addr, uint8_t val);
	void step();
	void render_line();
	void inc_x();
	void inc_y();
	void nmi_check(bool was);
	void a12(bool level);
	bool sprite_a12() const { return (ctrl & 0x20) || (ctrl & 0x08); }
};

#endif
