package chat.buku.skate3;

import android.content.Context;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;

/** Installs character files that are intentionally shipped inside the APK. */
final class BundledMods {
    private static final String SEIYU_VERSION = "2.0.0-rayman.1";
    private static final String[] FILES = {"base.obj", "base.skin", "texture_diffuse.png"};
    private static final long[] SIZES = {194575L, 88000L, 3640247L};
    private static final String[] HASHES = {
        "668802273503650ba1edc1b201410e13030b4fd1fe3bf28c7794e0e6b485e8c5",
        "734d91a5ebd49ff7c628f1c71bfa0acb6129a1fafe4d9bf6761a9233eebc1557",
        "c813b41305bd4f461503d095c890300a59e56cf9f87a2657456f5586eb843ae4"
    };
    private static final String VERSION_MARKER = ".bundled-seiyu-version";

    private BundledMods() {}

    static boolean isSeiyuReady(Path gameRoot) {
        Path target = gameRoot.resolve("mods/penguin");
        try {
            Path marker = target.resolve(VERSION_MARKER);
            if (!Files.isRegularFile(marker) ||
                    !new String(Files.readAllBytes(marker), StandardCharsets.UTF_8)
                        .trim().equals(SEIYU_VERSION)) {
                return false;
            }
            for (int i = 0; i < FILES.length; i++) {
                if (!verified(target.resolve(FILES[i]), SIZES[i], HASHES[i])) return false;
            }
            return true;
        } catch (IOException exception) {
            return false;
        }
    }

    static synchronized void installSeiyu(Context context, Path gameRoot) throws IOException {
        if (isSeiyuReady(gameRoot)) return;
        Path mods = gameRoot.resolve("mods");
        Files.createDirectories(mods);
        Path target = mods.resolve("penguin");
        Path staging = Files.createTempDirectory(mods, ".seiyu-rayman-install-");
        Path backup = null;
        boolean published = false;
        try {
            for (int i = 0; i < FILES.length; i++) {
                copyVerified(context, "mods/seiyu/" + FILES[i], staging.resolve(FILES[i]),
                             SIZES[i], HASHES[i]);
            }
            Files.write(staging.resolve(VERSION_MARKER),
                        (SEIYU_VERSION + "\n").getBytes(StandardCharsets.UTF_8),
                        StandardOpenOption.CREATE_NEW);
            // Keep the entire previous character (including custom files) recoverable.
            // Publish a complete directory, never a mixture of old and new skin files.
            if (Files.exists(target)) {
                backup = Files.createTempDirectory(mods, "penguin-backup-");
                Files.delete(backup);
                Files.move(target, backup);
            }
            try {
                Files.move(staging, target);
                published = true;
            } catch (IOException exception) {
                if (backup != null) Files.move(backup, target);
                throw exception;
            }
        } finally {
            if (!published) {
                for (String name : FILES) Files.deleteIfExists(staging.resolve(name));
                Files.deleteIfExists(staging.resolve(VERSION_MARKER));
                Files.deleteIfExists(staging);
            }
        }
        if (!isSeiyuReady(gameRoot)) {
            throw new IOException("The bundled Seiyu files did not pass final verification.");
        }
    }

    private static void copyVerified(Context context, String asset, Path destination,
                                     long expectedSize, String expectedHash) throws IOException {
        MessageDigest digest = sha256Digest();
        long copied = 0;
        byte[] buffer = new byte[256 * 1024];
        Files.deleteIfExists(destination);
        try (InputStream input = context.getAssets().open(asset);
             OutputStream output = Files.newOutputStream(destination,
                 StandardOpenOption.CREATE_NEW)) {
            for (;;) {
                int read = input.read(buffer);
                if (read < 0) break;
                copied += read;
                if (copied > expectedSize) {
                    throw new IOException("The bundled " + asset + " is unexpectedly large.");
                }
                output.write(buffer, 0, read);
                digest.update(buffer, 0, read);
            }
        } catch (IOException exception) {
            Files.deleteIfExists(destination);
            throw exception;
        }
        if (copied != expectedSize || !hex(digest.digest()).equals(expectedHash)) {
            Files.deleteIfExists(destination);
            throw new IOException("The bundled " + asset + " failed verification.");
        }
    }

    private static boolean verified(Path path, long expectedSize, String expectedHash)
            throws IOException {
        if (!Files.isRegularFile(path) || Files.size(path) != expectedSize) return false;
        MessageDigest digest = sha256Digest();
        byte[] buffer = new byte[256 * 1024];
        try (InputStream input = Files.newInputStream(path)) {
            for (;;) {
                int read = input.read(buffer);
                if (read < 0) break;
                digest.update(buffer, 0, read);
            }
        }
        return hex(digest.digest()).equals(expectedHash);
    }

    private static MessageDigest sha256Digest() throws IOException {
        try {
            return MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException exception) {
            throw new IOException("SHA-256 is unavailable.", exception);
        }
    }

    private static String hex(byte[] bytes) {
        StringBuilder output = new StringBuilder(bytes.length * 2);
        for (byte value : bytes) output.append(String.format("%02x", value & 0xff));
        return output.toString();
    }
}
