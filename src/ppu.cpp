//
// ppu.cpp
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
// PPU 2C02 (see ppu.h).
//
#include "ppu.h"
#include "cart.h"

#include <string.h>

#ifndef NMI_OFF_WINDOW
#define NMI_OFF_WINDOW 2
#endif

void Ppu::reset()
{
	ctrl = mask = 0;
	status = 0xA0;
	oam_addr = 0;
	w = false;
	t = 0;
	x = 0;
	read_buffer = 0;
	odd = false;
	nmi_pending = false;
	memset(oam, 0xFF, sizeof(oam));
	static bool powered = false;
	if (!powered) {
		memset(vram, 0, sizeof(vram));
		// power-up palette of the 2C02 (as most emulators use)
		static const uint8_t pal[32] = {
			0x09, 0x01, 0x00, 0x01, 0x00, 0x02, 0x02, 0x0D, 0x08, 0x10, 0x08, 0x24, 0x00, 0x00, 0x04, 0x2C,
			0x09, 0x01, 0x34, 0x03, 0x00, 0x04, 0x00, 0x14, 0x08, 0x3A, 0x00, 0x02, 0x00, 0x20, 0x2C, 0x08 };
		memcpy(palette, pal, sizeof(palette));
		memset(frame, 0, sizeof(frame));
		memset(emphasis, 0, sizeof(emphasis));
		powered = true;
	}
}

// ---------------------------------------------------------------------------
// memory
// ---------------------------------------------------------------------------

uint16_t Ppu::nt_addr(uint16_t addr) const
{
	uint16_t a = addr & 0x0FFF;			// $2000-$2FFF (and $3000-$3EFF)
	switch (cart->mirroring()) {
	case MIRROR_VERTICAL:   return a & 0x07FF;
	case MIRROR_HORIZONTAL: return (uint16_t)(((a >> 1) & 0x0400) | (a & 0x03FF));
	case MIRROR_SINGLE0:    return a & 0x03FF;
	case MIRROR_SINGLE1:    return (uint16_t)(0x0400 | (a & 0x03FF));
	default:                return a;		// four screen
	}
}

uint8_t Ppu::mem_read(uint16_t addr) const
{
	addr &= 0x3FFF;
	if (addr < 0x2000)
		return cart->chr_read(addr);
	if (addr < 0x3F00)
		return vram[nt_addr(addr)];
	uint8_t i = addr & 0x1F;
	if ((i & 0x13) == 0x10) i &= 0x0F;		// $3F10/14/18/1C mirror $3F00/04/08/0C
	return palette[i];
}

void Ppu::mem_write(uint16_t addr, uint8_t val)
{
	addr &= 0x3FFF;
	if (addr < 0x2000)
		cart->chr_write(addr, val);
	else if (addr < 0x3F00)
		vram[nt_addr(addr)] = val;
	else {
		uint8_t i = addr & 0x1F;
		if ((i & 0x13) == 0x10) i &= 0x0F;
		palette[i] = val & 0x3F;
	}
}

// ---------------------------------------------------------------------------
// registers
// ---------------------------------------------------------------------------

void Ppu::nmi_check(bool was)
{
	bool now = (ctrl & 0x80) && (status & 0x80);
	if (now && !was) {
		nmi_pending = true;
		nmi_dot = dots;
	}
}

uint8_t Ppu::peek_reg(uint8_t reg) const
{
	switch (reg & 7) {
	case 2: return (uint8_t)((status & 0xE0) | (io_latch & 0x1F));
	case 4: return oam[oam_addr];
	case 7: return read_buffer;
	default: return io_latch;
	}
}

