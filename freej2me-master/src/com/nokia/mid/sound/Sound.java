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
package com.nokia.mid.sound;

import java.io.ByteArrayInputStream;

import javax.microedition.media.Manager;
import javax.microedition.media.Player;

import org.recompile.mobile.PlatformPlayer;

/* v0.1.9: FreeJ2ME's Nokia Sound was an empty stub (play() did nothing), so
 * games that play their effects / music through com.nokia.mid.sound.Sound
 * were silent.  This implementation routes the sound through the same
 * pure-Java mixer as JSR-135: WAV data via the wav player, a
 * Sound(frequency, duration) via the tone generator, and tone data through
 * the tone-sequence parser. */
public class Sound
{
	public static final int FORMAT_TONE = 1;
	public static final int FORMAT_WAV = 5;
	public static final int SOUND_PLAYING = 0;
	public static final int SOUND_STOPPED = 1;
	public static final int SOUND_UNINITIALIZED = 3;

	private byte[] data;
	private int format = FORMAT_TONE;
	private int frequency = 0;
	private long duration = 0;
	private int gain = 100;
	private boolean playing = false;
	private SoundListener listener;
	private Player player;

	public Sound(byte[] data, int type)
	{
		this.data = data;
		this.format = type;
	}

	public Sound(int freq, long duration)
	{
		this.frequency = freq;
		this.duration = duration;
	}

	public static int getConcurrentSoundCount(int type) { return 1; }

	public int getGain() { return gain; }

	public int getState()
	{
		if (data == null && frequency <= 0) return SOUND_UNINITIALIZED;
		return playing ? SOUND_PLAYING : SOUND_STOPPED;
	}

	public static int[] getSupportedFormats() { return new int[] { FORMAT_TONE, FORMAT_WAV }; }

	public void init(byte[] data, int type)
	{
		stop();
		this.data = data;
		this.format = type;
		this.frequency = 0;
		this.duration = 0;
	}

	public void init(int freq, long duration)
	{
		stop();
		this.data = null;
		this.frequency = freq;
		this.duration = duration;
	}

	public void play(int loop)
	{
		stop();
		try
		{
			if (data == null)
			{
				if (frequency <= 0 || duration <= 0) return;
				PlatformPlayer.playFrequencyTone(frequency, duration, gain);
				playing = true;
				return;
			}
			String type = (format == FORMAT_WAV) ? "audio/x-wav" : "audio/x-tone-seq";
			Player p = Manager.createPlayer(new ByteArrayInputStream(data), type);
			if (loop == 0) p.setLoopCount(-1);
			else p.setLoopCount(1);
			p.start();
			player = p;
			playing = true;
		}
		catch (Throwable t)
		{
			playing = false;
			player = null;
		}
	}

	public void release()
	{
		stop();
		data = null;
		frequency = 0;
		duration = 0;
	}

	public void resume()
	{
		if (player != null)
		{
			try { player.start(); playing = true; }
			catch (Throwable t) { }
		}
	}

	public void setGain(int gain)
	{
		if (gain < 0) gain = 0;
		if (gain > 100) gain = 100;
		this.gain = gain;
	}

	public void setSoundListener(SoundListener listener) { this.listener = listener; }

	public void stop()
	{
		if (player != null)
		{
			try { player.stop(); }
			catch (Throwable t) { }
			player = null;
		}
		playing = false;
	}
}
