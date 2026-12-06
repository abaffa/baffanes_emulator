//
// cart.cpp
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
// Cartridge and mappers (see cart.h).
//
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "cart.h"

#include <stdio.h>
#include <string.h>

bool Cartridge::load(const std::string &file, std::string &err)
{
	FILE *f = fopen(file.c_str(), "rb");
	if (!f) {
		err = "cannot open " + file;
		return false;
	}
	std::vector<uint8_t> d;
	int ch;
	while ((ch = fgetc(f)) != EOF)
		d.push_back((uint8_t)ch);
	fclose(f);

	if (d.size() < 16 || memcmp(d.data(), "NES\x1A", 4) != 0) {
		err = "not an iNES file (.nes)";
		return false;
	}
	const uint8_t *h = d.data();
	bool nes2 = (h[7] & 0x0C) == 0x08;
	size_t prg_banks = h[4], chr_banks = h[5];
	if (nes2) {
		prg_banks |= (size_t)(h[9] & 0x0F) << 8;
		chr_banks |= (size_t)(h[9] & 0xF0) << 4;
	}
	mapper = (h[6] >> 4) | (h[7] & 0xF0);
	if (!nes2 && (h[7] & 0x0C) != 0)
		mapper &= 0x0F;		// old headers with garbage in bytes 7-15 ("DiskDude!")
	battery = (h[6] & 0x02) != 0;
	if (h[6] & 0x08)
		hw_mirror = MIRROR_FOUR;
	else
		hw_mirror = (h[6] & 0x01) ? MIRROR_VERTICAL : MIRROR_HORIZONTAL;

	size_t pos = 16 + ((h[6] & 0x04) ? 512 : 0);		// trainer
	size_t prg_len = prg_banks * 0x4000, chr_len = chr_banks * 0x2000;
	if (prg_len == 0 || d.size() < pos + prg_len + chr_len) {
		err = "truncated or empty iNES file";
		return false;
	}
	prg.assign(d.begin() + pos, d.begin() + pos + prg_len);
	pos += prg_len;
	if (chr_len) {
		chr.assign(d.begin() + pos, d.begin() + pos + chr_len);
		chr_is_ram = false;
	}
	else {
		chr.assign(0x2000, 0);		// 8K CHR RAM
		chr_is_ram = true;
	}

	switch (mapper) {
	case 0: case 1: case 2: case 3: case 4: case 7: case 11: case 66:
		break;
	default: {
		char m[96];
		snprintf(m, sizeof(m), "mapper %d is not supported (0, 1, 2, 3, 4, 7, 11, 66)", mapper);
		err = m;
		return false;
	}
	}

	memset(prg_ram, 0, sizeof(prg_ram));
	if (battery) {
		size_t dot = file.find_last_of('.');
		save_file = (dot == std::string::npos ? file : file.substr(0, dot)) + ".sav";
		FILE *s = fopen(save_file.c_str(), "rb");
		if (s) {
			if (fread(prg_ram, 1, sizeof(prg_ram), s) == 0) { /* empty save */ }
			fclose(s);
		}
	}
	reset();
	return true;
}

void Cartridge::save()
{
	if (!battery || save_file.empty())
		return;
	FILE *s = fopen(save_file.c_str(), "wb");
	if (s) {
		fwrite(prg_ram, 1, sizeof(prg_ram), s);
		fclose(s);
	}
}

const char *Cartridge::mapper_name() const
{
	switch (mapper) {
	case 0: return "NROM";
	case 1: return "MMC1";
	case 2: return "UxROM";
	case 3: return "CNROM";
	case 4: return "MMC3";
	case 7: return "AxROM";
	case 11: return "Color Dreams";
	case 66: return "GxROM";
	default: return "?";
	}
}

// ---------------------------------------------------------------------------
// windows
// ---------------------------------------------------------------------------

void Cartridge::map_prg8(int window, int bank)
{
	size_t n = prg.size() / 0x2000;
	if (bank < 0) bank += (int)n;		// negative: from the end
	prg_map[window] = (uint32_t)(((size_t)bank % n) * 0x2000);
}

