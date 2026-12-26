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

import javax.microedition.lcdui.Image;
import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.Font;
import javax.microedition.lcdui.game.GameCanvas;
import javax.microedition.lcdui.game.Sprite;

import com.nokia.mid.ui.DirectGraphics;

import java.awt.Color;
import java.awt.Graphics2D;
import java.awt.image.BufferedImage;
import java.awt.geom.AffineTransform;

public class PlatformGraphics extends javax.microedition.lcdui.Graphics implements DirectGraphics
{
	protected BufferedImage canvas;
	protected Graphics2D gc;
	protected int scale = 1;
	protected int logicalWidth;
	protected int logicalHeight;
	private java.awt.FontMetrics fontMetrics;

	protected Color awtColor;

	protected int strokeStyle = SOLID;

	/* v1.5.19: scratch buffers for the pixel-array draw calls.  drawRGB and
	 * drawPixels used to allocate a fresh BufferedImage (and new int[]) on
	 * every call - hot GC work on the handheld. */
	private BufferedImage scratchImage;
	private int[] scratchIntBuffer;

	private BufferedImage scratchImage(int w, int h)
	{
		BufferedImage img = scratchImage;
		if (img == null || img.getWidth() != w || img.getHeight() != h)
		{
			img = new BufferedImage(w, h, BufferedImage.TYPE_INT_ARGB);
			scratchImage = img;
		}
		return img;
	}

	private int[] scratchInts(int n)
	{
		if (scratchIntBuffer == null || scratchIntBuffer.length < n)
			scratchIntBuffer = new int[n];
		return scratchIntBuffer;
	}

	protected Font font = Font.getFont(Font.FACE_SYSTEM, Font.STYLE_PLAIN, Font.SIZE_MEDIUM);

	public PlatformGraphics platformGraphics;
	public PlatformImage platformImage;

	public PlatformGraphics(PlatformImage image)
	{
		canvas = image.getCanvas();
		scale = PlatformImage.scale();
		if (scale < 1) scale = 1;
		logicalWidth = image.getWidth();
		logicalHeight = image.getHeight();
		gc = canvas.createGraphics();
		/* v0.4.0: draw in logical J2ME coordinates on a canvas that is
		 * supersampled by "scale".  The transform makes Java2D rasterise
		 * system-font text and shapes at the higher resolution; with anti-
		 * aliasing enabled for HD the glyphs stay sharp after downscaling. */
		gc.scale(scale, scale);
		if (scale > 1) {
			gc.setRenderingHint(java.awt.RenderingHints.KEY_TEXT_ANTIALIASING,
			                    java.awt.RenderingHints.VALUE_TEXT_ANTIALIAS_ON);
		} else {
			gc.setRenderingHint(java.awt.RenderingHints.KEY_TEXT_ANTIALIASING,
			                    java.awt.RenderingHints.VALUE_TEXT_ANTIALIAS_OFF);
		}
		gc.setRenderingHint(java.awt.RenderingHints.KEY_FRACTIONALMETRICS,
		                    java.awt.RenderingHints.VALUE_FRACTIONALMETRICS_OFF);
		gc.setRenderingHint(java.awt.RenderingHints.KEY_INTERPOLATION,
		                    java.awt.RenderingHints.VALUE_INTERPOLATION_NEAREST_NEIGHBOR);
		platformImage = image;

		platformGraphics = this;

		clipX = 0;
		clipY = 0;
		clipWidth = logicalWidth;
		clipHeight = logicalHeight;

		setColor(0,0,0);
		gc.setBackground(new Color(0, 0, 0, 0));
		gc.setFont(font.platformFont.awtFont);
		fontMetrics = gc.getFontMetrics();
	}

	private java.awt.FontMetrics metrics()
	{
		if (fontMetrics == null) fontMetrics = gc.getFontMetrics();
		return fontMetrics;
	}

	/** Draws a physical (supersampled) image 1:1 in logical coordinates. */
	public void drawPhysical(BufferedImage physical, int x, int y)
	{
		if (physical == null) return;
		int w = physical.getWidth(), h = physical.getHeight();
		if (fastBlit(physical, 0, 0, w / scale, h / scale, x, y)) return;
		gc.drawImage(physical, x, y, w / scale, h / scale, null);
	}

	/* v0.4.1: direct int[] blit for the image draw paths.  Java2D's general
	 * drawImage pipeline was several times slower than a tight row copy on
	 * the R36S CPU, which made sprite-heavy J2ME games drop below 15 fps at
	 * 2x supersampling.  fastBlit copies opaque rows with System.arraycopy
	 * and only runs SrcOver arithmetic on rows with real transparency. */
	private static int[] intPixels(BufferedImage img)
	{
		try
		{
			if (img == null || img.getType() != BufferedImage.TYPE_INT_ARGB) return null;
			java.awt.image.Raster r = img.getRaster();
			if (r.getSampleModelTranslateX() != 0 || r.getSampleModelTranslateY() != 0) return null;
			if (r.getSampleModel().getNumBands() != 4) return null;
			java.awt.image.DataBuffer db = r.getDataBuffer();
			if (!(db instanceof java.awt.image.DataBufferInt)) return null;
			return ((java.awt.image.DataBufferInt)db).getData();
		}
		catch (Throwable t) { return null; }
	}

