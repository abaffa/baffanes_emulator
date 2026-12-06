//
// main.cpp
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
// baffanes: Nintendo Entertainment System (NES) emulator, SDL2 front end.
//
//   ./bin/baffanes game.nes [options]
//
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifdef HAVE_SDL2
#define SDL_MAIN_HANDLED
#include <SDL.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

#include "6502.h"
#include "nes.h"

static Nes nes;

// ---- 6502 bus ----
uint8_t read6502(uint16_t addr) { return nes.read(addr); }
uint8_t read6502_debug(uint16_t addr) { return nes.peek(addr); }
void write6502(uint16_t addr, uint8_t val) { nes.write(addr, val); }
static void each_instruction(void) { nes.interrupts(); }

struct Options {
	std::string rom;
	int scale = 3;
	bool window = true;
	long frames = 0;			// quit after N frames
	long shot_frame = 0;		// save frame N
	std::string shot_file;
	bool trace = false;
	std::string input;			// scripted buttons: "frame:buttons,..." (tests)
};

static void usage(void)
{
	printf("baffanes - Nintendo Entertainment System (NES) emulator\n\n"
		"usage: baffanes GAME.nes [options]\n\n"
		"  --scale N         window scale (default 3)\n"
		"  --shot N FILE     save frame N as a BMP\n"
		"  --frames N        quit after N frames\n"
		"  --nowindow        no window and no sound (with --frames/--shot)\n"
		"  --input LIST      press buttons from a frame on: 60:start,90:-,120:a+right\n"
		"  --trace           CPU trace on stderr\n\n"
		"mappers: 0 NROM, 1 MMC1, 2 UxROM, 3 CNROM, 4 MMC3, 7 AxROM, 11 Color Dreams, 66 GxROM\n\n"
		"keys: controller 1  arrows, X = A, Z = B, Right Shift = Select, Enter = Start\n"
		"      controller 2  W A S D, K = A, J = B, U = Select, I = Start\n"
		"      game controllers (SDL) are controllers 1 and 2\n"
		"      F2 reset, F9 power off/on, F11 pause, F12 screenshot, Esc quit\n");
}

static bool parse(int argc, char **argv, Options &o)
{
	for (int i = 1; i < argc; i++) {
		std::string a = argv[i];
		bool next = i + 1 < argc;
		if (a == "--scale" && next) o.scale = atoi(argv[++i]);
		else if (a == "--frames" && next) o.frames = atol(argv[++i]);
		else if (a == "--shot" && i + 2 < argc) { o.shot_frame = atol(argv[++i]); o.shot_file = argv[++i]; }
		else if (a == "--nowindow") o.window = false;
		else if (a == "--input" && next) o.input = argv[++i];
		else if (a == "--trace") o.trace = true;
		else if (a == "-h" || a == "--help") return false;
		else if (a[0] != '-' && o.rom.empty()) o.rom = a;
		else { printf("unknown option: %s\n\n", a.c_str()); return false; }
	}
	if (o.scale < 1) o.scale = 1;
	return !o.rom.empty();
}

// scripted input: "60:start,90:-,120:a+right" -> buttons of controller 1
static uint8_t scripted(const std::string &list, uint64_t frame, bool &active)
{
	uint8_t b = 0;
	active = false;
	size_t p = 0;
	while (p < list.size()) {
		size_t e = list.find(',', p);
		std::string item = list.substr(p, e == std::string::npos ? std::string::npos : e - p);
		p = (e == std::string::npos) ? list.size() : e + 1;
		size_t c = item.find(':');
		if (c == std::string::npos || (uint64_t)atol(item.c_str()) > frame)
			continue;
		active = true;
		b = 0;
		std::string keys = item.substr(c + 1) + "+";
		size_t q = 0;
		while (q < keys.size()) {
			size_t k = keys.find('+', q);
			std::string key = keys.substr(q, k - q);
			q = k + 1;
			if (key == "a") b |= BTN_A;
			else if (key == "b") b |= BTN_B;
			else if (key == "select") b |= BTN_SELECT;
			else if (key == "start") b |= BTN_START;
			else if (key == "up") b |= BTN_UP;
			else if (key == "down") b |= BTN_DOWN;
			else if (key == "left") b |= BTN_LEFT;
			else if (key == "right") b |= BTN_RIGHT;
		}
	}
	return b;
}

#ifdef HAVE_SDL2
struct Host {
	SDL_Window *window = nullptr;
	SDL_Renderer *renderer = nullptr;
	SDL_Texture *texture = nullptr;
	SDL_AudioDeviceID audio = 0;
	SDL_GameController *pad[2] = { nullptr, nullptr };
	int shot_seq = 0;
	bool paused = false;
};

