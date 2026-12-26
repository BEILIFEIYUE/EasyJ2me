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

import java.net.URL;
import java.util.Arrays;
import java.io.IOException;
import java.io.InputStream;
import java.io.ByteArrayInputStream;

import javax.microedition.lcdui.Image;
import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.game.Sprite;
import javax.microedition.lcdui.game.GameCanvas;

import javax.imageio.ImageIO;
import java.awt.Graphics2D;
import java.awt.image.BufferedImage;
import java.awt.geom.AffineTransform;

public class PlatformImage extends javax.microedition.lcdui.Image
{
	protected BufferedImage canvas;
	protected PlatformGraphics gc;

	public boolean isNull = false;

	/* v0.4.0: full-frame supersampling factor.  Every image is allocated at
	 * renderScale x its logical size and its Graphics2D is scaled to match,
	 * so system-font text is re-rasterised natively at the higher resolution
	 * (the J2ME-Loader-HD approach) before the native side downscales it to
	 * the handheld screen. */
	public static volatile int renderScale = 1;

	public static int scale()
	{
		int s = renderScale;
		return s < 1 ? 1 : s;
	}

	public BufferedImage getCanvas()
	{
		return canvas;
	}

	public static volatile PlatformImage easyj2meFrame = null;

	public BufferedImage getCanvasRaster()
	{
		easyj2meFrame = this;
		return canvas;
	}

	public PlatformGraphics getGraphics()
	{
		return gc;
	}

	protected void createGraphics()
	{
		gc = new PlatformGraphics(this);
		gc.setColor(0x000000);
	}

	/** Allocates a physical canvas for the given logical size. */
	private void allocate(int Width, int Height)
	{
		int s = scale();
		width = Width;
		height = Height;
		canvas = new BufferedImage(Width * s, Height * s, BufferedImage.TYPE_INT_ARGB);
		createGraphics();
	}

	/** Adopts an already-scaled physical BufferedImage. */
	private void adopt(BufferedImage physical, int Width, int Height)
	{
		width = Width;
		height = Height;
		canvas = physical;
		createGraphics();
	}

	public PlatformImage(int Width, int Height)
	{
		// Create blank Image
		allocate(Width, Height);

		gc.setColor(0xFFFFFF);
		gc.fillRect(0, 0, width, height);
		gc.setColor(0x000000);

		platformImage = this;
	}

	public PlatformImage(String name)
	{
		// Create Image from resource name
		BufferedImage temp;

		InputStream stream = Mobile.getPlatform().loader.getMIDletResourceAsStream(name);

		if(stream==null)
		{
			System.out.println("Couldn't Load Image Stream (can't find "+name+")");
			isNull = true;
		}
		else
		{
			try
			{
				temp = ImageIO.read(stream);
				int w = (int)temp.getWidth();
				int h = (int)temp.getHeight();
				allocate(w, h);
				gc.drawImage2(temp, 0, 0);
			}
			catch (Exception e)
			{
				System.out.println("Couldn't Load Image Stream " + name);
				e.printStackTrace();
				isNull = true;
			}
		}
		platformImage = this;
	}

	public PlatformImage(InputStream stream)
	{
		// Create Image from InputStream
		BufferedImage temp;
		try
		{
			temp = ImageIO.read(stream);
			int w = (int)temp.getWidth();
			int h = (int)temp.getHeight();
			allocate(w, h);
			gc.drawImage2(temp, 0, 0);
		}
		catch(Exception e)
		{
			System.out.println("Couldn't Load Image Stream");
			isNull = true;
		}

		platformImage = this;
	}

	public PlatformImage(Image source)
	{
		// Create Image from Image
		int w = source.platformImage.width;
		int h = source.platformImage.height;
		allocate(w, h);
		gc.drawPhysical(source.platformImage.getCanvas(), 0, 0);
		platformImage = this;
	}

	public PlatformImage(byte[] imageData, int imageOffset, int imageLength)
	{
		// Create Image from Byte Array Range (Data is PNG, JPG, etc.)
		try
		{
			InputStream stream = new ByteArrayInputStream(imageData, imageOffset, imageLength);

			BufferedImage temp;

			temp = ImageIO.read(stream);
			int w = (int)temp.getWidth();
			int h = (int)temp.getHeight();
			allocate(w, h);
			gc.drawImage2(temp, 0, 0);
		}
		catch(Exception e)
		{
			System.out.println("Couldn't Load Image Data From Byte Array");
			int s = scale();
			int lw = Mobile.getPlatform() != null ? Mobile.getPlatform().lcdWidth : 240;
			int lh = Mobile.getPlatform() != null ? Mobile.getPlatform().lcdHeight : 320;
			width = lw;
			height = lh;
			canvas = new BufferedImage(lw * s, lh * s, BufferedImage.TYPE_INT_ARGB);
			createGraphics();
			isNull = true;
		}

		platformImage = this;
	}

