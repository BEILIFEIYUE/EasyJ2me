package org.recompile.mobile;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.Vector;

import javax.microedition.media.Control;
import javax.microedition.media.Player;
import javax.microedition.media.PlayerListener;
import javax.microedition.media.control.MIDIControl;
import javax.microedition.media.control.TempoControl;
import javax.microedition.media.control.VolumeControl;

/**
 * EasyJ2me build of FreeJ2ME's PlatformPlayer.
 *
 * The same Player API as FreeJ2ME, but sound is synthesised in pure Java
 * (Standard MIDI Files, WAV and JSR-135 tone sequences) and mixed into the
 * single stereo stream owned by the native front end.  FreeJ2ME's original
 * implementation opens Java Sound lines, which need optional JDK modules
 * (libjsound, libjsoundalsa, libsndfile) that the 40 MB JRE shipped with this
 * app does not contain.
 */
public class PlatformPlayer implements Player
{
	public static final int SAMPLE_RATE = 22050;

	public interface AudioSink
	{
		void write(short[] pcm, int frames);
	}

	private static volatile AudioSink sink = null;
	private static final SoundMixer mixer = new SoundMixer();
	/* v0.1.9: audio.pos says how many audio.pcm bytes the sound device consumed. */
	private static volatile java.io.File progressFile = null;

	public static void setAudioSink(AudioSink newSink)
	{
		sink = newSink;
	}

	public static void setAudioProgressFile(java.io.File f) { progressFile = f; }

	/** Called from the host main loop; renders whatever is due. */
	public static void pumpAudio()
	{
		mixer.pump();
	}

	/** v0.1.9: JSR-135 Manager.playTone.  Builds a one-shot tone sequence from the MIDI note number. */
	public static void playTone(int note, int duration, int volume)
	{
		if (Mobile.sound == false || duration <= 0) return;
		try
		{
			int n = note < 0 ? 0 : (note > 127 ? 127 : note);
			int v = volume < 0 ? 0 : (volume > 100 ? 100 : volume);
			String[] names = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
			String name = names[n % 12] + (n / 12 - 1);
			String seq = "V" + v + "," + name + ":" + duration;
			PlatformPlayer p = new PlatformPlayer(new ByteArrayInputStream(seq.getBytes("US-ASCII")), "audio/x-tone-seq");
			p.start();
		}
		catch (Throwable t) { }
	}

	/** v0.1.9: Nokia Sound(int frequency, long duration) - nearest MIDI note. */
	public static void playFrequencyTone(int frequency, long durationMs, int volume)
	{
		if (Mobile.sound == false || frequency <= 0 || durationMs <= 0) return;
		int note = (int)Math.round(69.0 + 12.0 * Math.log((double)frequency / 440.0) / Math.log(2.0));
		int dur = (int)Math.min(30000L, durationMs);
		playTone(note, dur, volume);
	}

	/** Drops every player when a MIDlet stops. */
	public static void stopAll()
	{
		mixer.reset();
	}

	private String contentType = "";
	private audioplayer player;
	private int state = Player.UNREALIZED;
	private Vector<PlayerListener> listeners = new Vector<PlayerListener>();
	private Control[] controls;

	public PlatformPlayer(InputStream stream, String type)
	{
		controls = new Control[3];
		contentType = type == null ? "" : type;

		if (Mobile.sound == false)
		{
			player = new audioplayer();
		}
		else if (type.equalsIgnoreCase("audio/mid") || type.equalsIgnoreCase("audio/midi")
				|| type.equalsIgnoreCase("sp-midi") || type.equalsIgnoreCase("audio/spmidi"))
		{
			player = new midiPlayer(stream);
		}
		else if (type.equalsIgnoreCase("audio/x-wav") || type.equalsIgnoreCase("audio/wav"))
		{
			player = new wavPlayer(stream);
		}
		else if (type.equalsIgnoreCase("audio/x-tone-seq") || type.equalsIgnoreCase("audio/tone-seq"))
		{
			player = new tonePlayer(stream);
		}
		else if (type.equalsIgnoreCase(""))
		{
			byte[] data = readAll(stream);
			if (looksLikeMidi(data)) player = new midiPlayer(new ByteArrayInputStream(data));
			else if (looksLikeRiff(data)) player = new wavPlayer(new ByteArrayInputStream(data));
			else player = new tonePlayer(new ByteArrayInputStream(data));
		}
		else
		{
			player = new audioplayer();
		}

		controls[0] = new volumeControl();
		controls[1] = new tempoControl();
		controls[2] = new midiControl();
	}

	public PlatformPlayer(String locator)
	{
		controls = new Control[3];
		controls[0] = new volumeControl();
		controls[1] = new tempoControl();
		controls[2] = new midiControl();
		player = new audioplayer();
	}

	public void close()
	{
		state = Player.CLOSED;
		mixer.remove(this);
		player.deallocate();
	}

	public int getState() { return state; }

	public void start()
	{
		if (state == Player.CLOSED) return;
		if (!player.isRunning())
		{
			player.start();
			state = Player.STARTED;
			mixer.add(this);
		}
	}

	public void stop()
	{
		if (state == Player.STARTED)
		{
			mixer.remove(this);
			state = Player.PREFETCHED;
		}
		player.stop();
	}

