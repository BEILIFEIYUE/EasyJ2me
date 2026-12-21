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
import org.recompile.mobile.PlatformGraphics;
import org.recompile.mobile.PlatformImage;

public class TextBox extends Screen implements TextInput.Host
{

	private String title;
	private String text;
	private int max;
	private int constraints;
	private String mode;
	private Ticker ticker;
	private TextInput input;


	public TextBox(String Title, String value, int maxSize, int Constraints)
	{
		title = Title;
		text = value == null ? "" : value;
		max = maxSize;
		constraints = Constraints;
	}

	private void ensureImage()
	{
		if (platformImage == null) platformImage = new PlatformImage(width, height);
		if (input == null) input = new TextInput(this, width, height);
	}

	/* v0.2.3: original FreeJ2ME left TextBox completely unimplemented: it had
	 * no platformImage, no render() and no keyPressed at all, so Display.setCurrent
	 * threw a NullPointerException and a game asking for text hung.  Draw the
	 * screen with the shared on-screen text editor instead. */
	protected void render()
	{
		ensureImage();
		if (listCommands)
		{
			renderCommands();
			return;
		}
		input.paint(platformImage.getGraphics(), title);
		if (getDisplay() != null && getDisplay().getCurrent() == this)
			Mobile.getPlatform().repaint(platformImage, 0, 0, width, height);
	}

	public void notifySetCurrent()
	{
		ensureImage();
		render();
	}

	public void keyPressed(int key)
	{
		ensureImage();
		if (listCommands)
		{
			keyPressedCommands(key);
			return;
		}
		/* Left/right soft keys trigger the game's Commands (e.g. 确定/取消).
		 * This is the raw Nokia code used by the default 通用 phone setting. */
		if (key == Mobile.NOKIA_SOFT1) { doLeftCommand(); render(); return; }
		if (key == Mobile.NOKIA_SOFT2) { doRightCommand(); render(); return; }
		if (input.keyPressed(key)) render();
	}

	public void delete(int offset, int length)
	{
		text = text.substring(0, offset) + text.substring(offset+length);
		if (platformImage != null) render();
	}

	public int getCaretPosition() { return text.length(); }

	public int getChars(char[] data)
	{
		for(int i=0; i<text.length(); i++)
		{
			data[i] = text.charAt(i);
		}
		return text.length();
	}

	public int getConstraints() { return constraints; }

	public int getMaxSize() { return max; }

	public String getString() { return text; }

	public void insert(char[] data, int offset, int length, int position)
	{
		StringBuilder out = new StringBuilder();
		out.append(text, 0, position);
		out.append(data, offset, length);
		out.append(text.substring(position));
		text = out.toString();
		if (platformImage != null) render();
	}

	public void insert(String src, int position)
	{
		StringBuilder out = new StringBuilder();
		out.append(text, 0, position);
		out.append(src);
		out.append(text.substring(position));
		text = out.toString();
		if (platformImage != null) render();
	}

	public void setChars(char[] data, int offset, int length)
	{
		StringBuilder out = new StringBuilder();
		out.append(data, offset, length);
		text = out.toString();
		if (platformImage != null) render();
	}

	public void setConstraints(int Constraints) { constraints = Constraints; }

	public void setInitialInputMode(String characterSubset) { mode = characterSubset; }

	public int setMaxSize(int maxSize) { max = maxSize; return max; }

	public void setString(String value) { text = value == null ? "" : value; if (platformImage != null) render(); }

	public void setTitle(String s) { title = s; if (platformImage != null) render(); }

	public void setTicker(Ticker tick) { ticker = tick; }

	public int size() { return text.length(); }

	/* TextInput.Host (used by the on-screen editor) */
	public String imeGetText() { return text; }
	public void imeSetText(String value) { text = value == null ? "" : value; }
	public int imeGetMaxSize() { return max; }
	public int imeGetConstraints() { return constraints; }
	public void imeDone()
	{
		if (commands.size() > 0) doDefaultCommand();
	}
}
