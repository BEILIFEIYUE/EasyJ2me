package com.cyjo;

import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Font;
import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.Image;
import javax.microedition.lcdui.game.GameCanvas;
import javax.microedition.midlet.MIDlet;
import java.util.Random;

/**
 * Bean Saga - an original endless jumper for EasyJ2me.
 *
 * Written only against MIDP 2.0 / CLDC, so it runs on the same engine path as
 * real feature-phone games.  Every sprite is drawn with Graphics calls; the
 * only bitmap is the storm cloud rendered once into an Image.
 *
 * Controls: OK / UP jump, LEFT / RIGHT nudge the bean (changing the wind),
 * softkeys pause and resume.
 */
public class BeanSaga extends MIDlet
{
	private SagaCanvas canvas;

	public void startApp()
	{
		if (canvas == null)
		{
			canvas = new SagaCanvas();
		}
		Display.getDisplay(this).setCurrent(canvas);
		canvas.resume();
	}

	public void pauseApp()
	{
		if (canvas != null) canvas.pause();
	}

	public void destroyApp(boolean unconditional)
	{
		if (canvas != null) canvas.stop();
	}

	final class SagaCanvas extends GameCanvas implements Runnable
	{
		final int W = 240;
		final int H = 320;
		final int GROUND = 286;
		final int PILLARS = 3;
		final int SPACING = 96;

		final Random rnd = new Random();

		volatile boolean running = true;
		volatile boolean paused = false;
		Thread thread;

		int mode = 0; // 0 title, 1 play, 2 game over
		int score;
		int best;
		int frames;
		int speed = 2;
		int scroll;

		float beanY = GROUND;
		float beanVy;
		boolean grounded = true;
		int beanX = 46;

		final int[] px = new int[PILLARS];
		final int[] pw = new int[PILLARS];
		final int[] pTop = new int[PILLARS];
		final int[] pType = new int[PILLARS];
		final boolean[] scored = new boolean[PILLARS];
		int lastMask;

		boolean leftDown;
		boolean rightDown;

		Image cloud;

		SagaCanvas()
		{
			super(false);
			cloud = paintCloud();
		}

		void resume()
		{
			paused = false;
			if (thread == null)
			{
				thread = new Thread(this, "bean-saga");
				thread.start();
			}
		}

		void pause() { paused = true; }

		void stop() { running = false; }

		public void run()
		{
			while (running)
			{
				try
				{
					step();
					Thread.sleep(16);
				}
				catch (InterruptedException e)
				{
					break;
				}
				catch (Throwable t)
				{
					// Never let a paint hiccup kill the game loop.
				}
			}
		}

		/** Key events drive the game directly, so any MIDP key mapping works. */
		public void keyPressed(int code)
		{
			// Decode the action by key code first.  FreeJ2ME maps Enter to FIRE
			// only in some phone layouts, so keys are matched explicitly and
			// getGameAction() is used as a fallback for vendor key codes.
			int action = 0;
			if (code == 13 || code == KEY_NUM5) action = FIRE; // Enter or 5
			else if (code == KEY_NUM2) action = UP;
			else if (code == KEY_NUM8) action = DOWN;
			else if (code == KEY_NUM4) action = LEFT;
			else if (code == KEY_NUM6) action = RIGHT;
			else if (code == KEY_NUM1) action = GAME_A;
			else if (code == KEY_NUM3) action = GAME_B;
			else action = getGameAction(code);
			if (action == LEFT) leftDown = true;
			else if (action == RIGHT) rightDown = true;
			else applyAction(action);
		}

		public void keyReleased(int code)
		{
			int action = 0;
			if (code == KEY_NUM4) action = LEFT;
			else if (code == KEY_NUM6) action = RIGHT;
			else action = getGameAction(code);
			if (action == LEFT) leftDown = false;
			else if (action == RIGHT) rightDown = false;
		}

		/** Runs one game action.  Key events use it, and so does the polled
		 * getKeyStates() path when the platform reports held keys. */
		void applyAction(int action)
		{
			if (action == 0) return;
			if (action == FIRE || action == UP)
			{
				if (mode == 0 || mode == 2)
				{
					reset();
				}
				else if (grounded)
				{
					beanVy = -9.6f;
					grounded = false;
				}
			}
			else if (action == GAME_A || action == GAME_B)
			{
				if (mode == 1) paused = !paused;
			}
		}

		void pollHeldKeys()
		{
			int states = getKeyStates();
			if (states == 0) return;
			if ((states & FIRE_PRESSED) != 0) applyAction(FIRE);
			if ((states & UP_PRESSED) != 0) applyAction(UP);
			leftDown = (states & LEFT_PRESSED) != 0;
			rightDown = (states & RIGHT_PRESSED) != 0;
		}

