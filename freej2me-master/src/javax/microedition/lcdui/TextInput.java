/*
	This file is part of EasyJ2me (built on FreeJ2ME).

	EasyJ2me is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.
*/

package javax.microedition.lcdui;

import org.recompile.mobile.Mobile;
import org.recompile.mobile.PlatformGraphics;

/**
 * v0.2.3: on-screen text entry for J2ME TextBox and TextField.
 *
 * The handheld only has a game pad and no system keyboard/IME.  This draws a
 * compact keyboard directly on the emulated LCD, driven entirely by the normal
 * game pad keys (game actions): D-pad moves, FIRE enters, GAME_A opens the
 * pinyin candidate list, GAME_B is backspace, GAME_C toggles Chinese/English
 * and GAME_D finishes.  Chinese is typed with toneless pinyin: the letters
 * build a syllable, PinyinTable supplies the frequency ordered candidates.
 */
class TextInput
{
	interface Host
	{
		String imeGetText();
		void imeSetText(String value);
		int imeGetMaxSize();
		int imeGetConstraints();
		void imeDone();
	}

	private static final int LAYOUT_ALPHA = 0;
	private static final int LAYOUT_SYMBOL = 1;
	private static final int LAYOUT_NUMERIC = 2;

	private static final String[][] ALPHA_ROWS = {
		{ "a", "b", "c", "d", "e", "f" },
		{ "g", "h", "i", "j", "k", "l" },
		{ "m", "n", "o", "p", "q", "r" },
		{ "s", "t", "u", "v", "w", "x" },
		{ "y", "z", "#ZH", "#DEL", "#CAND", "#DONE" },
		{ "#SYM", "#SPACE" },
	};

	private static final String[][] SYMBOL_ROWS = {
		{ "0", "1", "2", "3", "4", "5" },
		{ "6", "7", "8", "9", ".", "@" },
		{ "_", "-", "+", "/", ":", "?" },
		{ "!", "%", "&", "=", "(", ")" },
		{ "[", "]", "{", "}", "\"", "'" },
		{ ",", ";", "#ABC", "#DONE", "#SPACE", "#DEL" },
	};

	private static final String[][] NUMERIC_ROWS = {
		{ "1", "2", "3", "4", "5" },
		{ "6", "7", "8", "9", "0" },
		{ "#DEL", "#DONE" },
	};

	private static final String[][] DECIMAL_ROWS = {
		{ "1", "2", "3", "4", "5" },
		{ "6", "7", "8", "9", "0" },
		{ ".", "#DEL", "#DONE" },
	};

	private static final String[][] PHONE_ROWS = {
		{ "1", "2", "3", "4", "5" },
		{ "6", "7", "8", "9", "0" },
		{ "+", "*", "#", "#DEL", "#DONE" },
	};

	private final Host host;
	private final int width;
	private final int height;
	private final Font font;
	private final boolean editable;
	private final boolean allowChinese;
	private final int constraintKind;
	private final boolean password;

	private int layout = LAYOUT_ALPHA;
	private boolean chinese = true;
	private String compose = "";
	private String candidates = null;
	private boolean candidateMode = false;
	private int candidateIndex = 0;
	private int curRow = 0;
	private int curCol = 0;

