package org.recompile.freej2me;

import org.recompile.mobile.MIDletLoader;
import org.recompile.mobile.Mobile;
import org.recompile.mobile.MobilePlatform;
import org.recompile.mobile.PlatformPlayer;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.Charset;
import java.util.Iterator;
import java.util.Map;
import java.util.jar.JarFile;
import java.util.jar.Manifest;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * EasyJ2me Java host.
 *
 * The native front end starts this class with no arguments in a session
 * directory that holds start.txt:
 *   PATH<TAB><absolute JAR path>
 *   WORK<TAB><directory the MIDlet sees as its working directory>
 *   WIDTH<TAB><lcd width>      (optional, default 240)
 *   HEIGHT<TAB><lcd height>    (optional, default 320)
 *
 * Output written here and read by the front end:
 *   frame.raw   240x320 little-endian RGB565 canvas, refreshed ~60 Hz
 *   frame.seq   one byte, incremented after each complete frame
 *   frame.size  "W H" of the MIDlet's real LCD
 *   audio.pcm   signed 16-bit little-endian stereo PCM at 22050 Hz
 *   input.bin   commands appended by the front end.  Each command is one
 *               whitespace separated line: "K + <keycode>", "K - <keycode>"
 *               or "P" (pump audio).  The host remembers the read offset, so
 *               it never truncates or races with the writer; the front end
 *               deletes consumed prefixes when the file grows.
 *
 * The first stdout line is the status object: {"ok":true,...} once the MIDlet
 * has launched, or {"ok":false,"error":"..."} when it cannot run.
 */
public class EasyJ2meHost
{
	private static final int CANVAS_WIDTH = 240;
	private static final int CANVAS_HEIGHT = 320;

	private static volatile int lcdWidth = CANVAS_WIDTH;
	private static volatile int lcdHeight = CANVAS_HEIGHT;

	private static File dataDir;
	private static final Object frameLock = new Object();
	private static RandomAccessFile frameFile;
	private static RandomAccessFile seqFile;
	private static RandomAccessFile audioFile;
	private static RandomAccessFile inputFile;
	private static int sequence = 0;
	private static volatile boolean framePending = false;
	private static volatile boolean sizePending = true;
	private static long lastSizeWrite = 0;

	private static long inputOffset = 0;
	private static final byte[] inputChunk = new byte[8192];
	private static final byte[] inputRest = new byte[8192];
	private static int inputRestLen = 0;

	private static volatile boolean statusSent = false;

	private static String readText(File file) throws IOException
	{
		FileInputStream stream = new FileInputStream(file);
		try
		{
			byte[] bytes = new byte[(int)Math.min(file.length(), 65536)];
			int n = 0;
			int r;
			while (n < bytes.length && (r = stream.read(bytes, n, bytes.length - n)) > 0) n += r;
			return new String(bytes, 0, n, "UTF-8");
		}
		finally
		{
			stream.close();
		}
	}

