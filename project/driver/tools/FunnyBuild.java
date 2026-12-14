import jasmin.ClassFile;

import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.jar.Attributes;
import java.util.jar.JarEntry;
import java.util.jar.JarOutputStream;
import java.util.jar.Manifest;

/**
 * Сборка в одном процессе JVM: исходник Jasmin -> класс -> (при --jar) jar.
 * В jar попадает только сгенерированный класс; ImmutableIntArray остаётся в funny-runtime.jar.
 *
 *   FunnyBuild <source.j> <ClassName> --class <dir>
 *   FunnyBuild <source.j> <ClassName> --jar <out.jar>
 */
public final class FunnyBuild {

    private FunnyBuild() {}

    public static void main(String[] args) throws Exception {
        if (args.length < 4) {
            System.err.println("usage: FunnyBuild <source.j> <ClassName> (--class <dir> | --jar <out.jar>)");
            System.exit(2);
        }
        final String source = args[0];
        final String className = args[1];
        final ClassFile klass = new ClassFile();
        try (InputStream in = new FileInputStream(source)) {
            klass.readJasmin(in, source, false);
        } catch (Exception e) {
            System.err.println("jasmin: " + source + ": " + e.getMessage());
            System.exit(1);
        }
        if (klass.errorCount() > 0) {
            System.err.println("jasmin: " + source + ": " + klass.errorCount() + " error(s)");
            System.exit(1);
        }

        if ("--class".equals(args[2])) {
            try (OutputStream out = new FileOutputStream(args[3] + "/" + className + ".class")) {
                klass.write(out);
            }
            return;
        }
        if (!"--jar".equals(args[2])) {
            System.err.println("FunnyBuild: unknown mode");
            System.exit(2);
        }

        final Manifest manifest = new Manifest();
        final Attributes attributes = manifest.getMainAttributes();
        attributes.put(Attributes.Name.MANIFEST_VERSION, "1.0");
        attributes.putValue("Created-By", "Funny Compiler");

        try (JarOutputStream out = new JarOutputStream(new FileOutputStream(args[3]), manifest)) {
            final JarEntry classEntry = new JarEntry(className + ".class");
            classEntry.setMethod(JarEntry.DEFLATED);
            out.putNextEntry(classEntry);
            klass.write(out);
            out.closeEntry();
        }
    }
}