	public PlatformImage(int[] rgb, int Width, int Height, boolean processAlpha)
	{
		// createRGBImage (Data is ARGB pixel data)
		if(Width < 1) { Width = 1; }
		if(Height < 1) { Height = 1; }
		allocate(Width, Height);
		gc.drawRGB(rgb, 0, Width, 0, 0, Width, Height, true);
		platformImage = this;
	}

	public PlatformImage(Image image, int x, int y, int Width, int Height, int transform)
	{
		// Create Image From Sub-Image, Transformed
		int s = scale();
		BufferedImage sub = image.platformImage.canvas.getSubimage(x * s, y * s, Width * s, Height * s);
		BufferedImage transformed = transformImage(sub, transform);
		int out_w = Width, out_h = Height;
		if (transform == Sprite.TRANS_ROT90 || transform == Sprite.TRANS_ROT270
				|| transform == Sprite.TRANS_MIRROR_ROT90 || transform == Sprite.TRANS_MIRROR_ROT270)
		{
			out_w = Height;
			out_h = Width;
		}
		adopt(transformed, out_w, out_h);
		platformImage = this;
	}

	/** Copies the logical rectangle from the physical (supersampled) canvas. */
	private int samplePixel(int lx, int ly)
	{
		int s = scale();
		if (lx < 0) lx = 0; else if (lx >= width) lx = width - 1;
		if (ly < 0) ly = 0; else if (ly >= height) ly = height - 1;
		int px = lx * s + (s >> 1);
		int py = ly * s + (s >> 1);
		if (px >= canvas.getWidth()) px = canvas.getWidth() - 1;
		if (py >= canvas.getHeight()) py = canvas.getHeight() - 1;
		return canvas.getRGB(px, py);
	}

	public void getRGB(int[] rgbData, int offset, int scanlength, int x, int y, int width, int height)
	{
		int s = scale();
		if (s == 1)
		{
			canvas.getRGB(x, y, width, height, rgbData, offset, scanlength);
			return;
		}
		for (int row = 0; row < height; ++row)
		{
			int dst = offset + row * scanlength;
			int ly = y + row;
			for (int col = 0; col < width; ++col)
			{
				rgbData[dst + col] = samplePixel(x + col, ly);
			}
		}
	}

	public int getARGB(int x, int y)
	{
		return samplePixel(x, y);
	}

	public int getPixel(int x, int y)
	{
		return samplePixel(x, y);
	}

	public void setPixel(int x, int y, int color)
	{
		int[] rgbData = { color };
		gc.drawRGB(rgbData, 0, 1, x, y, 1, 1, false);
	}

	public static BufferedImage transformImage(BufferedImage image, int transform)
	{
		int width = (int)image.getWidth();
		int height = (int)image.getHeight();
		int out_width = width;
		int out_height = height;

		AffineTransform af = new AffineTransform();

		switch (transform) {
			case Sprite.TRANS_NONE:
				break;

			case Sprite.TRANS_ROT90:
				af.translate(height, 0);
				af.rotate(Math.PI / 2);
				out_width = height;
				out_height = width;
				break;

			case Sprite.TRANS_ROT180:
				af.translate(width, height);
				af.rotate(Math.PI);
				break;

			case Sprite.TRANS_ROT270:
				af.translate(0, width);
				af.rotate(Math.PI * 3 / 2);
				out_width = height;
				out_height = width;
				break;

			case Sprite.TRANS_MIRROR:
				af.translate(width, 0);
				af.scale(-1, 1);
				break;

			case Sprite.TRANS_MIRROR_ROT90:
				af.translate(height, 0);
				af.rotate(Math.PI / 2);
				af.translate(width, 0);
				af.scale(-1, 1);
				out_width = height;
				out_height = width;
				break;

			case Sprite.TRANS_MIRROR_ROT180:
				af.translate(width, 0);
				af.scale(-1, 1);
				af.translate(width, height);
				af.rotate(Math.PI);
				break;

			case Sprite.TRANS_MIRROR_ROT270:
				af.translate(0, width);
				af.rotate(Math.PI * 3 / 2);
				af.translate(width, 0);
				af.scale(-1, 1);
				out_width = height;
				out_height = width;
				break;
		}

		BufferedImage transimage = new BufferedImage(out_width, out_height, BufferedImage.TYPE_INT_ARGB);
		Graphics2D gc = transimage.createGraphics();
		gc.drawImage(image, af, null);

		return transimage;
	}
}
