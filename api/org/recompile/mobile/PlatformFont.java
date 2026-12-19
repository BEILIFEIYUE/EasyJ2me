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
package org.recompile.mobile;

import javax.microedition.lcdui.Font;

import java.awt.Graphics2D;
import java.awt.image.BufferedImage;
import java.awt.font.TextAttribute;

import java.util.Hashtable;
import java.util.Map;

public class PlatformFont
{
	private Graphics2D gc;

	public java.awt.Font awtFont;

	private int height;
	private int ascent;

	public PlatformFont(Font font)
	{
		// We'll use SansSerif for both SYSTEM and PROPORTIONAL
		String fontFace = java.awt.Font.SANS_SERIF;
		if(font.getFace() == Font.FACE_MONOSPACE) { fontFace = java.awt.Font.MONOSPACED; }

		// v1.5.22: font.getPointSize() is now the resolution-dependent target
		// line height (J2ME Loader's SCREEN_SIZES/FONT_SIZES table).  Like
		// J2ME Loader (paint.setTextSize(height * height / fontSpacing)) pick
		// the AWT size so the resulting line height matches that target.
		int target = font.getPointSize();
		gc = new BufferedImage(1, 1, BufferedImage.TYPE_INT_RGB).createGraphics();
		gc.setFont(new java.awt.Font(fontFace, font.getStyle(), target));
		int spacing = gc.getFontMetrics().getHeight();
		if (spacing < 1) spacing = target < 1 ? 1 : target;
		float px = (float)target * (float)target / (float)spacing;
		if (px < 1f) px = 1f;
		awtFont = new java.awt.Font(fontFace, font.getStyle(), 1).deriveFont(px);

		// Standard java doesn't handle underlining the same way, so do it here
		if((font.getStyle() & Font.STYLE_UNDERLINED) > 0)
		{
			Map<TextAttribute, Object> map = new Hashtable<TextAttribute, Object>(1);
			map.put(TextAttribute.UNDERLINE, TextAttribute.UNDERLINE_ON);

			awtFont = awtFont.deriveFont(map);
		}

		gc.setFont(awtFont);
		java.awt.FontMetrics fm = gc.getFontMetrics();
		height = fm.getHeight();
		ascent = fm.getAscent();
	}

	public int getHeight() { return height; }

	public int getAscent() { return ascent; }

	public int stringWidth(String str)
	{
		return gc.getFontMetrics().stringWidth(str);
	}
}