	public void addPlayerListener(PlayerListener playerListener) { listeners.add(playerListener); }

	public void removePlayerListener(PlayerListener playerListener) { listeners.remove(playerListener); }

	public void deallocate()
	{
		mixer.remove(this);
		player.deallocate();
		state = Player.UNREALIZED;
	}

	public String getContentType() { return contentType; }

	public long getDuration() { return Player.TIME_UNKNOWN; }

	public long getMediaTime() { return player.getMediaTime(); }

	public void prefetch() { state = Player.PREFETCHED; }

	public void realize() { state = Player.REALIZED; }

	public void setLoopCount(int count) { player.setLoopCount(count); }

	public long setMediaTime(long now) { return player.setMediaTime(now); }

	public Control getControl(String controlType)
	{
		if (controlType == null) return null;
		if (controlType.equals("VolumeControl") || controlType.equals("javax.microedition.media.control.VolumeControl")) return controls[0];
		if (controlType.equals("TempoControl") || controlType.equals("javax.microedition.media.control.TempoControl")) return controls[1];
		if (controlType.equals("MIDIControl") || controlType.equals("javax.microedition.media.control.MIDIControl")) return controls[2];
		return null;
	}

	public Control[] getControls() { return controls; }

	public static void readInputStreamData(InputStream input, byte[] output, int offset, int nBytes) throws java.io.IOException
	{
		int total = 0;
		while (total < nBytes)
		{
			int read = input.read(output, offset + total, nBytes - total);
			if (read <= 0) break;
			total += read;
		}
	}

	private static byte[] readAll(InputStream input)
	{
		try
		{
			ByteArrayOutputStream out = new ByteArrayOutputStream();
			byte[] buffer = new byte[4096];
			int n;
			while ((n = input.read(buffer)) > 0) out.write(buffer, 0, n);
			return out.toByteArray();
		}
		catch (Exception e)
		{
			return new byte[0];
		}
	}

	private static boolean looksLikeMidi(byte[] d)
	{
		return d.length > 4 && d[0] == 'M' && d[1] == 'T' && d[2] == 'h' && d[3] == 'd';
	}

	private static boolean looksLikeRiff(byte[] d)
	{
		return d.length > 12 && d[0] == 'R' && d[1] == 'I' && d[2] == 'F' && d[3] == 'F' && d[8] == 'W' && d[9] == 'A';
	}

	private static int le16(byte[] d, int o) { return (d[o] & 0xFF) | ((d[o + 1] & 0xFF) << 8); }
	private static int le32(byte[] d, int o) { return (d[o] & 0xFF) | ((d[o + 1] & 0xFF) << 8) | ((d[o + 2] & 0xFF) << 16) | ((d[o + 3] & 0xFF) << 24); }

	// ------------------------------------------------------------------
	// Internal players
	// ------------------------------------------------------------------

	private class audioplayer
	{
		public void start() { }
		public void stop() { }
		public void setLoopCount(int count) { }
		public long setMediaTime(long now) { return now; }
		public long getMediaTime() { return 0; }
		public boolean isRunning() { return false; }
		public void deallocate() { }
		/** Adds this player's samples. Returns frames written, or -1 when done. */
		public int render(float[] out, int frames) { return -1; }
	}

	private class tonePlayer extends audioplayer
	{
		private String text;
		private final ArrayList<int[]> notes = new ArrayList<int[]>(); // {freqMhz, durationMs}
		private int noteIndex = 0;
		private double noteSamplesLeft = 0;
		private double phase = 0;
		private double activeFreq = 440;
		private boolean running = false;
		private boolean loops = false;
		private int toneVolume = 100;

		public tonePlayer(InputStream stream)
		{
			text = new String(readAll(stream));
			/* v0.2.2: some games hand binary ringtone/AMR data to the tone
			 * sequence parser.  Decoding those bytes as text produced random
			 * "notes" (a nasty hum).  Only accept a plain printable-ASCII
			 * sequence with at least one note:duration entry. */
			for (int i = 0; i < text.length(); i++)
			{
				char c = text.charAt(i);
				if (!(c == '\n' || c == '\r' || c == '\t' || (c >= 0x20 && c <= 0x7E)))
				{
					text = "";
					break;
				}
			}
			if (text.indexOf(':') < 0) text = "";
			parse();
		}

		private void parse()
		{
			int i = 0;
			while (i < text.length())
			{
				while (i < text.length() && (text.charAt(i) == ',' || text.charAt(i) == ' ')) i++;
				if (i >= text.length()) break;
				char c = text.charAt(i);
				if (c == 'V' || c == 'v')
				{
					int end = text.indexOf(',', i);
					if (end < 0) end = text.length();
					try { toneVolume = Integer.parseInt(text.substring(i + 1, end).trim()); }
					catch (Exception e) { }
					i = end + 1;
					continue;
				}
				if (c == '&' || c == '~' || c == '{' || c == '}' || c == ';')
				{
					i++;
					continue;
				}
				int colon = text.indexOf(':', i);
				if (colon < 0) break;
				int end = text.indexOf(',', colon);
				if (end < 0) end = text.length();
				String name = text.substring(i, colon).trim();
				int duration = 100;
				try { duration = (int)Double.parseDouble(text.substring(colon + 1, end).trim()); }
				catch (Exception e) { duration = 100; }
				int freqMhz = (int)(noteFrequency(name) * 1000.0f);
				notes.add(new int[]{ freqMhz, Math.max(0, Math.min(30000, duration)) });
				i = end + 1;
			}
		}

