//
// cart.h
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
// Cartridge: iNES / NES 2.0 file, PRG ROM, CHR ROM or RAM, PRG RAM ($6000),
// nametable mirroring and mappers:
//   0 NROM, 1 MMC1 (SxROM), 2 UxROM, 3 CNROM, 4 MMC3 (TxROM, scanline IRQ),
//   7 AxROM, 11 Color Dreams, 66 GxROM
// PRG is mapped in four 8K windows ($8000, $A000, $C000, $E000) and CHR in
// eight 1K windows ($0000 ... $1C00); each mapper only moves these windows.
//
#ifndef CART_H
#define CART_H

#include <stdint.h>
#include <string>
#include <vector>

enum Mirroring { MIRROR_HORIZONTAL, MIRROR_VERTICAL, MIRROR_SINGLE0, MIRROR_SINGLE1, MIRROR_FOUR };

class Cartridge {
public:
	bool load(const std::string &file, std::string &err);
	void reset();
	void save();			// battery RAM -> .sav

	// CPU $4020-$FFFF: returns false when nothing answers (open bus)
	bool cpu_read(uint16_t addr, uint8_t &val);
	void cpu_write(uint16_t addr, uint8_t val, uint64_t cycle);
	// PPU $0000-$1FFF
	uint8_t chr_read(uint16_t addr) const { return chr[chr_map[(addr >> 10) & 7] + (addr & 0x3FF)]; }
	void chr_write(uint16_t addr, uint8_t val) { if (chr_is_ram) chr[chr_map[(addr >> 10) & 7] + (addr & 0x3FF)] = val; }

	Mirroring mirroring() const { return mirror; }
	void scanline();		// MMC3: one clock of the scanline counter (PPU A12)
	bool irq() const { return irq_line; }

	int mapper_id() const { return mapper; }
	size_t prg_size() const { return prg.size(); }
	size_t chr_size() const { return chr.size(); }
	bool chr_ram() const { return chr_is_ram; }
	bool has_battery() const { return battery; }
	const char *mapper_name() const;

private:
	std::vector<uint8_t> prg, chr;
	uint8_t prg_ram[0x2000];
	bool chr_is_ram = false, battery = false;
	int mapper = 0;
	Mirroring mirror = MIRROR_HORIZONTAL, hw_mirror = MIRROR_HORIZONTAL;
	std::string save_file;

	uint32_t prg_map[4];		// offsets in prg of the 8K windows
	uint32_t chr_map[8];		// offsets in chr of the 1K windows

	// mapper registers
	uint8_t reg[8];
	uint8_t mmc1_shift = 0x10;
	uint64_t mmc1_last = 0;
	uint8_t mmc3_select = 0, mmc3_latch = 0, mmc3_counter = 0;
	bool mmc3_reload = false, mmc3_irq_on = false;
	bool irq_line = false;

	void map_prg8(int window, int bank);
	void map_prg16(int window, int bank);	// window 0 = $8000, 1 = $C000
	void map_prg32(int bank);
	void map_chr1(int window, int bank);
	void map_chr4(int window, int bank);
	void map_chr8(int bank);
	void update();				// registers -> windows
};

#endif
