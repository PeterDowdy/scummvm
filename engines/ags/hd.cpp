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
#include "common/formats/json.h"
#include "common/list.h"
#include "common/system.h"
#include "engines/util.h"
#ifdef USE_PNG
#include "image/png.h"
#endif
#include "ags/hd.h"

namespace AGS {

HdOutput *HdOutput::create() {
	Common::FSNode root;
	if (ConfMan.hasKey("hd_pack_path"))
		root = Common::FSNode(ConfMan.getPath("hd_pack_path"));
	else
		root = Common::FSNode(ConfMan.getPath("path")).getChild("hd");
	if (!root.exists() || !root.isDirectory())
		return nullptr;
	if (ConfMan.hasKey("hd_disable") && ConfMan.getBool("hd_disable"))
		return nullptr;

	int scale = 4;
	Common::FSNode manifest = root.getChild("manifest.json");
	if (manifest.exists()) {
		Common::SeekableReadStream *s = manifest.createReadStream();
		if (s) {
			Common::String text = s->readString(0, s->size());
			delete s;
			Common::JSONValue *v = Common::JSON::parse(text);
			if (v && v->isObject() && v->hasChild("scale") && v->child("scale")->isIntegerNumber())
				scale = (int)v->child("scale")->asIntegerNumber();
			delete v;
		}
	}
	if (scale < 1 || scale > 8) {
		warning("HD pack: unsupported scale %d, HD disabled", scale);
		return nullptr;
	}
	debug("HD pack: %s, scale %d", root.getPath().toString().c_str(), scale);
	return new HdOutput(scale);
}

HdOutput::HdOutput(int scale) : _scale(scale), _w(0), _h(0), _low(nullptr), _out(nullptr), _dumpInterval(0), _lastDump(0),
		_dumpCount(0), _dumpPending(false) {
	if (ConfMan.hasKey("hd_dump_path")) {
		_dumpPath = ConfMan.getPath("hd_dump_path");
		_dumpInterval = ConfMan.hasKey("hd_dump_interval") ? ConfMan.getInt("hd_dump_interval") : 2000;
	}
}

HdOutput::~HdOutput() {
	delete[] _low;
	delete[] _out;
}

void HdOutput::initScreen(int w, int h) {
	// True colour: the backend's default ("best") format may be 16-bit, so ask for a 32-bit one when it has it
	Common::List<Graphics::PixelFormat> formats = g_system->getSupportedFormats();
	Graphics::PixelFormat want = formats.front();
	for (const auto &f : formats) {
		if (f.bytesPerPixel == 4) {
			want = f;
			break;
		}
	}
	initGraphics(w * _scale, h * _scale, &want);
	_format = g_system->getScreenFormat();
	if (_format.bytesPerPixel != 2 && _format.bytesPerPixel != 4)
		error("HD layer needs a 16- or 32-bit screen format (got %d bytes per pixel)", _format.bytesPerPixel);
	_w = w;
	_h = h;
	delete[] _low;
	delete[] _out;
	_low = new byte[w * h * _format.bytesPerPixel]();
	_out = new byte[w * _scale * h * _scale * _format.bytesPerPixel]();
}

void HdOutput::present(const Graphics::Surface &src) {
	if (!_out || src.w != _w || src.h != _h)
		return;
	const int n = _scale, bpp = _format.bytesPerPixel;
	const int outPitch = _w * n * bpp;

	for (int y = 0; y < _h; y++) {
		const byte *s = (const byte *)src.getBasePtr(0, y);
		byte *low = _low + y * _w * bpp;
		byte *row = _out + y * n * outPitch;
		for (int x = 0; x < _w; x++) {
			uint32 raw = src.format.bytesPerPixel == 4 ? ((const uint32 *)s)[x] : ((const uint16 *)s)[x];
			uint8 r, g, b;
			src.format.colorToRGB(raw, r, g, b);
			const uint32 c = _format.RGBToColor(r, g, b);
			if (bpp == 4) {
				((uint32 *)low)[x] = c;
				for (int i = 0; i < n; i++)
					((uint32 *)row)[x * n + i] = c;
			} else {
				((uint16 *)low)[x] = (uint16)c;
				for (int i = 0; i < n; i++)
					((uint16 *)row)[x * n + i] = (uint16)c;
			}
		}
		for (int j = 1; j < n; j++)
			memcpy(row + j * outPitch, row, outPitch);
	}
	g_system->copyRectToScreen(_out, outPitch, 0, 0, _w * n, _h * n);
	g_system->updateScreen();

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

void HdOutput::tick() {
	if (_dumpPending && g_system->getMillis() - _lastDump >= _dumpInterval) {
		_lastDump = g_system->getMillis();
		_dumpPending = false;
		dumpFrame();
	}
}

void HdOutput::warpMouse(int x, int y) const {
	g_system->warpMouse(x * _scale, y * _scale);
}

/** Debug/test aid: write the HD frame and the game-resolution frame into hd_dump_path, as the SCI drivers do. */
void HdOutput::dumpFrame() {
#ifdef USE_PNG
	Graphics::Surface hd;
	hd.init(_w * _scale, _h * _scale, _w * _scale * _format.bytesPerPixel, _out, _format);
	Graphics::Surface low;
	low.init(_w, _h, _w * _format.bytesPerPixel, _low, _format);

	Common::DumpFile f;
	if (_dumpCount == 0 && f.open(_dumpPath.appendComponent("hd-format.txt"), true)) {
		f.writeString(Common::String::format("%d %d %d\n", _format.rBits(), _format.gBits(), _format.bBits()));
		f.close();
	}
	if (f.open(_dumpPath.appendComponent(Common::String::format("hd-%04d.png", _dumpCount)), true))
		Image::writePNG(f, hd);
	f.close();
	if (f.open(_dumpPath.appendComponent(Common::String::format("low-%04d.png", _dumpCount)), true))
		Image::writePNG(f, low);
	f.close();
	// Written last, so a reader knows which dump is complete
	if (f.open(_dumpPath.appendComponent("hd-last.txt"), true))
		f.writeString(Common::String::format("%d\n", _dumpCount));
	f.close();
	_dumpCount++;
#endif
}

} // End of namespace AGS
