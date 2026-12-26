package org.recompile.mobile;

/**
 * Virtual clock for instrumented MIDlet classes (game speed).
 *
 * MIDletLoader redirects MIDlet calls to System.currentTimeMillis(),
 * System.nanoTime() and Thread.sleep() here.  Running the clock at 2x/3x/4x
 * makes time-based game loops progress faster than real time, while the Java
 * host's own loop and the native front end keep using real time.
 */
public final class VirtualClock
{
	/* Longest real sleep between two checks, so a speed change or an interrupt
	 * is picked up quickly even inside a long MIDlet sleep. */
	private static final long MAX_CHUNK_NANOS = 15000000L;
	private static final long MIN_CHUNK_NANOS = 1000000L;

	private static final Object LOCK = new Object();
	private static double speed = 1.0;
	private static long lastRealNanos = System.nanoTime();
	private static double virtualNanos = 0.0;
	private static final long epochBaseMillis = System.currentTimeMillis();

	private VirtualClock() { }

	/** Callers hold LOCK. */
	private static void advance()
	{
		long now = System.nanoTime();
		long delta = now - lastRealNanos;
		if (delta > 0)
		{
			virtualNanos += (double)delta * speed;
			lastRealNanos = now;
		}
	}

	public static void setSpeed(int factor)
	{
		if (factor < 1) factor = 1;
		if (factor > 4) factor = 4;
		synchronized (LOCK)
		{
			/* Settle the time already elapsed at the old speed first, so the
			 * clock stays monotonic across a change. */
			advance();
			speed = (double)factor;
		}
	}

	public static int getSpeed()
	{
		synchronized (LOCK)
		{
			return (int)speed;
		}
	}

	public static long currentTimeMillis()
	{
		synchronized (LOCK)
		{
			advance();
			return epochBaseMillis + (long)(virtualNanos / 1000000.0);
		}
	}

	public static long nanoTime()
	{
		synchronized (LOCK)
		{
			advance();
			return (long)virtualNanos;
		}
	}

	public static void sleep(long millis) throws InterruptedException
	{
		sleep(millis, 0);
	}

	public static void sleep(long millis, int nanos) throws InterruptedException
	{
		if (millis < 0)
			throw new IllegalArgumentException("timeout value is negative");
		if (nanos < 0 || nanos > 999999)
			throw new IllegalArgumentException("nanosecond timeout value out of range");
		long requestNanos = millis > Long.MAX_VALUE / 1000000L ? Long.MAX_VALUE : millis * 1000000L + (long)nanos;
		if (requestNanos <= 0)
		{
			if (Thread.interrupted()) throw new InterruptedException();
			return;
		}
		long target;
		synchronized (LOCK)
		{
			advance();
			target = (long)virtualNanos + requestNanos;
			if (target < 0) target = Long.MAX_VALUE;
		}
		while (true)
		{
			if (Thread.interrupted()) throw new InterruptedException();
			long remaining;
			double currentSpeed;
			synchronized (LOCK)
			{
				advance();
				remaining = target - (long)virtualNanos;
				currentSpeed = speed;
			}
			if (remaining <= 0) return;
			long realNanos = (long)((double)remaining / currentSpeed);
			if (realNanos > MAX_CHUNK_NANOS) realNanos = MAX_CHUNK_NANOS;
			if (realNanos < MIN_CHUNK_NANOS) realNanos = MIN_CHUNK_NANOS;
			Thread.sleep(realNanos / 1000000L, (int)(realNanos % 1000000L));
		}
	}
}
