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

import java.util.ArrayList;

public class Form extends Screen
{

	public ItemStateListener listener;

	/* v0.2.3: a TextField is edited with the shared on-screen IME. */
	private TextField activeField;
	private TextInput activeInput;
	private String activeOriginal;

	public Form(String title)
	{
		setTitle(title);
		platformImage = new PlatformImage(width, height);
		render();
	}

	public Form(String title, Item[] itemarray)
	{
		setTitle(title);

		if (itemarray != null)
		{
			for (int i=0; i<itemarray.length; i++)
			{
				items.add(itemarray[i]);
				attach(itemarray[i]);
			}
		}
		platformImage = new PlatformImage(width, height);
		render();
	}

	private void attach(Item item)
	{
		if (item instanceof TextField) ((TextField)item).owner = this;
	}

	public int append(Image img) { items.add(new ImageItem("",img,0,"")); render(); return items.size()-1;  }

	public int append(Item item) { items.add(item); attach(item); render(); return items.size()-1; }

	public int append(String str) { items.add(new StringItem("",str)); render(); return items.size()-1; }

	public void delete(int itemNum)
	{
		Item removed = items.remove(itemNum);
		if (removed == activeField) { activeField = null; activeInput = null; activeOriginal = null; }
		render();
	}

	public void deleteAll()
	{
		items.clear();
		activeField = null; activeInput = null; activeOriginal = null;
		render();
	}

	public Item get(int itemNum) { return items.get(itemNum); }

	public int getHeight() { return 128; }

	public int getWidth() { return 64; }

	public void insert(int itemNum, Item item) { items.add(itemNum, item); attach(item); render(); }

	public void set(int itemNum, Item item)
	{
		Item old = items.set(itemNum, item);
		attach(item);
		if (old == activeField) { activeField = null; activeInput = null; activeOriginal = null; }
		render();
	}

	public void setItemStateListener(ItemStateListener iListener) { listener = iListener; }

	public int size() { return items.size(); }

	private void startFieldEdit(TextField tf)
	{
		activeField = tf;
		activeOriginal = tf.imeGetText();
		activeInput = new TextInput(tf, width, height);
		render();
	}

	/** v0.2.3: called by TextField.imeDone() when the user finishes the field. */
	void finishFieldEdit(TextField tf)
	{
		if (activeField != tf) return;
		String now = tf.imeGetText();
		boolean changed = activeOriginal == null ? now != null : !activeOriginal.equals(now);
		activeField = null;
		activeInput = null;
		activeOriginal = null;
		if (changed && listener != null)
		{
			try { listener.itemStateChanged(tf); } catch (Throwable t) { }
		}
		render();
	}

	/*
		Draw form, handle input
	*/

	public void keyPressed(int key)
	{
		if(listCommands==true)
		{
			keyPressedCommands(key);
			return;
		}

		if(items.size()<1) { return; }

		if (activeField != null)
		{
			if (key == Mobile.NOKIA_SOFT1) { doLeftCommand(); return; }
			if (key == Mobile.NOKIA_SOFT2) { doRightCommand(); return; }
			TextInput inp = activeInput;
			if (inp != null && inp.keyPressed(key)) render();
			return;
		}

		int action = TextInput.actionFor(key);
		if (action == Canvas.UP) currentItem--;
		else if (action == Canvas.DOWN) currentItem++;
		else if (key == Mobile.NOKIA_SOFT1) { doLeftCommand(); render(); return; }
		else if (key == Mobile.NOKIA_SOFT2) { doRightCommand(); render(); return; }
		else if (action == Canvas.FIRE)
		{
			if (currentItem >= 0 && currentItem < items.size())
			{
				Item it = items.get(currentItem);
				if (it instanceof TextField && (((TextField)it).imeGetConstraints() & TextField.UNEDITABLE) == 0)
				{
					startFieldEdit((TextField)it);
					return;
				}
			}
			doDefaultCommand();
		}
		if (currentItem>=items.size()) { currentItem=0; }
		if (currentItem<0) { currentItem = items.size()-1; }
		render();
	}

	public void notifySetCurrent()
	{
		render();
	}

	protected void render()
	{
		if (platformImage == null) platformImage = new PlatformImage(width, height);
		if (listCommands == true)
		{
			renderCommands();
			return;
		}
		if (activeField != null)
		{
			String title = activeField.getLabel();
			if (title == null || title.length() == 0) title = "输入文字";
			activeInput.paint(platformImage.getGraphics(), title);
			if (getDisplay() != null && getDisplay().getCurrent() == this)
				Mobile.getPlatform().repaint(platformImage, 0, 0, width, height);
			return;
		}
		renderItems();
	}

