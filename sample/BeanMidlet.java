package sample.bean;

import javax.microedition.lcdui.*;
import javax.microedition.lcdui.game.GameCanvas;
import javax.microedition.midlet.MIDlet;
import javax.microedition.media.Manager;
import javax.microedition.media.Player;
import java.util.Random;

/**
 * EasyJ2me original sample game "Magic Bean Saga" (璞嗚眴澶у啋闄?.
 *
 * An endless jumper written only against MIDP 2.0 / CLDC.  It is this
 * project's own test MIDlet, its Store art source and the playable demo
 * bundled in the package.  Every sprite is drawn with Graphics calls, so the
 * JAR is tiny and ships no third-party art.  Controls: OK / UP jumps, START
 * (softkey 1) restarts after a game over.
 */
public class BeanMidlet extends MIDlet
{
	private BeanCanvas canvas;

	public void startApp()
	{
		if (canvas == null)
		{
			canvas = new BeanCanvas();
		}
		Display.getDisplay(this).setCurrent(canvas);
		canvas.resumeLoop();
	}

	public void pauseApp()
	{
		if (canvas != null) canvas.pauseLoop();
	}

	public void destroyApp(boolean unconditional)
	{
		if (canvas != null) canvas.stopLoop();
	}

	class BeanCanvas extends GameCanvas implements Runnable
	{
		private final int W = 240;
		private final int H = 320;
		private final int GROUND = 286;
		private final int PILLARS = 3;
		private final int SPACING = 98;

		private final Random rnd = new Random();
		private volatile boolean running = true;
		private volatile boolean paused = false;
		private Thread thread;

		private int state = 0; // 0 title, 1 playing, 2 game over
		private int score;
		private int best;
		private int frame;
		private int speed = 2;
		private int scroll;

		private float beanY = GROUND;
		private float beanVy;
		private boolean onGround = true;

		private final int[] pillarX = new int[PILLARS];
		private final int[] pillarW = new int[PILLARS];
		private final int[] pillarTop = new int[PILLARS];
		private final int[] pillarType = new int[PILLARS];
		private final boolean[] scored = new boolean[PILLARS];

		private boolean jumpLatch;

		private Player music;

		BeanCanvas()
		{
			super(false);
		}

		void resumeLoop()
		{
			paused = false;
			if (thread == null)
			{
				thread = new Thread(this);
				thread.start();
			}
		}

		void pauseLoop() { paused = true; }

		void stopLoop()
		{
			running = false;
			stopMusic();
		}

		public void run()
		{
			while (running)
			{
				try
				{
					if (!paused)
					{
						tick();
						paintFrame();
					}
					Thread.sleep(16);
				}
				catch (InterruptedException e)
				{
					break;
				}
				catch (Throwable t)
				{
					// Keep the loop alive on unexpected paint/config errors.
				}
			}
		}

		// ---------------------------------------------------------------- game

		private void resetGame()
		{
			score = 0;
			frame = 0;
			speed = 2;
			scroll = 0;
			beanY = GROUND;
			beanVy = 0;
			onGround = true;
			lastTypes = 0;
			for (int i = 0; i < PILLARS; i++)
			{
				pillarX[i] = W + 80 + i * SPACING;
				scored[i] = false;
				spawn(i);
			}
		}

		private int lastTypes;

		private void spawn(int i)
		{
			int type = rnd.nextInt(5);
			// Never repeat the same pillar colour twice in a row and vary gaps.
			if (type < 4 && (lastTypes & (1 << type)) != 0)
			{
				type = 4;
			}
			pillarType[i] = type;
			pillarW[i] = type == 4 ? 84 : 58 + rnd.nextInt(3) * 4;
			int low = 140 + rnd.nextInt(40) + speed * 6;
			int top = GROUND - low - (type == 4 ? 0 : 22);
			if (top < 132) top = 132;
			pillarTop[i] = top;
			lastTypes = (lastTypes | (1 << type)) & 0x1F;
		}

		private void action()
		{
			if (state == 0)
			{
				state = 1;
				resetGame();
				startMusic();
			}
			else if (state == 2)
			{
				state = 1;
				resetGame();
			}
			else if (onGround)
			{
				beanVy = -9.4f;
				onGround = false;
			}
		}

		private int gapFor(int type)
		{
			// Gap shrinks slightly as the speed rises.
			return 76 - (speed - 2) * 8 + (type == 4 ? 14 : 0);
		}

