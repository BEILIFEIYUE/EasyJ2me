/*
	This file is part of FreeJ2ME.

	FreeJ2ME is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	FreeJ2ME is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with FreeJ2ME.  If not, see http://www.gnu.org/licenses/
*/
package javax.microedition.lcdui;

import org.recompile.mobile.Mobile;
import org.recompile.mobile.MobilePlatform;
import org.recompile.mobile.PlatformFont;

public final class Font
{
	public static final int FACE_MONOSPACE = 32;
	public static final int FACE_PROPORTIONAL = 64;
	public static final int FACE_SYSTEM = 0;

	public static final int FONT_INPUT_TEXT = 1;
	public static final int FONT_STATIC_TEXT = 0;

	public static final int SIZE_LARGE = 16;
	public static final int SIZE_MEDIUM = 0;
	public static final int SIZE_SMALL = 8;

	public static final int STYLE_BOLD = 1;
	public static final int STYLE_ITALIC = 2;
	public static final int STYLE_PLAIN = 0;
	public static final int STYLE_UNDERLINED = 4;


	private int face;
	private int style;
	private int size;

	private static Font defaultFont = null;
	private static int lastScreen = -1;
	private static final Font[] fontCache = new Font[3 * 8 * 3];

	/* v1.5.22: J2ME Loader's resolution-dependent font sizes.  The table is
	 * indexed by the emulated LCD's longer side (its ScreenWidth/Height) with
	 * three columns: small (SIZE_SMALL=8), medium (SIZE_MEDIUM=0), large
	 * (SIZE_LARGE=16).  Above the last row the 320 values are used. */
	private static final int[] SCREEN_SIZES = { 128, 176, 220, 320 };
	private static final int[] FONT_SIZES = {
		9, 13, 15,
		13, 15, 20,
		15, 18, 22,
		18, 22, 26
	};

	public PlatformFont platformFont;

	private Font(int fontFace, int fontStyle, int fontSize)
	{
		face = fontFace;
		style = fontStyle;
		size = fontSize;
		platformFont = new PlatformFont(this);
	}

	public int charsWidth(char[] ch, int offset, int length)
	{
		int len = 0;
		for(int i=offset; i<ch.length+length; i++)
		{
			if(i<ch.length) { len += charWidth(ch[i]); }
		}
		return len;
	}

	public int charWidth(char ch) { return stringWidth(String.valueOf(ch)); }

	public int getBaselinePosition() { return platformFont.getAscent(); }

	public static Font getDefaultFont()
	{
		ensureScreen();
		if (defaultFont == null) defaultFont = new Font(FACE_SYSTEM, STYLE_PLAIN, SIZE_MEDIUM);
		return defaultFont;
	}

	public int getFace() { return face; }

	public static Font getFont(int fontSpecifier) { return getDefaultFont(); }

	public static Font getFont(int face, int style, int size)
	{
		ensureScreen();
		int fi = face == FACE_MONOSPACE ? 1 : face == FACE_PROPORTIONAL ? 2 : 0;
		int zi = size == SIZE_SMALL ? 1 : size == SIZE_LARGE ? 2 : 0;
		if (size != SIZE_SMALL && size != SIZE_MEDIUM && size != SIZE_LARGE) size = SIZE_MEDIUM;
		int idx = (fi * 8 + (style & 7)) * 3 + zi;
		Font f = fontCache[idx];
		if (f == null)
		{
			f = new Font(face, style, size);
			fontCache[idx] = f;
		}
		return f;
	}

	public int getHeight() { return platformFont.getHeight(); }

	public int getSize() { return size; }

	public int getPointSize() { return convertSize(size); }

	public int getStyle() { return style; }

	public boolean isBold() { return (style & STYLE_BOLD) == STYLE_BOLD; }

	public boolean isItalic() { return (style & STYLE_ITALIC) == STYLE_ITALIC; }

	public boolean isPlain() { return style == STYLE_PLAIN; }

	public boolean isUnderlined() { return (style & STYLE_UNDERLINED) == STYLE_UNDERLINED; }

	public int stringWidth(String str)
	{
		return platformFont.stringWidth(str);
	}

	public int substringWidth(String str, int offset, int len)
	{
		return stringWidth(str.substring(offset, offset+len));
	}

	private static int screenMax()
	{
		MobilePlatform p = Mobile.getPlatform();
		if (p == null) return 0;
		int m = Math.max(p.lcdWidth, p.lcdHeight);
		return m > 0 ? m : 0;
	}

	private static void ensureScreen()
	{
		int s = screenMax();
		if (s != lastScreen)
		{
			lastScreen = s;
			defaultFont = null;
			for (int i = 0; i < fontCache.length; i++) fontCache[i] = null;
		}
	}

	/* Target line height in pixels for the current emulated LCD resolution. */
	private int convertSize(int size)
	{
		int type = size == SIZE_SMALL ? 0 : size == SIZE_LARGE ? 2 : 1;
		int screen = screenMax();
		if (screen <= 0) screen = 320;
		for (int i = 0; i < SCREEN_SIZES.length; i++)
		{
			if (SCREEN_SIZES[i] >= screen) return FONT_SIZES[i * 3 + type];
		}
		return FONT_SIZES[FONT_SIZES.length - 3 + type];
	}
}
