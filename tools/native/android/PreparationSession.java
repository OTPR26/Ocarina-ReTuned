// SPDX-License-Identifier: GPL-2.0-or-later
package org.triaevum.android;

import java.io.File;
import java.io.IOException;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.channels.OverlappingFileLockException;
import java.nio.file.Files;
import java.nio.file.FileVisitResult;
import java.nio.file.Path;
import java.nio.file.SimpleFileVisitor;
import java.nio.file.StandardOpenOption;
import java.nio.file.attribute.BasicFileAttributes;

/** The OS releases this lock if either isolated worker process is killed. */
final class PreparationSession implements AutoCloseable {
    private final FileChannel channel;
    private final FileLock lock;
    private final File directory;
    private PreparationSession(FileChannel channel, FileLock lock, File directory) {
        this.channel = channel;
        this.lock = lock;
        this.directory = directory;
    }
    static PreparationSession acquire(File directory) throws IOException {
        if(!directory.isDirectory()&&!directory.mkdirs())throw new IOException("Game storage is unavailable");
        File file=new File(directory,".preparation-session.lock");
        if(Files.isSymbolicLink(file.toPath()))throw new IOException("Invalid preparation session file");
        FileChannel channel=FileChannel.open(file.toPath(),StandardOpenOption.CREATE,StandardOpenOption.WRITE);
        try {
            FileLock lock=channel.tryLock();
            if(lock==null)throw new IOException("Another game preparation or model import is running");
            return new PreparationSession(channel, lock, directory);
        } catch(OverlappingFileLockException error) {
            channel.close(); throw new IOException("Another game preparation or model import is running");
        } catch(IOException | RuntimeException error) { channel.close(); throw error; }
    }

    void recoverInterruptedPreparation(File appFiles) throws IOException {
        if (!lock.isValid()) throw new IOException("Game preparation session is closed");
        try {
            // The OS lock excludes every preparation and model worker. Only
            // remove their reserved staging files and the legacy Python lock.
            Files.deleteIfExists(new File(directory, ".rom-setup.lock").toPath());
            File[] work = directory.listFiles((parent, name) -> name.matches("\\.rom-setup-[a-z0-9_]{8}"));
            if (work != null) for (File partial : work) {
                Files.walkFileTree(partial.toPath(), new SimpleFileVisitor<Path>() {
                    @Override public FileVisitResult visitFile(Path file, BasicFileAttributes attributes) throws IOException {
                        Files.deleteIfExists(file);
                        return FileVisitResult.CONTINUE;
                    }
                    @Override public FileVisitResult postVisitDirectory(Path folder, IOException error) throws IOException {
                        if (error != null) throw error;
                        Files.deleteIfExists(folder);
                        return FileVisitResult.CONTINUE;
                    }
                });
            }
            File[] romCopies = appFiles.listFiles((parent, name) ->
                name.matches("\\.rom-input-[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}\\.cci"));
            if (romCopies != null) for (File copy : romCopies) Files.deleteIfExists(copy.toPath());
        } catch (IOException error) {
            throw new IOException("Interrupted game preparation could not be cleared. Restart the app and try again.", error);
        }
    }

    @Override public void close() throws IOException {
        try { lock.release(); } finally { channel.close(); }
    }
}