	private static int scanWidth(BufferedImage img)
	{
		return img.getRaster().getSampleModel().getWidth();
	}

	/** Blits a logical source rectangle (sx,sy,sw,sh) to logical (dx,dy). */
	private boolean fastBlit(BufferedImage src, int sx, int sy, int sw, int sh, int dx, int dy)
	{
		if (src == null || src == canvas) return false;
		if (translateX != 0 || translateY != 0) return false;
		int[] s = intPixels(src);
		int[] d = intPixels(canvas);
		if (s == null || d == null) return false;
		int x0 = dx > clipX ? dx : clipX;
		int y0 = dy > clipY ? dy : clipY;
		int x1 = dx + sw; if (x1 > clipX + clipWidth) x1 = clipX + clipWidth;
		int y1 = dy + sh; if (y1 > clipY + clipHeight) y1 = clipY + clipHeight;
		if (x1 > logicalWidth) x1 = logicalWidth;
		if (y1 > logicalHeight) y1 = logicalHeight;
		if (x0 < 0) x0 = 0;
		if (y0 < 0) y0 = 0;
		if (x1 <= x0 || y1 <= y0) return true;
		int S = scale;
		int sscan = scanWidth(src);
		int dscan = scanWidth(canvas);
		int psx = (sx + (x0 - dx)) * S;
		int psy = (sy + (y0 - dy)) * S;
		int pdx = x0 * S;
		int pdy = y0 * S;
		int rowPixels = (x1 - x0) * S;
		int rows = (y1 - y0) * S;
		int srcMax = src.getWidth() * src.getHeight();
		for (int y = 0; y < rows; ++y)
		{
			int si = (psy + y) * sscan + psx;
			int di = (pdy + y) * dscan + pdx;
			if (si < 0 || di < 0 || si + rowPixels > srcMax || di + rowPixels > d.length) return false;
			boolean opaque = true;
			for (int x = 0; x < rowPixels; ++x)
			{
				if ((s[si + x] >>> 24) != 0xFF) { opaque = false; break; }
			}
			if (opaque)
			{
				System.arraycopy(s, si, d, di, rowPixels);
			}
			else
			{
				for (int x = 0; x < rowPixels; ++x)
				{
					int sv = s[si + x];
					int a = sv >>> 24;
					if (a == 0) continue;
					if (a == 255) { d[di + x] = sv; continue; }
					int dv = d[di + x];
					int da = dv >>> 24;
					int inv = 255 - a;
					int dk = da * inv / 255;
					int outA = a + dk;
					if (outA <= 0) { d[di + x] = 0; continue; }
					int r = (((sv >> 16) & 0xFF) * a + ((dv >> 16) & 0xFF) * dk) / outA;
					int g = (((sv >> 8) & 0xFF) * a + ((dv >> 8) & 0xFF) * dk) / outA;
					int b = ((sv & 0xFF) * a + (dv & 0xFF) * dk) / outA;
					d[di + x] = (outA << 24) | (r << 16) | (g << 8) | b;
				}
			}
		}
		return true;
	}

