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
package javax.microedition.io;

import java.io.InputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;

import org.recompile.mobile.Mobile;

public class Connector
{

	public static final int READ = 1;
	public static final int READ_WRITE = 3;
	public static final int WRITE = 2;

	
	public static InputStream openInputStream(String name) throws IOException
	{
		//System.out.println("Connector: " + name);
		if(name.startsWith("resource:")) // older Siemens phones?
		{
			return Mobile.getPlatform().loader.getMIDletResourceAsSiemensStream(name.substring(9));
		}
		else if(name.startsWith("http://") || name.startsWith("https://") || name.startsWith("socket://"))
		{
			Connection c = open(name, READ);
			InputStream i = ((InputConnection) c).openInputStream();
			if (i == null) { c.close(); throw new IOException("cannot open " + name); }
			return i;
		}
		else
		{
			//return Mobile.getPlatform().loader.getMIDletResourceAsStream(name); // possible
			System.out.println("Faked InputStream for "+name); // just in case //
			return new fakeIS();
		}
	}


	public static DataInputStream openDataInputStream(String name) throws IOException
	{
		InputStream i = openInputStream(name);
		if (i == null) throw new IOException("cannot open " + name);
		return new DataInputStream(i);
	}

	// ------------------------------------------------------------------
	// Real Connector.open() (v1.5.6).  FreeJ2ME originally had all of these
	// commented out, so any MIDlet that used Connector.open(...) died with
	// NoSuchMethodError at startup (many large / online games do).
	// ------------------------------------------------------------------

	public static Connection open(String name) throws IOException
	{
		return open(name, READ_WRITE, false);
	}

	public static Connection open(String name, int mode) throws IOException
	{
		return open(name, mode, false);
	}

	public static Connection open(String name, int mode, boolean timeouts) throws IOException
	{
		if (name == null) throw new IllegalArgumentException("name is null");
		if (name.startsWith("sms://"))
		{
			/* v0.1.12: offline simulated SMS connection (sends succeed + a
			 * payment-confirmation reply is queued) instead of throwing
			 * ConnectionNotFoundException on every sms:// payment attempt. */
			return new javax.wireless.messaging.LocalSmsConnection(name);
		}
		if (name.startsWith("http://") || name.startsWith("https://"))
		{
			return new org.recompile.mobile.MobileHttpConnection(name, mode, timeouts);
		}
		if (name.startsWith("socket://"))
		{
			String rest = name.substring("socket://".length());
			int slash = rest.indexOf('/');
			if (slash >= 0) rest = rest.substring(0, slash);
			int colon = rest.lastIndexOf(':');
			String host = colon >= 0 ? rest.substring(0, colon) : rest;
			int port = 0;
			try { if (colon >= 0) port = Integer.parseInt(rest.substring(colon + 1)); }
			catch (NumberFormatException e) { throw new ConnectionNotFoundException("bad socket URL: " + name); }
			return new org.recompile.mobile.MobileSocketConnection(host, port, timeouts);
		}
		System.out.println("Connector.open: unsupported protocol: " + name);
		throw new ConnectionNotFoundException("protocol not supported: " + name);
	}

	public static DataOutputStream openDataOutputStream(String name) throws IOException
	{
		return new DataOutputStream(openOutputStream(name));
	}

	public static OutputStream openOutputStream(String name) throws IOException
	{
		Connection c = open(name, WRITE);
		if (c instanceof OutputConnection)
		{
			OutputStream o = ((OutputConnection) c).openOutputStream();
			if (o != null) return o;
		}
		c.close();
		throw new IOException("cannot open output: " + name);
	}


	// fake inputstream 
	private static class fakeIS extends InputStream
	{
		public int avaliable() { return 0; }

		public void close() { }

		public void mark() { }

		public boolean markSupported() { return false; }

		public int read() { return 0; }

		public int read(byte[] b) { return 0; }
		
		public int read(byte[] b, int off, int len) { return 0; }

		public void reset() { }

		public long skip(long n) { return (long)0; }
	}

}