		private float noteFrequency(String name)
		{
			if (name.length() == 0 || name.startsWith("-")) return 0;
			int index = "ABCDEFG".indexOf(Character.toUpperCase(name.charAt(0)));
			if (index < 0) return 0;
			int[] semi = { 9, 11, 0, 2, 4, 5, 7 };
			int pos = 1;
			int semitone = semi[index];
			if (pos < name.length() && name.charAt(pos) == '#') { semitone++; pos++; }
			int octave = 4;
			if (pos < name.length())
			{
				try { octave = Integer.parseInt(name.substring(pos)); }
				catch (Exception e) { octave = 4; }
			}
			double midi = (octave + 1) * 12 + semitone;
			return (float)(440.0 * Math.pow(2.0, (midi - 69.0) / 12.0));
		}

		public void start() { running = true; noteIndex = 0; noteSamplesLeft = 0; }
		public void stop() { running = false; }
		public void deallocate() { running = false; noteIndex = 0; noteSamplesLeft = 0; }
		public void setLoopCount(int count) { loops = count != 1; }
		public boolean isRunning() { return running; }

		public int render(float[] out, int frames)
		{
			if (!running) return -1;
			if (notes.isEmpty()) { running = false; return -1; }
			int done = 0;
			float gain = 0.20f * (toneVolume / 100.0f);
			for (int i = 0; i < frames; i++)
			{
				if (noteSamplesLeft <= 0)
				{
					if (noteIndex >= notes.size())
					{
						if (!loops) { running = false; break; }
						noteIndex = 0;
					}
					int[] note = notes.get(noteIndex++);
					noteSamplesLeft = note[1] * SAMPLE_RATE / 1000.0;
					phase = 0;
					activeFreq = note[0] / 1000.0;
					if (noteSamplesLeft <= 0) { i--; continue; }
				}
				if (activeFreq > 0)
				{
					phase += 2.0 * Math.PI * activeFreq / SAMPLE_RATE;
					if (phase > 2 * Math.PI) phase -= 2 * Math.PI;
					float v = (float)Math.sin(phase) * gain;
					out[i * 2] += v;
					out[i * 2 + 1] += v;
				}
				noteSamplesLeft -= 1.0;
				done++;
			}
			return done > 0 ? done : -1;
		}
	}

	private class wavPlayer extends audioplayer
	{
		private short[] samples;
		private int channels = 1;
		private int rate = 8000;
		private int bits = 8;
		private int law = 0;                 /* v0.2.2: 0=PCM, 6=A-law, 7=mu-law */
		private volatile boolean running = false;
		private boolean loops = false;
		private double positionFrames = 0;

		public wavPlayer(InputStream stream) { parse(readAll(stream)); }

		private void parse(byte[] d)
		{
			if (d.length < 12) return;
			int p = 12;
			while (p + 8 <= d.length)
			{
				String id = "" + (char)d[p] + (char)d[p + 1] + (char)d[p + 2] + (char)d[p + 3];
				int size = le32(d, p + 4);
				int body = p + 8;
				if (id.equals("fmt ") && body + 16 <= d.length)
				{
					int format = le16(d, body);
					channels = le16(d, body + 2);
					rate = le32(d, body + 4);
					bits = le16(d, body + 14);
					if (channels < 1) channels = 1;
					if (channels > 2) channels = 2;
					if (rate < 4000) rate = 8000;
					/* v0.2.2: format 7 is mu-law and 6 is A-law, NOT 8-bit PCM.
					 * Treating mu-law bytes as linear PCM produced full-scale
					 * harsh noise in games that ship G.711 WAVs. */
					if (format == 6 || format == 7) law = format;
					else if (format == 1) law = 0;
					else { samples = null; return; }
				}
				else if (id.equals("data"))
				{
					int len = Math.min(size, d.length - body);
					if (len < 0) len = 0;
					if (law != 0)
					{
						/* 8-bit G.711: one byte per sample (channels interleaved). */
						samples = new short[len];
						for (int i = 0; i < len; i++)
						{
							int b = d[body + i] & 0xFF;
							samples[i] = law == 7 ? decodeMuLaw(b) : decodeALaw(b);
						}
						return;
					}
					int bytesPerSample = bits / 8;
					if (bytesPerSample < 1) bytesPerSample = 1;
					int count = len / bytesPerSample;
					samples = new short[count];
					for (int i = 0; i < count; i++)
					{
						int o = body + i * bytesPerSample;
						if (bits == 16) samples[i] = (short)((d[o] & 0xFF) | ((d[o + 1] & 0xFF) << 8));
						else if (bits == 8) samples[i] = (short)(((d[o] & 0xFF) - 128) << 8);
						else samples[i] = 0;
					}
					return;
				}
				if (size <= 0) break;
				p = body + size + (size & 1);
			}
		}