	/** Direct blit for drawRegion with a Sprite transform.  The old path
	 * allocated a transformed BufferedImage on every call, which was the
	 * dominant cost in RPGs that flip/rotate tiles and sprites each frame. */
	private boolean fastBlitTransform(BufferedImage src, int sx, int sy, int sw, int sh, int transform, int dx, int dy)
	{
		if (src == null || src == canvas) return false;
		if (translateX != 0 || translateY != 0) return false;
		int[] s = intPixels(src);
		int[] d = intPixels(canvas);
		if (s == null || d == null) return false;
		int S = scale;
		int psw = sw * S, psh = sh * S;
		boolean swap = transform == Sprite.TRANS_ROT90 || transform == Sprite.TRANS_ROT270
				|| transform == Sprite.TRANS_MIRROR_ROT90 || transform == Sprite.TRANS_MIRROR_ROT270;
		int outLw = swap ? sh : sw;
		int outLh = swap ? sw : sh;
		int a, b, c, dd, e, f;
		switch (transform)
		{
			case Sprite.TRANS_MIRROR:
				a = -1; b = 0; c = psw - 1; dd = 0; e = 1; f = 0; break;
			case Sprite.TRANS_ROT180:
				a = -1; b = 0; c = psw - 1; dd = 0; e = -1; f = psh - 1; break;
			case Sprite.TRANS_MIRROR_ROT180:
				a = 1; b = 0; c = 0; dd = 0; e = -1; f = psh - 1; break;
			case Sprite.TRANS_ROT90:
				a = 0; b = 1; c = 0; dd = -1; e = 0; f = psh - 1; break;
			case Sprite.TRANS_ROT270:
				a = 0; b = -1; c = psw - 1; dd = 1; e = 0; f = 0; break;
			case Sprite.TRANS_MIRROR_ROT90:
				a = 0; b = -1; c = psw - 1; dd = -1; e = 0; f = psh - 1; break;
			case Sprite.TRANS_MIRROR_ROT270:
				a = 0; b = 1; c = 0; dd = 1; e = 0; f = 0; break;
			default:
				return false;
		}
		int x0 = dx > clipX ? dx : clipX;
		int y0 = dy > clipY ? dy : clipY;
		int x1 = dx + outLw; if (x1 > clipX + clipWidth) x1 = clipX + clipWidth;
		int y1 = dy + outLh; if (y1 > clipY + clipHeight) y1 = clipY + clipHeight;
		if (x1 > logicalWidth) x1 = logicalWidth;
		if (y1 > logicalHeight) y1 = logicalHeight;
		if (x0 < 0) x0 = 0;
		if (y0 < 0) y0 = 0;
		if (x1 <= x0 || y1 <= y0) return true;
		int psx0 = sx * S, psy0 = sy * S;
		int sscan = scanWidth(src);
		int dscan = scanWidth(canvas);
		int srcMax = src.getWidth() * src.getHeight();
		int swidth = src.getWidth(), sheight = src.getHeight();
		int oy0 = (y0 - dy) * S, oy1 = (y1 - dy) * S;
		int ox0 = (x0 - dx) * S, ox1 = (x1 - dx) * S;
		int dpy0 = y0 * S, dpx0 = x0 * S;
		for (int oy = oy0; oy < oy1; ++oy)
		{
			int sxp = a * ox0 + b * oy + c;
			int syp = dd * ox0 + e * oy + f;
			int di = (dpy0 + (oy - oy0)) * dscan + dpx0;
			for (int ox = ox0; ox < ox1; ++ox)
			{
				int gsx = psx0 + sxp, gsy = psy0 + syp;
				if (gsx < 0 || gsy < 0 || gsx >= swidth || gsy >= sheight) return false;
				int si = gsy * sscan + gsx;
				if (si < 0 || si >= srcMax) return false;
				int sv = s[si];
				int alpha = sv >>> 24;
				if (alpha == 255)
				{
					d[di] = sv;
				}
				else if (alpha != 0)
				{
					int dv = d[di];
					int da = dv >>> 24;
					int inv = 255 - alpha;
					int dk = da * inv / 255;
					int outA = alpha + dk;
					if (outA > 0)
					{
						int rr = (((sv >> 16) & 0xFF) * alpha + ((dv >> 16) & 0xFF) * dk) / outA;
						int gg = (((sv >> 8) & 0xFF) * alpha + ((dv >> 8) & 0xFF) * dk) / outA;
						int bb = ((sv & 0xFF) * alpha + (dv & 0xFF) * dk) / outA;
						d[di] = (outA << 24) | (rr << 16) | (gg << 8) | bb;
					}
				}
				sxp += a; syp += dd;
				di++;
			}
		}
		return true;
	}

	public void reset() //Internal use method, resets the Graphics object to its inital values
	{
		translate(-1 * translateX, -1 * translateY);
		setClip(0, 0, logicalWidth, logicalHeight);
		setColor(0,0,0);
		setFont(Font.getDefaultFont());
		setStrokeStyle(SOLID);
	}

	public Graphics2D getGraphics2D()
	{
		return gc;
	}

	public BufferedImage getCanvas()
	{
		return canvas;
	}

	public void clearRect(int x, int y, int width, int height)
	{
		gc.clearRect(x, y, width, height);
	}

	public void copyArea(int subx, int suby, int subw, int subh, int x, int y, int anchor)
	{
		x = AnchorX(x, subw, anchor);
		y = AnchorY(y, subh, anchor);

		BufferedImage sub = canvas.getSubimage(subx * scale, suby * scale, subw * scale, subh * scale);

		drawPhysical(sub, x, y);
	}

	public void drawArc(int x, int y, int width, int height, int startAngle, int arcAngle)
	{
		gc.drawArc(x, y, width, height, startAngle, arcAngle);
	}

	public void drawChar(char character, int x, int y, int anchor)
	{
		drawString(Character.toString(character), x, y, anchor);
	}

	public void drawChars(char[] data, int offset, int length, int x, int y, int anchor)
	{
		char[] str = new char[length];
		for(int i=offset; i<offset+length; i++)
		{
			if(i>=0 && i<data.length)
			{
				str[i-offset] = data[i];
			}
		}	
		drawString(new String(str), x, y, anchor);
	}