static bool host_open(Host &h, const Options &o, std::string &err)
{
	SDL_SetMainReady();
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
		err = std::string("SDL_Init: ") + SDL_GetError();
		return false;
	}
	int w = 256 * o.scale * 8 / 7, hgt = 240 * o.scale;		// 8:7 pixel aspect
	std::string title = "baffanes - " + o.rom;
	h.window = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
		w, hgt, SDL_WINDOW_RESIZABLE);
	if (!h.window) { err = std::string("SDL_CreateWindow: ") + SDL_GetError(); return false; }
	h.renderer = SDL_CreateRenderer(h.window, -1, 0);
	if (!h.renderer) { err = std::string("SDL_CreateRenderer: ") + SDL_GetError(); return false; }
	SDL_RenderSetLogicalSize(h.renderer, w, hgt);
	h.texture = SDL_CreateTexture(h.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 256, 240);
	if (!h.texture) { err = std::string("SDL_CreateTexture: ") + SDL_GetError(); return false; }

	SDL_AudioSpec want, have;
	SDL_zero(want);
	want.freq = 44100;
	want.format = AUDIO_S16SYS;
	want.channels = 2;
	want.samples = 1024;
	h.audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
	if (h.audio) {
		nes.apu.set_rate(have.freq);
		SDL_PauseAudioDevice(h.audio, 0);
	}
	else
		fprintf(stderr, "no audio: %s\n", SDL_GetError());

	for (int i = 0, n = 0; i < SDL_NumJoysticks() && n < 2; i++)
		if (SDL_IsGameController(i) && (h.pad[n] = SDL_GameControllerOpen(i)) != nullptr)
			n++;
	return true;
}

static void host_close(Host &h)
{
	for (int i = 0; i < 2; i++)
		if (h.pad[i]) SDL_GameControllerClose(h.pad[i]);
	if (h.audio) SDL_CloseAudioDevice(h.audio);
	if (h.texture) SDL_DestroyTexture(h.texture);
	if (h.renderer) SDL_DestroyRenderer(h.renderer);
	if (h.window) SDL_DestroyWindow(h.window);
	SDL_Quit();
}

static void host_present(Host &h)
{
	void *pixels;
	int pitch;
	if (SDL_LockTexture(h.texture, NULL, &pixels, &pitch) == 0) {
		for (int y = 0; y < 240; y++) {
			uint32_t *dst = (uint32_t *)((uint8_t *)pixels + y * pitch);
			uint8_t e = nes.ppu.emphasis[y];
			for (int x = 0; x < 256; x++)
				dst[x] = 0xFF000000u | Nes::rgb(nes.ppu.frame[y][x], e);
		}
		SDL_UnlockTexture(h.texture);
	}
	SDL_RenderClear(h.renderer);
	SDL_RenderCopy(h.renderer, h.texture, NULL, NULL);
	SDL_RenderPresent(h.renderer);
}

static uint8_t pad_buttons(SDL_GameController *p)
{
	if (!p) return 0;
	uint8_t b = 0;
	if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_A)) b |= BTN_B;	// bottom: B
	if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_B)) b |= BTN_A;	// right: A
	if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_X)) b |= BTN_B;
	if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_Y)) b |= BTN_A;
	if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_BACK)) b |= BTN_SELECT;
	if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_START)) b |= BTN_START;
	int ax = SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_LEFTX);
	int ay = SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_LEFTY);
	if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_DPAD_UP) || ay < -16000) b |= BTN_UP;
	if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ay > 16000) b |= BTN_DOWN;
	if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_DPAD_LEFT) || ax < -16000) b |= BTN_LEFT;
	if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || ax > 16000) b |= BTN_RIGHT;
	return b;
}

