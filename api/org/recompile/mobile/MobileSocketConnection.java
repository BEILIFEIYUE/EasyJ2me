package org.recompile.mobile;

import java.io.InputStream;
import java.io.OutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.net.InetSocketAddress;
import java.net.Socket;
import javax.microedition.io.SocketConnection;

/**
 * Minimal MIDP SocketConnection on top of java.net.Socket (v1.5.6).
 * Used by games that connect with Connector.open("socket://host:port").
 */
public class MobileSocketConnection implements SocketConnection
{
    private final String host;
    private final int port;
    private final boolean timeouts;
    private Socket socket;
    private InputStream in;
    private OutputStream out;
    private boolean closed = false;

    public MobileSocketConnection(String host, int port, boolean timeouts)
    {
        this.host = host;
        this.port = port;
        this.timeouts = timeouts;
    }

    private Socket socket() throws IOException
    {
        if (closed) throw new IOException("connection closed");
        if (socket == null)
        {
            Socket s = new Socket();
            s.connect(new InetSocketAddress(host, port), timeouts ? 5000 : 15000);
            socket = s;
        }
        return socket;
    }

    public String getAddress() { return host; }
    public int getPort() { return port; }

    public String getLocalAddress()
    {
        try { return socket().getLocalAddress().getHostAddress(); } catch (Exception e) { return "127.0.0.1"; }
    }

    public int getLocalPort()
    {
        try { return socket().getLocalPort(); } catch (Exception e) { return -1; }
    }

    public int getSocketOption(byte option) { return -1; }

    public void setSocketOption(byte option, int value)
    {
        try
        {
            Socket s = socket();
            if (option == DELAY) s.setTcpNoDelay(value != 0);
            else if (option == KEEPALIVE) s.setKeepAlive(value != 0);
            else if (option == LINGER) s.setSoLinger(value > 0, value);
            else if (option == RCVBUF) s.setReceiveBufferSize(value);
            else if (option == SNDBUF) s.setSendBufferSize(value);
        }
        catch (Exception e) { }
    }

    public InputStream openInputStream()
    {
        if (in != null) return in;
        try { in = socket().getInputStream(); }
        catch (Exception e) { System.out.println("socket openInputStream: " + e); }
        return in;
    }

    public OutputStream openOutputStream()
    {
        if (out != null) return out;
        try { out = socket().getOutputStream(); }
        catch (Exception e) { System.out.println("socket openOutputStream: " + e); }
        return out;
    }

    public DataInputStream openDataInputStream()
    {
        InputStream i = openInputStream();
        return i == null ? null : new DataInputStream(i);
    }

    public DataOutputStream openDataOutputStream()
    {
        OutputStream o = openOutputStream();
        return o == null ? null : new DataOutputStream(o);
    }

    public void close()
    {
        closed = true;
        try { if (in != null) in.close(); } catch (Exception e) { }
        try { if (out != null) out.close(); } catch (Exception e) { }
        try { if (socket != null) socket.close(); } catch (Exception e) { }
    }
}