uint8_t Ppu::read_reg(uint8_t reg)
{
	uint8_t val = io_latch;
	switch (reg & 7) {
	case 2:			// PPUSTATUS
		// race with the start of vblank (line 241, dot 1): a read just
		// before it sees 0 and cancels the flag and the NMI of this frame;
		// a read just after it sees the flag but still cancels the NMI
		if (scanline == 241 && dot == 1)
			suppress_vbl = true;
		val = (uint8_t)((status & 0xE0) | (io_latch & 0x1F));
		if (scanline == 241 && (dot == 2 || dot == 3))
			nmi_pending = false;
		status &= ~0x80;
		w = false;
		break;
	case 4:			// OAMDATA
		val = oam[oam_addr];
		if ((oam_addr & 3) == 2) val &= 0xE3;	// unused attribute bits read 0
		break;
	case 7: {		// PPUDATA
		uint16_t a = v & 0x3FFF;
		if (a >= 0x3F00) {
			val = (uint8_t)((mem_read(a) & 0x3F) | (io_latch & 0xC0));
			read_buffer = mem_read(a - 0x1000);	// nametable under the palette
		}
		else {
			val = read_buffer;
			read_buffer = mem_read(a);
		}
		v = (uint16_t)((v + ((ctrl & 0x04) ? 32 : 1)) & 0x7FFF);
		a12((v & 0x1000) != 0);
		break;
	}
	default:
		break;
	}
	io_latch = val;
	return val;
}

void Ppu::write_reg(uint8_t reg, uint8_t val)
{
	io_latch = val;
	switch (reg & 7) {
	case 0: {		// PPUCTRL
		bool was = (ctrl & 0x80) && (status & 0x80);
		// NMI turned off right after the edge: the CPU has not seen it yet
		if (!(val & 0x80) && nmi_pending && dots - nmi_dot < NMI_OFF_WINDOW)
			nmi_pending = false;
		ctrl = val;
		t = (uint16_t)((t & 0xF3FF) | ((val & 0x03) << 10));
		nmi_check(was);
		break;
	}
	case 1: mask = val; break;
	case 3: oam_addr = val; break;
	case 4: oam[oam_addr++] = val; break;
	case 5:			// PPUSCROLL
		if (!w) {
			t = (uint16_t)((t & 0xFFE0) | (val >> 3));
			x = val & 7;
		}
		else
			t = (uint16_t)((t & 0x8C1F) | ((val & 0x07) << 12) | ((val & 0xF8) << 2));
		w = !w;
		break;
	case 6:			// PPUADDR
		if (!w)
			t = (uint16_t)((t & 0x00FF) | ((val & 0x3F) << 8));
		else {
			t = (uint16_t)((t & 0xFF00) | val);
			v = t;
			a12((v & 0x1000) != 0);
		}
		w = !w;
		break;
	case 7:			// PPUDATA
		mem_write(v, val);
		v = (uint16_t)((v + ((ctrl & 0x04) ? 32 : 1)) & 0x7FFF);
		a12((v & 0x1000) != 0);
		break;
	}
}

// ---------------------------------------------------------------------------
// timing
// ---------------------------------------------------------------------------

// MMC3 counts rising edges of PPU A12 that follow a low time of a few CPU
// cycles (the mapper filters the short pulses of the fetches)
void Ppu::a12(bool level)
{
	if (level && !a12_level && dots - a12_low_since >= 9 && cart)
		cart->scanline();
	if (!level && a12_level)
		a12_low_since = dots;
	a12_level = level;
}

void Ppu::inc_x()
{
	if ((v & 0x001F) == 31) {
		v &= ~0x001F;
		v ^= 0x0400;
	}
	else
		v++;
}

void Ppu::inc_y()
{
	if ((v & 0x7000) != 0x7000)
		v += 0x1000;
	else {
		v &= ~0x7000;
		int y = (v & 0x03E0) >> 5;
		if (y == 29) {
			y = 0;
			v ^= 0x0800;
		}
		else if (y == 31)
			y = 0;
		else
			y++;
		v = (uint16_t)((v & ~0x03E0) | (y << 5));
	}
}

void Ppu::run_to(uint64_t target)
{
	while (dots < target)
		step();
}