void Cartridge::map_prg16(int window, int bank)
{
	size_t n = prg.size() / 0x4000;
	if (bank < 0) bank += (int)n;
	uint32_t base = (uint32_t)(((size_t)bank % n) * 0x4000);
	prg_map[window * 2] = base;
	prg_map[window * 2 + 1] = base + 0x2000;
}

void Cartridge::map_prg32(int bank)
{
	size_t n = prg.size() / 0x8000;
	if (n == 0) {			// 16K PRG: mirrored
		map_prg16(0, 0);
		map_prg16(1, 0);
		return;
	}
	uint32_t base = (uint32_t)(((size_t)bank % n) * 0x8000);
	for (int i = 0; i < 4; i++)
		prg_map[i] = base + i * 0x2000;
}

void Cartridge::map_chr1(int window, int bank)
{
	size_t n = chr.size() / 0x400;
	chr_map[window] = (uint32_t)(((size_t)bank % n) * 0x400);
}

void Cartridge::map_chr4(int window, int bank)
{
	for (int i = 0; i < 4; i++)
		map_chr1(window * 4 + i, bank * 4 + i);
}

void Cartridge::map_chr8(int bank)
{
	for (int i = 0; i < 8; i++)
		map_chr1(i, bank * 8 + i);
}

// ---------------------------------------------------------------------------
// mappers
// ---------------------------------------------------------------------------

void Cartridge::reset()
{
	memset(reg, 0, sizeof(reg));
	mirror = hw_mirror;
	irq_line = false;
	mmc1_shift = 0x10;
	mmc3_select = mmc3_latch = mmc3_counter = 0;
	mmc3_reload = mmc3_irq_on = false;
	switch (mapper) {
	case 1:
		reg[0] = 0x0C;			// control: PRG mode 3 (last bank fixed at $C000)
		break;
	case 4:
		// R0..R7 (reg[0..7]) start at sensible banks
		reg[0] = 0; reg[1] = 2; reg[2] = 4; reg[3] = 5; reg[4] = 6; reg[5] = 7; reg[6] = 0; reg[7] = 1;
		break;
	default:
		break;
	}
	update();
}

void Cartridge::update()
{
	switch (mapper) {
	case 0:
		map_prg32(0);
		map_chr8(0);
		break;

	case 1: {			// MMC1: reg[0] control, reg[1] CHR 0, reg[2] CHR 1, reg[3] PRG
		uint8_t ctl = reg[0];
		switch (ctl & 3) {
		case 0: mirror = MIRROR_SINGLE0; break;
		case 1: mirror = MIRROR_SINGLE1; break;
		case 2: mirror = MIRROR_VERTICAL; break;
		case 3: mirror = MIRROR_HORIZONTAL; break;
		}
		// SUROM (512K): bit 4 of the CHR register selects the 256K PRG half
		int outer = (prg.size() > 0x40000) ? (reg[1] & 0x10) : 0;
		int bank = (reg[3] & 0x0F) | outer;
		int last = 0x0F | outer;
		switch ((ctl >> 2) & 3) {
		case 0: case 1:		// 32K
			map_prg16(0, bank & ~1);
			map_prg16(1, bank | 1);
			break;
		case 2:				// $8000 fixed to the first bank, $C000 switched
			map_prg16(0, outer);
			map_prg16(1, bank);
			break;
		case 3:				// $8000 switched, $C000 fixed to the last bank
			map_prg16(0, bank);
			map_prg16(1, last);
			break;
		}
		if (prg.size() <= 0x40000 && (ctl & 0x0C) == 0x0C)
			map_prg16(1, -1);
		if (ctl & 0x10) {		// two 4K CHR banks
			map_chr4(0, reg[1]);
			map_chr4(1, reg[2]);
		}
		else {				// one 8K CHR bank
			map_chr4(0, reg[1] & ~1);
			map_chr4(1, reg[1] | 1);
		}
		break;
	}

	case 2:				// UxROM: $8000 switched, $C000 last bank
		map_prg16(0, reg[0]);
		map_prg16(1, -1);
		map_chr8(0);
		break;

	case 3:				// CNROM
		map_prg32(0);
		map_chr8(reg[0]);
		break;

	case 4: {			// MMC3
		bool prg_swap = (mmc3_select & 0x40) != 0;
		map_prg8(prg_swap ? 2 : 0, reg[6]);
		map_prg8(1, reg[7]);
		map_prg8(prg_swap ? 0 : 2, -2);
		map_prg8(3, -1);
		bool chr_swap = (mmc3_select & 0x80) != 0;
		int b = chr_swap ? 4 : 0, s = chr_swap ? 0 : 4;
		map_chr1(b + 0, reg[0] & 0xFE);
		map_chr1(b + 1, reg[0] | 1);
		map_chr1(b + 2, reg[1] & 0xFE);
		map_chr1(b + 3, reg[1] | 1);
		map_chr1(s + 0, reg[2]);
		map_chr1(s + 1, reg[3]);
		map_chr1(s + 2, reg[4]);
		map_chr1(s + 3, reg[5]);
		break;
	}

	case 7:				// AxROM: 32K PRG, single screen
		map_prg32(reg[0] & 0x0F);
		map_chr8(0);
		mirror = (reg[0] & 0x10) ? MIRROR_SINGLE1 : MIRROR_SINGLE0;
		break;

	case 11:			// Color Dreams: PRG bits 0-1, CHR bits 4-7
		map_prg32(reg[0] & 0x03);
		map_chr8(reg[0] >> 4);
		break;

	case 66:			// GxROM: PRG bits 4-5, CHR bits 0-1
		map_prg32((reg[0] >> 4) & 0x03);
		map_chr8(reg[0] & 0x03);
		break;
	}
}