		private short decodeMuLaw(int b)
		{
			b = ~b & 0xFF;
			int sign = b & 0x80;
			int exponent = (b >> 4) & 7;
			int mantissa = b & 0x0F;
			int sample = (((mantissa << 3) + 0x84) << exponent) - 0x84;
			return (short)(sign != 0 ? -sample : sample);
		}

		private short decodeALaw(int b)
		{
			b ^= 0x55;
			int sign = b & 0x80;
			int exponent = (b >> 4) & 7;
			int mantissa = b & 0x0F;
			int sample;
			if (exponent == 0) sample = (mantissa << 4) + 8;
			else sample = ((mantissa << 4) + 0x108) << (exponent - 1);
			return (short)(sign != 0 ? sample : -sample);
		}

		public void start() { positionFrames = 0; running = samples != null && samples.length > 0; }
		public void stop() { running = false; }
		public void deallocate() { running = false; samples = null; }
		public void setLoopCount(int count) { loops = count != 1; }
		public boolean isRunning() { return running; }
		public long getMediaTime() { return samples == null ? 0 : (long)(positionFrames / channels * 1000000.0 / rate); }

		public int render(float[] out, int frames)
		{
			if (!running || samples == null) return -1;
			int totalFrames = samples.length / channels;
			if (totalFrames == 0) return -1;
			double step = (double)rate / SAMPLE_RATE;
			int done = 0;
			for (int i = 0; i < frames; i++)
			{
				double src = positionFrames * step;
				if (src >= totalFrames)
				{
					if (!loops) { running = false; break; }
					positionFrames = 0;
					src = 0;
				}
				int idx = (int)src;
				int next = idx + 1 < totalFrames ? idx + 1 : (loops ? 0 : idx);
				float frac = (float)(src - idx);
				if (step > 1.0)
				{
					/* v0.2.2: proper box-filter downmix for 16k/22k/44.1k WAVs.
					 * The old linear formula extrapolated past "next" when the
					 * source was consumed faster than the output, which aliased
					 * high-rate WAVs into harsh high-frequency noise. */
					double end = src + step;
					if (end > totalFrames) end = totalFrames;
					int last = (int)Math.floor(end - 1e-9);
					if (last < idx) last = idx;
					float l = 0f, r = 0f;
					int count = 0;
					for (int k = idx; k <= last && k < totalFrames; k++)
					{
						if (channels == 1) { l += samples[k] / 32768.0f; }
						else { l += samples[k * 2] / 32768.0f; r += samples[k * 2 + 1] / 32768.0f; }
						count++;
					}
					if (count > 0)
					{
						out[i * 2] += l / count;
						out[i * 2 + 1] += (channels == 1 ? l : r) / count;
					}
					positionFrames += 1.0;
					done++;
					continue;
				}
				if (channels == 1)
				{
					float a = samples[idx] / 32768.0f;
					float b = samples[next] / 32768.0f;
					float v = a + (b - a) * frac;
					out[i * 2] += v;
					out[i * 2 + 1] += v;
				}
				else
				{
					float al = samples[idx * 2] / 32768.0f;
					float bl = samples[next * 2] / 32768.0f;
					float ar = samples[idx * 2 + 1] / 32768.0f;
					float br = samples[next * 2 + 1] / 32768.0f;
					out[i * 2] += al + (bl - al) * frac;
					out[i * 2 + 1] += ar + (br - ar) * frac;
				}
				positionFrames += 1.0;
				done++;
			}
			return done > 0 ? done : -1;
		}
	}

	private class midiPlayer extends audioplayer
	{
		private final MidiFile synth = new MidiFile();
		private volatile boolean running = false;
		private boolean loops = false;

		public midiPlayer(InputStream stream) { synth.load(readAll(stream)); }

		public void start() { synth.reset(); running = !synth.isEmpty(); }
		public void stop() { running = false; synth.silence(); }
		public void deallocate() { running = false; synth.silence(); }
		public void setLoopCount(int count) { loops = count != 1; }
		public boolean isRunning() { return running; }
		public long getMediaTime() { return synth.getTimeMs(); }

		public int render(float[] out, int frames)
		{
			if (!running) return -1;
			boolean alive = synth.render(out, frames);
			if (!alive)
			{
				if (!loops) { running = false; return frames; }
				synth.reset();
			}
			return frames;
		}
	}

	// ------------------------------------------------------------------
	// Mixer
	// ------------------------------------------------------------------

	private static final class SoundMixer
	{
		private final ArrayList<PlatformPlayer> players = new ArrayList<PlatformPlayer>();
		private final float[] mixBuffer = new float[512 * 2];
		private final short[] pcm = new short[512 * 2];
		private long nextDueNs = 0;
		private boolean started = false;
		/* v0.1.9: consumption-driven pacing.  The old wall-clock pacing let the
		 * synth run slightly ahead of (or behind) the sound device, so latency
		 * drifted and the buffer underran (out-of-sync / stutter). */
		private static final int TARGET_LEAD_FRAMES = 2048;   /* ~93 ms of audio ahead of the reader */
		private long producedFrames = 0;
		private long baseConsumedBytes = 0;
		private boolean hasBaseline = false;
		private long lastConsumedBytes = -1;
		private long lastProgressCheckNs = 0;

