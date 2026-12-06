//
// apu.cpp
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
// APU of the 2A03 (see apu.h).
//
#include "apu.h"

static const uint8_t length_table[32] = {
	10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
	12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30 };
static const uint8_t duty_table[4][8] = {
	{ 0, 1, 0, 0, 0, 0, 0, 0 }, { 0, 1, 1, 0, 0, 0, 0, 0 },
	{ 0, 1, 1, 1, 1, 0, 0, 0 }, { 1, 0, 0, 1, 1, 1, 1, 1 } };
static const uint8_t tri_table[32] = {
	15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0,
	0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
static const uint16_t noise_table[16] = {
	4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068 };
static const uint16_t dmc_table[16] = {
	428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54 };

#define CPU_HZ 1789773.0

void Apu::reset()
{
	for (int i = 0; i < 2; i++) {
		pulse[i] = Pulse();
		pulse[i].second = (i == 1);
	}
	tri = Triangle();
	noise = Noise();
	dmc = Dmc();
	five_step = irq_inhibit = frame_irq = dmc_irq = false;
	frame_cycle = 0;
	reset_delay = -1;
	audio.clear();
}

// ---------------------------------------------------------------------------
// units
// ---------------------------------------------------------------------------

void Apu::Envelope::clock()
{
	if (start) {
		start = false;
		decay = 15;
		divider = period;
	}
	else if (divider == 0) {
		divider = period;
		if (decay) decay--;
		else if (loop) decay = 15;
	}
	else
		divider--;
}

uint16_t Apu::Pulse::target() const
{
	uint16_t change = period >> sweep_shift;
	if (sweep_neg)
		return (uint16_t)(period - change - (second ? 0 : 1));
	return (uint16_t)(period + change);
}

void Apu::Pulse::clock_timer()
{
	if (timer == 0) {
		timer = period;
		seq = (seq + 1) & 7;
	}
	else
		timer--;
}

void Apu::Pulse::clock_sweep()
{
	if (sweep_div == 0 && sweep_on && sweep_shift && !muted())
		period = target();
	if (sweep_div == 0 || sweep_reload) {
		sweep_div = sweep_period;
		sweep_reload = false;
	}
	else
		sweep_div--;
}

uint8_t Apu::Pulse::output() const
{
	if (!length || muted() || !duty_table[duty][seq])
		return 0;
	return env.volume();
}

void Apu::Triangle::clock_timer()
{
	if (timer == 0) {
		timer = period;
		if (length && linear)
			seq = (seq + 1) & 31;
	}
	else
		timer--;
}

uint8_t Apu::Triangle::output() const
{
	if (period < 2)
		return 7;			// ultrasonic: hold the middle instead of a whine
	return tri_table[seq];
}

void Apu::Noise::clock_timer()
{
	if (timer == 0) {
		timer = period;
		uint16_t bit = (uint16_t)((shift ^ (shift >> (mode ? 6 : 1))) & 1);
		shift = (uint16_t)((shift >> 1) | (bit << 14));
	}
	else
		timer--;
}

uint8_t Apu::Noise::output() const
{
	if (!length || (shift & 1))
		return 0;
	return env.volume();
}

// ---------------------------------------------------------------------------
// registers
// ---------------------------------------------------------------------------

void Apu::write(uint16_t addr, uint8_t val)
{
	switch (addr) {
	case 0x4000: case 0x4004: {
		Pulse &p = pulse[(addr >> 2) & 1];
		p.duty = val >> 6;
		p.env.loop = (val & 0x20) != 0;
		p.env.constant = (val & 0x10) != 0;
		p.env.period = val & 0x0F;
		break;
	}
	case 0x4001: case 0x4005: {
		Pulse &p = pulse[(addr >> 2) & 1];
		p.sweep_on = (val & 0x80) != 0;
		p.sweep_period = (val >> 4) & 7;
		p.sweep_neg = (val & 0x08) != 0;
		p.sweep_shift = val & 7;
		p.sweep_reload = true;
		break;
	}
	case 0x4002: case 0x4006: {
		Pulse &p = pulse[(addr >> 2) & 1];
		p.period = (uint16_t)((p.period & 0x700) | val);
		break;
	}
	case 0x4003: case 0x4007: {
		Pulse &p = pulse[(addr >> 2) & 1];
		p.period = (uint16_t)((p.period & 0xFF) | ((val & 7) << 8));
		if (p.enabled) p.length = length_table[val >> 3];
		p.seq = 0;
		p.env.start = true;
		break;
	}
	case 0x4008:
		tri.control = (val & 0x80) != 0;
		tri.linear_period = val & 0x7F;
		break;
	case 0x400A:
		tri.period = (uint16_t)((tri.period & 0x700) | val);
		break;
	case 0x400B:
		tri.period = (uint16_t)((tri.period & 0xFF) | ((val & 7) << 8));
		if (tri.enabled) tri.length = length_table[val >> 3];
		tri.linear_reload = true;
		break;
	case 0x400C:
		noise.env.loop = (val & 0x20) != 0;
		noise.env.constant = (val & 0x10) != 0;
		noise.env.period = val & 0x0F;
		break;
	case 0x400E:
		noise.mode = (val & 0x80) != 0;
		noise.period = noise_table[val & 0x0F];
		break;
	case 0x400F:
		if (noise.enabled) noise.length = length_table[val >> 3];
		noise.env.start = true;
		break;
	case 0x4010:
		dmc.irq_on = (val & 0x80) != 0;
		dmc.loop = (val & 0x40) != 0;
		dmc.rate = dmc_table[val & 0x0F];
		if (!dmc.irq_on) dmc_irq = false;
		break;
	case 0x4011:
		dmc.level = val & 0x7F;
		break;
	case 0x4012:
		dmc.start = (uint16_t)(0xC000 | (val << 6));
		break;
	case 0x4013:
		dmc.len = (uint16_t)((val << 4) | 1);
		break;
	case 0x4015:
		pulse[0].enabled = (val & 1) != 0; if (!pulse[0].enabled) pulse[0].length = 0;
		pulse[1].enabled = (val & 2) != 0; if (!pulse[1].enabled) pulse[1].length = 0;
		tri.enabled = (val & 4) != 0;      if (!tri.enabled) tri.length = 0;
		noise.enabled = (val & 8) != 0;    if (!noise.enabled) noise.length = 0;
		dmc_irq = false;
		if (val & 0x10) {
			if (dmc.remaining == 0) {
				dmc.addr = dmc.start;
				dmc.remaining = dmc.len;
			}
		}
		else
			dmc.remaining = 0;
		break;
	case 0x4017:
		five_step = (val & 0x80) != 0;
		irq_inhibit = (val & 0x40) != 0;
		if (irq_inhibit) frame_irq = false;
		reset_delay = (cycles & 1) ? 3 : 2;		// restart 3 or 4 cycles after the write
		break;
	default:
		break;
	}
}

uint8_t Apu::peek_status() const
{
	uint8_t s = 0;
	if (pulse[0].length) s |= 0x01;
	if (pulse[1].length) s |= 0x02;
	if (tri.length) s |= 0x04;
	if (noise.length) s |= 0x08;
	if (dmc.remaining) s |= 0x10;
	if (frame_irq) s |= 0x40;
	if (dmc_irq) s |= 0x80;
	return s;
}

uint8_t Apu::read_status()
{
	uint8_t s = peek_status();
	frame_irq = false;
	return s;
}

// ---------------------------------------------------------------------------
// sequencer
// ---------------------------------------------------------------------------

void Apu::quarter_frame()
{
	pulse[0].env.clock();
	pulse[1].env.clock();
	noise.env.clock();
	if (tri.linear_reload)
		tri.linear = tri.linear_period;
	else if (tri.linear)
		tri.linear--;
	if (!tri.control)
		tri.linear_reload = false;
}

void Apu::half_frame()
{
	for (int i = 0; i < 2; i++) {
		if (pulse[i].length && !pulse[i].env.loop) pulse[i].length--;
		pulse[i].clock_sweep();
	}
	if (tri.length && !tri.control) tri.length--;
	if (noise.length && !noise.env.loop) noise.length--;
}

void Apu::dmc_step()
{
	// memory reader: refill the sample buffer
	if (!dmc.buffer_full && dmc.remaining) {
		dmc.buffer = dmc_read ? dmc_read(dmc.addr) : 0;
		dmc.buffer_full = true;
		dmc.addr = (uint16_t)(dmc.addr == 0xFFFF ? 0x8000 : dmc.addr + 1);
		if (--dmc.remaining == 0) {
			if (dmc.loop) {
				dmc.addr = dmc.start;
				dmc.remaining = dmc.len;
			}
			else if (dmc.irq_on)
				dmc_irq = true;
		}
	}
	if (dmc.timer) {
		dmc.timer--;
		return;
	}
	dmc.timer = (uint16_t)(dmc.rate - 1);
	if (!dmc.silence) {
		if (dmc.shift & 1) { if (dmc.level <= 125) dmc.level += 2; }
		else { if (dmc.level >= 2) dmc.level -= 2; }
	}
	dmc.shift >>= 1;
	if (--dmc.bits == 0) {
		dmc.bits = 8;
		if (dmc.buffer_full) {
			dmc.silence = false;
			dmc.shift = dmc.buffer;
			dmc.buffer_full = false;
		}
		else
			dmc.silence = true;
	}
}

float Apu::mix() const
{
	int p = pulse[0].output() + pulse[1].output();
	float pulse_out = p ? 95.88f / (8128.0f / p + 100.0f) : 0.0f;
	float tnd_in = tri.output() / 8227.0f + noise.output() / 12241.0f + dmc.level / 22638.0f;
	float tnd_out = tnd_in > 0 ? 159.79f / (1.0f / tnd_in + 100.0f) : 0.0f;
	return pulse_out + tnd_out;
}

void Apu::step()
{
	// timers: triangle every CPU cycle, the others every APU cycle (2 CPU)
	tri.clock_timer();
	if (cycles & 1) {
		pulse[0].clock_timer();
		pulse[1].clock_timer();
		noise.clock_timer();
	}
	dmc_step();

	// frame counter (CPU cycles)
	if (reset_delay >= 0 && --reset_delay < 0) {
		frame_cycle = 0;
		if (five_step) {
			quarter_frame();
			half_frame();
		}
	}
	else {
		frame_cycle++;
		if (!five_step) {
			switch (frame_cycle) {
			case 7457: quarter_frame(); break;
			case 14913: quarter_frame(); half_frame(); break;
			case 22371: quarter_frame(); break;
			case 29828: if (!irq_inhibit) frame_irq = true; break;
			case 29829: quarter_frame(); half_frame(); if (!irq_inhibit) frame_irq = true; break;
			case 29830: if (!irq_inhibit) frame_irq = true; frame_cycle = 0; break;
			}
		}
		else {
			switch (frame_cycle) {
			case 7457: quarter_frame(); break;
			case 14913: quarter_frame(); half_frame(); break;
			case 22371: quarter_frame(); break;
			case 37281: quarter_frame(); half_frame(); break;
			case 37282: frame_cycle = 0; break;
			}
		}
	}

	// output: box filter down to the host rate, then a DC blocker
	out_acc += mix();
	out_count += 1;
	out_phase += out_rate;
	if (out_phase >= CPU_HZ) {
		out_phase -= CPU_HZ;
		double in = out_acc / out_count;
		out_acc = out_count = 0;
		double hp = in - hp_prev_in + 0.996 * hp_prev_out;	// ~30 Hz high pass
		hp_prev_in = in;
		hp_prev_out = hp;
		double s = hp * 32767.0 * 1.4;
		if (s > 32767) s = 32767;
		if (s < -32768) s = -32768;
		audio.push_back((int16_t)s);
		audio.push_back((int16_t)s);
	}
	cycles++;
}

void Apu::run_to(uint64_t cpu_cycle)
{
	while (cycles < cpu_cycle)
		step();
}
