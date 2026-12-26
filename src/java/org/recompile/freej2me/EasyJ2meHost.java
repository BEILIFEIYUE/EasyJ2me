package org.recompile.freej2me;

import org.recompile.mobile.MIDletLoader;
import org.recompile.mobile.PlatformImage;
import org.recompile.mobile.Mobile;
import org.recompile.mobile.MobilePlatform;
import org.recompile.mobile.PlatformPlayer;
import org.recompile.mobile.VirtualClock;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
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
 *   SPEED<TAB><1..4>           (optional, default 1: virtual game clock)
 *   HD<TAB><1..4>              (optional, default 1: supersampling factor)
 *
 * Output written here and read by the front end:
 *   frame.raw   little-endian RGB565 canvas, refreshed ~60 Hz; its size is
 *               the MIDlet's LCD times the HD factor
 *   frame.seq   one byte, incremented after each complete frame
 *   frame.size  "W H" of the frame just written
 *   audio.pcm   signed 16-bit little-endian stereo PCM at 22050 Hz
 *   input.bin   commands appended by the front end.  Each command is one
 *               whitespace separated line: "K + <keycode>", "K - <keycode>",
 *               "S <1..4>" (virtual game clock speed) or "P" (pump audio).
 *               The host remembers the read offset, so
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
	/* Largest supersampled frame edge the front end reads. */
	private static final int MAX_FRAME_DIM = 2048;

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
		String gameDataDir = null;
		int width = CANVAS_WIDTH;
		int height = CANVAS_HEIGHT;
		int speed = 1;
		int hd = 1;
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
				else if (tag.equals("DATA")) gameDataDir = stripTrailingCr(rest);
				else if (tag.equals("WIDTH")) width = parseInt(stripTrailingCr(rest), CANVAS_WIDTH);
				else if (tag.equals("HEIGHT")) height = parseInt(stripTrailingCr(rest), CANVAS_HEIGHT);
				else if (tag.equals("SPEED")) speed = parseInt(stripTrailingCr(rest), 1);
				else if (tag.equals("HD")) hd = parseInt(stripTrailingCr(rest), 1);
			}
		}
		catch (Throwable t)
		{
			emitStatus(false, "start.txt could not be read: " + t);
			return;
		}
		lcdWidth = width;
		lcdHeight = height;
		VirtualClock.setSpeed(speed);
		/* Supersampling must not push the frame past what the front end reads,
		 * nor past a sane memory and bandwidth budget. */
		while (hd > 1 && ((long)width * hd > MAX_FRAME_DIM || (long)height * hd > MAX_FRAME_DIM
				|| (long)width * (long)height * hd * hd > 2500000L)) hd--;
		PlatformImage.renderScale = hd;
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
			int frameBytes = lcdWidth * PlatformImage.scale() * lcdHeight * PlatformImage.scale() * 2;
			frameFile.setLength(frameBytes);
			frameFile.seek(0);
			frameFile.write(new byte[frameBytes]);
			seqFile = new RandomAccessFile(new File(dataDir, "frame.seq"), "rw");
			seqFile.setLength(1);
			seqFile.seek(0);
			seqFile.write(0);
			audioFile = new RandomAccessFile(new File(dataDir, "audio.pcm"), "rw");
			audioFile.setLength(0);
			PlatformPlayer.setAudioProgressFile(new File(dataDir, "audio.pos"));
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
			if (target.isDirectory())
			{
				System.setProperty("user.dir", target.getAbsolutePath());
			}
		}
		// v0.1.2: each program's writable data (RecordStore) lives in its own folder
		// named after the JAR, inside the app's own writable data directory.  The
		// native side creates that folder and passes it as DATA in start.txt.
		File dataBase = null;
		if (gameDataDir != null && gameDataDir.length() > 0) dataBase = new File(gameDataDir);
		if (dataBase == null || !ensureWritableDir(dataBase)) {
			// v0.1.3: the per-game folder could not be created or written here; fall
			// back to the app's plain data folder so RecordStore still has a home.
			File fb = new File(dataDir.getAbsoluteFile().getParentFile(), "j2me-data");
			if (!ensureWritableDir(fb)) fb = dataDir.getAbsoluteFile();
			if (!ensureWritableDir(fb)) fb = dataDir.getAbsoluteFile();
			dataBase = fb;
		}
		new File(dataBase, "rms").mkdirs();
		String dp = dataBase.getAbsolutePath();
		if (!dp.endsWith(File.separator)) dp += File.separator;
		Mobile.getPlatform().dataPath = dp;

		// v0.1.5: pre-create the per-game RMS suite folder with java.io.File.mkdirs()
		// (which works on the handheld where Files.createDirectories() does not
		// reliably create the tree).
		try
		{
			File rmsSuite = new File(new File(dataBase, "rms"), loader.suitename);
			if (!rmsSuite.isDirectory()) rmsSuite.mkdirs();
		}
		catch (Throwable t) { }

		/* v0.3.0: remember the MIDlet's own display name and JAR icon in its
		 * installed data folder.  The native library reads these files on the
		 * next refresh so an installed game shows the name and icon that the
		 * JAR itself declares instead of its file name and the generic tile. */
		writeInstalledMetadata(loader, dataBase);

		// Carry old saves over once: before v0.1.2 the RecordStore data sat in
		// <workDir>/rms/<suite name>/.  If the new per-program folder has none of
		// that suite yet, copy it there.
		try
		{
			String suite = loader.suitename;
			if (suite != null && suite.length() > 0 && workDir != null && workDir.length() > 0)
			{
				File oldSuite = new File(new File(workDir, "rms"), suite);
				File newSuite = new File(new File(dataBase, "rms"), suite);
				if (oldSuite.isDirectory() && !newSuite.exists()) copyTree(oldSuite, newSuite);
			}
		}
		catch (Throwable t) { }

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

	/** Writes easyj2me-name.txt / easyj2me-icon into the installed game folder. */
	private static void writeInstalledMetadata(MIDletLoader loader, File dataBase)
	{
		if (loader == null || dataBase == null) return;
		try
		{
			String name = loader.name == null ? "" : loader.name.trim();
			if (name.length() > 0)
			{
				java.io.FileOutputStream out = new java.io.FileOutputStream(new File(dataBase, "easyj2me-name.txt"));
				try { out.write(name.getBytes("UTF-8")); }
				finally { out.close(); }
			}
		}
		catch (Throwable t) { }
		try
		{
			File icon = new File(dataBase, "easyj2me-icon");
			if (icon.exists()) icon.delete();
			String res = loader.icon == null ? "" : loader.icon.trim();
			if (res.length() > 0)
			{
				InputStream in = loader.getResourceAsStream(res);
				if (in != null)
				{
					java.io.ByteArrayOutputStream buf = new java.io.ByteArrayOutputStream();
					byte[] b = new byte[8192];
					int n;
					while ((n = in.read(b)) > 0) buf.write(b, 0, n);
					in.close();
					if (buf.size() > 0)
					{
						java.io.FileOutputStream out = new java.io.FileOutputStream(icon);
						try { buf.writeTo(out); }
						finally { out.close(); }
					}
				}
			}
		}
		catch (Throwable t) { }
	}

	/** v0.1.3: true when dir exists (or could be made) and a file can be written in it. */
	private static boolean ensureWritableDir(File dir)
	{
		try
		{
			if (dir == null) return false;
			if (!dir.isDirectory()) dir.mkdirs();
			if (!dir.isDirectory()) return false;
			File probe = new File(dir, ".easyj2me-write-test");
			java.io.FileOutputStream out = new java.io.FileOutputStream(probe);
			try { out.write(1); } finally { out.close(); }
			probe.delete();
			return true;
		}
		catch (Throwable t) { return false; }
	}

	private static void copyTree(File src, File dst) throws IOException
	{
		if (src.isDirectory())
		{
			dst.mkdirs();
			File[] kids = src.listFiles();
			if (kids != null)
			{
				for (int i = 0; i < kids.length; i++) copyTree(kids[i], new File(dst, kids[i].getName()));
			}
			return;
		}
		InputStream in = new FileInputStream(src);
		try
		{
			java.io.OutputStream out = new java.io.FileOutputStream(dst);
			try
			{
				byte[] buf = new byte[8192];
				int n;
				while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
			}
			finally { out.close(); }
		}
		finally { in.close(); }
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
			nextFrameNs += 4000000L;	// pick up repaints promptly (v1.5.21: 8 ms -> 4 ms)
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
		if (parts.length >= 2 && parts[0].equals("S"))
		{
			int factor;
			try { factor = Integer.parseInt(parts[1]); }
			catch (Exception e) { return; }
			VirtualClock.setSpeed(factor);
			return;
		}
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

	private static int[] framePixels = null;
	private static byte[] frameBytes565 = null;

	private static void writeFrame()
	{
		try
		{
			java.awt.image.BufferedImage image = Mobile.getPlatform().getCanvasRaster();
			int w = image.getWidth();
			int h = image.getHeight();
			if (w <= 0 || h <= 0 || w > MAX_FRAME_DIM || h > MAX_FRAME_DIM) return;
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
			int n = w * h;
			// v1.5.19: the same RGB565 result without the three temporary
			// channels: bits 23..16 -> 15..11, 15..8 -> 10..5, 7..0 -> 4..0.
			for (int i = 0; i < n; i++)
			{
				int pixel = line[i];
				int rgb565 = ((pixel >> 8) & 0xF800) | ((pixel >> 5) & 0x07E0) | ((pixel >>> 3) & 0x001F);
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
