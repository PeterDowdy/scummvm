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

#ifndef AGS_HD_H
#define AGS_HD_H

#include "common/path.h"
#include "common/rect.h"
#include "graphics/pixelformat.h"
#include "graphics/surface.h"

namespace AGS {

/**
 * HD output for AGS games (QFG2 AGDI), the counterpart of the SCI drivers.
 *
 * AGS composes every frame into one "virtual screen" bitmap at the game's resolution and hands the whole
 * of it to ScummVMRendererGraphicsDriver::Present(). With an HD pack present (hd/manifest.json: {"scale": N}
 * in the game folder, or ConfMan "hd_pack_path"), the OSystem screen is N x larger and HdOutput shows each
 * presented frame as N x N blocks of its pixels. The game itself, its scripts, mouse coordinates and hit
 * testing stay at the game's resolution: mouse events are divided by N and warps multiplied.
 *
 * `hd_dump_path` / `hd_dump_interval` write hd-NNNN.png / low-NNNN.png pairs as the SCI drivers do.
 * This is the output path only: no HD art is substituted yet.
 */
class HdOutput {
public:
	/** Returns nullptr when no HD pack is configured or found. */
	static HdOutput *create();
	~HdOutput();

	int scale() const { return _scale; }

	/** True for the colour depths it can present (not 8-bit: that needs the game's palette). */
	static bool supportsDepth(int depth) { return depth == 16 || depth == 32; }

	/** Switch OSystem to the N x larger screen for a game of w x h pixels. */
	void initScreen(int w, int h);

	/** Show a frame of the game (its virtual screen) at N x. */
	void present(const Graphics::Surface &src);

	/** Writes a dump a busy burst of presents skipped. */
	void tick();

	Common::Point toLow(const Common::Point &p) const { return Common::Point(p.x / _scale, p.y / _scale); }
	void warpMouse(int x, int y) const;

	const Graphics::PixelFormat &format() const { return _format; }

private:
	explicit HdOutput(int scale);
	void dumpFrame();

	int _scale;
	int _w, _h;
	Graphics::PixelFormat _format;
	byte *_low;   ///< the last frame shown, in the screen format
	byte *_out;   ///< the N x frame
	Common::Path _dumpPath;
	uint32 _dumpInterval, _lastDump, _dumpCount;
	bool _dumpPending;
};

} // End of namespace AGS

#endif