void Ppu::step()
{
	dots++;
	bool render = rendering();

	if (scanline < 240) {
		if (dot == 1)
			render_line();
		if (dot == sprite0_dot && render) {
			status |= 0x40;
			sprite0_dot = -1;
		}
		if (dot == overflow_dot) {
			if (render)
				status |= 0x20;
			overflow_dot = -1;
		}
		if (render) {
			if (dot == 1) a12((ctrl & 0x10) != 0);		// background fetches
			else if (dot == 256) inc_y();
			else if (dot == 257) v = (uint16_t)((v & ~0x041F) | (t & 0x041F));
			else if (dot == 260) a12(sprite_a12());		// sprite fetches
			else if (dot == 321) a12((ctrl & 0x10) != 0);	// next line's tiles
		}
	}
	else if (scanline == 241 && dot == 1) {
		bool was = (ctrl & 0x80) && (status & 0x80);
		if (!suppress_vbl)
			status |= 0x80;
		suppress_vbl = false;
		nmi_check(was);
		frame_ready = true;
		frame_count++;
	}
	else if (scanline == 261) {
		if (dot == 1)
			status &= ~0xE0;		// vblank, sprite 0 hit, overflow
		if (render) {
			if (dot == 1) a12((ctrl & 0x10) != 0);
			else if (dot == 256) inc_y();
			else if (dot == 257) v = (uint16_t)((v & ~0x041F) | (t & 0x041F));
			else if (dot == 260) a12(sprite_a12());
			else if (dot == 321) a12((ctrl & 0x10) != 0);
			else if (dot == 280) v = (uint16_t)((v & ~0x7BE0) | (t & 0x7BE0));
			// odd frames skip the last dot of the pre-render line
			else if (dot == 338 && odd) dot++;	// (decided with the rendering state one dot early)
		}
	}

	if (++dot > 340) {
		dot = 0;
		if (++scanline > 261) {
			scanline = 0;
			odd = !odd;
		}
	}
}

