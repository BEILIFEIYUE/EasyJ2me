package org.recompile.mobile;

import java.io.InputStream;
import java.io.OutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URLConnection;
import java.util.Enumeration;
import java.util.Hashtable;
import javax.microedition.io.HttpConnection;

/**
 * Minimal MIDP HttpConnection on top of java.net.HttpURLConnection.
 *
 * Added in v1.5.6 together with Connector.open(): FreeJ2ME's Connector had all
 * the open() methods commented out, so games that use Connector.open(...)
 * died with NoSuchMethodError at startup (many large/online games do).
 */
public class MobileHttpConnection implements HttpConnection
{
    private final String url;
    private final int mode;
    private final boolean timeouts;
    private HttpURLConnection conn;
    private InputStream in;
    private OutputStream out;
    private String method = HttpConnection.GET;
    private final Hashtable<String, String> props = new Hashtable<String, String>();
    private boolean closed = false;

    public MobileHttpConnection(String url, int mode, boolean timeouts)
    {
        this.url = url;
        this.mode = mode;
        this.timeouts = timeouts;
    }

    private HttpURLConnection connection() throws IOException
    {
        if (closed) throw new IOException("connection closed");
        if (conn == null)
        {
            URL u = new URL(url);
            URLConnection raw = u.openConnection();
            if (!(raw instanceof HttpURLConnection)) throw new IOException("not an HTTP URL: " + url);
            conn = (HttpURLConnection) raw;
            conn.setInstanceFollowRedirects(true);
            conn.setConnectTimeout(timeouts ? 5000 : 15000);
            conn.setReadTimeout(timeouts ? 8000 : 20000);
            conn.setUseCaches(false);
            conn.setDoInput(true);
            conn.setRequestMethod(method);
            for (Enumeration<String> e = props.keys(); e.hasMoreElements();)
            {
                String k = e.nextElement();
                conn.setRequestProperty(k, props.get(k));
            }
            if (!"GET".equals(method) && !"HEAD".equals(method)) conn.setDoOutput(true);
        }
        return conn;
    }

    public String getURL() { return url; }
    public String getProtocol() { try { return new URL(url).getProtocol(); } catch (Exception e) { return "http"; } }
    public String getHost() { try { return new URL(url).getHost(); } catch (Exception e) { return null; } }
    public int getPort() { try { return new URL(url).getPort(); } catch (Exception e) { return -1; } }
    public String getFile() { try { return new URL(url).getFile(); } catch (Exception e) { return null; } }
    public String getRef() { try { return new URL(url).getRef(); } catch (Exception e) { return null; } }
    public String getQuery() { try { return new URL(url).getQuery(); } catch (Exception e) { return null; } }

    public String getRequestMethod() { return method; }

    public void setRequestMethod(String m)
    {
        if (m == null) return;
        method = m;
    }

    public String getRequestProperty(String key)
    {
        if (key == null) return null;
        String v = props.get(key);
        if (v == null && conn != null)
        {
            try { v = conn.getRequestProperty(key); } catch (Exception e) { }
        }
        return v;
    }

    public void setRequestProperty(String key, String value)
    {
        if (key == null) return;
        if (value == null) props.remove(key); else props.put(key, value);
        try { if (conn != null) conn.setRequestProperty(key, value); } catch (Exception e) { }
    }

    public int getResponseCode()
    {
        try { return connection().getResponseCode(); }
        catch (Exception e) { System.out.println("http getResponseCode: " + e); return -1; }
    }

    public String getResponseMessage()
    {
        try { return connection().getResponseMessage(); }
        catch (Exception e) { return null; }
    }

    public String getHeaderField(String name)
    {
        try { return connection().getHeaderField(name); } catch (Exception e) { return null; }
    }

    public String getHeaderField(int n)
    {
        try { return connection().getHeaderField(n); } catch (Exception e) { return null; }
    }

    public String getHeaderFieldKey(int n)
    {
        try { return connection().getHeaderFieldKey(n); } catch (Exception e) { return null; }
    }

    public long getHeaderFieldDate(String name, long def)
    {
        try { return connection().getHeaderFieldDate(name, def); } catch (Exception e) { return def; }
    }

    public int getHeaderFieldInt(String name, int def)
    {
        try { return connection().getHeaderFieldInt(name, def); } catch (Exception e) { return def; }
    }

    public long getDate() { return getHeaderFieldDate("Date", 0); }
    public long getExpiration() { return getHeaderFieldDate("Expires", 0); }
    public long getLastModified() { try { return connection().getLastModified(); } catch (Exception e) { return 0; } }

    public long getLength()
    {
        try
        {
            HttpURLConnection c = connection();
            String cl = c.getHeaderField("Content-Length");
            if (cl != null)
            {
                try { return Long.parseLong(cl.trim()); } catch (NumberFormatException e) { }
            }
            return c.getContentLength();
        }
        catch (Exception e) { return -1; }
    }

    public String getType() { try { return connection().getContentType(); } catch (Exception e) { return null; } }
    public String getEncoding() { try { return connection().getContentEncoding(); } catch (Exception e) { return null; } }

    public InputStream openInputStream()
    {
        if (in != null) return in;
        try
        {
            HttpURLConnection c = connection();
            int rc = c.getResponseCode();
            in = rc >= 400 ? c.getErrorStream() : c.getInputStream();
            if (in == null) in = c.getErrorStream();
        }
        catch (Exception e) { System.out.println("http openInputStream: " + e); }
        return in;
    }

    public OutputStream openOutputStream()
    {
        if (out != null) return out;
        try { out = connection().getOutputStream(); }
        catch (Exception e) { System.out.println("http openOutputStream: " + e); }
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
        try { if (conn != null) conn.disconnect(); } catch (Exception e) { }
    }
}