		private void tick()
		{
			frame++;
			int keys = getKeyStates();
			boolean pressed = (keys & (GameCanvas.FIRE_PRESSED | GameCanvas.UP_PRESSED)) != 0;
			if (pressed && !jumpLatch)
			{
				action();
			}
			jumpLatch = pressed;

			if (state != 1) return;

			if (frame % 420 == 0 && speed < 5) speed++;
			scroll += speed;

			beanVy += 0.55f;
			beanY += beanVy;
			if (beanY >= GROUND)
			{
				beanY = GROUND;
				beanVy = 0;
				onGround = true;
			}

			int beanLeft = 36;
			int beanRight = 36 + 20;
			int beanTop = (int)beanY - 22;
			int beanBottom = (int)beanY;

			for (int i = 0; i < PILLARS; i++)
			{
				pillarX[i] -= speed;
				if (pillarX[i] + pillarW[i] < 0)
				{
					pillarX[i] += PILLARS * SPACING;
					spawn(i);
					scored[i] = false;
				}

				int x0 = pillarX[i];
				int x1 = pillarX[i] + pillarW[i];
				if (x1 > beanLeft && x0 < beanRight && pillarType[i] != 4)
				{
					int gapTop = pillarTop[i];
					int gapBottom = gapTop + gapFor(pillarType[i]);
					if (gapBottom > GROUND - 24) gapBottom = GROUND - 24;
					if (beanTop < gapTop || beanBottom > gapBottom)
					{
						state = 2;
						if (score > best) best = score;
					}
				}

				if (!scored[i] && x1 < beanLeft)
				{
					scored[i] = true;
					score += 1 + (speed - 2);
					if (score > best) best = score;
				}
			}
		}

		// ---------------------------------------------------------------- music

		private void startMusic()
		{
			if (music != null) return;
			try
			{
				music = Manager.createPlayer(getClass().getResourceAsStream("/music.mid"), "audio/midi");
				music.setLoopCount(-1);
				music.start();
			}
			catch (Throwable t)
			{
				music = null;
			}
		}

		private void stopMusic()
		{
			if (music == null) return;
			try { music.stop(); music.deallocate(); } catch (Throwable t) { }
			music = null;
		}

		// ---------------------------------------------------------------- draw

		private void paintFrame()
		{
			Graphics g = getGraphics();
			if (state == 0) drawTitle(g);
			else
			{
				drawWorld(g);
				if (state == 2) drawGameOver(g);
			}
			flushGraphics();
		}

		private void drawSky(Graphics g)
		{
			int top = 0x141233;
			int bottom = 0x4a2a6b;
			for (int y = 0; y < GROUND; y += 4)
			{
				int t = y * 255 / GROUND;
				int r = ((top >> 16 & 0xFF) * (255 - t) + (bottom >> 16 & 0xFF) * t) / 255;
				int gg = ((top >> 8 & 0xFF) * (255 - t) + (bottom >> 8 & 0xFF) * t) / 255;
				int b = ((top & 0xFF) * (255 - t) + (bottom & 0xFF) * t) / 255;
				g.setColor(r, gg, b);
				g.fillRect(0, y, W, 4);
			}
			g.setColor(0xFFE9A8);
			for (int i = 0; i < 26; i++)
			{
				if ((frame / 7 + i) % 7 == 0) continue;
				int sx = (i * 53 + 17) % W;
				int sy = (i * 37 + 9) % 150;
				g.fillRect(sx, sy, 2, 2);
			}
			g.setColor(0xFFF3C4);
			g.fillArc(164, 36, 42, 42, 0, 360);
			g.setColor(0x24194c);
			g.fillArc(174, 30, 38, 38, 0, 360);

			g.setColor(0x32245e);
			for (int x = -40; x < W + 40; x += 80)
			{
				int ox = ((x - (scroll / 4) % 80) % (W + 80) + (W + 80)) % (W + 80) - 40;
				g.fillArc(ox, 196, 120, 120, 0, 180);
			}
			g.setColor(0x271d4f);
			for (int x = -60; x < W + 60; x += 70)
			{
				int ox = ((x - (scroll / 2) % 70) % (W + 70) + (W + 70)) % (W + 70) - 60;
				g.fillArc(ox, 228, 100, 100, 0, 180);
			}
		}

		private void drawGround(Graphics g)
		{
			g.setColor(0x2f7a4a);
			g.fillRect(0, GROUND, W, 3);
			g.setColor(0x255f3c);
			g.fillRect(0, GROUND + 3, W, H - GROUND - 3);
			g.setColor(0x1c4a30);
			for (int x = -(scroll % 16); x < W; x += 16)
			{
				g.fillRect(x, GROUND + 9, 8, 2);
				g.fillRect(x + 4, GROUND + 22, 10, 2);
			}
		}