	public void drawImage(Image image, int x, int y, int anchor)
	{
		try
		{
			int imgWidth = image.getWidth();
			int imgHeight = image.getHeight();

			x = AnchorX(x, imgWidth, anchor);
			y = AnchorY(y, imgHeight, anchor);

			drawPhysical(image.platformImage.getCanvas(), x, y);
		}
		catch (Exception e)
		{
			System.out.println("drawImage A:"+e.getMessage());
		}
	}

	public void drawImage(Image image, int x, int y)
	{
		try
		{
			drawPhysical(image.platformImage.getCanvas(), x, y);
		}
		catch (Exception e)
		{
			System.out.println("drawImage B:"+e.getMessage());
		}
	}

	public void drawImage2(Image image, int x, int y) // Internal use method called by PlatformImage
	{
		drawPhysical(image.platformImage.getCanvas(), x, y);
	}
	public void drawImage2(BufferedImage image, int x, int y) // Internal use method called by PlatformImage
	{
		gc.drawImage(image, x, y, null);
	}

	public void drawImage2Test(BufferedImage image, int x, int y)
	{
		// This Fixes some transparency issues with some images drawn 
		// with Nokia drawImage in a few games.  
		// There's probably a deeper underlying issue.
		int row=0;
		int col=0; 
		int imgWidth = image.getWidth();
		int imgHeight = image.getHeight();
		int cwidth = canvas.getWidth();
		int cheight = canvas.getHeight();
		int width = imgWidth;
		int height = imgHeight;

		try
		{
			int[] datargb = image.getRGB(0,0, imgWidth,imgHeight, null,0,imgWidth);
			if(x+width>=cwidth+1) { width -= ((x+width)-cwidth); }
			if(y+height>=cheight+1) { height-=((y+height)-cheight); }
			for(row=0; row<height; row++)
			{
				for(col=0; col<width; col++)
				{
					int c = datargb[col+ row*imgWidth] & 0xFFFFFFFF;
					if(c!=0xFF000000)
					{
						canvas.setRGB(col+x, row+y, c);
					}
				}
			}
		}
		catch (Exception e)
		{
			System.out.println("drawImage C:"+e.getMessage());
		}
	}

	public void flushGraphics(Image image, int x, int y, int width, int height)
	{
		// called by MobilePlatform.flushGraphics/repaint
		try
		{
			BufferedImage src = image.platformImage.getCanvas();
			// v1.5.19: fast path.  When the graphics state is untranslated and
			// unclipped and the source rectangle is fully opaque, a plain row
			// arraycopy produces exactly what the SrcOver drawImage below would;
			// it avoids Java2D's per-pixel blit loop for the full-screen copy
			// every repaint does.  Semi-transparent sources still go through
			// drawImage so blending stays correct.
			int px = x * scale, py = y * scale, pw = width * scale, ph = height * scale;
			if (translateX == 0 && translateY == 0
					&& clipX <= 0 && clipY <= 0
					&& clipWidth >= logicalWidth && clipHeight >= logicalHeight
					&& x >= 0 && y >= 0 && width > 0 && height > 0
					&& px + pw <= src.getWidth() && py + ph <= src.getHeight()
					&& x + width <= logicalWidth && y + height <= logicalHeight
					&& src.getType() == BufferedImage.TYPE_INT_ARGB
					&& canvas.getType() == BufferedImage.TYPE_INT_ARGB)
			{
				java.awt.image.DataBuffer sdb = src.getRaster().getDataBuffer();
				java.awt.image.DataBuffer ddb = canvas.getRaster().getDataBuffer();
				if (sdb instanceof java.awt.image.DataBufferInt && ddb instanceof java.awt.image.DataBufferInt)
				{
					int[] s = ((java.awt.image.DataBufferInt) sdb).getData();
					int[] d = ((java.awt.image.DataBufferInt) ddb).getData();
					int sscan = src.getRaster().getSampleModel().getWidth();
					int dscan = canvas.getRaster().getSampleModel().getWidth();
					if (sscan >= src.getWidth() && dscan >= canvas.getWidth() && src.getRaster().getSampleModelTranslateX() == 0
							&& src.getRaster().getSampleModelTranslateY() == 0)
					{
						/* v0.4.1: the LCD only shows RGB, so copying the Canvas
						 * double buffer straight into the LCD buffer is safe and
						 * avoids a per-pixel alpha pre-scan on every repaint. */
						for (int row = 0; row < ph; row++)
							System.arraycopy(s, (py + row) * sscan + px, d, (py + row) * dscan + px, pw);
						return;
					}
				}
			}
			/* Source rectangle is physical; destination rectangle stays in
			 * logical user coordinates (scaled by the Graphics2D transform). */
			gc.drawImage(src, x, y, x + width, y + height,
					px, py, px + pw, py + ph, null);
		}
		catch (Exception e)
		{
			//System.out.println("flushGraphics A:"+e.getMessage());
		}
	}