// one visible line, drawn from v as it is at the start of the line
void Ppu::render_line()
{
	uint8_t *out = frame[scanline];
	uint8_t grey = (mask & 0x01) ? 0x30 : 0x3F;
	emphasis[scanline] = (uint8_t)((mask >> 5) & 0x07);

	uint8_t bg[256];		// background pixel (0 = transparent) and palette
	memset(bg, 0, sizeof(bg));
	uint8_t bgpal[256];
	memset(bgpal, 0, sizeof(bgpal));
	sprite0_dot = -1;
	overflow_dot = -1;

	if (!rendering()) {
		// rendering off: backdrop color (or the palette entry v points at)
		uint8_t c = palette[0];
		if ((v & 0x3F00) == 0x3F00)
			c = mem_read(v);
		for (int i = 0; i < 256; i++)
			out[i] = c & grey;
		return;
	}

	// ---- background ----
	if (mask & 0x08) {
		uint16_t vv = v;
		uint16_t pt = (ctrl & 0x10) ? 0x1000 : 0x0000;
		int fine_y = (vv >> 12) & 7;
		int px = -(int)x;
		for (int tile = 0; tile < 33; tile++) {
			uint16_t nta = (uint16_t)(0x2000 | (vv & 0x0FFF));
			uint8_t idx = mem_read(nta);
			uint16_t ata = (uint16_t)(0x23C0 | (vv & 0x0C00) | ((vv >> 4) & 0x38) | ((vv >> 2) & 0x07));
			uint8_t at = mem_read(ata);
			int shift = ((vv >> 4) & 4) | (vv & 2);
			uint8_t pal = (at >> shift) & 3;
			uint8_t lo = cart->chr_read((uint16_t)(pt + idx * 16 + fine_y));
			uint8_t hi = cart->chr_read((uint16_t)(pt + idx * 16 + fine_y + 8));
			for (int b = 7; b >= 0; b--, px++) {
				if (px < 0 || px > 255) continue;
				uint8_t p = (uint8_t)(((lo >> b) & 1) | (((hi >> b) & 1) << 1));
				bg[px] = p;
				bgpal[px] = pal;
			}
			// coarse X of the copy
			if ((vv & 0x001F) == 31) { vv &= ~0x001F; vv ^= 0x0400; }
			else vv++;
		}
		if (!(mask & 0x02))
			for (int i = 0; i < 8; i++) bg[i] = 0;		// left 8 pixels hidden
	}

	// ---- sprites (evaluated for this line) ----
	uint8_t sp[256], sppal[256], spprio[256];
	bool sp0[256];
	memset(sp, 0, sizeof(sp));
	memset(sp0, 0, sizeof(sp0));
	memset(sppal, 0, sizeof(sppal));
	memset(spprio, 0, sizeof(spprio));
	{
		int h = (ctrl & 0x20) ? 16 : 8;
		// evaluation: the first eight sprites in range; after them the PPU
		// keeps looking for the overflow, but also steps the byte index m
		// (hardware bug), so it may miss or invent the ninth sprite
		int sel[8], found = 0;
		for (int n = 0; n < 64 && found < 8; n++) {
			int row = scanline - (oam[n * 4] + 1);	// sprites show one line below their Y
			if (row >= 0 && row < h)
				sel[found++] = n;
		}
		// overflow, as the evaluation during this line (for the next) sets it
		int cnt = 0, n = 0;
		for (; n < 64 && cnt < 8; n++) {
			int row = scanline - oam[n * 4];
			if (row >= 0 && row < h)
				cnt++;
		}
		if (cnt == 8) {
			int m = 0;
			for (; n < 64; n++) {
				int row = scanline - oam[n * 4 + m];
				if (row >= 0 && row < h) {
					// sprite overflow: evaluation reads two OAM bytes per dot from 65
					overflow_dot = 65 + n * 2 + m;
					break;
				}
				m = (m + 1) & 3;
			}
		}
		for (int k = 0; k < found && (mask & 0x10); k++) {
			int i = sel[k];
			int row = scanline - (oam[i * 4] + 1);
			uint8_t tile = oam[i * 4 + 1], attr = oam[i * 4 + 2], sx = oam[i * 4 + 3];
			if (attr & 0x80) row = h - 1 - row;		// vertical flip
			uint16_t addr;
			if (h == 16) {
				addr = (uint16_t)(((tile & 1) ? 0x1000 : 0) + (tile & 0xFE) * 16);
				if (row >= 8) { addr += 16; row -= 8; }
			}
			else
				addr = (uint16_t)(((ctrl & 0x08) ? 0x1000 : 0) + tile * 16);
			uint8_t lo = cart->chr_read((uint16_t)(addr + row));
			uint8_t hi = cart->chr_read((uint16_t)(addr + row + 8));
			for (int b = 0; b < 8; b++) {
				int px = sx + b;
				if (px > 255) break;
				int bit = (attr & 0x40) ? b : 7 - b;		// horizontal flip
				uint8_t p = (uint8_t)(((lo >> bit) & 1) | (((hi >> bit) & 1) << 1));
				if (p == 0 || sp[px])
					continue;		// lower OAM index wins
				sp[px] = p;
				sppal[px] = attr & 3;
				spprio[px] = (attr >> 5) & 1;
				if (i == 0) sp0[px] = true;
			}
		}
		if (!(mask & 0x04))
			for (int i = 0; i < 8; i++) sp[i] = 0;
	}

	// ---- mix ----
	for (int i = 0; i < 256; i++) {
		uint8_t c;
		if (sp[i] && bg[i] && sp0[i] && i != 255 && sprite0_dot < 0 && !(status & 0x40))
			sprite0_dot = i + 2;		// hit shows at this dot
		if (sp[i] && (!bg[i] || !spprio[i]))
			c = palette[0x10 | (sppal[i] << 2) | sp[i]];
		else if (bg[i])
			c = palette[(bgpal[i] << 2) | bg[i]];
		else
			c = palette[0];
		out[i] = c & grey;
	}
}