// returns false to quit
static bool host_events(Host &h)
{
	SDL_Event e;
	while (SDL_PollEvent(&e)) {
		if (e.type == SDL_QUIT)
			return false;
		if (e.type != SDL_KEYDOWN || e.key.repeat)
			continue;
		switch (e.key.keysym.scancode) {
		case SDL_SCANCODE_ESCAPE: return false;
		case SDL_SCANCODE_F2: nes.reset(); break;
		case SDL_SCANCODE_F9: nes.power_on(); break;
		case SDL_SCANCODE_F11: h.paused = !h.paused; break;
		case SDL_SCANCODE_F12: {
			char name[64];
			snprintf(name, sizeof(name), "baffanes_%03d.bmp", h.shot_seq++);
			if (nes.save_bmp(name))
				fprintf(stderr, "screenshot %s\n", name);
			break;
		}
		default: break;
		}
	}
	const Uint8 *k = SDL_GetKeyboardState(NULL);
	uint8_t b0 = 0, b1 = 0;
	if (k[SDL_SCANCODE_X]) b0 |= BTN_A;
	if (k[SDL_SCANCODE_Z]) b0 |= BTN_B;
	if (k[SDL_SCANCODE_RSHIFT]) b0 |= BTN_SELECT;
	if (k[SDL_SCANCODE_RETURN]) b0 |= BTN_START;
	if (k[SDL_SCANCODE_UP]) b0 |= BTN_UP;
	if (k[SDL_SCANCODE_DOWN]) b0 |= BTN_DOWN;
	if (k[SDL_SCANCODE_LEFT]) b0 |= BTN_LEFT;
	if (k[SDL_SCANCODE_RIGHT]) b0 |= BTN_RIGHT;
	if (k[SDL_SCANCODE_K]) b1 |= BTN_A;
	if (k[SDL_SCANCODE_J]) b1 |= BTN_B;
	if (k[SDL_SCANCODE_U]) b1 |= BTN_SELECT;
	if (k[SDL_SCANCODE_I]) b1 |= BTN_START;
	if (k[SDL_SCANCODE_W]) b1 |= BTN_UP;
	if (k[SDL_SCANCODE_S]) b1 |= BTN_DOWN;
	if (k[SDL_SCANCODE_A]) b1 |= BTN_LEFT;
	if (k[SDL_SCANCODE_D]) b1 |= BTN_RIGHT;
	nes.buttons[0] = (uint8_t)(b0 | pad_buttons(h.pad[0]));
	nes.buttons[1] = (uint8_t)(b1 | pad_buttons(h.pad[1]));
	return true;
}

static void host_audio(Host &h)
{
	if (h.audio && !nes.apu.audio.empty()) {
		// keep at most ~100 ms queued
		if (SDL_GetQueuedAudioSize(h.audio) < 44100 * 4 / 10)
			SDL_QueueAudio(h.audio, nes.apu.audio.data(), (Uint32)(nes.apu.audio.size() * sizeof(int16_t)));
	}
	nes.apu.audio.clear();
}
#endif

int main(int argc, char **argv)
{
	Options o;
	if (!parse(argc, argv, o)) {
		usage();
		return 1;
	}
	std::string err;
	if (!nes.load(o.rom, err)) {
		fprintf(stderr, "%s\n", err.c_str());
		return 1;
	}
	printf("baffanes: %s - mapper %d (%s), PRG %uK, CHR %uK%s%s\n", o.rom.c_str(),
		nes.cart.mapper_id(), nes.cart.mapper_name(),
		(unsigned)(nes.cart.prg_size() / 1024), (unsigned)(nes.cart.chr_size() / 1024),
		nes.cart.chr_ram() ? " RAM" : "", nes.cart.has_battery() ? ", battery" : "");

	init6502();
	log_6502 = o.trace ? 1 : 0;
	hookexternal(each_instruction);
	nes.power_on();

#ifdef HAVE_SDL2
	Host h;
	if (o.window && !host_open(h, o, err)) {
		fprintf(stderr, "%s\n", err.c_str());
		return 1;
	}
	uint64_t next = o.window ? SDL_GetPerformanceCounter() : 0;
	const double period = o.window ? SDL_GetPerformanceFrequency() / NES_FPS : 0;
	double next_f = (double)next;
#else
	if (o.window) {
		fprintf(stderr, "built without SDL2: use --nowindow with --frames/--shot\n");
		return 1;
	}
#endif

	for (;;) {
#ifdef HAVE_SDL2
		if (o.window && !host_events(h))
			break;
#endif
		if (!o.input.empty()) {
			bool active;
			uint8_t b = scripted(o.input, nes.ppu.frame_count, active);
			if (active) nes.buttons[0] = b;
		}
#ifdef HAVE_SDL2
		if (!(o.window && h.paused))
#endif
			nes.run_frame();

		if (o.shot_frame > 0 && (long)nes.ppu.frame_count >= o.shot_frame) {
			if (nes.save_bmp(o.shot_file))
				fprintf(stderr, "frame %ld saved to %s\n", o.shot_frame, o.shot_file.c_str());
			o.shot_frame = 0;
		}
		if (o.frames > 0 && (long)nes.ppu.frame_count >= o.frames)
			break;

#ifdef HAVE_SDL2
		if (o.window) {
			host_present(h);
			host_audio(h);
			next_f += period;
			uint64_t now = SDL_GetPerformanceCounter();
			if (next_f > (double)now)
				SDL_Delay((Uint32)((next_f - (double)now) * 1000 / SDL_GetPerformanceFrequency()));
			else if ((double)now - next_f > period * 10)
				next_f = (double)now;		// far behind: resync
			continue;
		}
#endif
		nes.apu.audio.clear();
		if (o.frames == 0 && o.shot_frame == 0 && nes.ppu.frame_count > 100000)
			break;
	}

	nes.cart.save();
#ifdef HAVE_SDL2
	if (o.window)
		host_close(h);
#endif
	return 0;
}
