"""Exercise production installer migration and corrupt-asset failure on a host JVM."""
from pathlib import Path
import os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp)
 sources={
 'android/content/Context.java': '''package android.content;
public class Context {
 private final android.content.res.AssetManager assets;
 public Context(String root) { assets = new android.content.res.AssetManager(root); }
 public android.content.res.AssetManager getAssets() { return assets; }
}''',
 'android/content/res/AssetManager.java': '''package android.content.res;
public class AssetManager {
 private final java.nio.file.Path root;
 public AssetManager(String root) { this.root = java.nio.file.Path.of(root); }
 public java.io.InputStream open(String name) throws java.io.IOException {
   return java.nio.file.Files.newInputStream(root.resolve(name));
 }
}''',
 'chat/buku/skate3/BundleTest.java': '''package chat.buku.skate3;
import java.nio.file.*;
public class BundleTest {
 public static void main(String[] args) throws Exception {
  Path game=Path.of(args[1]); Path old=game.resolve("mods/penguin");
  Files.createDirectories(old); Files.writeString(old.resolve("custom.txt"),"preserve me");
  Files.writeString(old.resolve("base.obj"),"old model");
  try { BundledMods.installSeiyu(new android.content.Context(args[1]),game);
    throw new AssertionError("Missing assets accepted");
  } catch (java.io.IOException expected) {}
  assert Files.readString(old.resolve("base.obj")).equals("old model");
  android.content.Context context=new android.content.Context(args[0]);
  BundledMods.installSeiyu(context,game);
  assert BundledMods.isSeiyuReady(game);
  try(var dirs=Files.list(game.resolve("mods"))) {
   Path backup=dirs.filter(x->x.getFileName().toString().startsWith("penguin-backup-")).findFirst().orElseThrow();
   assert Files.readString(backup.resolve("custom.txt")).equals("preserve me");
  }
  BundledMods.installSeiyu(context,game);
  Files.writeString(old.resolve("base.skin"),"bad skin");
  assert !BundledMods.isSeiyuReady(game);
  BundledMods.installSeiyu(context,game);
  assert BundledMods.isSeiyuReady(game);
  System.out.println("PASS migration, missing-asset rollback, custom backup, skin repair, repeat install");
 }
}'''}
 for name,text in sources.items():
  f=p/name; f.parent.mkdir(parents=True,exist_ok=True); f.write_text(text)
 java=Path(os.environ.get('JAVA_HOME','/opt/homebrew/opt/openjdk@17/libexec/openjdk.jdk/Contents/Home'))/'bin'
 subprocess.run([str(java/'javac'),'-d',str(p),str(root/'android/app/src/main/java/chat/buku/skate3/BundledMods.java'),*[str(p/n) for n in sources]],check=True)
 subprocess.run([str(java/'java'),'-ea','-cp',str(p),'chat.buku.skate3.BundleTest',str(root/'android/app/src/main/assets'),str(p/'game')],check=True)
