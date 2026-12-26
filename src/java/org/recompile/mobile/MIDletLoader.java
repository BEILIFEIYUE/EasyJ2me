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

	EasyJ2me patch (see README.md): the original loader called System.exit(0)
	when a MIDlet failed to construct or start, which killed the whole armed
	emulator on the handheld.  This copy keeps the original loading,
	instrumentation and property logic and instead reports lifecycle failure
	through getFailure() so the native front end stays alive and returns to
	the program library.
*/
package org.recompile.mobile;


import java.io.InputStream;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.io.ByteArrayOutputStream;
import java.io.ByteArrayInputStream;
import java.io.IOException;

import java.net.URL;
import java.net.URLClassLoader;

import java.lang.ClassLoader;
import java.lang.reflect.Constructor;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;

import java.util.HashMap;
import java.util.ArrayList;

import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.ClassAdapter;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.MethodAdapter;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;

import javax.microedition.lcdui.*;
import javax.microedition.midlet.*;
import javax.microedition.io.*;
import javax.microedition.midlet.MIDletStateChangeException;

public class MIDletLoader extends URLClassLoader
{
	public String name;
	public String icon;
	private String className;

	public String suitename;

	private Class<?> mainClass;
	private MIDlet mainInst;

	private HashMap<String, String> properties = new HashMap<String, String>(32);

	private volatile String failure = null;

	public String getFailure()
	{
		return failure;
	}

	public String getClassName()
	{
		return className;
	}

	public MIDletLoader(URL urls[])
	{
		super(urls);

		try
		{
			System.setProperty("microedition.platform", "j2me");
			System.setProperty("microedition.profiles", "MIDP-2.0");
			System.setProperty("microedition.configuration", "CLDC-1.0");
			System.setProperty("microedition.locale", "en-US");
			System.setProperty("microedition.encoding", "file.encoding");
		}
		catch (Exception e)
		{
			System.out.println("Can't add CLDC System Properties");
		}

		try
		{
			loadManifest();

			properties.put("microedition.platform", "j2me");
			properties.put("microedition.profiles", "MIDP-2.0");
			properties.put("microedition.configuration", "CLDC-1.0");
			properties.put("microedition.locale", "en-US");
			properties.put("microedition.encoding", "file.encoding");
		}
		catch (Exception e)
		{
			System.out.println("Can't Read Manifest!");
			return;
		}

	}

	public void start() throws MIDletStateChangeException
	{
		Method start = null;

		if(className == null)
		{
			// MANIFEST.MF is missing or has no MIDlet-1 attribute.
			failure = "Missing MIDlet-1 in MANIFEST.MF";
			return;
		}

		try
		{
			mainClass = loadClass(className, true);

			Constructor constructor;
			constructor = mainClass.getConstructor();
			constructor.setAccessible(true);

			MIDlet.initAppProperties(properties);
			mainInst = (MIDlet)constructor.newInstance();
		}
		catch (Throwable e)
		{
			System.out.println("Problem Constructing " + name + " class: " +className);
			System.out.println("Reason: "+e);
			e.printStackTrace();
			failure = "MIDlet construction failed: " + describeFailure(e);
			return;
		}

		try
		{
			while (start == null)
			{
				try
				{
					start = mainClass.getDeclaredMethod("startApp");
					start.setAccessible(true);
				}
				catch (NoSuchMethodException e)
				{
					mainClass = mainClass.getSuperclass();
					if (mainClass == null || mainClass == MIDlet.class)
					{
						throw e;
					}

					mainClass = loadClass(mainClass.getName(), true);
				}
			}
		}
		catch (Throwable e)
		{
			System.out.println("Can't Find startApp Method");
			e.printStackTrace();
			failure = "startApp not found: " + e;
			return;
		}

		try
		{
			start.invoke(mainInst);
		}
		catch (Throwable e)
		{
			e.printStackTrace();
			failure = "startApp failed: " + describeFailure(e);
		}
	}

