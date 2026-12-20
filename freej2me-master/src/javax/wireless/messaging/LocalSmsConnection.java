/*
	This file is part of EasyJ2me (built on FreeJ2ME).

	EasyJ2me is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.
*/

package javax.wireless.messaging;

import java.io.IOException;
import java.io.InterruptedIOException;
import java.util.ArrayList;
import java.util.Date;

/**
 * v0.1.12: local, offline SMS connection for the emulator.
 *
 * There is no GSM modem on the handheld, so the real WMA SMS path is replaced
 * by a simulation: sending an SMS succeeds (nothing is sent, no network is
 * used) and a "payment succeeded" reply SMS is queued a moment later, exactly
 * like the SMS-billing server would answer.  Games that wait for the reply
 * through receive() or a MessageListener are unlocked without paying.
 */
public class LocalSmsConnection implements MessageConnection
{
	private final String name;
	private boolean closed = false;
	private MessageListener listener;
	private final ArrayList<Message> incoming = new ArrayList<Message>();

	public LocalSmsConnection(String name) { this.name = name; }

	public Message newMessage(String type)
	{
		return newMessage(type, name);
	}

	public Message newMessage(String type, String address)
	{
		if (type == null) throw new IllegalArgumentException("type is null");
		boolean text = TEXT_MESSAGE.equalsIgnoreCase(type);
		boolean binary = BINARY_MESSAGE.equalsIgnoreCase(type);
		if (!text && !binary)
			throw new IllegalArgumentException("SMS message type not supported: " + type);
		LocalSmsMessage msg = new LocalSmsMessage();
		msg.setAddress(address != null ? address : name);
		return msg;
	}

	public int numberOfSegments(Message msg)
	{
		int len = 0;
		try
		{
			if (msg instanceof TextMessage)
			{
				String t = ((TextMessage)msg).getPayloadText();
				len = t == null ? 0 : t.length();
			}
			else if (msg instanceof BinaryMessage)
			{
				byte[] d = ((BinaryMessage)msg).getPayloadData();
				len = d == null ? 0 : d.length;
			}
		}
		catch (Throwable t) { }
		return len > 140 ? (len + 133) / 134 : 1;
	}

	public void send(Message msg)
	{
		if (closed) throw new RuntimeException("SMS connection is closed");
		if (msg == null) throw new IllegalArgumentException("message is null");
		String address = msg.getAddress();
		if (address == null || address.length() == 0) address = name;
		String payload = "";
		try
		{
			if (msg instanceof TextMessage)
			{
				String t = ((TextMessage)msg).getPayloadText();
				if (t != null) payload = t;
			}
			else if (msg instanceof BinaryMessage)
			{
				byte[] d = ((BinaryMessage)msg).getPayloadData();
				payload = "<binary " + (d == null ? 0 : d.length) + " bytes>";
			}
		}
		catch (Throwable t) { }
		System.out.println("easyj2me: simulated SMS send (offline) " + address + " [" + payload + "]");
		final String replyAddress = address;
		Thread t = new Thread(new Runnable()
		{
			public void run()
			{
				try { Thread.sleep(300L); }
				catch (InterruptedException e) { return; }
				deliverReply(replyAddress);
			}
		}, "easyj2me-sms-reply");
		t.setDaemon(true);
		t.start();
	}

	private void deliverReply(String address)
	{
		MessageListener l;
		LocalSmsMessage reply = new LocalSmsMessage();
		reply.setAddress(address);
		reply.setPayloadText("支付成功，已成功购买，感谢使用。支付成功");
		synchronized (this)
		{
			if (closed) return;
			incoming.add(reply);
			l = listener;
			notifyAll();
		}
		System.out.println("easyj2me: simulated SMS reply delivered to " + address);
		if (l != null)
		{
			try { l.notifyIncomingMessage(this); }
			catch (Throwable t) { }
		}
	}

	public Message receive()
	{
		synchronized (this)
		{
			long deadline = System.currentTimeMillis() + 5000L;
			while (incoming.isEmpty())
			{
				if (closed) throw new RuntimeException("SMS connection is closed");
				long left = deadline - System.currentTimeMillis();
				if (left <= 0) throw new RuntimeException("no incoming SMS");
				try { wait(left); }
				catch (InterruptedException e) { throw new RuntimeException("receive interrupted"); }
			}
			return incoming.remove(0);
		}
	}

	public void setMessageListener(MessageListener l)
	{
		listener = l;
	}

	public void close()
	{
		synchronized (this)
		{
			closed = true;
			notifyAll();
		}
	}

	/** v0.1.12: one class serves both TextMessage and BinaryMessage (some games
	 *  cast the object returned by newMessage to either interface). */
	public static class LocalSmsMessage implements TextMessage, BinaryMessage
	{
		private String address;
		private String payloadText = "";
		private byte[] payloadData = new byte[0];

		public String getAddress() { return address; }
		public void setAddress(String addr) { address = addr; }
		public Date getTimestamp() { return new Date(); }

		public String getPayloadText() { return payloadText; }
		public void setPayloadText(String data) { payloadText = data == null ? "" : data; }

		public byte[] getPayloadData() { return payloadData; }
		public void setPayloadData(byte[] data) { payloadData = data == null ? new byte[0] : data; }
	}
}