		void step()
		{
			pollHeldKeys();
			if (!paused)
			{
				tick();
			}
			paint();
		}

		// ------------------------------------------------------------ game

		void reset()
		{
			mode = 1;
			score = 0;
			frames = 0;
			speed = 2;
			scroll = 0;
			beanY = GROUND;
			beanVy = 0;
			grounded = true;
			beanX = 46;
			lastMask = 0;
			for (int i = 0; i < PILLARS; i++)
			{
				px[i] = W + 90 + i * SPACING;
				spawn(i);
				scored[i] = false;
			}
		}

		void spawn(int i)
		{
			int type = rnd.nextInt(5);
			if (type < 4 && (lastMask & (1 << type)) != 0) type = 4;
			pType[i] = type;
			pw[i] = type == 4 ? 92 : 54 + rnd.nextInt(3) * 5;
			int low = 138 + rnd.nextInt(42) + speed * 7;
			int top = GROUND - low - (type == 4 ? 0 : 20);
			if (top < 128) top = 128;
			pTop[i] = top;
			lastMask = ((lastMask << 1) | (1 << type)) & 0x3F;
		}

		int gapHeight(int type)
		{
			return (type == 4 ? 96 : 86) - (speed - 2) * 5;
		}

		void tick()
		{
			frames++;
			if (mode != 1)
			{
				scroll += 1;
				return;
			}

			if (frames % 400 == 0 && speed < 5) speed++;
			int drift = 0;
			if (leftDown) drift = -1;
			else if (rightDown) drift = 1;
			scroll += speed + (drift > 0 ? 2 : 0);
			if (drift != 0)
			{
				beanX += drift;
				if (beanX < 26) beanX = 26;
				if (beanX > 84) beanX = 84;
			}

			beanVy += 0.56f;
			beanY += beanVy;
			if (beanY >= GROUND)
			{
				beanY = GROUND;
				beanVy = 0;
				grounded = true;
			}

			int left = beanX;
			int right = beanX + 20;
			int top = (int)beanY - 22;
			int bottom = (int)beanY;

			for (int i = 0; i < PILLARS; i++)
			{
				px[i] -= speed + (drift > 0 ? 2 : 0);
				if (px[i] + pw[i] < -4)
				{
					px[i] += PILLARS * SPACING;
					spawn(i);
					scored[i] = false;
				}
				if (pType[i] != 4 && px[i] + pw[i] > left && px[i] < right)
				{
					int gapTop = pTop[i];
					int gapBottom = gapTop + gapHeight(pType[i]);
					if (gapBottom > GROUND - 20) gapBottom = GROUND - 20;
					if (top < gapTop || bottom > gapBottom)
					{
						mode = 2;
						if (score > best) best = score;
					}
				}
				if (!scored[i] && px[i] + pw[i] < left)
				{
					scored[i] = true;
					score += 1 + (speed - 2);
					if (score > best) best = score;
				}
			}
		}

		// ------------------------------------------------------------ paint

		Image paintCloud()
		{
			try
			{
				Image img = Image.createImage(96, 34);
				Graphics g = img.getGraphics();
				g.setColor(0x9f8be0);
				g.fillRoundRect(0, 12, 96, 18, 18, 18);
				g.setColor(0xe8ddff);
				g.fillArc(4, 2, 30, 24, 0, 360);
				g.fillArc(32, -4, 34, 30, 0, 360);
				g.fillArc(60, 2, 30, 24, 0, 360);
				g.fillRect(8, 10, 80, 14);
				g.setColor(0xb9a6f0);
				g.fillRect(10, 26, 76, 4);
				return img;
			}
			catch (Throwable t)
			{
				return null;
			}
		}