bool Cartridge::cpu_read(uint16_t addr, uint8_t &val)
{
	if (addr >= 0x8000) {
		val = prg[prg_map[(addr - 0x8000) >> 13] + (addr & 0x1FFF)];
		return true;
	}
	if (addr >= 0x6000) {
		val = prg_ram[addr & 0x1FFF];
		return true;
	}
	return false;
}

void Cartridge::cpu_write(uint16_t addr, uint8_t val, uint64_t cycle)
{
	if (addr < 0x6000)
		return;
	if (addr < 0x8000) {
		prg_ram[addr & 0x1FFF] = val;
		return;
	}

	switch (mapper) {
	case 1:
		// writes on consecutive cycles (read-modify-write) are ignored
		if (cycle == mmc1_last + 1) {
			mmc1_last = cycle;
			return;
		}
		mmc1_last = cycle;
		if (val & 0x80) {			// reset the shift register
			mmc1_shift = 0x10;
			reg[0] |= 0x0C;
			update();
			return;
		}
		{
			bool full = mmc1_shift & 1;
			mmc1_shift = (uint8_t)((mmc1_shift >> 1) | ((val & 1) << 4));
			if (full) {
				reg[(addr >> 13) & 3] = mmc1_shift;
				mmc1_shift = 0x10;
				update();
			}
		}
		break;

	case 2: case 3: case 7: case 11: case 66:
		reg[0] = val;
		update();
		break;

	case 4:
		switch (addr & 0xE001) {
		case 0x8000: mmc3_select = val; update(); break;
		case 0x8001: reg[mmc3_select & 7] = val; update(); break;
		case 0xA000:
			if (hw_mirror != MIRROR_FOUR)
				mirror = (val & 1) ? MIRROR_HORIZONTAL : MIRROR_VERTICAL;
			break;
		case 0xA001: break;			// PRG RAM protect (ignored)
		case 0xC000: mmc3_latch = val; break;
		case 0xC001: mmc3_counter = 0; mmc3_reload = true; break;
		case 0xE000: mmc3_irq_on = false; irq_line = false; break;
		case 0xE001: mmc3_irq_on = true; break;
		}
		break;
	}
}

void Cartridge::scanline()
{
	if (mapper != 4)
		return;
	if (mmc3_counter == 0 || mmc3_reload) {
		mmc3_counter = mmc3_latch;
		mmc3_reload = false;
	}
	else
		mmc3_counter--;
	if (mmc3_counter == 0 && mmc3_irq_on)
		irq_line = true;
}