	TextInput(Host host, int width, int height)
	{
		this.host = host;
		this.width = width;
		this.height = height;
		this.font = Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_PLAIN, Font.SIZE_SMALL);
		int raw = host.imeGetConstraints();
		this.editable = (raw & TextField.UNEDITABLE) == 0;
		this.password = (raw & TextField.PASSWORD) != 0;
		this.constraintKind = raw & TextField.CONSTRAINT_MASK;
		this.allowChinese = this.constraintKind == TextField.ANY;
		if (constraintKind == TextField.NUMERIC || constraintKind == TextField.DECIMAL
				|| constraintKind == TextField.PHONENUMBER)
			layout = LAYOUT_NUMERIC;
		this.chinese = allowChinese;
	}

	/** Maps a raw J2ME key code to a Canvas game action (mirrors Canvas.getGameAction). */
	static int actionFor(int key)
	{
		switch (key)
		{
			case Canvas.KEY_NUM2: case Mobile.NOKIA_UP: return Canvas.UP;
			case Canvas.KEY_NUM8: case Mobile.NOKIA_DOWN: return Canvas.DOWN;
			case Canvas.KEY_NUM4: case Mobile.NOKIA_LEFT: return Canvas.LEFT;
			case Canvas.KEY_NUM6: case Mobile.NOKIA_RIGHT: return Canvas.RIGHT;
			case Canvas.KEY_NUM5: case Mobile.NOKIA_SOFT3: return Canvas.FIRE;
			case Canvas.KEY_NUM1: return Canvas.GAME_A;
			case Canvas.KEY_NUM3: return Canvas.GAME_B;
			case Canvas.KEY_NUM7: return Canvas.GAME_C;
			case Canvas.KEY_NUM9: return Canvas.GAME_D;
		}
		return 0;
	}

	private String[][] rows()
	{
		if (layout == LAYOUT_SYMBOL) return SYMBOL_ROWS;
		if (layout == LAYOUT_NUMERIC)
		{
			if (constraintKind == TextField.DECIMAL) return DECIMAL_ROWS;
			if (constraintKind == TextField.PHONENUMBER) return PHONE_ROWS;
			return NUMERIC_ROWS;
		}
		return ALPHA_ROWS;
	}

	boolean keyPressed(int key)
	{
		if (!editable) return false;
		int action = actionFor(key);
		if (action == 0) return false;
		if (candidateMode)
		{
			if (action == Canvas.UP || action == Canvas.LEFT)
			{
				if (candidates != null && candidates.length() > 0)
					candidateIndex = (candidateIndex - 1 + candidates.length()) % candidates.length();
				return true;
			}
			if (action == Canvas.DOWN || action == Canvas.RIGHT)
			{
				if (candidates != null && candidates.length() > 0)
					candidateIndex = (candidateIndex + 1) % candidates.length();
				return true;
			}
			if (action == Canvas.FIRE)
			{
				if (candidates != null && candidates.length() > 0)
				{
					insertText(String.valueOf(candidates.charAt(candidateIndex)));
					clearCompose();
				}
				return true;
			}
			if (action == Canvas.GAME_B) { candidateMode = false; return true; }
			return true;
		}
		switch (action)
		{
			case Canvas.UP: moveCursor(-1, 0); break;
			case Canvas.DOWN: moveCursor(1, 0); break;
			case Canvas.LEFT: moveCursor(0, -1); break;
			case Canvas.RIGHT: moveCursor(0, 1); break;
			case Canvas.FIRE: pressKey(); break;
			case Canvas.GAME_A: if (candidates != null) { candidateMode = true; candidateIndex = 0; } break;
			case Canvas.GAME_B: backspace(); break;
			case Canvas.GAME_C: toggleChinese(); break;
			case Canvas.GAME_D: host.imeDone(); break;
			default: return false;
		}
		return true;
	}

	private void moveCursor(int dr, int dc)
	{
		String[][] rr = rows();
		if (dr != 0)
		{
			int nr = (curRow + dr + rr.length) % rr.length;
			curRow = nr;
			if (curCol >= rr[curRow].length) curCol = rr[curRow].length - 1;
		}
		else
		{
			int len = rr[curRow].length;
			curCol = (curCol + dc + len) % len;
		}
	}

	private void pressKey()
	{
		String key = rows()[curRow][curCol];
		if (key.startsWith("#"))
		{
			if (key.equals("#ZH")) toggleChinese();
			else if (key.equals("#DEL")) backspace();
			else if (key.equals("#CAND")) { if (candidates != null) { candidateMode = true; candidateIndex = 0; } }
			else if (key.equals("#DONE")) host.imeDone();
			else if (key.equals("#SYM")) { layout = LAYOUT_SYMBOL; curRow = 0; curCol = 0; }
			else if (key.equals("#ABC")) { layout = LAYOUT_ALPHA; curRow = 0; curCol = 0; }
			else if (key.equals("#SPACE"))
			{
				if (compose.length() > 0)
				{
					if (candidates != null && candidates.length() > 0)
					{
						insertText(String.valueOf(candidates.charAt(0)));
						clearCompose();
					}
					else commitRawCompose();
				}
				else insertText(" ");
			}
			return;
		}
		if (chinese && layout == LAYOUT_ALPHA)
		{
			if (compose.length() < 12) compose += key;
			candidates = PinyinTable.lookup(compose);
			candidateMode = false;
			candidateIndex = 0;
		}
		else insertText(key);
	}

	private void toggleChinese()
	{
		if (!allowChinese) return;
		chinese = !chinese;
		if (!chinese) { compose = ""; candidates = null; candidateMode = false; }
	}

	private void backspace()
	{
		if (compose.length() > 0)
		{
			compose = compose.substring(0, compose.length() - 1);
			candidates = PinyinTable.lookup(compose);
			candidateMode = false;
			candidateIndex = 0;
		}
		else
		{
			String t = host.imeGetText();
			if (t == null) t = "";
			if (t.length() > 0) host.imeSetText(t.substring(0, t.length() - 1));
		}
	}

	private void clearCompose()
	{
		compose = "";
		candidates = null;
		candidateMode = false;
		candidateIndex = 0;
	}

	private void commitRawCompose()
	{
		if (compose.length() > 0) insertText(compose);
		clearCompose();
	}

	private boolean allowedChar(char c)
	{
		switch (constraintKind)
		{
			case TextField.NUMERIC: return c >= '0' && c <= '9';
			case TextField.DECIMAL: return (c >= '0' && c <= '9') || c == '.';
			case TextField.PHONENUMBER: return (c >= '0' && c <= '9') || c == '+' || c == '*' || c == '#';
			case TextField.EMAILADDR:
			case TextField.URL: return c >= 0x20 && c <= 0x7E;
			default: return c >= 0x20;
		}
	}

	private void insertText(String s)
	{
		if (s == null || s.length() == 0) return;
		for (int i = 0; i < s.length(); i++) if (!allowedChar(s.charAt(i))) return;
		String t = host.imeGetText();
		if (t == null) t = "";
		int max = host.imeGetMaxSize();
		if (max > 0 && t.length() + s.length() > max) return;
		host.imeSetText(t + s);
	}

	private String label(String key)
	{
		if (key.equals("#ZH")) return "中/英";
		if (key.equals("#DEL")) return "退格";
		if (key.equals("#CAND")) return "选字";
		if (key.equals("#DONE")) return "完成";
		if (key.equals("#SYM")) return "符号";
		if (key.equals("#ABC")) return "字母";
		if (key.equals("#SPACE")) return "空格";
		return key;
	}

	private String mask(String s)
	{
		if (s == null) return "";
		if (!password) return s;
		StringBuilder sb = new StringBuilder(s.length());
		for (int i = 0; i < s.length(); i++) sb.append('*');
		return sb.toString();
	}

	private String[] wrap(String s, int maxWidth)
	{
		java.util.ArrayList<String> lines = new java.util.ArrayList<String>();
		String rest = s;
		while (rest.length() > 0)
		{
			int take = rest.length();
			while (take > 1 && font.stringWidth(rest.substring(0, take)) > maxWidth) take--;
			lines.add(rest.substring(0, take));
			rest = rest.substring(take);
		}
		if (lines.isEmpty()) lines.add("");
		return lines.toArray(new String[lines.size()]);
	}

	private String fit(String s, int maxWidth)
	{
		if (s == null) return "";
		if (font.stringWidth(s) <= maxWidth) return s;
		while (s.length() > 1 && font.stringWidth(s + "...") > maxWidth) s = s.substring(0, s.length() - 1);
		return s + "...";
	}

	void paint(PlatformGraphics gc, String title)
	{
		int w = width, h = height;
		int fh = font.getHeight();
		gc.setFont(font);
		gc.setColor(0xFFFFFF);
		gc.fillRect(0, 0, w, h);
		gc.setColor(0x000000);
		boolean showTitle = h >= 280;
		int y = 2;
		if (showTitle)
		{
			gc.drawString(title == null ? "" : fit(title, w - 6), w / 2, y, Graphics.HCENTER | Graphics.TOP);
			y += fh + 1;
			gc.drawLine(0, y, w, y);
			y += 2;
		}

		int textLines = h >= 280 ? 2 : 1;
		int boxH = textLines * fh + 4;
		gc.setColor(0xFFFFFF);
		gc.fillRect(2, y, w - 4, boxH);
		gc.setColor(0x000000);
		gc.drawRect(2, y, w - 4, boxH);
		String shown = mask(host.imeGetText());
		String[] lines = wrap(shown, w - 12);
		int first = lines.length - textLines;
		if (first < 0) first = 0;
		int ly = y + 3;
		for (int i = first; i < lines.length; i++)
		{
			gc.drawString(lines[i], 5, ly, Graphics.LEFT | Graphics.TOP);
			ly += fh;
		}
		if (shown.length() == 0) gc.drawString("点输入键开始输入", 5, y + 3, Graphics.LEFT | Graphics.TOP);
		int lastW = font.stringWidth(lines[lines.length - 1]);
		int caretY = y + 3 + (lines.length - 1 - first) * fh;
		gc.fillRect(6 + lastW, caretY + 1, 1, fh - 1);
		y += boxH + 4;

		String mode = layout == LAYOUT_NUMERIC ? "数字输入" : (chinese && allowChinese ? "中文拼音" : "英文");
		gc.drawString(mode, 3, y, Graphics.LEFT | Graphics.TOP);
		if (compose.length() > 0)
			gc.drawString("  " + compose, 3 + font.stringWidth(mode), y, Graphics.LEFT | Graphics.TOP);
		y += fh + 2;

		if (!candidateMode)
		{
			if (compose.length() > 0)
			{
				if (candidates == null || candidates.length() == 0)
					gc.drawString("无匹配，空格确认字母", 3, y, Graphics.LEFT | Graphics.TOP);
				else
				{
					StringBuilder sb = new StringBuilder();
					int maxw = w - 6;
					for (int i = 0; i < candidates.length(); i++)
					{
						String next = String.valueOf(candidates.charAt(i));
						if (sb.length() > 0 && font.stringWidth(sb.toString() + " " + next) > maxw) break;
						if (sb.length() > 0) sb.append(' ');
						sb.append(next);
					}
					gc.drawString(sb.toString(), 3, y, Graphics.LEFT | Graphics.TOP);
				}
			}
		}
		y += fh + 2;

		int hintH = fh + 1;
		int kbTop = y + 1;
		int kbBottom = h - hintH - 2;
		if (kbBottom - kbTop < 4 * fh) kbBottom = Math.min(h - 2, kbTop + 4 * fh);
		int kbH = kbBottom - kbTop;

		if (candidateMode && candidates != null)
		{
			int cols = 6;
			int rowH = fh + 6;
			int nrows = kbH / rowH;
			if (nrows < 1) nrows = 1;
			int perPage = cols * nrows;
			int pageStart = (candidateIndex / perPage) * perPage;
			for (int i = 0; i < perPage; i++)
			{
				int idx = pageStart + i;
				if (idx >= candidates.length()) break;
				int r = i / cols, c = i % cols;
				int x = c * (w / cols);
				int yy = kbTop + r * rowH;
				if (idx == candidateIndex)
				{
					gc.setColor(0x000000);
					gc.fillRect(x + 1, yy, w / cols - 2, rowH - 2);
					gc.setColor(0xFFFFFF);
				}
				String ch = String.valueOf(candidates.charAt(idx));
				int tw = font.stringWidth(ch);
				gc.drawString(ch, x + (w / cols - tw) / 2, yy + 2, Graphics.LEFT | Graphics.TOP);
				gc.setColor(0x000000);
			}
			gc.drawString("方向:选字  B:上屏  R1:返回", 3, h - hintH - 1, Graphics.LEFT | Graphics.TOP);
		}
		else
		{
			String[][] rr = rows();
			int nrows = rr.length;
			int rowH = kbH / nrows;
			for (int r = 0; r < nrows; r++)
			{
				int cols = rr[r].length;
				for (int c = 0; c < cols; c++)
				{
					int x = c * (w / 6);
					int yy = kbTop + r * rowH;
					boolean sel = (r == curRow && c == curCol);
					if (sel)
					{
						gc.setColor(0x000000);
						gc.fillRect(x + 1, yy + 1, w / 6 - 2, rowH - 2);
						gc.setColor(0xFFFFFF);
					}
					String lab = label(rr[r][c]);
					int tw = font.stringWidth(lab);
					gc.drawString(lab, x + (w / 6 - tw) / 2, yy + (rowH - fh) / 2, Graphics.LEFT | Graphics.TOP);
					gc.setColor(0x000000);
				}
			}
			gc.drawString("L1选字 R1退格 L2中英 R2完成", 3, h - hintH - 1, Graphics.LEFT | Graphics.TOP);
		}
	}
}
