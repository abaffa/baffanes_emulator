//
// nes.cpp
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
// The NES (see nes.h).
//
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "nes.h"
#include "6502.h"

#include <stdio.h>
#include <string.h>

// 2C02 palette (64 colors, 0xRRGGBB)
static const uint32_t nes_palette[64] = {
	0x626262, 0x001FB2, 0x2404C8, 0x5200B2, 0x730076, 0x800024, 0x730B00, 0x522800,
	0x244400, 0x005700, 0x005C00, 0x005324, 0x003C76, 0x000000, 0x000000, 0x000000,
	0xABABAB, 0x0D57FF, 0x4B30FF, 0x8A13FF, 0xBC08D6, 0xD21269, 0xC72E00, 0x9D5400,
	0x607B00, 0x209800, 0x00A300, 0x009942, 0x007DB4, 0x000000, 0x000000, 0x000000,
	0xFFFFFF, 0x53AEFF, 0x9085FF, 0xD365FF, 0xFF57FF, 0xFF5DCF, 0xFF7757, 0xFA9E00,
	0xBDC700, 0x7AE700, 0x43F611, 0x26EF7E, 0x2CD5F6, 0x4E4E4E, 0x000000, 0x000000,
	0xFFFFFF, 0xB6E1FF, 0xCED1FF, 0xE9C3FF, 0xFFBCFF, 0xFFBDF4, 0xFFC6C3, 0xFFD59A,
	0xE9E681, 0xCEF481, 0xB6FB9A, 0xA9FAC3, 0xA9F0F4, 0xB8B8B8, 0x000000, 0x000000 };

