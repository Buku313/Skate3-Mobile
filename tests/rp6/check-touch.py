"""Run production touch classes against a small host Android API test double.

Checks input state and draw bounds, not Android event dispatch or GPU rendering.
Use the separate Android build and real-device checklist for those boundaries.
"""
import os
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET
from common import b, out

root = out / 'touch'
source = b / 'android/app/src/main/java/chat/buku/skate3'
stubs = {
    'android/content/SharedPreferences.java': '''package android.content;
import java.util.HashMap;
public class SharedPreferences {
  private final HashMap<String,Object> data = new HashMap<>();
  public boolean contains(String k) { return data.containsKey(k); }
  public boolean getBoolean(String k, boolean fallback) { return (Boolean)data.getOrDefault(k,fallback); }
  public int getInt(String k,int fallback) { return (Integer)data.getOrDefault(k,fallback); }
  public Editor edit() { return new Editor(); }
  public class Editor {
    public Editor putBoolean(String k, boolean v) { data.put(k,v); return this; }
    public Editor putInt(String k,int v) { data.put(k,v);return this; }
    public void apply() {}
  }
}''',
    'android/content/Context.java': '''package android.content;
import android.content.res.Resources;
import android.graphics.drawable.Drawable;
public class Context {
  public static final int MODE_PRIVATE=0;
  private final SharedPreferences prefs = new SharedPreferences();
  public final Resources resources = new Resources();
  public int loads;
  public SharedPreferences getSharedPreferences(String n, int m) { return prefs; }
  public Resources getResources() { return resources; }
  public Drawable getDrawable(int id) { loads++; return new Drawable(id); }
}''',
    'android/content/res/Resources.java': '''package android.content.res;
public class Resources {
  private final android.util.DisplayMetrics metrics = new android.util.DisplayMetrics();
  public android.util.DisplayMetrics getDisplayMetrics() { return metrics; }
}''',
    'android/util/DisplayMetrics.java': '''package android.util;
public class DisplayMetrics { public float density=1; }''',
    'android/util/SparseArray.java': '''package android.util;
public class SparseArray<T> {
  private final java.util.HashMap<Integer,T> data = new java.util.HashMap<>();
  public void put(int k,T v) { data.put(k,v); }
  public T get(int k) { return data.get(k); }
  public void remove(int k) { data.remove(k); }
  public void clear() { data.clear(); }
}''',
    'android/graphics/Color.java': '''package android.graphics;
public class Color { public static final int WHITE=-1;
  public static int argb(int a,int r,int g,int b) { return a<<24|r<<16|g<<8|b; }
}''',
    'android/graphics/Typeface.java': '''package android.graphics;
public class Typeface { public static final Typeface DEFAULT_BOLD=new Typeface(); }''',
    'android/graphics/Paint.java': '''package android.graphics;
public class Paint {
  public static final int ANTI_ALIAS_FLAG=1;
  public enum Style { FILL, STROKE } public enum Align { CENTER }
  public Paint(int flags) {} public void setStyle(Style s) {} public void setStrokeWidth(float w) {}
  public void setColor(int c) {} public void setTextAlign(Align a) {} public void setTypeface(Typeface t) {}
  public void setTextSize(float s) { assert s>0; }
  public FontMetrics getFontMetrics() { return new FontMetrics(); }
  public static class FontMetrics { public float ascent=-8,descent=2; }
}''',
    'android/graphics/RectF.java': '''package android.graphics;
public class RectF {
  public float left,top,right,bottom;
  public RectF() {} public RectF(float l,float t,float r,float b) { set(l,t,r,b); }
  public void set(float l,float t,float r,float b) { left=l;top=t;right=r;bottom=b; }
  public float width() { return right-left; } public float height() { return bottom-top; }
  public float centerX() { return (left+right)/2; } public float centerY() { return (top+bottom)/2; }
  public boolean contains(float x,float y) { return x>=left&&x<right&&y>=top&&y<bottom; }
}''',
    'android/graphics/Canvas.java': '''package android.graphics;
public class Canvas {
  public void drawRoundRect(RectF r,float x,float y,Paint p) { assert r.width()>0&&r.height()>0; }
  public void drawCircle(float x,float y,float r,Paint p) { assert r>0; }
  public void drawText(String t,float x,float y,Paint p) {}
}''',
    'android/graphics/drawable/Drawable.java': '''package android.graphics.drawable;
public class Drawable {
  public static int draws;
  private final int id;
  public Drawable(int id) { this.id=id; }
  public Drawable mutate() { return this; }
  public int getIntrinsicWidth() { return new int[]{212,197,212,212,134,108,134,127,127,240}[id]; }
  public int getIntrinsicHeight() { return new int[]{127,186,127,208,134,100,134,151,151,166}[id]; }
  public void setBounds(int l,int t,int r,int b) { assert r>l&&b>t : "Invisible artwork "+id; }
  public void setAlpha(int a) { assert a>=0&&a<=255; }
  public void draw(android.graphics.Canvas c) { draws++; }
}''',
    'android/view/InputDevice.java': '''package android.view;
public class InputDevice {
  public static boolean connected;
  public static int[] getDeviceIds() { return connected ? new int[]{10} : new int[0]; }
}''',
    'org/libsdl/app/SDLControllerManager.java': '''package org.libsdl.app;
public class SDLControllerManager {
  public static boolean isDeviceSDLJoystick(int id) { return android.view.InputDevice.connected; }
}''',
    'android/view/View.java': '''package android.view;
public class View {
  private final android.content.Context context;
  public View(android.content.Context c) { context=c; }
  public android.content.Context getContext() { return context; }
  public android.content.res.Resources getResources() { return context.getResources(); }
  public void setWillNotDraw(boolean v) {} public void setFocusable(boolean v) {} public void invalidate() {}
  protected void onAttachedToWindow() {} protected void onDetachedFromWindow() {}
  protected void onSizeChanged(int w,int h,int ow,int oh) {} protected void onDraw(android.graphics.Canvas c) {}
  public boolean onTouchEvent(MotionEvent e) { return false; }
}''',
    'android/view/MotionEvent.java': '''package android.view;
public class MotionEvent {
  public static final int ACTION_DOWN=0,ACTION_UP=1,ACTION_MOVE=2,ACTION_CANCEL=3,
    ACTION_POINTER_DOWN=5,ACTION_POINTER_UP=6;
  private final int action,index; private final int[] ids; private final float[] xs,ys;
  public MotionEvent(int a,int i,int[] p,float[] x,float[] y) { action=a;index=i;ids=p;xs=x;ys=y; }
  public int getActionMasked() { return action; } public int getActionIndex() { return index; }
  public int getPointerId(int i) { return ids[i]; } public int getPointerCount() { return ids.length; }
  public float getX(int i) { return xs[i]; } public float getY(int i) { return ys[i]; }
}''',
    'chat/buku/skate3/TouchControllerBridge.java': '''package chat.buku.skate3;
public class TouchControllerBridge {
  static int buttons; static float lx,ly,rx,ry,lt,rt;
  static boolean trySetState(int b,float x,float y,float xx,float yy,float l,float r) {
    buttons=b;lx=x;ly=y;rx=xx;ry=yy;lt=l;rt=r;return true;
  }
}''',
    'chat/buku/skate3/R.java': '''package chat.buku.skate3;
public class R { public static class drawable {
  public static final int touch_art_a=0,touch_art_b=1,touch_art_x=2,touch_art_y=3,
    touch_art_back=4,touch_art_start=5,touch_art_lb=6,touch_art_lt=7,touch_art_rt=8,touch_art_both_triggers=9;
} }''',
    'chat/buku/skate3/TouchTest.java': '''package chat.buku.skate3;
import android.content.Context;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.graphics.Canvas;
import android.graphics.RectF;
import android.graphics.drawable.Drawable;
import java.lang.reflect.Field;
import java.util.List;
import static chat.buku.skate3.TouchControllerBridge.*;
public class TouchTest {
  static void event(TouchControllerView v,int a,int id,float x,float y) {
    assert v.onTouchEvent(new MotionEvent(a,0,new int[]{id},new float[]{x},new float[]{y}));
  }
  static Object field(Object o,String name) throws Exception {
    Field f=o.getClass().getDeclaredField(name);f.setAccessible(true);return f.get(o);
  }
  static void neutral() { assert buttons==0&&lx==0&&ly==0&&rx==0&&ry==0&&lt==0&&rt==0; }
  public static void main(String[] args) throws Exception {
    Context c=new Context();
    assert TouchControllerView.sizePercent(c)==100;
    TouchControllerView.setSizePercent(c,1);assert TouchControllerView.sizePercent(c)==70;
    TouchControllerView.setSizePercent(c,999);assert TouchControllerView.sizePercent(c)==130;
    TouchControllerView.setSizePercent(c,100);
    assert TouchControllerView.isEnabled(c)&&TouchControllerView.followsPhysicalController(c);
    InputDevice.connected=true; assert TouchControllerView.isEnabled(c);
    TouchInputMode mode=new TouchInputMode(true);
    assert !mode.show(true);mode.touched();assert mode.show(true);
    mode.devicesChanged(true);assert mode.show(true); // Unrelated device updates keep touch active.
    mode.controllerUsed();assert !mode.show(true);
    mode.devicesChanged(false);assert mode.show(true);
    mode.devicesChanged(true);assert !mode.show(true);
    mode.touched();assert !mode.show(false); // Explicit Off wins over screen touches.
    TouchInputMode phone=new TouchInputMode(false);assert phone.show(true);
    TouchControllerView.setEnabled(c,true);
    assert TouchControllerView.isEnabled(c)&&TouchControllerView.followsPhysicalController(c);
    TouchControllerView.setEnabled(c,false); InputDevice.connected=false;
    assert !TouchControllerView.isEnabled(c); // Explicit OFF survives a disconnect.
    TouchControllerView.setEnabled(c,true);
    TouchControllerView v=new TouchControllerView(c); v.onSizeChanged(1600,900,0,0);
    v.onAttachedToWindow();neutral();assert c.loads==10;
    event(v,0,3,1360,680);assert buttons==0x1000;
    event(v,5,7,1428,612);assert buttons==(0x1000|0x2000);
    event(v,6,3,1360,680);assert buttons==0x2000;
    event(v,1,7,1428,612);neutral();
    event(v,0,1,800,531);assert lt==1&&rt==1;
    event(v,5,2,112,90);assert lt==1&&rt==1;
    event(v,6,1,800,531);assert lt==1&&rt==0;
    event(v,1,2,112,90);neutral();
    event(v,0,1,112,90);event(v,5,2,800,531);event(v,6,1,112,90);
    assert lt==1&&rt==1;event(v,1,2,800,531);neutral();
    event(v,0,1,256,657);neutral();
    event(v,2,1,1256,-343);assert lx>0&&ly>0&&Math.abs(lx*lx+ly*ly-1)<.0001;
    event(v,1,1,1256,-343);neutral();
    event(v,0,11,256,657);
    assert v.onTouchEvent(new MotionEvent(5,1,new int[]{11,12},
      new float[]{256,1072},new float[]{657,693}));
    assert v.onTouchEvent(new MotionEvent(2,0,new int[]{11,12},
      new float[]{334,994},new float[]{657,615}));
    assert lx==1&&ly==0&&rx<0&&ry>0;
    assert v.onTouchEvent(new MotionEvent(6,0,new int[]{11,12},
      new float[]{334,994},new float[]{657,615}));
    assert lx==0&&ly==0&&rx<0&&ry>0;
    event(v,1,12,994,615);neutral();
    event(v,0,1,452,588);assert buttons==(0x0001|0x0004);
    event(v,3,1,452,588);neutral();
    event(v,0,1,880,711);assert buttons==0x10;v.clearInput();neutral();
    event(v,0,1,704,711);assert buttons==0x20;v.onSizeChanged(1600,900,1600,900);neutral();
    event(v,0,1,800,50);assert buttons==-1; // HIDE disconnects virtual pad.
    RectF hit=(RectF)field(v,"toggleHit");assert hit.width()>=48&&hit.height()>=48;
    assert !v.onTouchEvent(new MotionEvent(0,0,new int[]{1},new float[]{1360},new float[]{680}));
    TouchControllerView.setEnabled(c,true);
    v=new TouchControllerView(c);v.onSizeChanged(1600,900,0,0);neutral();
    assert (Boolean)field(v,"controlsVisible"); // Explicit ON undoes saved HIDE.
    event(v,0,1,1360,680);v.onDetachedFromWindow();assert buttons==-1&&lt==0&&rt==0;
    int[] widths={640,960,1920,2340},heights={480,720,1080,1080};
    for(int percent:new int[]{70,100,130}) for(float density:new float[]{1,2,3,4}) for(int i=0;i<widths.length;i++) {
      TouchControllerView.setSizePercent(c,percent);assert TouchControllerView.sizePercent(c)==percent;
      c.resources.getDisplayMetrics().density=density;
      v=new TouchControllerView(c);v.onSizeChanged(widths[i],heights[i],0,0);
      Object stick=field(v,"leftStick");
      float radius=(Float)field(stick,"radius");
      float expected=Math.min(widths[i]/16f,heights[i]/9f)*percent/100f*.78f;
      assert Math.abs(radius-expected)<.001f;
      int before=Drawable.draws,loads=c.loads;v.onDraw(new Canvas());
      assert Drawable.draws-before==10 : "Every supplied icon must render";
      assert c.loads==loads : "Artwork must be cached, not loaded per frame";
      for(Object control:(List<?>)field(v,"controls"))
        assert !((Boolean)fieldInHierarchy(control,"inUse"));
    }
    System.out.println("PASS: master preference/defaults, automatic input switching and explicit Off, resized controls at 48 size/density pairs, multitouch, both grabs, stick clamp, D-pad, pause/cancel/resize/detach release.");
  }
  static Object fieldInHierarchy(Object o,String name) throws Exception {
    Class<?> type=o.getClass();
    while(type!=null) {
      try { Field f=type.getDeclaredField(name);f.setAccessible(true);return f.get(o); }
      catch(NoSuchFieldException e) { type=type.getSuperclass(); }
    }
    throw new NoSuchFieldException(name);
  }
}''',
}
files = []
for name, content in stubs.items():
    target = root / name
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(content)
    files.append(str(target))