		synchronized void add(PlatformPlayer p)
		{
			if (!players.contains(p)) players.add(p);
		}

		synchronized void remove(PlatformPlayer p)
		{
			players.remove(p);
		}

		synchronized void reset()
		{
			players.clear();
			started = false;
			nextDueNs = 0;
			producedFrames = 0;
			hasBaseline = false;
			lastConsumedBytes = -1;
			lastProgressCheckNs = 0;
		}

		synchronized void pump()
		{
			if (players.isEmpty()) { started = false; nextDueNs = 0; return; }
			long now = System.nanoTime();
			if (!started)
			{
				started = true;
				nextDueNs = now;
				producedFrames = 0;
				hasBaseline = false;
				lastConsumedBytes = -1;
				lastProgressCheckNs = 0;
			}
			if (progressFile != null && (lastProgressCheckNs == 0 || now - lastProgressCheckNs >= 20000000L))
			{
				lastProgressCheckNs = now;
				long c = readProgress();
				if (c >= 0) lastConsumedBytes = c;
			}
			if (lastConsumedBytes >= 0)
			{
				if (!hasBaseline) { baseConsumedBytes = lastConsumedBytes; hasBaseline = true; }
				long played = (lastConsumedBytes - baseConsumedBytes) / 4;   /* 2ch x 16bit */
				if (played < 0) played = 0;
				int chunks = 0;
				while (producedFrames - played < TARGET_LEAD_FRAMES && chunks < 4)
				{
					renderBlock(512);
					producedFrames += 512;
					chunks++;
				}
			}
			else
			{
				/* No sound-device feedback (e.g. preview capture without audio): old clock pacing. */
				int chunks = 0;
				while (nextDueNs <= now && chunks < 4)
				{
					renderBlock(512);
					nextDueNs += 512L * 1000000000L / SAMPLE_RATE;
					producedFrames += 512;
					chunks++;
				}
				if (now - nextDueNs > 2000000000L) nextDueNs = now;
			}
		}

		private static long readProgress()
		{
			java.io.File f = progressFile;
			if (f == null) return -1;
			java.io.FileInputStream in = null;
			try
			{
				in = new java.io.FileInputStream(f);
				byte[] b = new byte[32];
				int n = in.read(b);
				if (n <= 0) return -1;
				long v = 0;
				int digits = 0;
				for (int i = 0; i < n; i++)
				{
					int ch = b[i] & 0xFF;
					if (ch >= '0' && ch <= '9') { v = v * 10 + (ch - '0'); digits++; }
					else if (digits > 0) break;
				}
				return digits > 0 ? v : -1;
			}
			catch (Throwable t) { return -1; }
			finally { if (in != null) try { in.close(); } catch (Throwable t) { } }
		}

		private void renderBlock(int frames)
		{
			Arrays.fill(mixBuffer, 0f);
			boolean any = false;
			for (int i = players.size() - 1; i >= 0; i--)
			{
				PlatformPlayer p = players.get(i);
				try
				{
					int n = p.player.render(mixBuffer, frames);
					if (n > 0) any = true;
					if (n < 0) players.remove(i);
				}
				catch (Throwable t)
				{
					players.remove(i);
				}
			}
			AudioSink target = sink;
			if (!any || target == null) return;
			for (int i = 0; i < frames * 2; i++)
			{
				/* v0.1.9: a little headroom plus a soft limiter instead of hard
				 * clipping, so loud overlapping voices do not crackle / hurt. */
				float v = mixBuffer[i] * 0.78f;
				if (v > 0.75f) v = 0.75f + (v - 0.75f) / (1.0f + (v - 0.75f) * 3.0f);
				else if (v < -0.75f) v = -0.75f + (v + 0.75f) / (1.0f - (v + 0.75f) * 3.0f);
				if (v > 1.0f) v = 1.0f;
				if (v < -1.0f) v = -1.0f;
				pcm[i] = (short)(v * 32767.0f);
			}
			target.write(pcm, frames);
		}
	}

	// ------------------------------------------------------------------
	// Controls
	// ------------------------------------------------------------------

	private class midiControl implements MIDIControl
	{
		public int[] getBankList(boolean custom) { return new int[]{}; }
		public int getChannelVolume(int channel) { return 100; }
		public String getKeyName(int bank, int prog, int key) { return ""; }
		public int[] getProgram(int channel) { return new int[]{ channel, channel }; }
		public int[] getProgramList(int bank) { return new int[]{}; }
		public String getProgramName(int bank, int prog) { return ""; }
		public boolean isBankQuerySupported() { return false; }
		public int longMidiEvent(byte[] data, int offset, int length) { return offset + length; }
		public void setChannelVolume(int channel, int volume) { }
		public void setProgram(int channel, int bank, int program) { }
		public void shortMidiEvent(int type, int data1, int data2) { }
	}

	private class volumeControl implements VolumeControl
	{
		private int level = 100;
		private boolean muted = false;
		public int getLevel() { return level; }
		public boolean isMuted() { return muted; }
		public int setLevel(int value)
		{
			if (value < 0) value = 0;
			if (value > 100) value = 100;
			level = value;
			return level;
		}
		public void setMute(boolean mute) { muted = mute; }
	}

