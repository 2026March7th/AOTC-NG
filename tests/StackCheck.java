final class StackCheck {
    private static native void check(Throwable pending);
    private static native void checkEmpty();

    private static void recurse(int depth) {
        if (depth > 0) {
            recurse(depth - 1);
            return;
        }
        check(null);
        RuntimeException marker = new RuntimeException("marker");
        try {
            check(marker);
            throw new AssertionError("lost pending exception");
        } catch (RuntimeException ex) {
            if (ex != marker) throw ex;
        }
    }

    public static void main(String[] args) {
        System.load(args[0]);
        recurse(96);
        checkEmpty();
    }
}