	public static void main(String[] args)
	{
		dataDir = new File(".");
		String jar = null;
		String workDir = null;
		int width = CANVAS_WIDTH;
		int height = CANVAS_HEIGHT;
		boolean autoSize = false;
		try
		{
			String text = readText(new File(dataDir, "start.txt"));
			for (String rawLine : text.split("\n"))
			{
				String line = rawLine;
				while (line.endsWith("\r")) line = line.substring(0, line.length() - 1);
				while (line.startsWith("\uFEFF")) line = line.substring(1);
				if (line.trim().length() == 0) continue;
				int tab = line.indexOf('\t');
				if (tab <= 0) continue;
				String tag = line.substring(0, tab).trim();
				String rest = line.substring(tab + 1);
				if (tag.equals("PATH")) jar = stripTrailingCr(rest);
				else if (tag.equals("WORK")) workDir = stripTrailingCr(rest);
				else if (tag.equals("WIDTH")) width = parseInt(stripTrailingCr(rest), CANVAS_WIDTH);
				else if (tag.equals("HEIGHT")) height = parseInt(stripTrailingCr(rest), CANVAS_HEIGHT);
				else if (tag.equals("AUTO")) autoSize = parseInt(stripTrailingCr(rest), 0) == 1;
			}
		}
		catch (Throwable t)
		{
			emitStatus(false, "start.txt could not be read: " + t);
			return;
		}
		lcdWidth = width;
		lcdHeight = height;
		if (jar == null || jar.length() == 0)
		{
			emitStatus(false, "No PATH in start.txt");
			return;
		}
		File jarFile = new File(jar);
		if (!jarFile.isFile())
		{
			emitStatus(false, "JAR not found: " + jar);
			return;
		}
		if (autoSize)
		{
			// "屏幕尺寸 = AUTO": let the JAR's own hints replace the 240x320 default.
			int[] detected = detectScreenSize(jarFile);
			if (detected != null)
			{
				width = detected[0];
				height = detected[1];
				lcdWidth = width;
				lcdHeight = height;
				System.out.println("EASYJ2ME screen auto-detected: " + width + "x" + height);
			}
		}
		try
		{
			System.setProperty("java.awt.headless", "true");
		}
		catch (Exception e) { }

		try
		{
			// "rws" flushes every write to disk so the native side never sees a
			// stale frame.
			frameFile = new RandomAccessFile(new File(dataDir, "frame.raw"), "rws");
			int frameBytes = lcdWidth * lcdHeight * 2;
			frameFile.setLength(frameBytes);
			frameFile.seek(0);
			frameFile.write(new byte[frameBytes]);
			seqFile = new RandomAccessFile(new File(dataDir, "frame.seq"), "rws");
			seqFile.setLength(1);
			seqFile.seek(0);
			seqFile.write(0);
			audioFile = new RandomAccessFile(new File(dataDir, "audio.pcm"), "rw");
			audioFile.setLength(0);
			inputFile = new RandomAccessFile(new File(dataDir, "input.bin"), "rw");
			inputFile.setLength(0);
		}
		catch (IOException e)
		{
			emitStatus(false, "Session files could not be created: " + e.getMessage());
			return;
		}

		PlatformPlayer.setAudioSink(new PlatformPlayer.AudioSink()
		{
			public void write(short[] pcm, int frames)
			{
				if (frames <= 0) return;
				byte[] bytes = new byte[frames * 4];
				for (int i = 0; i < frames * 2; i++)
				{
					bytes[i * 2] = (byte)(pcm[i] & 0xFF);
					bytes[i * 2 + 1] = (byte)((pcm[i] >> 8) & 0xFF);
				}
				synchronized (audioFile)
				{
					try
					{
						audioFile.seek(audioFile.length());
						audioFile.write(bytes);
					}
					catch (IOException e) { }
				}
			}
		});

		Mobile.setPlatform(new MobilePlatform(lcdWidth, lcdHeight));
		Mobile.sound = true;

		Mobile.getPlatform().setPainter(new Runnable()
		{
			public void run()
			{
				framePending = true;
			}
		});

		Thread loop = new Thread(new Runnable()
		{
			public void run() { hostLoop(); }
		}, "easyj2me-host");
		loop.setPriority(Thread.MAX_PRIORITY);
		loop.setDaemon(true);
		loop.start();

		java.net.URL url;
		try
		{
			// The URL must be encoded: an unescaped space makes URLClassLoader
			// treat the JAR as an ordinary directory and nothing loads.
			url = jarFile.getAbsoluteFile().toURI().toURL();
		}
		catch (Exception e)
		{
			emitStatus(false, "Invalid JAR path");
			return;
		}

		if (!Mobile.getPlatform().loadJar(url.toString()))
		{
			emitStatus(false, "The JAR could not be opened");
			return;
		}

		final MIDletLoader loader = Mobile.getPlatform().loader;
		if (loader.name == null || loader.getClassName() == null)
		{
			emitStatus(false, "MANIFEST.MF has no MIDlet-1 entry");
			return;
		}

		// Relative file access inside the MIDlet resolves in the player's J2ME folder.
		if (workDir != null && workDir.length() > 0)
		{
			File target = new File(workDir);
			if (target.isDirectory()) System.setProperty("user.dir", target.getAbsolutePath());
		}

		Thread midlet = new Thread(null, new Runnable()
		{
			public void run()
			{
				try
				{
					Mobile.getPlatform().runJar();
					String failure = loader.getFailure();
					if (failure != null) emitStatus(false, failure);
					else emitStatus(true, null);
				}
				catch (Throwable t)
				{
					emitStatus(false, "The MIDlet crashed: " + t);
					t.printStackTrace();
				}
			}
		}, "easyj2me-midlet", 8L * 1024 * 1024);
		midlet.setDaemon(true);
		midlet.start();

		while (true)
		{
			try { Thread.sleep(3600000L); }
			catch (InterruptedException e) { }
		}
	}

	private static String stripTrailingCr(String s)
	{
		while (s.endsWith("\r")) s = s.substring(0, s.length() - 1);
		return s;
	}

