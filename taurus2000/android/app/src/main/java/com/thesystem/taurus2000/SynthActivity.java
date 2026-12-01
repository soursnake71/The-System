package com.thesystem.taurus2000;

import android.app.Activity;
import android.content.Context;
import android.media.midi.MidiDevice;
import android.media.midi.MidiDeviceInfo;
import android.media.midi.MidiManager;
import android.media.midi.MidiOutputPort;
import android.media.midi.MidiReceiver;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.WindowManager;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import androidx.webkit.WebViewAssetLoader;
import java.util.ArrayList;
import java.util.List;

/** Taurus 2000: the synth page, served from the APK's assets over https://appassets.androidplatform.net/
 *  (a secure origin, so AudioWorklet and WebAssembly work), with Android's MIDI devices bridged into it. */
public class SynthActivity extends Activity {
  static final String START = "https://appassets.androidplatform.net/web/index.html";
  WebView web;
  final Handler ui = new Handler(Looper.getMainLooper());
  MidiManager midi;
  final List<MidiDevice> open = new ArrayList<>();

  @Override protected void onCreate(Bundle b) {
    super.onCreate(b);
    getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    if (Build.VERSION.SDK_INT >= 28) {
      WindowManager.LayoutParams lp = getWindow().getAttributes();
      lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
      getWindow().setAttributes(lp);
    }
    final WebViewAssetLoader assets = new WebViewAssetLoader.Builder()
        .addPathHandler("/", new WebViewAssetLoader.AssetsPathHandler(this)).build();
    web = new WebView(this);
    web.setBackgroundColor(0xff0d0d0e);
    // Holding a pedal or knob is a long-press to Android: without this the WebView buzzes
    // (text-selection / context-menu haptics) every time a note is held.
    web.setHapticFeedbackEnabled(false);
    web.setLongClickable(false);
    web.setOnLongClickListener(v -> true);
    WebSettings s = web.getSettings();
    s.setJavaScriptEnabled(true);
    s.setDomStorageEnabled(true);
    s.setMediaPlaybackRequiresUserGesture(false);
    s.setAllowFileAccess(false);
    s.setAllowContentAccess(false);
    web.setWebViewClient(new WebViewClient() {
      @Override public WebResourceResponse shouldInterceptRequest(WebView v, WebResourceRequest r) { return assets.shouldInterceptRequest(r.getUrl()); }
      @Override public boolean shouldOverrideUrlLoading(WebView v, WebResourceRequest r) { return !"appassets.androidplatform.net".equals(r.getUrl().getHost()); }
      @Override public void onPageFinished(WebView v, String url) { startMidi(); }
    });
    setContentView(web);
    if (b != null) web.restoreState(b); else web.loadUrl(START);
  }

  // ---------- MIDI: every connected device's output ports feed the synth ----------
  void startMidi() {
    if (midi != null || !getPackageManager().hasSystemFeature("android.software.midi")) { status(midi == null ? "No MIDI on this device" : null); return; }
    midi = (MidiManager) getSystemService(Context.MIDI_SERVICE);
    if (midi == null) return;
    for (MidiDeviceInfo info : midi.getDevices()) openDevice(info);
    midi.registerDeviceCallback(new MidiManager.DeviceCallback() {
      @Override public void onDeviceAdded(MidiDeviceInfo info) { openDevice(info); }
      @Override public void onDeviceRemoved(MidiDeviceInfo info) { status("MIDI —"); }
    }, ui);
    if (midi.getDevices().length == 0) status("MIDI —");
  }
  void openDevice(final MidiDeviceInfo info) {
    if (info.getOutputPortCount() == 0) return;
    midi.openDevice(info, device -> {
      if (device == null) return;
      open.add(device);
      for (int p = 0; p < info.getOutputPortCount(); p++) {
        MidiOutputPort port = device.openOutputPort(p);
        if (port != null) port.connect(new Parser());
      }
      String name = info.getProperties().getString(MidiDeviceInfo.PROPERTY_NAME);
      status("MIDI " + (name != null ? name : "in"));
    }, ui);
  }
  void status(String s) { if (s != null) ui.post(() -> web.evaluateJavascript("window.T2K_midiStatus&&T2K_midiStatus(" + jsString(s) + ")", null)); }
  static String jsString(String s) { return "'" + s.replace("\\", "\\\\").replace("'", "\\'") + "'"; }

  /** Splits the byte stream into channel messages (with running status) and hands them to the page. */
  class Parser extends MidiReceiver {
    int status = 0, need = 0, have = 0; final int[] data = new int[2];
    @Override public void onSend(byte[] msg, int offset, int count, long timestamp) {
      for (int i = offset; i < offset + count; i++) {
        int x = msg[i] & 0xff;
        if (x >= 0xf8) continue;                         // real-time (clock etc.)
        if (x >= 0x80) {
          if (x >= 0xf0) { status = 0; continue; }      // system common / sysex: ignore
          status = x; have = 0; int t = x & 0xf0; need = (t == 0xc0 || t == 0xd0) ? 1 : 2; continue;
        }
        if (status == 0) continue;
        data[have++] = x;
        if (have == need) { send(status, data[0], need == 2 ? data[1] : 0); have = 0; }
      }
    }
    void send(final int st, final int d1, final int d2) { ui.post(() -> web.evaluateJavascript("T2K_midi(" + st + "," + d1 + "," + d2 + ")", null)); }
  }

  @Override public void onWindowFocusChanged(boolean f) {
    super.onWindowFocusChanged(f);
    if (f) getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
        | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
  }
  @Override protected void onSaveInstanceState(Bundle o) { super.onSaveInstanceState(o); web.saveState(o); }
  @Override protected void onPause() { web.onPause(); super.onPause(); }
  @Override protected void onResume() { super.onResume(); web.onResume(); }
  @Override protected void onDestroy() { for (MidiDevice d : open) { try { d.close(); } catch (Exception e) { } } super.onDestroy(); }
}
