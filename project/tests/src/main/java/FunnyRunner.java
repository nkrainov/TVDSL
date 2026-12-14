import java.io.File;
import java.lang.reflect.Method;

public final class FunnyRunner {
    private FunnyRunner() {}

    public static void main(String[] args) throws Exception {
        if (args.length < 2) {
            System.err.println("usage: FunnyRunner <ClassName> <function> [args...]");
            System.exit(2);
        }
        final String className = args[0];
        final String function = args[1];
        final String[] given = new String[args.length - 2];
        System.arraycopy(args, 2, given, 0, given.length);

        try (FunnyModule module = FunnyModule.load(className)) {
            final Method method = module.method(function, given.length);
            if (method == null) {
                System.err.println("FunnyRunner: unknown function '" + function + "' in " + className
                        + " (" + module.signature(function) + ")");
                System.exit(2);
            }
            if (given.length != method.getParameterCount()) {
                System.err.println("FunnyRunner: function '" + function + "' expects "
                        + method.getParameterCount() + " argument(s), got " + given.length);
                System.exit(2);
            }
            final Object[] callArgs = new Object[given.length];
            for (int i = 0; i < given.length; i++)
                callArgs[i] = method.getParameterTypes()[i] == int.class
                        ? (Object) Integer.valueOf(Integer.parseInt(given[i].trim()))
                        : (Object) ImmutableIntArray.of(parseArray(given[i]));
            print(module.call(function, callArgs));
        } catch (java.lang.reflect.InvocationTargetException e) {
            System.err.println("FunnyRunner: " + className + "." + function + ": " + e.getCause());
            System.exit(1);
        } catch (NumberFormatException e) {
            System.err.println("FunnyRunner: " + e);
            System.exit(1);
        } catch (Exception e) {
            System.err.println("FunnyRunner: " + className + "." + function + ": " + e);
            System.exit(2);
        }
    }

    private static void print(Object result) {
        if (result == null) return;
        if (result instanceof Integer) {
            System.out.println(result);
        } else if (result instanceof int[]) {
            for (int v : (int[]) result) System.out.println(v);
        } else {
            final int[] values = FunnyModule.array((ImmutableIntArray) result);
            final StringBuilder out = new StringBuilder("[");
            for (int i = 0; i < values.length; i++) {
                if (i > 0) out.append(", ");
                out.append(values[i]);
            }
            System.out.println(out.append("]"));
        }
    }

    private static int[] parseArray(String text) {
        final String s = text.trim();
        final String body = s.startsWith("[") && s.endsWith("]") && s.length() >= 2 ? s.substring(1, s.length() - 1) : s;
        if (body.isEmpty()) return new int[0];
        final String[] parts = body.split(",");
        final int[] data = new int[parts.length];
        for (int i = 0; i < parts.length; i++) data[i] = Integer.parseInt(parts[i].trim());
        return data;
    }
}