	/** Unwraps reflection wrappers so the on-screen error shows the real cause. */
	private static String describeFailure(Throwable e)
	{
		Throwable c = e;
		for (int depth = 0; depth < 8; depth++)
		{
			if ((c instanceof java.lang.reflect.InvocationTargetException ||
			     c instanceof ExceptionInInitializerError ||
			     c instanceof java.lang.reflect.UndeclaredThrowableException) && c.getCause() != null)
				c = c.getCause();
			else break;
		}
		// v0.1.3: keep the on-screen message to the exception chain; the full stack
		// trace stays in host.log / easyj2me-last.log.
		StringBuilder sb = new StringBuilder();
		sb.append(e);
		if (c != e) sb.append(" -> ").append(c);
		return sb.toString();
	}

	private void loadManifest()
	{
		String resource = "META-INF/MANIFEST.MF";
		URL url = findResource(resource);
		if(url==null)
		{
			resource = "meta-inf/MANIFEST.MF";
			url = findResource(resource);
			if(url==null)
			{
				resource = "META-INF/manifest.fm";
				url = findResource(resource);
				if(url==null)
				{
					resource = "meta-inf/manifest.fm";
					url = findResource(resource);
					if(url==null)
					{
						return;
					}
				}
			}
		}

		String line;
		String[] parts;
		int split;
		String key;
		String value;
		try
		{
			InputStream is = url.openStream();
			BufferedReader br = new BufferedReader(new InputStreamReader(is));

			ArrayList<String> lines = new ArrayList<String>();
			while ((line = br.readLine()) != null)
			{
				if(line.startsWith(" "))
				{
					if(lines.isEmpty()) { continue; }
					line = lines.get(lines.size()-1) + line.trim();
					lines.remove(lines.size()-1);
				}
				lines.add(line);
			}
			br.close();

			for (int i=0; i<lines.size(); i++)
			{
				line = lines.get(i);
				if(line.startsWith("MIDlet-1:"))
				{
					System.out.println(line);
					line = line.substring(9);
					parts = line.split(",");
					if(parts.length == 3)
					{
						name = parts[0].trim();
						icon = parts[1].trim();
						className = parts[2].trim();
						suitename = name;
					}
				}

				split = line.indexOf(":");
				if(split>0)
				{
					key = line.substring(0, split).trim();
					value = line.substring(split+1).trim();
					properties.put(key, value);
				}
			}
			// for RecordStore, remove illegal chars from name
			if(suitename != null)
			{
				suitename = suitename.replace(":","");
			}
		}
		catch (Exception e)
		{
			System.out.println("Can't Read Jar Manifest!");
			e.printStackTrace();
		}
	}


	public InputStream getResourceAsStream(String resource)
	{
		URL url;

		if(resource.startsWith("/"))
		{
			resource = resource.substring(1);
		}

		try
		{
			url = findResource(resource);
			// Read all bytes, return ByteArrayInputStream //
			InputStream stream = url.openStream();

			ByteArrayOutputStream buffer = new ByteArrayOutputStream();
			int count=0;
			byte[] data = new byte[4096];
			while (count!=-1)
			{
				count = stream.read(data);
				if(count!=-1) { buffer.write(data, 0, count); }
			}
			stream.close();
			return new ByteArrayInputStream(buffer.toByteArray());
		}
		catch (Exception e)
		{
			System.out.println(resource + " Not Found");
			return super.getResourceAsStream(resource);
		}
	}


	public URL getResource(String resource)
	{
		if(resource.startsWith("/"))
		{
			resource = resource.substring(1);
		}
		try
		{
			URL url = findResource(resource);
			return url;
		}
		catch (Exception e)
		{
			System.out.println(resource + " Not Found");
			return super.getResource(resource);
		}
	}

	/*
		********  loadClass Modifies Methods with ObjectWeb ASM  ********
		Replaces java.lang.Class.getResourceAsStream calls with calls
		to Mobile.getResourceAsStream which calls
		MIDletLoader.getResourceAsStream(class, string)
	*/

	public InputStream getMIDletResourceAsStream(String resource)
	{
		URL url = getResource(resource);

		// Read all bytes, return ByteArrayInputStream //
		try
		{
			InputStream stream = url.openStream();

			ByteArrayOutputStream buffer = new ByteArrayOutputStream();
			int count=0;
			byte[] data = new byte[4096];
			while (count!=-1)
			{
				count = stream.read(data);
				if(count!=-1) { buffer.write(data, 0, count); }
			}
			stream.close();
			return new ByteArrayInputStream(buffer.toByteArray());
		}
		catch (Exception e)
		{
			return super.getResourceAsStream(resource);
		}
	}