uint32_t Nes::rgb(uint8_t color, uint8_t emphasis)
{
	uint32_t c = nes_palette[color & 0x3F];
	if (!emphasis)
		return c;
	// emphasis (R G B bits): the other channels are dimmed
	double r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
	if (!(emphasis & 1)) r *= 0.75;
	if (!(emphasis & 2)) g *= 0.75;
	if (!(emphasis & 4)) b *= 0.75;
	return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

bool Nes::load(const std::string &file, std::string &err)
{
	if (!cart.load(file, err))
		return false;
	ppu.cart = &cart;
	apu.dmc_read = [this](uint16_t a) { return peek(a); };
	return true;
}

void Nes::power_on()
{
	memset(ram, 0, sizeof(ram));
	cart.reset();
	ppu.reset();
	apu.reset();
	reset6502();
	ppu.run_to(getclockticks() * 3);
	apu.run_to(getclockticks());
}

void Nes::reset()
{
	cart.reset();
	ppu.reset();
	apu.write(0x4015, 0);
	reset6502();
	sync();
}

// cycle of the bus access: the read or write of a 6502 instruction is its
// last cycle (getclockticks() is the count before the instruction)
uint64_t Nes::access_cycle() const
{
	return getclockticks() + getinstrcycles() - 1;
}

void Nes::sync()
{
	ppu.run_to(getclockticks() * 3);
	apu.run_to(getclockticks());
}

// The 6502 polls its interrupt lines before the last cycle of an instruction:
// an NMI edge in that last cycle (e.g. the write that enables it) is taken
// after the next instruction, and CLI / PLP change I too late for the poll
// of their own instruction.
void Nes::interrupts()
{
	sync();
	uint8_t op = getopcode6502();
	bool i_now = (getstatus6502() & 0x04) != 0;
	bool i_poll = (op == 0x58 || op == 0x28) ? i_before : i_now;	// CLI, PLP
	i_before = i_now;
	uint64_t poll_dot = (getclockticks() - 1) * 3;
	if (ppu.nmi_pending && ppu.nmi_dot <= poll_dot) {
		ppu.nmi_pending = false;
		nmi6502();
		sync();
		i_before = true;
	}
	else if ((apu.irq() || cart.irq()) && !i_poll) {
		irq6502();
		sync();
		i_before = true;
	}
}

uint8_t Nes::read(uint16_t addr)
{
	uint8_t v = bus_latch;
	if (addr < 0x2000)
		v = ram[addr & 0x7FF];
	else if (addr < 0x4000) {
		ppu.run_to(access_cycle() * 3 + 2);
		v = ppu.read_reg((uint8_t)(addr & 7));
	}
	else if (addr == 0x4015) {
		apu.run_to(access_cycle());
		v = (uint8_t)(apu.read_status() | (bus_latch & 0x20));
	}
	else if (addr == 0x4016 || addr == 0x4017) {
		int n = addr & 1;
		uint8_t bit = strobe ? (buttons[n] & 1) : (pad_shift[n] & 1);
		if (!strobe)
			pad_shift[n] = (uint8_t)((pad_shift[n] >> 1) | 0x80);	// 1s after 8 reads
		v = (uint8_t)((bus_latch & 0xE0) | bit);
	}
	else if (addr >= 0x4020) {
		uint8_t c;
		if (cart.cpu_read(addr, c))
			v = c;
	}
	bus_latch = v;
	return v;
}

uint8_t Nes::peek(uint16_t addr)
{
	if (addr < 0x2000)
		return ram[addr & 0x7FF];
	if (addr < 0x4000)
		return ppu.peek_reg((uint8_t)(addr & 7));
	if (addr == 0x4015)
		return apu.peek_status();
	if (addr >= 0x4020) {
		uint8_t c;
		if (cart.cpu_read(addr, c))
			return c;
	}
	return bus_latch;
}

void Nes::write(uint16_t addr, uint8_t val)
{
	bus_latch = val;
	if (addr < 0x2000)
		ram[addr & 0x7FF] = val;
	else if (addr < 0x4000) {
		ppu.run_to(access_cycle() * 3 + 2);
		ppu.write_reg((uint8_t)(addr & 7), val);
	}
	else if (addr == 0x4014) {
		// OAM DMA: 256 reads and writes, the CPU waits 513 or 514 cycles
		uint16_t base = (uint16_t)(val << 8);
		for (int i = 0; i < 256; i++)
			ppu.oam_dma_write(peek((uint16_t)(base + i)));
		waitstates(513 + (uint32_t)((access_cycle() + 1) & 1));
	}
	else if (addr == 0x4016) {
		bool old = strobe;
		strobe = (val & 1) != 0;
		if (old && !strobe) {
			pad_shift[0] = buttons[0];
			pad_shift[1] = buttons[1];
		}
	}
	else if (addr < 0x4018) {
		apu.run_to(access_cycle());
		apu.write(addr, val);
	}
	else if (addr >= 0x4020)
		cart.cpu_write(addr, val, access_cycle());
}

void Nes::run_frame()
{
	uint64_t limit = getclockticks() + 2 * 29781;	// rendering off: do not hang
	ppu.frame_ready = false;
	while (!ppu.frame_ready && getclockticks() < limit)
		step6502();
}

bool Nes::save_bmp(const std::string &file) const
{
	const int w = 256, h = 240;
	FILE *f = fopen(file.c_str(), "wb");
	if (!f)
		return false;
	uint32_t row = w * 3, size = 54 + row * h;
	uint8_t hdr[54];
	memset(hdr, 0, sizeof(hdr));
	hdr[0] = 'B'; hdr[1] = 'M';
	hdr[2] = size & 0xFF; hdr[3] = (size >> 8) & 0xFF; hdr[4] = (size >> 16) & 0xFF;
	hdr[10] = 54; hdr[14] = 40;
	hdr[18] = w & 0xFF; hdr[19] = w >> 8;
	hdr[22] = h & 0xFF; hdr[23] = h >> 8;
	hdr[26] = 1; hdr[28] = 24;
	fwrite(hdr, 1, 54, f);
	for (int y = h - 1; y >= 0; y--)
		for (int x = 0; x < w; x++) {
			uint32_t c = rgb(ppu.frame[y][x], ppu.emphasis[y]);
			uint8_t px[3] = { (uint8_t)(c & 0xFF), (uint8_t)((c >> 8) & 0xFF), (uint8_t)(c >> 16) };
			fwrite(px, 1, 3, f);
		}
	fclose(f);
	return true;
}