	private class tempoControl implements TempoControl
	{
		private int tempo = 120000;
		private int rate = 100000;
		public int getTempo() { return tempo; }
		public int setTempo(int millitempo) { tempo = millitempo; return tempo; }
		public int getMaxRate() { return 400000; }
		public int getMinRate() { return 50000; }
		public int getRate() { return rate; }
		public int setRate(int millirate) { rate = millirate; return rate; }
	}

	// ------------------------------------------------------------------
	// Pure Java Standard MIDI File renderer (format 0/1)
	// ------------------------------------------------------------------

	/**
	 * Flattens every track into one event list, converts ticks to absolute
	 * sample positions with the running tempo map, and renders up to 24
	 * sine-ish voices with fixed per-sample phase increments.
	 */
	static final class MidiFile
	{
		private static final int MAX_VOICES = 24;

		private final ArrayList<Event> events = new ArrayList<Event>();
		private int eventIndex = 0;
		private int ppq = 96;
		private long positionSamples = 0;
		private long timeMs = 0;

		private final int[] vNote = new int[MAX_VOICES];
		private final int[] vChannel = new int[MAX_VOICES];
		private final float[] vPhase = new float[MAX_VOICES];
		private final float[] vPhaseInc = new float[MAX_VOICES];
		private final float[] vGain = new float[MAX_VOICES];
		private final float[] vTarget = new float[MAX_VOICES];
		private final int[] vAge = new int[MAX_VOICES];
		/* v0.2.2: percussion (MIDI channel 10, zero-based 9) is a one-shot
		 * drum voice: vEnv is its age in seconds, vDecay the per-sample
		 * amplitude decay and vNoise the xorshift noise generator state. */
		private final float[] vEnv = new float[MAX_VOICES];
		private final float[] vDecay = new float[MAX_VOICES];
		private final int[] vNoise = new int[MAX_VOICES];
		private int noiseSeed = 0x13579BDF;
		private int ageCounter = 0;
		private final int[] chProgram = new int[16];
		private final int[] chVolume = new int[16];
		private final int[] chPan = new int[16];

		private static final class Event
		{
			long atSample;
			boolean isTempo;
			int status;
			int a;
			int b;
			int tempo;
		}

		boolean isEmpty() { return events.isEmpty(); }

		long getTimeMs() { return timeMs; }

		void load(byte[] d)
		{
			events.clear();
			try
			{
				if (!(d.length > 14 && d[0] == 'M' && d[1] == 'T' && d[2] == 'h' && d[3] == 'd')) return;
				int p = 4;
				int hlen = be32(d, p); p += 4;
				int format = be16(d, p); p += 2;
				int tracks = be16(d, p); p += 2;
				int division = be16(d, p); p += 2;
				ppq = division & 0x7FFF;
				if (ppq < 1) ppq = 96;
				p += Math.max(0, hlen - 6);
				if (format == 2) tracks = 1;

				ArrayList<Event> raw = new ArrayList<Event>();
				for (int t = 0; t < tracks && p + 8 <= d.length; t++)
				{
					if (!(d[p] == 'M' && d[p + 1] == 'T' && d[p + 2] == 'r' && d[p + 3] == 'k')) break;
					int trackLen = be32(d, p + 4);
					p += 8;
					int end = Math.min(d.length, p + trackLen);
					long tick = 0;
					int running = 0;
					while (p < end)
					{
						long delta = 0;
						int b;
						do
						{
							if (p >= end) break;
							b = d[p++] & 0xFF;
							delta = (delta << 7) | (b & 0x7F);
						} while ((b & 0x80) != 0);
						tick += delta;
						if (p >= end) break;
						int status = d[p] & 0xFF;
						if (status < 0x80) status = running;
						else
						{
							p++;
							if (status < 0xF0) running = status;
						}
						if (status == 0xFF)
						{
							if (p >= end) break;
							int meta = d[p++] & 0xFF;
							long len = 0;
							do
							{
								if (p >= end) break;
								b = d[p++] & 0xFF;
								len = (len << 7) | (b & 0x7F);
							} while ((b & 0x80) != 0);
							if (meta == 0x51 && len == 3 && p + 3 <= end)
							{
								Event e = new Event();
								e.isTempo = true;
								e.atSample = tick;
								e.tempo = ((d[p] & 0xFF) << 16) | ((d[p + 1] & 0xFF) << 8) | (d[p + 2] & 0xFF);
								raw.add(e);
							}
							p += (int)len;
							continue;
						}
						if (status == 0xF0 || status == 0xF7)
						{
							long len = 0;
							do
							{
								if (p >= end) break;
								b = d[p++] & 0xFF;
								len = (len << 7) | (b & 0x7F);
							} while ((b & 0x80) != 0);
							p += (int)len;
							continue;
						}
						int type = status & 0xF0;
						/* v0.2.2: compare the event TYPE (status & 0xF0), not the
						 * full status byte.  `status == 0x90` only matched channel 1
						 * (zero based channel 0); every note/CC on channels 2-16 was
						 * skipped by one byte and the rest of the track was parsed as
						 * garbage.  That is why multi-channel game music (including
						 * the channel-10 drum track) sounded like a buzzing noise. */
						if (type == 0x80 || type == 0x90 || type == 0xB0)
						{
							if (p + 1 >= end) break;
							Event e = new Event();
							e.atSample = tick;
							e.status = status;
							e.a = d[p++] & 0x7F;
							e.b = d[p++] & 0x7F;
							raw.add(e);
						}
						else if (type == 0xC0)
						{
							Event e = new Event();
							e.atSample = tick;
							e.status = status;
							e.a = d[p++] & 0x7F;
							raw.add(e);
						}
						else if (type == 0xA0 || type == 0xE0)
						{
							p += 2;
						}
						else
						{
							p += 1;
						}
					}
					p = end;
				}

				java.util.Collections.sort(raw, new Comparator<Event>()
				{
					public int compare(Event x, Event y) { return x.atSample < y.atSample ? -1 : (x.atSample > y.atSample ? 1 : 0); }
				});

				int tempo = 500000;
				long lastSample = 0;
				long lastTick = 0;
				for (int i = 0; i < raw.size(); i++)
				{
					Event e = raw.get(i);
					long samples = (long)((double)(e.atSample - lastTick) * tempo * SAMPLE_RATE / (1000000.0 * ppq));
					lastSample += samples;
					lastTick = e.atSample;
					e.atSample = lastSample;
					if (e.isTempo) tempo = e.tempo;
					events.add(e);
				}
			}
			catch (Exception e)
			{
				events.clear();
			}
		}

