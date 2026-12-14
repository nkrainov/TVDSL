import java.io.File;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.net.URL;
import java.net.URLClassLoader;
import java.util.ArrayList;
import java.util.List;

public final class FunnyModule implements AutoCloseable {
    private final ClassLoader loader;
    private final Class<?> klass;

    private FunnyModule(ClassLoader loader, Class<?> klass) {
        this.loader = loader;
        this.klass = klass;
    }

    public static FunnyModule load(String className) throws Exception {
        final ClassLoader loader = FunnyModule.class.getClassLoader();
        return new FunnyModule(loader, Class.forName(className, true, loader));
    }

    public static FunnyModule load(File moduleJar, String className) throws Exception {
        final ClassLoader loader = new URLClassLoader(new URL[] {moduleJar.toURI().toURL()},
                FunnyModule.class.getClassLoader());
        return new FunnyModule(loader, Class.forName(className, true, loader));
    }

    public List<String> functions() {
        final List<String> names = new ArrayList<>();
        for (Method m : klass.getMethods())
            if (Modifier.isStatic(m.getModifiers()) && m.getDeclaringClass() != Object.class) names.add(m.getName());
        return names;
    }

    public Method method(String function, int argc) {
        for (Method m : klass.getMethods())
            if (m.getName().equals(function) && Modifier.isStatic(m.getModifiers())
                    && m.getDeclaringClass() != Object.class && m.getParameterCount() == argc) return m;
        return null;
    }

    public String signature(String function) {
        final StringBuilder out = new StringBuilder();
        for (Method m : klass.getMethods()) {
            if (!m.getName().equals(function) || !Modifier.isStatic(m.getModifiers())) continue;
            if (out.length() > 0) out.append(", ");
            out.append(function).append('(');
            for (int i = 0; i < m.getParameterCount(); i++) {
                if (i > 0) out.append(", ");
                out.append(m.getParameterTypes()[i] == int.class ? "int" : m.getParameterTypes()[i].getSimpleName());
            }
            out.append(") -> ").append(m.getReturnType() == int.class ? "int" : m.getReturnType().getSimpleName());
        }
        return out.length() > 0 ? out.toString() : function + ": not found";
    }

    public Object call(String function, Object... args) throws Exception {
        final Method m = find(function, args);
        if (m == null) throw new NoSuchMethodException(klass.getName() + '.' + function);
        return m.invoke(null, args);
    }

    public static int[] array(ImmutableIntArray a) {
        final int[] out = new int[a.length()];
        for (int i = 0; i < out.length; i++) out[i] = a.get(i);
        return out;
    }

    private Method find(String function, Object[] args) {
        for (Method m : klass.getMethods()) {
            if (!m.getName().equals(function) || !Modifier.isStatic(m.getModifiers())) continue;
            if (m.getParameterCount() != args.length) continue;
            boolean matches = true;
            for (int i = 0; i < args.length && matches; i++) {
                final Class<?> p = m.getParameterTypes()[i];
                final Object a = args[i];
                matches = p == int.class ? a instanceof Integer : p.isInstance(a);
            }
            if (matches) return m;
        }
        return null;
    }

    @Override
    public void close() throws Exception {
        if (loader instanceof AutoCloseable) ((AutoCloseable) loader).close();
    }
}