		private void drawWorld(Graphics g)
		{
			drawSky(g);
			for (int i = 0; i < PILLARS; i++)
			{
				int x = pillarX[i];
				int w = pillarW[i];
				if (x > W + 4 || x + w < -4) continue;
				if (pillarType[i] == 4)
				{
					drawCloud(g, x, GROUND - 26, w);
				}
				else
				{
					int top = pillarTop[i];
					int bottomTop = top + gapFor(pillarType[i]);
					if (bottomTop > GROUND) bottomTop = GROUND;
					drawPillar(g, x, 0, w, top, pillarType[i]);
					drawPillar(g, x, bottomTop, w, GROUND - bottomTop, pillarType[i]);
				}
			}
			drawGround(g);
			drawBean(g, 36, (int)beanY);

			g.setColor(0x141233);
			g.fillRect(0, 0, W, 30);
			g.setColor(0x3d3272);
			g.fillRect(0, 30, W, 2);
			g.setColor(0xFFD866);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_BOLD, Font.SIZE_LARGE));
			g.drawString("" + score, 10, 2, Graphics.TOP | Graphics.LEFT);
			g.setColor(0xFFF4DC);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_PLAIN, Font.SIZE_SMALL));
			g.drawString("BEST " + best, 92, 10, Graphics.TOP | Graphics.LEFT);
			g.drawString("SPD " + speed, 184, 10, Graphics.TOP | Graphics.LEFT);
		}

		private final int[] PILLAR_BASE = { 0x8a4bd8, 0x3b9ee0, 0xe0665a, 0x4bbf8f };

		private void drawPillar(Graphics g, int x, int y, int w, int h, int type)
		{
			if (h <= 0 || w <= 0) return;
			int base = PILLAR_BASE[type & 3];
			int dark = scale(base, 0.62);
			int light = scale(base, 1.35);
			g.setColor(dark);
			g.fillRect(x, y, w, h);
			g.setColor(base);
			g.fillRect(x + 3, y, w - 6, h);
			g.setColor(light);
			g.fillRect(x + 5, y, 6, h);
			g.setColor(dark);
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

		private void drawCloud(Graphics g, int x, int y, int w)
		{
			g.setColor(0x9f8be0);
			g.fillRoundRect(x, y + 6, w, 16, 8, 8);
			g.setColor(0xe8ddff);
			g.fillArc(x + 4, y - 2, 24, 20, 0, 360);
			g.fillArc(x + w / 2 - 14, y - 10, 28, 26, 0, 360);
			g.fillArc(x + w - 28, y - 2, 24, 20, 0, 360);
			g.fillRect(x + 8, y + 4, w - 16, 12);
		}

		private void drawBean(Graphics g, int x, int y)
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
			g.fillArc(x + 8, y - 17, 8, 8, 0, 360);
			g.fillArc(x + 14, y - 17, 8, 8, 0, 360);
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

		private void drawTitle(Graphics g)
		{
			drawSky(g);
			drawGround(g);
			drawBean(g, 108, GROUND - ((frame / 24) % 2));

			g.setColor(0x141233);
			g.fillRoundRect(24, 38, 192, 98, 18, 18);
			g.setColor(0xFFD866);
			g.drawRoundRect(24, 38, 192, 98, 18, 18);
			g.drawRoundRect(27, 41, 186, 92, 16, 16);
			g.setColor(0xFFF4DC);
			g.setFont(Font.getFont(Font.FACE_MONOSPACE, Font.STYLE_BOLD, Font.SIZE_LARGE));
			g.drawString("MAGIC", 62, 48, Graphics.TOP | Graphics.LEFT);
			g.drawString("BEAN", 70, 72, Graphics.TOP | Graphics.LEFT);
			g.setColor(0xFFD866);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_BOLD, Font.SIZE_SMALL));
			g.drawString("SAGA", 170, 118, Graphics.TOP | Graphics.LEFT);

			g.setColor(0x141233);
			g.fillRoundRect(34, 168, 172, 36, 10, 10);
			g.setColor(0xFFF4DC);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_BOLD, Font.SIZE_SMALL));
			g.drawString("PRESS OK TO START", 56, 174, Graphics.TOP | Graphics.LEFT);
			g.setColor(0xB8A8E8);
			g.drawString("JUMP  OK / UP", 76, 189, Graphics.TOP | Graphics.LEFT);

			g.setColor(0xFFD866);
			if ((frame / 25) % 2 == 0)
			{
				g.drawString("DEMO FOR EASYJ2ME", 56, 220, Graphics.TOP | Graphics.LEFT);
			}
		}

		private void drawGameOver(Graphics g)
		{
			g.setColor(0x141233);
			g.fillRoundRect(28, 86, 184, 140, 16, 16);
			g.setColor(0xFFD866);
			g.drawRoundRect(28, 86, 184, 140, 16, 16);
			g.setColor(0xFFF4DC);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_BOLD, Font.SIZE_LARGE));
			g.drawString("GAME OVER", 58, 98, Graphics.TOP | Graphics.LEFT);
			g.setColor(0xFFD866);
			g.setFont(Font.getFont(Font.FACE_MONOSPACE, Font.STYLE_BOLD, Font.SIZE_LARGE));
			g.drawString("SCORE " + score, 62, 132, Graphics.TOP | Graphics.LEFT);
			g.setColor(0xFFF4DC);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_PLAIN, Font.SIZE_SMALL));
			g.drawString("BEST " + best, 90, 160, Graphics.TOP | Graphics.LEFT);
			g.setColor(0xFFD866);
			g.setFont(Font.getFont(Font.FACE_PROPORTIONAL, Font.STYLE_BOLD, Font.SIZE_SMALL));
			g.drawString("OK  RETRY    SOFT1  TITLE", 46, 194, Graphics.TOP | Graphics.LEFT);
		}

		private int scale(int c, double f)
		{
			int r = Math.min(255, (int)((c >> 16 & 0xFF) * f));
			int gg = Math.min(255, (int)((c >> 8 & 0xFF) * f));
			int b = Math.min(255, (int)((c & 0xFF) * f));
			return (r << 16) | (gg << 8) | b;
		}
	}
}
