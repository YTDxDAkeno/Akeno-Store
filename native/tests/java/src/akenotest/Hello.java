// Akeno Gaming Hub - test game for the Java runtime (tests/java/run.sh).
// SPDX-License-Identifier: GPL-3.0-or-later
package akenotest;

import java.io.File;
import java.nio.file.Files;
import java.nio.file.Path;

public final class Hello {
    public static void main(String[] args) throws Exception {
        System.out.println("hello from " + System.getProperty("java.version") + " args=" + String.join("|", args));
        System.err.println("stderr line");
        // A class from the manifest's Class-Path (lib/dep.jar).
        System.out.println("dependency: " + akenodep.Dep.greet());
        // Saves go to user.home, the profile's saves folder.
        Path save = Path.of(System.getProperty("user.home"), "save.txt");
        Files.writeString(save, "saved");
        System.out.println("saved to " + save + " cwd=" + new File(".").getCanonicalPath());
        // A non-daemon thread outlives main(): the VM must wait for it.
        Thread worker = new Thread(() -> {
            try {
                Thread.sleep(300);
            } catch (InterruptedException ignored) {
            }
            System.out.println("worker done");
        });
        worker.start();
        String mode = args.length > 0 ? args[0] : "";
        if (mode.equals("exit")) {
            worker.join();
            System.exit(7);
        }
        if (mode.equals("throw"))
            throw new IllegalStateException("boom");
        System.out.println("main returns");
    }
}