	private static void hostLoop()
	{
		long nextFrameNs = System.nanoTime();
		while (true)
		{
			try
			{
				drainInput();
				PlatformPlayer.pumpAudio();
				if (framePending)
				{
					framePending = false;
					writeFrame();
				}
			}
			catch (Throwable t)
			{
				// A transient file or paint error must not stop the loop.
			}
			nextFrameNs += 16666667L;
			long sleep = nextFrameNs - System.nanoTime();
			if (sleep > 0)
			{
				try { Thread.sleep(sleep / 1000000L, (int)(sleep % 1000000L)); }
				catch (InterruptedException e) { }
			}
			else
			{
				nextFrameNs = System.nanoTime();
			}
		}
	}

	/** Reads only bytes newly appended to input.bin (no truncation, no races). */
	private static void drainInput()
	{
		long length;
		try { length = inputFile.length(); }
		catch (IOException e) { return; }
		if (length <= inputOffset) return;
		synchronized (inputFile)
		{
			long avail = length - inputOffset;
			int want = (int)Math.min((long)inputChunk.length, avail);
			try
			{
				inputFile.seek(inputOffset);
				inputFile.readFully(inputChunk, 0, want);
			}
			catch (IOException e) { return; }
			inputOffset += want;

			int pos = 0;
			while (pos < want)
			{
				byte b = inputChunk[pos++];
				if (b == '\n')
				{
					if (inputRestLen > 0)
					{
						execute(new String(inputRest, 0, inputRestLen, Charset.forName("US-ASCII")).trim());
						inputRestLen = 0;
					}
				}
				else if (inputRestLen < inputRest.length)
				{
					inputRest[inputRestLen++] = b;
				}
			}
		}
	}

	private static void execute(String line)
	{
		if (line.length() == 0) return;
		if (line.equals("P"))
		{
			PlatformPlayer.pumpAudio();
			return;
		}
		String[] parts = line.split("\\s+");
		if (parts.length >= 3 && parts[0].equals("K"))
		{
			int key;
			try { key = Integer.parseInt(parts[2]); }
			catch (Exception e) { return; }
			boolean press = parts[1].equals("+");
			try
			{
				MobilePlatform platform = Mobile.getPlatform();
				if (platform == null || Mobile.getDisplay() == null || Mobile.getDisplay().getCurrent() == null) return;
				if (press) platform.keyPressed(key);
				else platform.keyReleased(key);
			}
			catch (Throwable t)
			{
				System.out.println("input error: " + t);
				t.printStackTrace();
			}
		}
	}

	private static void writeFrame()
	{
		try
		{
			java.awt.image.BufferedImage image = Mobile.getPlatform().getCanvasRaster();
			int w = image.getWidth();
			int h = image.getHeight();
			if (w <= 0 || h <= 0 || w > 800 || h > 800) return;
			int[] line = new int[w];
			// The frame is w*h RGB565 with stride w: the emulated phone screen can
			// be 320x240, 176x220, ... as well as the 240x320 default.
			byte[] rows = new byte[w * h * 2];
			for (int y = 0; y < h; y++)
			{
				image.getRGB(0, y, w, 1, line, 0, w);
				int o = y * w * 2;
				for (int x = 0; x < w; x++)
				{
					int pixel = line[x];
					int r = (pixel >> 16) & 0xFF;
					int g = (pixel >> 8) & 0xFF;
					int b = pixel & 0xFF;
					int rgb565 = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
					rows[o++] = (byte)(rgb565 & 0xFF);
					rows[o++] = (byte)((rgb565 >> 8) & 0xFF);
				}
			}
			// Publish the size BEFORE bumping frame.seq so the native side always
			// reads the frame with the same dimensions the Java side just wrote.
			long now = System.currentTimeMillis();
			if (sizePending || now - lastSizeWrite >= 200)
			{
				sizePending = false;
				lastSizeWrite = now;
				RandomAccessFile size = new RandomAccessFile(new File(dataDir, "frame.size"), "rw");
				size.setLength(0);
				size.write(("" + w + " " + h).getBytes(Charset.forName("US-ASCII")));
				size.close();
			}
			synchronized (frameLock)
			{
				frameFile.seek(0);
				frameFile.write(rows);
				sequence = (sequence + 1) & 0xFF;
				seqFile.seek(0);
				seqFile.write(sequence);
			}
		}
		catch (Throwable t) { }
	}