		void reset()
		{
			eventIndex = 0;
			timeMs = 0;
			positionSamples = 0;
			Arrays.fill(vNote, -1);
			Arrays.fill(vGain, 0f);
			Arrays.fill(vTarget, 0f);
			Arrays.fill(vPhase, 0f);
			Arrays.fill(vEnv, 0f);
			Arrays.fill(vDecay, 1f);
			Arrays.fill(vNoise, 0x13579BDF);
			Arrays.fill(chProgram, 0);
			Arrays.fill(chVolume, 100);
			Arrays.fill(chPan, 64);
			ageCounter = 0;
		}

		void silence()
		{
			Arrays.fill(vTarget, 0f);
		}

		boolean render(float[] out, int frames)
		{
			int ecount = events.size();
			for (int i = 0; i < frames; i++)
			{
				long sample = positionSamples + i;
				while (eventIndex < ecount && events.get(eventIndex).atSample <= sample)
				{
					Event e = events.get(eventIndex++);
					if (!e.isTempo) applyEvent(e);
				}
				float left = 0;
				float right = 0;
				for (int v = 0; v < MAX_VOICES; v++)
				{
					if (vNote[v] < 0) continue;
					if (vChannel[v] == 9)
					{
						/* v0.2.2: real drum voices instead of the old
						 * sin(phase * 1.7) tone that turned every drum track
						 * into a piercing hum. */
						if (vGain[v] <= 0.00005f) { vNote[v] = -1; continue; }
						float s = drumSample(v);
						left += s * vGain[v];
						right += s * vGain[v];
						vGain[v] *= vDecay[v];
						vEnv[v] += 1.0f / SAMPLE_RATE;
						vPhase[v] += vPhaseInc[v];
						if (vPhase[v] > 6.2831855f) vPhase[v] -= 6.2831855f;
						continue;
					}
					if (vGain[v] < vTarget[v]) { vGain[v] += 0.0015f; if (vGain[v] > vTarget[v]) vGain[v] = vTarget[v]; }
					else if (vGain[v] > vTarget[v]) { vGain[v] -= 0.0009f; if (vGain[v] < vTarget[v]) vGain[v] = vTarget[v]; }
					if (vGain[v] <= 0f && vTarget[v] <= 0f) { vNote[v] = -1; continue; }
					vPhase[v] += vPhaseInc[v];
					if (vPhase[v] > 6.2831855f) vPhase[v] -= 6.2831855f;
					float s = (float)Math.sin(vPhase[v]);
					int prog = chProgram[vChannel[v]];
					if (vChannel[v] == 9) s = (float)Math.sin(vPhase[v] * 1.7f) * 0.9f;
					else if (prog >= 32 && prog < 40) s = s * 0.72f + (float)Math.sin(vPhase[v] * 2.0f) * 0.28f;
					else if (prog >= 80 && prog < 96) s = (float)Math.abs(s) * 2f - 1f;
					else if (prog >= 24 && prog < 32) s = s + (float)Math.sin(vPhase[v] * 3.0f) * 0.25f;
					float g = vGain[v];
					float pan = chPan[vChannel[v]] / 127.0f;
					if (vChannel[v] == 9) { left += s * g; right += s * g; }
					else
					{
						left += s * g * (1.0f - pan * 0.5f);
						right += s * g * (0.5f + pan * 0.5f);
					}
				}
				out[i * 2] += left;
				out[i * 2 + 1] += right;
			}
			positionSamples += frames;
			timeMs = positionSamples * 1000L / SAMPLE_RATE;
			if (eventIndex >= ecount)
			{
				for (int v = 0; v < MAX_VOICES; v++) if (vGain[v] > 0.0005f) return true;
				return false;
			}
			return true;
		}