	public void drawRegion(Image image, int subx, int suby, int subw, int subh, int transform, int x, int y, int anchor)
	{
		try
		{
			if(transform == 0)
			{
				x = AnchorX(x, subw, anchor);
				y = AnchorY(y, subh, anchor);
				if (!fastBlit(image.platformImage.getCanvas(), subx, suby, subw, subh, x, y))
				{
					BufferedImage sub = image.platformImage.getCanvas().getSubimage(subx * scale, suby * scale, subw * scale, subh * scale);
					gc.drawImage(sub, x, y, subw, subh, null);
				}
			}
			else
			{
				boolean swap = transform == Sprite.TRANS_ROT90 || transform == Sprite.TRANS_ROT270
						|| transform == Sprite.TRANS_MIRROR_ROT90 || transform == Sprite.TRANS_MIRROR_ROT270;
				int outW = swap ? subh : subw;
				int outH = swap ? subw : subh;
				x = AnchorX(x, outW, anchor);
				y = AnchorY(y, outH, anchor);
				if (!fastBlitTransform(image.platformImage.getCanvas(), subx, suby, subw, subh, transform, x, y))
				{
					PlatformImage sub = new PlatformImage(image, subx, suby, subw, subh, transform);
					drawPhysical(sub.getCanvas(), x, y);
				}
			}
		}
		catch (Exception e)
		{
			//System.out.println("drawRegion A (x:"+x+" y:"+y+" w:"+subw+" h:"+subh+"):"+e.getMessage());
		}
	}

	public void drawRGB(int[] rgbData, int offset, int scanlength, int x, int y, int width, int height, boolean processAlpha)
	{
		if(width<1 || height<1) { return; }
		if(!processAlpha)
		{
			for (int i=offset; i<rgbData.length; i++) { rgbData[i] &= 0x00FFFFFF; rgbData[i] |= 0xFF000000; }
		}
		else
		{	// Fix Alpha //
			for (int i=offset; i<rgbData.length; i++) { rgbData[i] |= 0x00000000; rgbData[i] &= 0xFFFFFFFF; }
		}
		// Copy from new image.  This avoids some problems with games that don't
		// properly adapt to different display sizes.
		BufferedImage temp = scratchImage(width, height);
		temp.setRGB(0, 0, width, height, rgbData, offset, scanlength);
		gc.drawImage(temp, x, y, null);
	}


	public void drawLine(int x1, int y1, int x2, int y2)
	{
		gc.drawLine(x1, y1, x2, y2);
	}

	public void drawRect(int x, int y, int width, int height)
	{
		gc.drawRect(x, y, width, height);
	}

	public void drawRoundRect(int x, int y, int width, int height, int arcWidth, int arcHeight)
	{
		gc.drawRoundRect(x, y, width, height, arcWidth, arcHeight);
	}

	public void drawString(String str, int x, int y, int anchor)
	{
		if(str!=null)
		{
			java.awt.FontMetrics fm = metrics();
			x = AnchorX(x, fm.stringWidth(str), anchor);
			y = y + fm.getAscent() - 1;
			y = AnchorY(y, fm.getHeight(), anchor);
			gc.drawString(str, x, y);
		}
	}

	public void drawSubstring(String str, int offset, int len, int x, int y, int anchor)
	{
		if (str.length() >= offset + len)
		{
			drawString(str.substring(offset, offset+len), x, y, anchor);
		}
	}

	public void fillArc(int x, int y, int width, int height, int startAngle, int arcAngle)
	{
		gc.fillArc(x, y, width, height, startAngle, arcAngle);
	}

	public void fillRect(int x, int y, int width, int height)
	{
		gc.fillRect(x, y, width, height);
	}

	public void fillRoundRect(int x, int y, int width, int height, int arcWidth, int arcHeight)
	{
		gc.fillRoundRect(x, y, width, height, arcWidth, arcHeight);
		gc.fillRect(x, y, width, height);
	}

	//public int getBlueComponent() { }
	//public Font getFont() { return font; }
	//public int getColor() { return color; }
	//public int getGrayScale() { }
	//public int getGreenComponent() { }
	//public int getRedComponent() { }
	//public int getStrokeStyle() { return strokeStyle; }

	public void setColor(int rgb)
	{
		setColor((rgb>>16) & 0xFF, (rgb>>8) & 0xFF, rgb & 0xFF);
	}

	public void setColor(int r, int g, int b)
	{
		color = (r<<16) + (g<<8) + b;
		awtColor = new Color(r, g, b);
		gc.setColor(awtColor);
	}

