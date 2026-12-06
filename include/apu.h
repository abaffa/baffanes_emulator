//
// apu.h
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
// APU of the 2A03 (NTSC): two pulse channels, triangle, noise and DMC, the
// frame counter (4 and 5 step, frame IRQ) and the non-linear mixer. Runs one
// step per CPU cycle; the output is averaged down to the host sample rate.
//
#ifndef APU_H
#define APU_H

#include <stdint.h>
#include <vector>
#include <functional>

class Apu {
public:
	std::function<uint8_t(uint16_t)> dmc_read;	// DMC sample fetch from the CPU bus
	std::vector<int16_t> audio;					// samples, interleaved L/R

	void reset();
	void set_rate(int rate) { out_rate = rate; }
	void run_to(uint64_t cpu_cycle);
	uint64_t clock() const { return cycles; }

	void write(uint16_t addr, uint8_t val);		// $4000-$4013, $4015, $4017
	uint8_t read_status();						// $4015
	uint8_t peek_status() const;
	bool irq() const { return frame_irq || dmc_irq; }

private:
	struct Envelope {
		bool start = false, loop = false, constant = false;
		uint8_t period = 0, divider = 0, decay = 0;
		void clock();
		uint8_t volume() const { return constant ? period : decay; }
	};
	struct Pulse {
		bool enabled = false;
		uint8_t duty = 0, seq = 0;
		uint16_t timer = 0, period = 0;
		uint8_t length = 0;
		Envelope env;
		bool sweep_on = false, sweep_neg = false, sweep_reload = false;
		uint8_t sweep_period = 0, sweep_shift = 0, sweep_div = 0;
		bool second = false;		// pulse 2: two's complement sweep
		uint16_t target() const;
		bool muted() const { return period < 8 || target() > 0x7FF; }
		void clock_timer();
		void clock_sweep();
		uint8_t output() const;
	} pulse[2];
	struct Triangle {
		bool enabled = false, control = false, linear_reload = false;
		uint8_t linear_period = 0, linear = 0, length = 0, seq = 0;
		uint16_t timer = 0, period = 0;
		void clock_timer();
		uint8_t output() const;
	} tri;
	struct Noise {
		bool enabled = false, mode = false;
		uint16_t shift = 1, timer = 0, period = 4;
		uint8_t length = 0;
		Envelope env;
		void clock_timer();
		uint8_t output() const;
	} noise;
	struct Dmc {
		bool enabled = false, irq_on = false, loop = false;
		uint16_t rate = 428, timer = 0;
		uint8_t level = 0;
		uint16_t start = 0xC000, len = 1, addr = 0xC000, remaining = 0;
		uint8_t buffer = 0, shift = 0, bits = 8;
		bool buffer_full = false, silence = true;
	} dmc;

	uint64_t cycles = 0;
	bool five_step = false, irq_inhibit = false, frame_irq = false, dmc_irq = false;
	uint32_t frame_cycle = 0;
	int reset_delay = -1;			// $4017 write: the sequencer restarts a bit later

	int out_rate = 44100;
	double out_acc = 0, out_count = 0, out_phase = 0;
	double hp_prev_in = 0, hp_prev_out = 0;

	void step();
	void quarter_frame();
	void half_frame();
	void dmc_step();
	float mix() const;
};

#endif