	public byte[] getMIDletResourceAsByteArray(String resource)
	{
		URL url = getResource(resource);

		try
		{
			InputStream stream = url.openStream();

			ByteArrayOutputStream buffer = new ByteArrayOutputStream();
			int count=0;
			byte[] data = new byte[4096];
			while (count!=-1)
			{
				count = stream.read(data);
				if(count!=-1) { buffer.write(data, 0, count); }
			}
			stream.close();
			return buffer.toByteArray();
		}
		catch (Exception e)
		{
			System.out.println(resource + " Not Found");
			return new byte[0];
		}
	}


	private static boolean isHostClass(String name)
	{
		return name.startsWith("java.") || name.startsWith("javax.") || name.startsWith("com.nokia") ||
			name.startsWith("com.mascotcapsule") || name.startsWith("com.samsung") || name.startsWith("sun.") ||
			name.startsWith("com.siemens") || name.startsWith("org.recompile") || name.startsWith("org.objectweb");
	}

	public Class loadClass(String name) throws ClassNotFoundException
	{
		return loadClass(name, false);
	}

	/* Game speed: the JVM and MIDletLoader.start() both resolve classes through
	 * the two-argument loadClass, so the main class and its superclasses were
	 * loaded uninstrumented before.  Instrumenting here covers every MIDlet
	 * class, including the one that usually holds the game loop. */
	protected Class<?> loadClass(String name, boolean resolve) throws ClassNotFoundException
	{
		if(isHostClass(name))
		{
			return super.loadClass(name, resolve);
		}

		synchronized (getClassLoadingLock(name))
		{
			Class<?> loaded = findLoadedClass(name);
			if(loaded != null) return loaded;

			String resource = name.replace(".", "/") + ".class";
			InputStream stream = super.getResourceAsStream(resource);
			if(stream == null)
			{
				/* Not in the MIDlet's JAR: let the parent find it. */
				return super.loadClass(name, resolve);
			}

			byte[] raw;
			try
			{
				raw = readAll(stream);
			}
			catch (Exception e)
			{
				throw new ClassNotFoundException(name, e);
			}
			finally
			{
				try { stream.close(); } catch (Exception e) { }
			}

			byte[] code;
			try
			{
				code = instrument(raw);
			}
			catch (Throwable t)
			{
				code = raw;
			}

			Class<?> defined;
			try
			{
				defined = defineClass(name, code, 0, code.length);
			}
			catch (LinkageError e)
			{
				if(code == raw) throw new ClassNotFoundException(name, e);
				/* An instrumented class the JVM rejects must not take the game
				 * down: run this class at normal speed instead. */
				System.out.println("Instrumented class rejected, using original "+name);
				defined = defineClass(name, raw, 0, raw.length);
			}
			if(resolve) resolveClass(defined);
			return defined;
		}
	}


/* **************************************************************
 * Special Siemens Stuff
 * ************************************************************** */

	public InputStream getMIDletResourceAsSiemensStream(String resource)
	{
		URL url = getResource(resource);

		try
		{
			InputStream stream = url.openStream();

			ByteArrayOutputStream buffer = new ByteArrayOutputStream();
			int count=0;
			byte[] data = new byte[4096];
			while (count!=-1)
			{
				count = stream.read(data);
				if(count!=-1) { buffer.write(data, 0, count); }
			}
			stream.close();
			return new SiemensInputStream(buffer.toByteArray());
		}
		catch (Exception e)
		{
			return super.getResourceAsStream(resource);
		}
	}

	private class SiemensInputStream extends InputStream
	{
		private ByteArrayInputStream iostream;

		public SiemensInputStream(byte[] data)
		{
			iostream = new ByteArrayInputStream(data);
		}

		public int read()
		{
			int t = iostream.read();
			if (t == -1) { return 0; }
			return t;
		}
		public int read(byte[] b, int off, int len)
		{
			int t = iostream.read(b, off, len);
			if (t == -1) { return 0; }
			return t;
		}
	}


/* **************************************************************
 * Instrumentation
 * ************************************************************** */

	private static byte[] readAll(InputStream stream) throws IOException
	{
		ByteArrayOutputStream bo = new ByteArrayOutputStream();
		byte[] buf = new byte[8192];
		int n;
		while ((n = stream.read(buf)) > 0) bo.write(buf, 0, n);
		return bo.toByteArray();
	}

