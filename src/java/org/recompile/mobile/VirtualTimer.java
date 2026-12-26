package org.recompile.mobile;

import java.util.ArrayList;
import java.util.Date;
import java.util.Timer;
import java.util.TimerTask;

/**
 * Virtual-clock replacement for java.util.Timer (game speed).
 *
 * MIDletLoader redirects "new java.util.Timer()" to this subclass, so field and
 * method types in the MIDlet stay java.util.Timer while delays follow
 * VirtualClock and react to a speed change while a task is waiting.
 *
 * Tasks run on this class's own worker thread.  Timer.cancel() is honoured;
 * cancelling a single TimerTask is not, because java.util.TimerTask keeps its
 * state private.
 */
public class VirtualTimer extends Timer
{
	private static final class Entry
	{
		TimerTask task;
		long nextNanos;
		long periodNanos;    /* >0: repeating, 0: one-shot */
		boolean fixedRate;
	}

	private static final long MAX_WAIT_NANOS = 15000000L;
	private static final long MIN_WAIT_NANOS = 1000000L;

	private final Object lock = new Object();
	private final ArrayList<Entry> entries = new ArrayList<Entry>();
	private Thread worker;
	private boolean cancelled = false;

	public VirtualTimer() { super(true); }
	public VirtualTimer(boolean isDaemon) { super(isDaemon); }
	public VirtualTimer(String name) { super(name); }
	public VirtualTimer(String name, boolean isDaemon) { super(name, isDaemon); }

	private void addEntry(TimerTask task, long delayMs, long periodMs, boolean fixedRate)
	{
		if (task == null) throw new NullPointerException("task is null");
		if (delayMs < 0) throw new IllegalArgumentException("negative delay");
		if (fixedRate && periodMs <= 0) throw new IllegalArgumentException("non-positive period");
		Entry entry = new Entry();
		entry.task = task;
		entry.nextNanos = VirtualClock.nanoTime() + delayMs * 1000000L;
		entry.periodNanos = periodMs * 1000000L;
		entry.fixedRate = fixedRate;
		synchronized (lock)
		{
			if (cancelled) throw new IllegalStateException("Timer already cancelled");
			entries.add(entry);
			if (worker == null)
			{
				worker = new Thread(new Runnable()
				{
					public void run() { loop(); }
				}, "EasyJ2me-VirtualTimer");
				worker.setDaemon(true);
				worker.start();
			}
			lock.notifyAll();
		}
	}

	public void schedule(TimerTask task, long delay)
	{
		addEntry(task, delay, 0, false);
	}

	public void schedule(TimerTask task, long delay, long period)
	{
		addEntry(task, delay, period, false);
	}

	public void schedule(TimerTask task, Date time)
	{
		addEntry(task, Math.max(0L, time.getTime() - VirtualClock.currentTimeMillis()), 0, false);
	}

	public void schedule(TimerTask task, Date firstTime, long period)
	{
		addEntry(task, Math.max(0L, firstTime.getTime() - VirtualClock.currentTimeMillis()), period, false);
	}

	public void scheduleAtFixedRate(TimerTask task, long delay, long period)
	{
		addEntry(task, delay, period, true);
	}

	public void scheduleAtFixedRate(TimerTask task, Date firstTime, long period)
	{
		addEntry(task, Math.max(0L, firstTime.getTime() - VirtualClock.currentTimeMillis()), period, true);
	}

	private void loop()
	{
		while (true)
		{
			Entry due = null;
			synchronized (lock)
			{
				if (cancelled) return;
				long now = VirtualClock.nanoTime();
				int best = -1;
				for (int i = 0; i < entries.size(); ++i)
				{
					if (best < 0 || entries.get(i).nextNanos < entries.get(best).nextNanos) best = i;
				}
				if (best < 0)
				{
					try { lock.wait(); }
					catch (InterruptedException ie) { }
					continue;
				}
				Entry next = entries.get(best);
				if (next.nextNanos > now)
				{
					long remainingVirtual = next.nextNanos - now;
					double speed = VirtualClock.getSpeed();
					long remainingReal = (long)((double)remainingVirtual / speed);
					if (remainingReal > MAX_WAIT_NANOS) remainingReal = MAX_WAIT_NANOS;
					if (remainingReal < MIN_WAIT_NANOS) remainingReal = MIN_WAIT_NANOS;
					try { lock.wait(remainingReal / 1000000L, (int)(remainingReal % 1000000L)); }
					catch (InterruptedException ie) { }
					continue;
				}
				due = next;
				if (due.periodNanos > 0)
				{
					if (due.fixedRate) due.nextNanos += due.periodNanos;
					else due.nextNanos = now + due.periodNanos;
				}
				else
				{
					entries.remove(best);
				}
			}
			if (due != null)
			{
				try { due.task.run(); }
				catch (Throwable t) { }
			}
		}
	}

	public void cancel()
	{
		synchronized (lock)
		{
			cancelled = true;
			entries.clear();
			if (worker != null) worker.interrupt();
			lock.notifyAll();
		}
		super.cancel();
	}

	public int purge()
	{
		return 0;
	}
}
