//
// nes.h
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
// The NES: 2A03 (6502 core without decimal mode + APU), 2K RAM, PPU 2C02,
// two controllers and the cartridge. CPU map:
//
//   $0000-$1FFF  2K RAM (mirrored every $800)
//   $2000-$3FFF  PPU registers (mirrored every 8)
//   $4000-$4017  APU, OAM DMA ($4014), controllers ($4016/$4017)
//   $4020-$FFFF  cartridge (PRG RAM at $6000, PRG ROM at $8000)
//
// CPU 1.789773 MHz (21.477272 MHz / 12), PPU three dots per CPU cycle.
//
#ifndef NES_H
#define NES_H

#include <stdint.h>
#include <string>

#include "cart.h"
#include "ppu.h"
#include "apu.h"

#define NES_CPU_HZ 1789773
#define NES_FPS 60.0988

// controller buttons (bit order of the serial read)
enum { BTN_A = 0x01, BTN_B = 0x02, BTN_SELECT = 0x04, BTN_START = 0x08,
	BTN_UP = 0x10, BTN_DOWN = 0x20, BTN_LEFT = 0x40, BTN_RIGHT = 0x80 };

class Nes {
public:
	Cartridge cart;
	Ppu ppu;
	Apu apu;
	uint8_t buttons[2] = { 0, 0 };		// pressed buttons of each controller

	bool load(const std::string &file, std::string &err);
	void power_on();
	void reset();				// the console RESET button
	void run_frame();			// up to the next vertical blank
	void sync();				// PPU and APU up to the current CPU cycle
	void interrupts();			// NMI / IRQ lines -> CPU (between instructions)

	uint8_t read(uint16_t addr);
	uint8_t peek(uint16_t addr);
	void write(uint16_t addr, uint8_t val);

	static uint32_t rgb(uint8_t color, uint8_t emphasis);
	bool save_bmp(const std::string &file) const;

private:
	uint8_t ram[0x800];
	uint8_t bus_latch = 0;		// open bus
	uint8_t pad_shift[2] = { 0, 0 };
	bool strobe = false;

	uint64_t access_cycle() const;
	bool i_before = true;		// I flag before the last instruction
};

#endif