java_home = os.environ.get('JAVA_HOME')
def java_tool(name):
    return str(Path(java_home) / 'bin' / name) if java_home else name
subprocess.run([java_tool('javac'), '-d', str(root), *files,
                str(source / 'TouchInputMode.java'), str(source / 'TouchControllerView.java'), str(source / 'TouchButtonArt.java')], check=True)
subprocess.run([java_tool('java'), '-ea', '-cp', str(root), 'chat.buku.skate3.TouchTest'], check=True)

ns = '{http://schemas.android.com/apk/res/android}'
icons = list((b / 'android/app/src/main/res/drawable').glob('touch_art_*.xml'))
assert len(icons) == 10
for icon in icons:
    vector = ET.parse(icon).getroot()
    group = vector.find('group')
    assert float(group.get(ns + 'scaleY')) < 0
    assert float(group.get(ns + 'translateY')) == float(vector.get(ns + 'viewportHeight'))
    paths = group.findall('path')
    assert paths and all(p.get(ns + 'fillColor') == '#FFFFFFFF' for p in paths)
    assert all(p.get(ns + 'pathData') for p in paths)
launcher = (source / 'LauncherActivity.java').read_text()
assert 'Touch button art: u/antideodorant on Reddit' in launcher
assert 'touchControlsButton.setEnabled(enabled)' in launcher
activity = (source / 'Skate3Activity.java').read_text()
assert 'if (enabled && touchController == null)' in activity
assert 'mLayout.removeView(touchController)' in activity
assert 'unregisterInputDeviceListener(inputListener)' in activity
assert 'touchMode.devicesChanged(TouchControllerView.hasPhysicalController())' in activity
assert 'public boolean dispatchTouchEvent(MotionEvent event)' in activity
assert 'touchMode.controllerUsed()' in activity
assert 'restartProcess' not in activity, 'Untested PR restart behavior must remain separate'
print('PASS: vector resources, artist credit, busy-state guard and overlay lifecycle wiring.')