	private static int parseInt(String text, int fallback)
	{
		try { return Integer.parseInt(text.trim()); }
		catch (Exception e) { return fallback; }
	}

	private static final Pattern SCREEN_SIZE_PATTERN =
		Pattern.compile("(\\d{2,3})\\s*[xX\\u00d7*,\\s]\\s*(\\d{2,3})");

	/** Pulls a plausible "320x240" / "320,240" / "320 240" out of text. */
	private static int[] parseScreenSize(String text)
	{
		if (text == null) return null;
		Matcher m = SCREEN_SIZE_PATTERN.matcher(text);
		while (m.find())
		{
			int w = Integer.parseInt(m.group(1));
			int h = Integer.parseInt(m.group(2));
			if (w >= 96 && w <= 800 && h >= 96 && h <= 800) return new int[]{w, h};
		}
		return null;
	}

	/**
	 * Best-effort screen size detection for a J2ME JAR.  MIDP has no standard
	 * "preferred resolution" query, so this reads the hints games sometimes
	 * carry: the file name, manifest attributes whose name mentions screen /
	 * display / resolution / lcd (e.g. Nokia-MIDlet-Original-Display-Size), and
	 * a sibling .jad with the same base name.  Returns null when nothing hints.
	 */
	private static int[] detectScreenSize(File jarFile)
	{
		int[] r = parseScreenSize(jarFile.getName());
		if (r != null) return r;
		try
		{
			JarFile jar = new JarFile(jarFile);
			try
			{
				Manifest mf = jar.getManifest();
				if (mf != null)
				{
					Iterator<?> it = mf.getMainAttributes().entrySet().iterator();
					while (it.hasNext())
					{
						Map.Entry<?, ?> e = (Map.Entry<?, ?>) it.next();
						String key = String.valueOf(e.getKey()).toLowerCase();
						if (key.indexOf("screen") < 0 && key.indexOf("display") < 0 &&
						    key.indexOf("resolution") < 0 && key.indexOf("lcd") < 0) continue;
						r = parseScreenSize(String.valueOf(e.getValue()));
						if (r != null) return r;
					}
				}
			}
			finally { jar.close(); }
		}
		catch (Throwable t) { }
		try
		{
			String name = jarFile.getName();
			int dot = name.lastIndexOf('.');
			File jad = new File(jarFile.getParentFile(), (dot > 0 ? name.substring(0, dot) : name) + ".jad");
			if (jad.isFile())
			{
				String text = new String(java.nio.file.Files.readAllBytes(jad.toPath()), "UTF-8");
				for (String line : text.split("\\r?\\n"))
				{
					int c = line.indexOf(':');
					if (c <= 0) continue;
					String key = line.substring(0, c).toLowerCase();
					if (key.indexOf("screen") < 0 && key.indexOf("display") < 0 &&
					    key.indexOf("resolution") < 0 && key.indexOf("lcd") < 0) continue;
					r = parseScreenSize(line.substring(c + 1));
					if (r != null) return r;
				}
			}
		}
		catch (Throwable t) { }
		return null;
	}

	private static synchronized void emitStatus(boolean ok, String error)
	{
		if (statusSent) return;
		statusSent = true;
		StringBuilder sb = new StringBuilder(160);
		sb.append("EASYJ2ME {\"ok\":").append(ok ? "true" : "false");
		sb.append(",\"width\":").append(lcdWidth).append(",\"height\":").append(lcdHeight);
		MIDletLoader loader = Mobile.getPlatform() == null ? null : Mobile.getPlatform().loader;
		String name = loader == null || loader.name == null ? "" : loader.name;
		String cls = loader == null || loader.getClassName() == null ? "" : loader.getClassName();
		sb.append(",\"name\":").append(json(name)).append(",\"class\":").append(json(cls));
		if (error != null) sb.append(",\"error\":").append(json(error));
		sb.append("}");
		System.out.println(sb.toString());
		System.out.flush();
	}

	private static String json(String value)
	{
		StringBuilder sb = new StringBuilder(value.length() + 2);
		sb.append('"');
		for (int i = 0; i < value.length(); i++)
		{
			char c = value.charAt(i);
			if (c == '"') sb.append("\\\"");
			else if (c == '\\') sb.append("\\\\");
			else if (c == '\n') sb.append("\\n");
			else if (c == '\r') sb.append("\\r");
			else if (c < 0x20 || c > 0x7E) sb.append(String.format("\\u%04x", (int)c));
			else sb.append(c);
		}
		sb.append('"');
		return sb.toString();
	}
}