	/* v0.2.3: TextField-aware, font-metric based Form rendering (the old
	 * fixed 15 px rows only drew labels and never showed a TextField value). */
	public void renderItems()
	{
		PlatformGraphics gc = platformImage.getGraphics();
		Font f = Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_PLAIN, Font.SIZE_SMALL);
		gc.setFont(f);
		int fh = f.getHeight();
		int w = width, h = height;
		gc.setColor(0xFFFFFF);
		gc.fillRect(0,0,w,h);
		gc.setColor(0x000000);
		gc.drawString(title == null ? "" : title, w/2, 2, Graphics.HCENTER | Graphics.TOP);
		gc.drawLine(0, fh+3, w, fh+3);
		gc.drawLine(0, h-fh-4, w, h-fh-4);

		int y = fh + 6;
		int bottom = h - fh - 6;
		int rowH = fh + 4;
		int visible = (bottom - y) / rowH;
		if (visible < 1) visible = 1;
		if (currentItem < 0) currentItem = 0;
		if (currentItem >= items.size()) currentItem = items.size()-1;
		int page = currentItem / visible;
		int first = page * visible;
		int last = first + visible - 1;
		if (last >= items.size()) last = items.size()-1;

		for (int i=first; i<=last; i++)
		{
			Item it = items.get(i);
			boolean sel = (i == currentItem);
			if (sel)
			{
				gc.setColor(0x000000);
				gc.fillRect(0, y, w, rowH);
				gc.setColor(0xFFFFFF);
			}
			String label = it.getLabel();
			if (label == null) label = "";
			String line = label;
			if (it instanceof TextField)
			{
				TextField tf = (TextField)it;
				String value = tf.imeGetText();
				if (value == null) value = "";
				if ((tf.imeGetConstraints() & TextField.PASSWORD) != 0)
				{
					StringBuilder sb = new StringBuilder();
					for (int k=0; k<value.length(); k++) sb.append('*');
					value = sb.toString();
				}
				if (line.length() > 0 && value.length() > 0) line = line + ": " + value;
				else if (value.length() > 0) line = value;
			}
			else if (it instanceof StringItem)
			{
				String text = ((StringItem)it).getText();
				if (label.length() > 0 && text != null && text.length() > 0) line = label + ": " + text;
				else if (text != null) line = text;
			}
			if (it instanceof ImageItem)
			{
				Image img = ((ImageItem)it).getImage();
				if (img != null) gc.drawImage(img, w/2, y, Graphics.HCENTER | Graphics.TOP);
				if (line.length() > 0) gc.drawString(truncate(gc, label, w-6), 3, y + 1, Graphics.LEFT | Graphics.TOP);
			}
			else
			{
				gc.drawString(truncate(gc, line, w-6), 3, y + 1, Graphics.LEFT | Graphics.TOP);
			}
			gc.setColor(0x000000);
			y += rowH;
		}

		// Draw Commands (same convention as the old Displayable.renderItems)
		switch(commands.size())
		{
			case 0: break;
			case 1:
				gc.drawString(commands.get(0).getLabel(), 3, h-fh-2, Graphics.LEFT | Graphics.TOP);
				gc.drawString(""+(currentItem+1)+" of "+items.size(), w-3, h-fh-2, Graphics.RIGHT | Graphics.TOP);
				break;
			case 2:
				gc.drawString(commands.get(0).getLabel(), 3, h-fh-2, Graphics.LEFT | Graphics.TOP);
				gc.drawString(commands.get(1).getLabel(), w-3, h-fh-2, Graphics.RIGHT | Graphics.TOP);
				break;
			default:
				gc.drawString("选项", 3, h-fh-2, Graphics.LEFT | Graphics.TOP);
		}

		if (getDisplay() != null && getDisplay().getCurrent() == this)
		{
			Mobile.getPlatform().repaint(platformImage, 0, 0, w, h);
		}
	}

	private String truncate(PlatformGraphics gc, String s, int maxw)
	{
		if (s == null) return "";
		if (gc.getFont().stringWidth(s) <= maxw) return s;
		while (s.length() > 1 && gc.getFont().stringWidth(s + "...") > maxw)
			s = s.substring(0, s.length()-1);
		return s + "...";
	}
}