	public void setFont(Font font)
	{
		super.setFont(font);
		gc.setFont(font.platformFont.awtFont);
		fontMetrics = gc.getFontMetrics();
	}
	//public void setGrayScale(int value)
	//public void setStrokeStyle(int style)

	public void setClip(int x, int y, int width, int height)
	{
		gc.setClip(x, y, width, height);
		clipX = (int)gc.getClipBounds().getX();
		clipY = (int)gc.getClipBounds().getY();
		clipWidth = (int)gc.getClipBounds().getWidth();
		clipHeight = (int)gc.getClipBounds().getHeight();
	}

	public void clipRect(int x, int y, int width, int height)
	{
		gc.clipRect(x, y, width, height);
		clipX = (int)gc.getClipBounds().getX();
		clipY = (int)gc.getClipBounds().getY();
		clipWidth = (int)gc.getClipBounds().getWidth();
		clipHeight = (int)gc.getClipBounds().getHeight();
	}

	//public int getTranslateX() { }
	//public int getTranslateY() { }

	public void translate(int x, int y)
	{
		translateX += x;
		translateY += y;
		gc.translate(x, y);
		clipX -= x;
		clipY -= y;
	}

	private int AnchorX(int x, int width, int anchor)
	{
		int xout = x;
		if((anchor & HCENTER)>0) { xout = x-(width/2); }
		if((anchor & RIGHT)>0) { xout = x-width; }
		if((anchor & LEFT)>0) { xout = x; }
		return xout;
	}

	private int AnchorY(int y, int height, int anchor)
	{
		int yout = y;
		if((anchor & VCENTER)>0) { yout = y-(height/2); }
		if((anchor & TOP)>0) { yout = y; }
		if((anchor & BOTTOM)>0) { yout = y-height; }
		if((anchor & BASELINE)>0) { yout = y+height; }
		return yout;
	}

	public void setAlphaRGB(int ARGB)
	{
		gc.setColor(new Color(ARGB, true));
	}

	/*
		****************************
			Nokia Direct Graphics
		****************************
	*/
	// http://www.j2megame.org/j2meapi/Nokia_UI_API_1_1/com/nokia/mid/ui/DirectGraphics.html

	private int colorAlpha;

	public int getNativePixelFormat() { return DirectGraphics.TYPE_INT_8888_ARGB; }

	public int getAlphaComponent() { return colorAlpha; }

	public void setARGBColor(int argbColor)
	{
		colorAlpha = (argbColor>>>24) & 0xFF;
		setColor(argbColor);
	}

	public void drawImage(javax.microedition.lcdui.Image img, int x, int y, int anchor, int manipulation)
	{
		//System.out.println("Nokia drawImage");
		BufferedImage image = manipulateImage(img.platformImage.getCanvas(), manipulation);
		x = AnchorX(x, image.getWidth() / scale, anchor);
		y = AnchorY(y, image.getHeight() / scale, anchor);
		drawPhysical(image, x, y);
		//drawImage2Test(image, x, y);
	}

	public void drawPixels(byte[] pixels, byte[] transparencyMask, int offset, int scanlength, int x, int y, int width, int height, int manipulation, int format)
	{
		//System.out.println("drawPixels A "+format); // Found In Use
		int[] Type1 = {0xFFFFFFFF, 0xFF000000, 0x00FFFFFF, 0x00000000};
		int c = 0;
		int[] data;
		BufferedImage temp;
		switch(format)
		{
			case -1: // TYPE_BYTE_1_GRAY_VERTICAL // used by Monkiki's Castles
				data = scratchInts(width*height);
				int ods = offset / scanlength;
				int oms = offset % scanlength;
				int b = ods % 8; //Bit offset in a byte
				for (int yj = 0; yj < height; yj++)
				{
					int ypos = yj * width;
					int tmp = (ods + yj) / 8 * scanlength+oms;
					for (int xj = 0; xj < width; xj++)
					{
						c = ((pixels[tmp + xj]>>b)&1);
						if(transparencyMask!=null) { c |= (((transparencyMask[tmp + xj]>>b)&1)^1)<<1; }
						data[(yj*width)+xj] = Type1[c];
					}
					b++;
					if(b>7) b=0;
				}

				temp = scratchImage(width, height);
				temp.setRGB(0, 0, width, height, data, 0, width);
				gc.drawImage(manipulateImage(temp, manipulation), x, y, null);
			break;

			case 1: // TYPE_BYTE_1_GRAY // used by Monkiki's Castles
				data = scratchInts(pixels.length*8);

				for(int i=(offset/8); i<pixels.length; i++)
				{
					for(int j=7; j>=0; j--)
					{
						c = ((pixels[i]>>j)&1);
						if(transparencyMask!=null) { c |= (((transparencyMask[i]>>j)&1)^1)<<1; }
						data[(i*8)+(7-j)] = Type1[c];
					}
				}
				temp = scratchImage(width, height);
				temp.setRGB(0, 0, width, height, data, 0, scanlength);
				gc.drawImage(manipulateImage(temp, manipulation), x, y, null);
			break;

			default: System.out.println("drawPixels A : Format " + format + " Not Implemented");
		}
	}