	private byte[] instrument(byte[] raw) throws Exception
	{
		// v1.5.10: skip ASM entirely when the constant pool has none of the
		// strings the visitor below rewrites.  Parsing + rewriting every class
		// with ASM was a big chunk of the slow class-loading time on the
		// handheld.
		boolean needsResource = containsAscii(raw, "getResourceAsStream");
		boolean needsClock = containsAscii(raw, "currentTimeMillis") || containsAscii(raw, "nanoTime")
				|| containsAscii(raw, "sleep") || containsAscii(raw, "java/util/Timer");
		if (!needsResource && !needsClock) return raw;
		/* The bundled ASM only knows class files up to Java 8; rewriting a newer
		 * one (nest attributes, for instance) produces a class the JVM rejects,
		 * so those classes are left untouched and run at normal speed. */
		if (raw.length > 7 && ((raw[6] & 0xFF) << 8 | (raw[7] & 0xFF)) > 52) return raw;
		ClassReader reader = new ClassReader(raw);
		ClassWriter writer = new ClassWriter(0);
		ClassVisitor visitor = new ASMVisitor(writer);
		reader.accept(visitor, 0);
		return writer.toByteArray();
	}

	private static boolean containsAscii(byte[] data, String text)
	{
		int n = text.length();
		if (n == 0) return true;
		outer:
		for (int i = 0; i <= data.length - n; i++)
		{
			for (int j = 0; j < n; j++)
			{
				if ((data[i + j] & 0xFF) != text.charAt(j)) continue outer;
			}
			return true;
		}
		return false;
	}

	private class ASMVisitor extends ClassAdapter
	{
		public ASMVisitor(ClassVisitor visitor)
		{
			super(visitor);
		}

		public void visit(final int version, final int access, final String name, final String signature, final String superName, final String[] interfaces)
		{
			super.visit(version, access, name, signature, superName, interfaces);
		}

		public MethodVisitor visitMethod(final int access, final String name, final String desc, final String signature, final String[] exceptions)
		{
			return new ASMMethodVisitor(super.visitMethod(access, name, desc, signature, exceptions));
		}

		private class ASMMethodVisitor extends MethodAdapter implements Opcodes
		{
			public ASMMethodVisitor(MethodVisitor visitor)
			{
				super(visitor);
			}

			public void visitTypeInsn(int opcode, String type)
			{
				/* Game speed: "new java.util.Timer()" instantiates VirtualTimer,
				 * which IS-A Timer, so every descriptor stays valid. */
				if(opcode == NEW && type.equals("java/util/Timer"))
				{
					mv.visitTypeInsn(opcode, "org/recompile/mobile/VirtualTimer");
				}
				else
				{
					mv.visitTypeInsn(opcode, type);
				}
			}

			public void visitMethodInsn(int opcode, String owner, String name, String desc)
			{
				if(opcode == INVOKEVIRTUAL && name.equals("getResourceAsStream") && owner.equals("java/lang/Class"))
				{
					mv.visitMethodInsn(INVOKESTATIC, "org/recompile/mobile/Mobile", name, "(Ljava/lang/Class;Ljava/lang/String;)Ljava/io/InputStream;");
				}
				else if(opcode == INVOKESTATIC && owner.equals("java/lang/System")
						&& (name.equals("currentTimeMillis") || name.equals("nanoTime")) && desc.equals("()J"))
				{
					mv.visitMethodInsn(INVOKESTATIC, "org/recompile/mobile/VirtualClock", name, desc);
				}
				else if(opcode == INVOKESTATIC && owner.equals("java/lang/Thread") && name.equals("sleep")
						&& (desc.equals("(J)V") || desc.equals("(JI)V")))
				{
					mv.visitMethodInsn(INVOKESTATIC, "org/recompile/mobile/VirtualClock", name, desc);
				}
				else if(opcode == INVOKESPECIAL && owner.equals("java/util/Timer") && name.equals("<init>"))
				{
					mv.visitMethodInsn(opcode, "org/recompile/mobile/VirtualTimer", name, desc);
				}
				else
				{
					mv.visitMethodInsn(opcode, owner, name, desc);
				}
			}
		}
	}
}
