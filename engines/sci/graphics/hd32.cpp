/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "common/config-manager.h"
#include "common/file.h"
#include "common/list.h"
#include "common/system.h"
#include "engines/util.h"
#include "graphics/paletteman.h"
#include "graphics/surface.h"
#ifdef USE_PNG
#include "image/png.h"
#endif
#include "sci/sci.h"
#include "sci/graphics/hd.h"
#include "sci/graphics/hd32.h"

namespace Sci {

GfxHd32 *GfxHd32::create(int16 width, int16 height) {
	GfxHd *hd = GfxHd::create();
	if (!hd)
		return nullptr;
	return new GfxHd32(hd, width, height);
}

GfxHd32::GfxHd32(GfxHd *hd, int16 width, int16 height) : _hd(hd), _scale(hd->scale()), _w(width), _h(height),
		_low(nullptr), _out(nullptr), _suspended(false), _dumpInterval(0), _lastDump(0), _dumpCount(0), _dumpPending(false) {
	memset(_palette, 0, sizeof(_palette));
	if (ConfMan.hasKey("hd_dump_path")) {
		_dumpPath = ConfMan.getPath("hd_dump_path");
		_dumpInterval = ConfMan.hasKey("hd_dump_interval") ? ConfMan.getInt("hd_dump_interval") : 2000;
	}
}

GfxHd32::~GfxHd32() {
	delete[] _low;
	delete[] _out;
	delete _hd;
}

void GfxHd32::initScreen() {
	// True-colour output needs a 32-bit screen; the backend's default ("best") format may be 16-bit.
	Common::List<Graphics::PixelFormat> formats = g_system->getSupportedFormats();
	Graphics::PixelFormat want = formats.front();
	for (const auto &f : formats) {
		if (f.bytesPerPixel == 4) {
			want = f;
			break;
		}
	}
	initGraphics(_w * _scale, _h * _scale, &want);
	_format = g_system->getScreenFormat();
	if (_format.bytesPerPixel != 2 && _format.bytesPerPixel != 4)
		error("HD layer needs a 16- or 32-bit screen format (got %d bytes per pixel)", _format.bytesPerPixel);

	delete[] _low;
	delete[] _out;
	_low = new byte[_w * _h]();
	_out = new byte[_w * _scale * _h * _scale * _format.bytesPerPixel]();
}

void GfxHd32::suspend() {
	if (_suspended)
		return;
	_suspended = true;
	initGraphics(_w, _h);
	g_system->getPaletteManager()->setPalette(_palette, 0, 256);
}

void GfxHd32::resume() {
	if (!_suspended)
		return;
	_suspended = false;
	initScreen();
}

void GfxHd32::copyRectToScreen(const byte *src, int pitch, int x, int y, int w, int h) {
	if (_suspended) {
		g_system->copyRectToScreen(src, pitch, x, y, w, h);
		return;
	}
	Common::Rect r(x, y, x + w, y + h);
	r.clip(Common::Rect(_w, _h));
	if (r.isEmpty())
		return;
	for (int j = r.top; j < r.bottom; j++)
		memcpy(_low + j * _w + r.left, src + (j - y) * pitch + (r.left - x), r.width());
	present(r);
}

void GfxHd32::setPalette(const byte *colors, uint start, uint num) {
	if (start + num > 256)
		return;
	memcpy(_palette + start * 3, colors, num * 3);
	if (_suspended)
		g_system->getPaletteManager()->setPalette(colors, start, num);
	else
		presentAll();
}

void GfxHd32::presentAll() {
	if (_low)
		present(Common::Rect(_w, _h));
}

void GfxHd32::present(const Common::Rect &r) {
	const int n = _scale;
	const int bpp = _format.bytesPerPixel;
	const int pitch = _w * n * bpp;

	uint32 colour[256];
	for (int i = 0; i < 256; i++)
		colour[i] = _format.RGBToColor(_palette[i * 3], _palette[i * 3 + 1], _palette[i * 3 + 2]);

	for (int y = r.top; y < r.bottom; y++) {
		byte *row = _out + y * n * pitch + r.left * n * bpp;
		for (int x = r.left; x < r.right; x++) {
			const uint32 c = colour[_low[y * _w + x]];
			byte *block = row + (x - r.left) * n * bpp;
			for (int i = 0; i < n; i++) {
				if (bpp == 4)
					((uint32 *)block)[i] = c;
				else
					((uint16 *)block)[i] = (uint16)c;
			}
		}
		// The rest of this low-res row's N lines repeat the first
		for (int j = 1; j < n; j++)
			memcpy(row + j * pitch, row, r.width() * n * bpp);
	}
	g_system->copyRectToScreen(_out + r.top * n * pitch + r.left * n * bpp, pitch, r.left * n, r.top * n, r.width() * n, r.height() * n);

	if (_dumpInterval) {
		if (g_system->getMillis() - _lastDump >= _dumpInterval) {
			_lastDump = g_system->getMillis();
			_dumpPending = false;
			dumpFrame();
		} else {
			_dumpPending = true;
		}
	}
}

void GfxHd32::tick() {
	if (!_suspended && _dumpPending && g_system->getMillis() - _lastDump >= _dumpInterval) {
		_lastDump = g_system->getMillis();
		_dumpPending = false;
		dumpFrame();
	}
}

void GfxHd32::verify(const byte *buffer, const byte *palette, const Common::Rect &ignore) {
	if (_suspended)
		return;
	int pixels = 0, colours = 0;
	Common::Rect box(0, 0, 0, 0);
	for (int y = 0; y < _h; y++) {
		for (int x = 0; x < _w; x++) {
			const byte a = buffer[y * _w + x], b = _low[y * _w + x];
			if (a == b || ignore.contains(x, y) || !memcmp(palette + a * 3, _palette + b * 3, 3))
				continue;
			if (!pixels++)
				box = Common::Rect(x, y, x + 1, y + 1);
			else
				box.extend(Common::Rect(x, y, x + 1, y + 1));
		}
	}
	for (int i = 0; i < 256; i++)
		colours += memcmp(palette + i * 3, _palette + i * 3, 3) != 0;
	if (pixels || colours)
		debugC(1, kDebugLevelGraphics, "HD32 mismatch: %d pixels differ from the engine's buffer (within %d,%d-%d,%d), %d palette entries",
			pixels, box.left, box.top, box.right, box.bottom, colours);
}

void GfxHd32::warpMouse(int16 x, int16 y) const {
	g_system->warpMouse(x * (_suspended ? 1 : _scale), y * (_suspended ? 1 : _scale));
}

void GfxHd32::setShakePos(int shakeXOffset, int shakeYOffset) const {
	const int n = _suspended ? 1 : _scale;
	g_system->setShakePos(shakeXOffset * n, shakeYOffset * n);
}

/** Debug/test aid: write the HD frame and the low-res frame into hd_dump_path, as the SCI1.1 driver does. */
void GfxHd32::dumpFrame() {
#ifdef USE_PNG
	Graphics::Surface hd;
	hd.init(_w * _scale, _h * _scale, _w * _scale * _format.bytesPerPixel, _out, _format);
	Graphics::Surface low;
	low.init(_w, _h, _w, _low, Graphics::PixelFormat::createFormatCLUT8());

	Common::DumpFile f;
	if (_dumpCount == 0 && f.open(_dumpPath.appendComponent("hd-format.txt"), true)) {
		f.writeString(Common::String::format("%d %d %d\n", _format.rBits(), _format.gBits(), _format.bBits()));
		f.close();
	}
	if (f.open(_dumpPath.appendComponent(Common::String::format("hd-%04d.png", _dumpCount)), true))
		Image::writePNG(f, hd);
	f.close();
	if (f.open(_dumpPath.appendComponent(Common::String::format("low-%04d.png", _dumpCount)), true))
		Image::writePNG(f, low, _palette, 256);
	f.close();
	// Written last, so a reader knows which dump is complete
	if (f.open(_dumpPath.appendComponent("hd-last.txt"), true))
		f.writeString(Common::String::format("%d\n", _dumpCount));
	f.close();
	_dumpCount++;
#endif
}

} // End of namespace Sci