	public void drawPixels(int[] pixels, boolean transparency, int offset, int scanlength, int x, int y, int width, int height, int manipulation, int format)
	{
		//System.out.println("drawPixels B "+format+" "+transparency); // Found In Use
		BufferedImage temp = scratchImage(width, height);
		temp.setRGB(0, 0, width, height, pixels, offset, scanlength);
		BufferedImage temp2 = manipulateImage(temp, manipulation);
		gc.drawImage(temp2, x, y, null);
	}

	public void drawPixels(short[] pixels, boolean transparency, int offset, int scanlength, int x, int y, int width, int height, int manipulation, int format)
	{
		//System.out.println("drawPixels C "+format+" "+transparency); // Found In Use
		int[] data = scratchInts(pixels.length);
		for(int i=0; i<pixels.length; i++)
		{
			data[i] = pixelToColor(pixels[i], format);
			if(!transparency) { data[i] &=0x00FFFFFF; }
		}

		BufferedImage temp = scratchImage(width, height);
		temp.setRGB(0, 0, width, height, data, offset, scanlength);
		gc.drawImage(manipulateImage(temp, manipulation), x, y, null);
	}

	public void drawPolygon(int[] xPoints, int xOffset, int[] yPoints, int yOffset, int nPoints, int argbColor)
	{
		int temp = color;
		int[] x = new int[nPoints];
		int[] y = new int[nPoints];

		setAlphaRGB(argbColor);

		for(int i=0; i<nPoints; i++)
		{
			x[i] = xPoints[xOffset+i];
			y[i] = yPoints[yOffset+i];
		}
		gc.drawPolygon(x, y, nPoints);
		setColor(temp);
	}

	public void drawTriangle(int x1, int y1, int x2, int y2, int x3, int y3, int argbColor)
	{
		//System.out.println("drawTriange");
		int temp = color;
		setAlphaRGB(argbColor);
		gc.drawPolygon(new int[]{x1,x2,x3}, new int[]{y1,y2,y3}, 3);
		setColor(temp);
	}

	public void fillPolygon(int[] xPoints, int xOffset, int[] yPoints, int yOffset, int nPoints, int argbColor)
	{
		int temp = color;
		int[] x = new int[nPoints];
		int[] y = new int[nPoints];

		setAlphaRGB(argbColor);

		for(int i=0; i<nPoints; i++)
		{
			x[i] = xPoints[xOffset+i];
			y[i] = yPoints[yOffset+i];
		}
		gc.fillPolygon(x, y, nPoints);
		setColor(temp);
	}

	public void fillTriangle(int x1, int y1, int x2, int y2, int x3, int y3)
	{
		//System.out.println("fillTriangle"); // Found In Use
		gc.fillPolygon(new int[]{x1,x2,x3}, new int[]{y1,y2,y3}, 3);
	}

	public void fillTriangle(int x1, int y1, int x2, int y2, int x3, int y3, int argbColor)
	{
		//System.out.println("fillTriangle"); // Found In Use
		int temp = color;
		setAlphaRGB(argbColor);
		gc.fillPolygon(new int[]{x1,x2,x3}, new int[]{y1,y2,y3}, 3);
		setColor(temp);
	}

	public void getPixels(byte[] pixels, byte[] transparencyMask, int offset, int scanlength, int x, int y, int width, int height, int format)
	{
		System.out.println("getPixels A");
	}

	private int samplePixel(int lx, int ly)
	{
		int px = lx * scale + (scale >> 1);
		int py = ly * scale + (scale >> 1);
		if (px < 0) px = 0; else if (px >= canvas.getWidth()) px = canvas.getWidth() - 1;
		if (py < 0) py = 0; else if (py >= canvas.getHeight()) py = canvas.getHeight() - 1;
		return canvas.getRGB(px, py);
	}

	public void getPixels(int[] pixels, int offset, int scanlength, int x, int y, int width, int height, int format)
	{
		//System.out.println("getPixels B");
		if (scale == 1)
		{
			canvas.getRGB(x, y, width, height, pixels, offset, scanlength);
			return;
		}
		for(int row=0; row<height; row++)
		{
			int dst = offset + row * scanlength;
			for (int col=0; col<width; col++)
			{
				pixels[dst + col] = samplePixel(col + x, row + y);
			}
		}
	}

	public void getPixels(short[] pixels, int offset, int scanlength, int x, int y, int width, int height, int format)
	{
		//System.out.println("getPixels C"); // Found In Use
		int i = offset;
		for(int row=0; row<height; row++)
		{
			for (int col=0; col<width; col++)
			{
				pixels[i] = colorToShortPixel(samplePixel(col+x, row+y), format);
				i++;
			}
		}
	}

