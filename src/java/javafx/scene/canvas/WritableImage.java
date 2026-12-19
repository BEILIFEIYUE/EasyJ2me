/*
 * EasyJ2me compatibility stub.
 *
 * The full Zulu Windows JDK (used to preview the app on a workstation) ships
 * the JavaFX stubs, so the JVM refuses to start without their native toolkit.
 * The embedded Java 8 JRE on the handheld has no JavaFX at all, so this tiny
 * jar-local class is the only javafx type the Java runtime will ever see.
 * Nothing in EasyJ2me calls it.
 */
package javafx.scene.canvas;

/** Minimal stand-in for JavaFX's WritableImage (see the package comment). */
public class WritableImage
{
	private final int width;
	private final int height;

	public WritableImage(int width, int height)
	{
		this.width = width;
		this.height = height;
	}

	public double getWidth() { return width; }
	public double getHeight() { return height; }
	public Object getPixelWriter() { return null; }
}
