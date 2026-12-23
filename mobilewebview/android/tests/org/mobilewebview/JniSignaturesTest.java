package org.mobilewebview;

import java.lang.invoke.MethodType;
import java.lang.reflect.Constructor;
import java.lang.reflect.Method;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.HashSet;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The C++ side finds MobileWebView's methods by name and signature at run time,
 * so a mismatch builds on both sides and leaves the method uncalled.
 */
public final class JniSignaturesTest {
    private static final Pattern LOOKUP = Pattern.compile(
        "GetMethodID\\(m_webViewClass,\\s*\"([^\"]+)\",\\s*((?:\"[^\"]*\"\\s*)+)\\)");

    public static void main(String[] args) throws Exception {
        String cpp = new String(Files.readAllBytes(Paths.get(args[0])), "UTF-8");
        Set<String> declared = declaredMethods();

        int lookups = 0;
        for (Matcher m = LOOKUP.matcher(cpp); m.find(); lookups++) {
            String wanted = m.group(1) + m.group(2).replaceAll("\"\\s*\"|\"|\\s", "");
            if (!declared.contains(wanted)) {
                throw new AssertionError("C++ looks up " + wanted + ", MobileWebView has no such method");
            }
        }
        if (lookups != cpp.split("GetMethodID\\(m_webViewClass", -1).length - 1 || lookups == 0) {
            throw new AssertionError("Read only " + lookups + " of the lookups in " + args[0]);
        }
        System.out.println("JniSignaturesTest passed: " + lookups + " lookups");
    }

    private static Set<String> declaredMethods() {
        Set<String> declared = new HashSet<>();
        for (Method method : MobileWebView.class.getDeclaredMethods()) {
            declared.add(method.getName()
                + MethodType.methodType(method.getReturnType(), method.getParameterTypes()).toMethodDescriptorString());
        }
        for (Constructor<?> constructor : MobileWebView.class.getDeclaredConstructors()) {
            declared.add("<init>"
                + MethodType.methodType(void.class, constructor.getParameterTypes()).toMethodDescriptorString());
        }
        return declared;
    }
}