	private int pixelToColor(short c, int format)
	{
		int a = 0xFF;
		int r = 0;
		int g = 0;
		int b = 0;
		switch(format)
		{
			case DirectGraphics.TYPE_USHORT_1555_ARGB:
				a = ((c>>15) & 0x01)*0xFF;
				r = (c>>10) & 0x1F; g = (c>>5) & 0x1F; b = c & 0x1F;
				r = (r<<3)|(r>>2); g = (g<<3)|(g>>2); b = (b<<3)|(b>>2);
				break;
			case DirectGraphics.TYPE_USHORT_444_RGB:
				r = (c>>8) & 0xF; g = (c>>4) & 0xF; b = c & 0xF;
				r = (r<<4)|r; g = (g<<4)|g; b = (b<<4)|b;
				break;
			case DirectGraphics.TYPE_USHORT_4444_ARGB:
				a = (c>>12) & 0xF; r = (c>>8) & 0xF; g = (c>>4) & 0xF; b = c & 0xF;
				a = (a<<4)|a; r = (r<<4)|r; g = (g<<4)|g; b = (b<<4)|b;
				break;
			case DirectGraphics.TYPE_USHORT_555_RGB:
				r = (c>>10) & 0x1F; g = (c>>5) & 0x1F; b = c & 0x1F;
				r = (r<<3)|(r>>2); g = (g<<3)|(g>>2); b = (b<<3)|(b>>2);
				break;
			case DirectGraphics.TYPE_USHORT_565_RGB:
				r = (c>>11) & 0x1F; g = (c>>5) & 0x3F; b = c & 0x1F;
				r = (r<<3)|(r>>2); g = (g<<2)|(g>>4); b = (b<<3)|(b>>2);
				break;
		}
		return (a<<24) | (r<<16) | (g<<8) | b;
	}

	private short colorToShortPixel(int c, int format)
	{
		int a = 0;
		int r = 0;
		int g = 0;
		int b = 0;
		int out = 0;
		switch(format)
		{
			case DirectGraphics.TYPE_USHORT_1555_ARGB:
				a=c>>>31; r=((c>>19)&0x1F); g=((c>>11)&0x1F); b=((c>>3)&0x1F);
				out=(a<<15)|(r<<10)|(g<<5)|b;
				break;
			case DirectGraphics.TYPE_USHORT_444_RGB:
				r=((c>>20)&0xF); g=((c>>12)&0xF); b=((c>>4)&0xF);
				out=(r<<8)|(g<<4)|b;
				break;
			case DirectGraphics.TYPE_USHORT_4444_ARGB:
				a=((c>>>28)&0xF); r=((c>>20)&0xF); g=((c>>12)&0xF); b=((c>>4)&0xF);
				out=(a<<12)|(r<<8)|(g<<4)|b;
				break;
			case DirectGraphics.TYPE_USHORT_555_RGB:
				r=((c>>19)&0x1F); g=((c>>11)&0x1F); b=((c>>3)&0x1F);
				out=(r<<10)|(g<<5)|b;
				break;
			case DirectGraphics.TYPE_USHORT_565_RGB:
				r=((c>>19)&0x1F); g=((c>>10)&0x3F); b=((c>>3)&0x1F);
				out=(r<<11)|(g<<5)|b;
				break;
		}
		return (short)out;
	}

	private BufferedImage manipulateImage(BufferedImage image, int manipulation)
	{
		final int HV = DirectGraphics.FLIP_HORIZONTAL | DirectGraphics.FLIP_VERTICAL;
		final int H90 = DirectGraphics.FLIP_HORIZONTAL | DirectGraphics.ROTATE_90;
		switch(manipulation)
		{
			case DirectGraphics.FLIP_HORIZONTAL:
				return PlatformImage.transformImage(image, Sprite.TRANS_MIRROR);
			case DirectGraphics.FLIP_VERTICAL: 
				return PlatformImage.transformImage(image, Sprite.TRANS_MIRROR_ROT180);
			case DirectGraphics.ROTATE_90: 
				return PlatformImage.transformImage(image, Sprite.TRANS_ROT270);
			case DirectGraphics.ROTATE_180:
				return PlatformImage.transformImage(image, Sprite.TRANS_ROT180);
			case DirectGraphics.ROTATE_270:
				return PlatformImage.transformImage(image, Sprite.TRANS_ROT90);
			case HV:
				return PlatformImage.transformImage(image, Sprite.TRANS_ROT180);
			case H90: 
				return PlatformImage.transformImage(PlatformImage.transformImage(image, Sprite.TRANS_MIRROR), Sprite.TRANS_ROT270);
			case 0: /* No Manipulation */ break;
			default:
				System.out.println("manipulateImage "+manipulation+" not defined");
		}
		return image;
	}

}
