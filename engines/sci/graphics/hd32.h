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

#ifndef SCI_GRAPHICS_HD32_H
#define SCI_GRAPHICS_HD32_H

#include "common/fs.h"
#include "common/rect.h"
#include "graphics/pixelformat.h"

namespace Sci {

class GfxHd;

/**
 * HD output for SCI32 games (QFG4), the counterpart of HdGfxDriver for SCI1.1.
 *
 * SCI32 draws a scene graph into a 320x200 CLUT8 buffer (GfxFrameout::_currentBuffer) and hands rectangles of
 * it to OSystem, with a hardware palette alongside. With a pack present (see hd.h) the screen is instead N x
 * larger and true colour, and everything that went to OSystem comes here: GfxHd32 keeps the low-res screen as
 * the game sees it (the pixels it was given, and the palette), and presents each changed rectangle as N x N
 * blocks of the live palette colour. A palette change recolours the whole screen at once, as it does in
 * CLUT8. The mouse, and the software cursor GfxCursor32 paints into the screen, stay in low-res coordinates.
 *
 * `hd_dump_path` / `hd_dump_interval` write hd-NNNN.png / low-NNNN.png pairs as the SCI1.1 driver does.
 */
class GfxHd32 {
public:
	/** Returns nullptr when no HD pack is configured or found. */
	static GfxHd32 *create(int16 width, int16 height);
	~GfxHd32();

	int scale() const { return _scale; }

	/** Switch OSystem to the N x larger true-colour screen. */
	void initScreen();

	/**
	 * A video player is about to draw straight into the OSystem screen at low-res coordinates, as it does
	 * without HD: give it that screen (8-bit, low-res) and pass everything on to OSystem until `resume`.
	 */
	void suspend();
	/** The video is over: back to the N x screen, which starts black like the screen after a video. */
	void resume();
	bool suspended() const { return _suspended; }

	/** OSystem::copyRectToScreen for a low-res CLUT8 rectangle. */
	void copyRectToScreen(const byte *src, int pitch, int x, int y, int w, int h);
	/** OSystem::getPaletteManager()->setPalette: recolours everything shown. */
	void setPalette(const byte *colors, uint start, uint num);
	/** Present the whole screen again (the palette changed, or the game redrew it). */
	void presentAll();
	/** Called once per frame: writes a dump a busy burst of presents skipped. */
	void tick();

	/**
	 * Debug/test aid: after the game's rectangles are shown (and before the software cursor is painted) the screen
	 * must equal the engine's frame buffer and hardware palette. Logs, on the graphics debug channel, what
	 * doesn't: a draw path that didn't come through here.
	 */
	void verify(const byte *buffer, const byte *palette, const Common::Rect &ignore);

	Common::Point toLow(const Common::Point &p) const { return _suspended ? p : Common::Point(p.x / _scale, p.y / _scale); }
	void warpMouse(int16 x, int16 y) const;
	void setShakePos(int shakeXOffset, int shakeYOffset) const;

private:
	GfxHd32(GfxHd *hd, int16 width, int16 height);
	void present(const Common::Rect &r);
	void dumpFrame();

	GfxHd *_hd;
	int _scale;
	int16 _w, _h;
	Graphics::PixelFormat _format;
	byte *_low;            ///< the screen as the game left it (palette indices)
	byte *_out;            ///< the HD frame, in the screen format
	byte _palette[256 * 3];

	bool _suspended;

	Common::Path _dumpPath;
	uint32 _dumpInterval, _lastDump, _dumpCount;
	bool _dumpPending;
};

} // End of namespace Sci

#endif
