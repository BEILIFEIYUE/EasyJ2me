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
		try
		{
			System.setProperty("java.awt.headless", "true");
		}
		catch (Exception e) { }

		try
		{
			// v1.5.7: "rw" (was "rws").  The synced mode forced two O_SYNC disk
			// flushes per frame, which made every game unplayable on the handheld.
			// Both processes share the OS page cache, so the native side still
			// sees the new frame as soon as frame.seq is bumped.
			frameFile = new RandomAccessFile(new File(dataDir, "frame.raw"), "rw");
			int frameBytes = lcdWidth * lcdHeight * 2;
			frameFile.setLength(frameBytes);
			frameFile.seek(0);
			frameFile.write(new byte[frameBytes]);
			seqFile = new RandomAccessFile(new File(dataDir, "frame.seq"), "rw");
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
		if (PROF) startProfiler();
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
			if (target.isDirectory())
			{
				System.setProperty("user.dir", target.getAbsolutePath());
			}
			// v1.5.13: RecordStore data needs a WRITABLE directory.  On the handheld
			// /home/EasyJ2me (the WORK folder) exists but the app cannot create files
			// in it: Files.createDirectories() returned normally (the folder existed)
			// while File.createNewFile() failed with "No such file or directory".
			// Probe it and fall back to <save_dir>/j2me-data.
			String base = null;
			try
			{
				File probe = new File(target, "rms");
				probe.mkdirs();
				File test = new File(probe, ".easyj2me-write-test");
				boolean ok = test.createNewFile();
				if (ok) ok = test.delete();
				if (ok && probe.isDirectory()) base = target.getAbsolutePath();
				System.out.println("EASYJ2ME rms probe: " + probe.getAbsolutePath() + " ok=" + ok
						+ " canWrite=" + probe.canWrite());
			}
			catch (Throwable t)
			{
				System.out.println("EASYJ2ME rms probe failed: " + t);
			}
			if (base == null)
			{
				File fb = new File(dataDir.getAbsoluteFile().getParentFile(), "j2me-data");
				fb.mkdirs();
				base = fb.getAbsolutePath();
				System.out.println("EASYJ2ME RMS dir fallback: " + base);
			}
			String dp = base;
			if (!dp.endsWith(File.separator)) dp += File.separator;
			Mobile.getPlatform().dataPath = dp;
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

	/** Set EASYJ2ME_PROFILE=1 to print hostLoop timing summaries to host.log. */
	private static final boolean PROF = System.getenv("EASYJ2ME_PROFILE") != null;

	// ---- PROF only: statistical sampler (EASYJ2ME_PROFILE=1) -------------------
	private static volatile boolean profRun = false;
	private static final java.util.HashMap<String, Integer> profHits = new java.util.HashMap<String, Integer>();

	private static void startProfiler()
	{
		profRun = true;
		Thread pt = new Thread(new Runnable()
		{
			public void run()
			{
				while (profRun)
				{
					try
					{
						java.util.Map<Thread, StackTraceElement[]> all = Thread.getAllStackTraces();
						java.util.HashMap<String, Integer> local = new java.util.HashMap<String, Integer>();
						for (java.util.Map.Entry<Thread, StackTraceElement[]> e : all.entrySet())
						{
							Thread th = e.getKey();
							if (th == Thread.currentThread()) continue;
							String nm = th.getName();
							if ("easyj2me-host".equals(nm) || "Signal Dispatcher".equals(nm)
									|| "Finalizer".equals(nm) || "Reference Handler".equals(nm)
									|| "Java2D Disposer".equals(nm)) continue;
							StackTraceElement[] st = e.getValue();
							if (st.length == 0) continue;
							StackTraceElement f = st[0];
							String key = nm + " | " + f.getClassName() + "." + f.getMethodName() + ":" + f.getLineNumber();
							Integer old = local.get(key);
							local.put(key, old == null ? 1 : old + 1);
						}
						synchronized (profHits)
						{
							for (java.util.Map.Entry<String, Integer> e : local.entrySet())
							{
								Integer old = profHits.get(e.getKey());
								profHits.put(e.getKey(), old == null ? e.getValue() : old + e.getValue());
							}
						}
						Thread.sleep(20);
					}
					catch (Throwable t) { }
				}
			}
		}, "easyj2me-prof");
		pt.setDaemon(true);
		pt.start();
	}

	private static void profPrintHits()
	{
		java.util.List<java.util.Map.Entry<String, Integer>> list;
		synchronized (profHits)
		{
			list = new java.util.ArrayList<java.util.Map.Entry<String, Integer>>(profHits.entrySet());
			profHits.clear();
		}
		final java.util.List<java.util.Map.Entry<String, Integer>> fList = list;
		java.util.Collections.sort(list, new java.util.Comparator<java.util.Map.Entry<String, Integer>>()
		{
			public int compare(java.util.Map.Entry<String, Integer> a, java.util.Map.Entry<String, Integer> b)
			{
				return b.getValue().compareTo(a.getValue());
			}
		});
		System.out.println("EASYHOT begin samples=" + list.size());
		for (int i = 0; i < list.size() && i < 14; i++)
			System.out.println("   " + list.get(i).getValue() + "  " + list.get(i).getKey());
		System.out.println("EASYHOT end");
		System.out.flush();
	}

	private static void hostLoop()
	{
		long nextFrameNs = System.nanoTime();
		long profStart = System.nanoTime();
		long accDrain = 0, accPump = 0, accFrame = 0, accSleep = 0;
		int profIters = 0, profFrames = 0;
		while (true)
		{
			long t0 = System.nanoTime();
			try
			{
				drainInput();
				long t1 = System.nanoTime();
				PlatformPlayer.pumpAudio();
				long t2 = System.nanoTime();
				if (framePending)
				{
					framePending = false;
					writeFrame();
					profFrames++;
				}
				long t3 = System.nanoTime();
				if (PROF) { accDrain += t1 - t0; accPump += t2 - t1; accFrame += t3 - t2; }
			}
			catch (Throwable t)
			{
				// A transient file or paint error must not stop the loop.
			}
			nextFrameNs += 8000000L;	// v1.5.10: pick up repaints faster (was 16.7 ms)
			long sleep = nextFrameNs - System.nanoTime();
			long ts0 = System.nanoTime();
			if (sleep > 0)
			{
				try { Thread.sleep(sleep / 1000000L, (int)(sleep % 1000000L)); }
				catch (InterruptedException e) { }
			}
			else
			{
				nextFrameNs = System.nanoTime();
			}
			if (PROF)
			{
				accSleep += System.nanoTime() - ts0;
				profIters++;
				if (System.nanoTime() - profStart >= 2000000000L)
				{
					System.out.println("EASYPROF iters=" + profIters + " frames=" + profFrames
						+ " drain=" + (accDrain / 1000000L) + "ms pump=" + (accPump / 1000000L)
						+ "ms writeFrame=" + (accFrame / 1000000L) + "ms sleep=" + (accSleep / 1000000L) + "ms");
					System.out.flush();
					profPrintHits();
					profStart = System.nanoTime();
					accDrain = accPump = accFrame = accSleep = 0;
					profIters = 0;
					profFrames = 0;
				}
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
				try
				{
					javax.microedition.lcdui.Displayable cur = Mobile.getDisplay().getCurrent();
					System.out.println("EASYKEY " + (press ? "+" : "-") + " " + key + " -> " + (cur == null ? "null" : cur.getClass().getName()));
				}
				catch (Throwable t2) { }
			}
			catch (Throwable t)
			{
				System.out.println("input error: " + t);
				t.printStackTrace();
			}
		}
	}

	private static int[] framePixels = null;
	private static byte[] frameBytes565 = null;

	private static void writeFrame()
	{
		try
		{
			java.awt.image.BufferedImage image = Mobile.getPlatform().getCanvasRaster();
			int w = image.getWidth();
			int h = image.getHeight();
			if (w <= 0 || h <= 0 || w > 800 || h > 800) return;
			// v1.5.7: reuse the conversion buffers (previously a fresh int[w*h]
			// and byte[w*h*2] were allocated every frame -> constant GC work on
			// the handheld).
			// v1.5.10: the LCD image is TYPE_INT_ARGB, so read its int[] raster
			// directly instead of copying it through getRGB() every frame.
			if (frameBytes565 == null || frameBytes565.length != w * h * 2) frameBytes565 = new byte[w * h * 2];
			int[] line = null;
			try
			{
				if (image.getType() == java.awt.image.BufferedImage.TYPE_INT_ARGB)
				{
					java.awt.image.DataBuffer db = image.getRaster().getDataBuffer();
					if (db instanceof java.awt.image.DataBufferInt && image.getRaster().getSampleModelTranslateX() == 0
							&& image.getRaster().getSampleModelTranslateY() == 0)
					{
						int[] data = ((java.awt.image.DataBufferInt) db).getData();
						int scan = image.getRaster().getSampleModel().getWidth();
						if (scan == w && data.length >= w * h) line = data;
					}
				}
			}
			catch (Throwable t2) { line = null; }
			if (line == null)
			{
				if (framePixels == null || framePixels.length != w * h) framePixels = new int[w * h];
				line = framePixels;
				image.getRGB(0, 0, w, h, line, 0, w);
			}
			byte[] rows = frameBytes565;
			int o = 0;
			for (int i = 0; i < w * h; i++)
			{
				int pixel = line[i];
				int r = (pixel >> 16) & 0xFF;
				int g = (pixel >> 8) & 0xFF;
				int b = pixel & 0xFF;
				int rgb565 = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
				rows[o++] = (byte)(rgb565 & 0xFF);
				rows[o++] = (byte)((rgb565 >> 8) & 0xFF);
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