		/** v0.2.2: GM percussion note -> drum sample in [-1, 1]. */
		private float drumSample(int v)
		{
			int note = vNote[v];
			int n = vNoise[v];
			n ^= n << 13; n ^= n >>> 17; n ^= n << 5;
			vNoise[v] = n;
			float noise = (n & 0x7FFFFFFF) / 1073741824.0f - 1.0f;
			float tone = (float)Math.sin(vPhase[v]);
			switch (note)
			{
				case 35: case 36: return tone;                                   /* bass drum */
				case 38: case 40: return noise * 0.65f + tone * 0.5f;             /* snare */
				case 37: return noise * 0.5f + tone * 0.35f;                      /* side stick */
				case 39: return noise * 0.8f;                                     /* hand clap */
				case 42: case 44: return noise;                                   /* closed / pedal hat */
				case 46: return noise;                                            /* open hat */
				case 41: case 43: case 45: case 47: case 48: case 50: return tone; /* toms */
				case 49: case 52: case 55: case 57: case 59: return noise * 0.8f;  /* crashes / splash / ride */
				case 51: case 53: return noise * 0.6f + tone * 0.25f;              /* ride / ride bell */
				default:
					return noise * 0.5f + tone * 0.3f;
			}
		}

		private void applyEvent(Event e)
		{
			int type = e.status & 0xF0;
			int channel = e.status & 0x0F;
			if (type == 0x90 && e.b > 0) noteOn(channel, e.a, e.b);
			else if (type == 0x80 || (type == 0x90 && e.b == 0)) noteOff(channel, e.a);
			else if (type == 0xC0) chProgram[channel] = e.a;
			else if (type == 0xB0)
			{
				if (e.a == 7) chVolume[channel] = e.b;
				else if (e.a == 10) chPan[channel] = e.b;
			}
		}

		private void noteOn(int channel, int note, int velocity)
		{
			int slot = -1;
			int oldest = 0;
			for (int i = 0; i < MAX_VOICES; i++)
			{
				if (vNote[i] == note && vChannel[i] == channel && (vTarget[i] > 0f || channel == 9)) { slot = i; break; }
				if (vNote[i] < 0 && slot < 0) slot = i;
				if (vAge[i] < vAge[oldest]) oldest = i;
			}
			if (slot < 0) slot = oldest;
			vNote[slot] = note;
			vChannel[slot] = channel;
			vPhase[slot] = 0f;
			vPhaseInc[slot] = (float)(2.0 * Math.PI * 440.0 * Math.pow(2.0, (note - 69) / 12.0) / SAMPLE_RATE);
			float vel = velocity / 127.0f;
			float vol = chVolume[channel] / 127.0f;
			if (channel == 9)
			{
				float amp; float decay; float freq = 0f;
				switch (note)
				{
					case 35: case 36: amp = 0.22f; decay = 0.12f; freq = note == 35 ? 52f : 60f; break;
					case 38: case 40: amp = 0.18f; decay = 0.11f; freq = 185f; break;
					case 37: amp = 0.14f; decay = 0.05f; freq = 700f; break;
					case 39: amp = 0.16f; decay = 0.08f; break;
					case 42: case 44: amp = 0.10f; decay = 0.03f; break;
					case 46: amp = 0.10f; decay = 0.25f; break;
					case 41: case 43: case 45: case 47: case 48: case 50:
						amp = 0.18f; decay = 0.22f; freq = 70f + (note - 41) * 8f; break;
					case 49: case 52: case 55: case 57: case 59: amp = 0.11f; decay = 0.55f; break;
					case 51: case 53: amp = 0.10f; decay = 0.35f; freq = note == 53 ? 560f : 400f; break;
					default: amp = 0.12f; decay = 0.08f; freq = 220f; break;
				}
				vTarget[slot] = 0f;
				vGain[slot] = vel * vel * vol * amp;
				vEnv[slot] = 0f;
				vDecay[slot] = (float)Math.exp(-1.0 / (decay * SAMPLE_RATE));
				if (freq > 0f) { vPhaseInc[slot] = (float)(2.0 * Math.PI * freq / SAMPLE_RATE); vPhase[slot] = 1.5707964f; }
				noiseSeed = noiseSeed * 1664525 + 1013904223;
				vNoise[slot] = (noiseSeed ^ (note * 7919)) | 0x20000001;
			}
			else
			{
				vGain[slot] = 0f;
				vTarget[slot] = vel * vel * vol * 0.13f;
			}
			vAge[slot] = ageCounter++;
		}

		private void noteOff(int channel, int note)
		{
			for (int i = 0; i < MAX_VOICES; i++)
			{
				if (vNote[i] == note && vChannel[i] == channel) vTarget[i] = 0f;
			}
		}

		private static int be16(byte[] d, int o) { return ((d[o] & 0xFF) << 8) | (d[o + 1] & 0xFF); }
		private static int be32(byte[] d, int o) { return ((d[o] & 0xFF) << 24) | ((d[o + 1] & 0xFF) << 16) | ((d[o + 2] & 0xFF) << 8) | (d[o + 3] & 0xFF); }
	}
}