		void paint()
		{
			Graphics g = getGraphics();
			if (paused)
			{
				paintWorld(g);
				g.setColor(0x141233);
				g.fillRoundRect(48, 132, 144, 54, 14, 14);
				g.setColor(0xFFD866);
				g.drawRoundRect(48, 132, 144, 54, 14, 14);
				g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_BOLD, Font.SIZE_LARGE));
				g.drawString("PAUSED", 120, 142, Graphics.TOP | Graphics.HCENTER);
				g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_PLAIN, Font.SIZE_SMALL));
				g.drawString("SOFT1 / SOFT2 RESUME", 120, 166, Graphics.TOP | Graphics.HCENTER);
				flushGraphics();
				return;
			}
			if (mode == 0) paintTitle(g);
			else
			{
				paintWorld(g);
				if (mode == 2) paintGameOver(g);
			}
			flushGraphics();
		}

		void paintSky(Graphics g)
		{
			// Solid dusk bands: simple fillRect calls keep every frame cheap and
			// deterministic.
			g.setColor(0x1a1638);
			g.fillRect(0, 0, W, 112);
			g.setColor(0x221b48);
			g.fillRect(0, 112, W, 62);
			g.setColor(0x2b2158);
			g.fillRect(0, 174, W, 52);
			g.setColor(0x362a68);
			g.fillRect(0, 226, W, 62);
			g.setColor(0xFFE9A8);
			for (int i = 0; i < 20; i++)
			{
				int sx = (i * 67 + 23) % W;
				int sy = (i * 43 + 13) % 150;
				g.fillRect(sx, sy, 2, 2);
			}
			g.setColor(0xFFF3C4);
			g.fillArc(166, 34, 44, 44, 0, 360);
			g.setColor(0x221b48);
			g.fillArc(176, 28, 40, 40, 0, 360);
		}

		int gradient(int a, int b, int t)
		{
			int r = ((a >> 16 & 0xFF) * (255 - t) + (b >> 16 & 0xFF) * t) / 255;
			int gg = ((a >> 8 & 0xFF) * (255 - t) + (b >> 8 & 0xFF) * t) / 255;
			int bb = ((a & 0xFF) * (255 - t) + (b & 0xFF) * t) / 255;
			return (r << 16) | (gg << 8) | bb;
		}

		void paintGround(Graphics g)
		{
			g.setColor(0x2f7a4a);
			g.fillRect(0, GROUND, W, 3);
			g.setColor(0x255f3c);
			g.fillRect(0, GROUND + 3, W, H - GROUND - 3);
			g.setColor(0x1c4a30);
			for (int x = -(scroll % 16); x < W; x += 16)
			{
				g.fillRect(x, GROUND + 9, 8, 2);
				g.fillRect(x + 5, GROUND + 22, 10, 2);
			}
		}

		void paintWorld(Graphics g)
		{
			paintSky(g);
			for (int i = 0; i < PILLARS; i++)
			{
				int x = px[i];
				int w = pw[i];
				if (x > W + 4 || x + w < -4) continue;
				if (pType[i] == 4)
				{
					if (cloud != null) g.drawImage(cloud, x + w / 2, GROUND - 22, Graphics.HCENTER | Graphics.BOTTOM);
					else
					{
						g.setColor(0xe8ddff);
						g.fillRoundRect(x, GROUND - 34, w, 14, 10, 10);
					}
					continue;
				}
				int gapTop = pTop[i];
				int gapBottom = gapTop + gapHeight(pType[i]);
				if (gapBottom > GROUND) gapBottom = GROUND;
				paintPillar(g, x, 0, w, gapTop, pType[i]);
				paintPillar(g, x, gapBottom, w, GROUND - gapBottom, pType[i]);
			}
			paintGround(g);
			paintBean(g, beanX, (int)beanY);
			paintHud(g);
		}

		void paintPillar(Graphics g, int x, int y, int w, int h, int type)
		{
			if (h <= 0 || w <= 0) return;
			int base = 0x8a4bd8;
			if (type == 1) base = 0x3b9ee0;
			else if (type == 2) base = 0xe0665a;
			else if (type == 3) base = 0x4bbf8f;
			g.setColor(scale(base, 0.62));
			g.fillRect(x, y, w, h);
			g.setColor(base);
			g.fillRect(x + 3, y, w - 6, h);
			g.setColor(scale(base, 1.35));
			g.fillRect(x + 5, y, 6, h);
			g.setColor(scale(base, 0.62));
			for (int by = y + 9; by < y + h; by += 13)
			{
				g.fillRect(x + 4, by, w - 8, 1);
				int off = ((by / 13) % 2 == 0) ? w / 2 : w / 3;
				g.fillRect(x + off, by, 1, 12);
			}
			g.setColor(0xFFF1A8);
			for (int gy = y + 12; gy + 6 < y + h; gy += 30)
			{
				g.fillRect(x + w / 2 - 2, gy, 4, 4);
			}
		}

		int scale(int c, double f)
		{
			int r = Math.min(255, (int)((c >> 16 & 0xFF) * f));
			int gg = Math.min(255, (int)((c >> 8 & 0xFF) * f));
			int bb = Math.min(255, (int)((c & 0xFF) * f));
			return (r << 16) | (gg << 8) | bb;
		}

		void paintBean(Graphics g, int x, int y)
		{
			g.setColor(0x143625);
			g.fillArc(x - 2, GROUND - 2, 24, 6, 0, 360);
			g.setColor(0xc8782e);
			g.fillRoundRect(x, y - 20, 19, 21, 8, 8);
			g.setColor(0xf2a64e);
			g.fillRoundRect(x + 2, y - 19, 12, 16, 7, 7);
			g.setColor(0xffd58a);
			g.fillRect(x + 4, y - 16, 4, 5);
			g.setColor(0xffffff);
			g.fillArc(x + 7, y - 17, 9, 9, 0, 360);
			g.fillArc(x + 13, y - 17, 9, 9, 0, 360);
			g.setColor(0x1c1420);
			int look = beanVy < 0 ? 1 : 0;
			g.fillRect(x + 11 + look, y - 15, 3, 4);
			g.fillRect(x + 17 + look, y - 15, 3, 4);
			g.setColor(0x7a3a1a);
			g.fillRect(x + 12, y - 7, 8, 2);
			g.setColor(0x7a4a1e);
			g.fillRect(x + 2, y - 1, 6, 3);
			g.fillRect(x + 11, y - 1, 6, 3);
			g.setColor(0x4fcf6a);
			g.fillArc(x + 8, y - 27, 8, 9, 0, 360);
			g.setColor(0x2f9a46);
			g.fillRect(x + 11, y - 26, 2, 6);
		}

		void paintHud(Graphics g)
		{
			g.setColor(0x141233);
			g.fillRect(0, 0, W, 30);
			g.setColor(0x3d3272);
			g.fillRect(0, 30, W, 2);
			g.setColor(0xFFD866);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_BOLD, Font.SIZE_LARGE));
			g.drawString("" + score, 10, 1, Graphics.TOP | Graphics.LEFT);
			g.setColor(0xFFF4DC);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_PLAIN, Font.SIZE_SMALL));
			g.drawString("BEST " + best, 92, 10, Graphics.TOP | Graphics.LEFT);
			g.drawString("SPD " + speed, 186, 10, Graphics.TOP | Graphics.LEFT);
		}

		void paintTitle(Graphics g)
		{
			paintSky(g);
			paintGround(g);
			paintBean(g, 110, GROUND);

			g.setColor(0x141233);
			g.fillRoundRect(22, 34, 196, 102, 20, 20);
			g.setColor(0xFFD866);
			g.drawRoundRect(22, 34, 196, 102, 20, 20);
			g.drawRoundRect(26, 38, 188, 94, 16, 16);
			g.setColor(0xFFF4DC);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_BOLD, Font.SIZE_LARGE));
			g.drawString("BEAN", 120, 44, Graphics.TOP | Graphics.HCENTER);
			g.drawString("SAGA", 120, 68, Graphics.TOP | Graphics.HCENTER);
			g.setColor(0xFFD866);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_BOLD, Font.SIZE_SMALL));
			g.drawString("AN ENDLESS JUMPER", 120, 112, Graphics.TOP | Graphics.HCENTER);

			g.setColor(0x141233);
			g.fillRoundRect(24, 158, 192, 46, 12, 12);
			g.setColor(0xFFF4DC);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_BOLD, Font.SIZE_SMALL));
			g.drawString("PRESS OK TO START", 120, 164, Graphics.TOP | Graphics.HCENTER);
			g.setColor(0xB8A8E8);
			g.drawString("OK JUMP  ·  LEFT/RIGHT NUDGE", 120, 182, Graphics.TOP | Graphics.HCENTER);

			g.setColor(0xFFD866);
			if ((frames / 25) % 2 == 0)
			{
				g.drawString("DEMO FOR EASYJ2ME", 120, 222, Graphics.TOP | Graphics.HCENTER);
			}
			if (best > 0)
			{
				g.setColor(0xFFF4DC);
				g.drawString("BEST " + best, 120, 244, Graphics.TOP | Graphics.HCENTER);
			}
		}

		void paintGameOver(Graphics g)
		{
			g.setColor(0x141233);
			g.fillRoundRect(26, 82, 188, 144, 18, 18);
			g.setColor(0xFFD866);
			g.drawRoundRect(26, 82, 188, 144, 18, 18);
			g.setColor(0xFFF4DC);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_BOLD, Font.SIZE_LARGE));
			g.drawString("GAME OVER", 120, 94, Graphics.TOP | Graphics.HCENTER);
			g.setColor(0xFFD866);
			g.setFont(Font.getFont(Font.FACE_MONOSPACE, Font.STYLE_BOLD, Font.SIZE_LARGE));
			g.drawString("SCORE " + score, 120, 128, Graphics.TOP | Graphics.HCENTER);
			g.setColor(0xFFF4DC);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_PLAIN, Font.SIZE_SMALL));
			g.drawString("BEST " + best, 120, 156, Graphics.TOP | Graphics.HCENTER);
			g.setColor(0xFFD866);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_BOLD, Font.SIZE_SMALL));
			g.drawString("PRESS OK TO RETRY", 120, 190, Graphics.TOP | Graphics.HCENTER);
		}
	}
}
