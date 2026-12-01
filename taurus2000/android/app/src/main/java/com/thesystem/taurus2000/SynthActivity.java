package com.thesystem.taurus2000;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.media.midi.MidiInputPort;
import android.net.Uri;
import android.util.Base64;
import android.webkit.JavascriptInterface;
import android.webkit.ValueCallback;
import android.webkit.WebChromeClient;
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
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Taurus 2000: the synth page, served from the APK's assets over https://appassets.androidplatform.net/
 *  (a secure origin, so AudioWorklet and WebAssembly work), with Android's MIDI devices bridged into it
 *  both ways (USB and Bluetooth MIDI in and out), and the system file pickers for MIDI file import / export. */
public class SynthActivity extends Activity {
  static final String START = "https://appassets.androidplatform.net/web/index.html";
  WebView web;
  final Handler ui = new Handler(Looper.getMainLooper());
  MidiManager midi;
  // every open device, by id, with the ports we send to (its MIDI inputs)
  final Map<Integer, MidiDevice> open = new HashMap<>();
  final Map<Integer, List<MidiInputPort>> sendPorts = new HashMap<>();
  final Map<Integer, String> inNames = new HashMap<>(), outNames = new HashMap<>();
  static final int REQ_OPEN = 1, REQ_SAVE = 2;
  ValueCallback<Uri[]> pickCallback;
  byte[] pendingSave; String pendingName;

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
    // <input type=file> (IMPORT on the sequencer page) opens the system file picker
    web.setWebChromeClient(new WebChromeClient() {
      @Override public boolean onShowFileChooser(WebView v, ValueCallback<Uri[]> cb, FileChooserParams params) {
        if (pickCallback != null) pickCallback.onReceiveValue(null);
        pickCallback = cb;
        Intent i = new Intent(Intent.ACTION_GET_CONTENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
        try { startActivityForResult(i, REQ_OPEN); } catch (Exception e) { pickCallback = null; return false; }
        return true;
      }
    });
    web.addJavascriptInterface(new Bridge(), "T2KAndroid");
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
      @Override public void onDeviceRemoved(MidiDeviceInfo info) { closeDevice(info.getId()); deviceStatus(); }
    }, ui);
    deviceStatus();
  }
  void openDevice(final MidiDeviceInfo info) {
    if (info.getOutputPortCount() == 0 && info.getInputPortCount() == 0) return;
    if (open.containsKey(info.getId())) return;
    midi.openDevice(info, device -> {
      if (device == null) return;
      final int id = info.getId();
      open.put(id, device);
      String name = info.getProperties().getString(MidiDeviceInfo.PROPERTY_NAME);
      if (name == null) name = "MIDI " + id;
      for (int p = 0; p < info.getOutputPortCount(); p++) {      // the device's outputs play the synth
        MidiOutputPort port = device.openOutputPort(p);
        if (port != null) { port.connect(new Parser()); inNames.put(id, name); }
      }
      List<MidiInputPort> ports = new ArrayList<>();
      for (int p = 0; p < info.getInputPortCount(); p++) {       // its inputs get MIDI OUT
        MidiInputPort port = device.openInputPort(p);
        if (port != null) ports.add(port);
      }
      if (!ports.isEmpty()) { synchronized (sendPorts) { sendPorts.put(id, ports); } outNames.put(id, name); }
      deviceStatus();
    }, ui);
  }
  void closeDevice(int id) {
    synchronized (sendPorts) {
      List<MidiInputPort> ports = sendPorts.remove(id);
      if (ports != null) for (MidiInputPort p : ports) { try { p.close(); } catch (Exception e) { } }
    }
    MidiDevice d = open.remove(id);
    if (d != null) { try { d.close(); } catch (Exception e) { } }
    inNames.remove(id); outNames.remove(id);
  }
  void deviceStatus() {
    if (inNames.isEmpty() && outNames.isEmpty()) { status("No MIDI devices"); return; }
    status("IN: " + (inNames.isEmpty() ? "—" : String.join(", ", inNames.values())) + " · OUT: " + (outNames.isEmpty() ? "—" : String.join(", ", outNames.values())));
  }

  /** Called from the page: MIDI OUT bytes, and saving an exported MIDI file. */
  class Bridge {
    @JavascriptInterface public void send(String csv) {
      String[] parts = csv.split(",");
      byte[] b = new byte[parts.length];
      try { for (int i = 0; i < parts.length; i++) b[i] = (byte) Integer.parseInt(parts[i].trim()); } catch (NumberFormatException e) { return; }
      synchronized (sendPorts) {
        for (List<MidiInputPort> ports : sendPorts.values())
          for (MidiInputPort p : ports) { try { p.send(b, 0, b.length); } catch (Exception e) { } }
      }
    }
    @JavascriptInterface public void saveFile(final String name, final String base64) {
      final byte[] data;
      try { data = Base64.decode(base64, Base64.DEFAULT); } catch (IllegalArgumentException e) { return; }
      ui.post(() -> {
        pendingSave = data; pendingName = name;
        Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("audio/midi").putExtra(Intent.EXTRA_TITLE, name);
        try { startActivityForResult(i, REQ_SAVE); } catch (Exception e) { saved(false); }
      });
    }
  }
  @Override protected void onActivityResult(int req, int result, Intent data) {
    super.onActivityResult(req, result, data);
    final Uri uri = result == RESULT_OK && data != null ? data.getData() : null;
    if (req == REQ_OPEN) {
      if (pickCallback != null) pickCallback.onReceiveValue(uri != null ? new Uri[] { uri } : null);
      pickCallback = null;
    } else if (req == REQ_SAVE) {
      boolean ok = false;
      if (uri != null && pendingSave != null) {
        try (OutputStream os = getContentResolver().openOutputStream(uri)) { if (os != null) { os.write(pendingSave); ok = true; } } catch (Exception e) { ok = false; }
      }
      pendingSave = null;
      saved(ok);
    }
  }
  void saved(boolean ok) { web.evaluateJavascript("window.T2K_saved&&T2K_saved(" + ok + "," + jsString(pendingName != null ? pendingName : "") + ")", null); }
  void status(String s) { if (s != null) ui.post(() -> web.evaluateJavascript("window.T2K_midiStatus&&T2K_midiStatus(" + jsString(s) + ")", null)); }
  static String jsString(String s) { return "'" + s.replace("\\", "\\\\").replace("'", "\\'") + "'"; }

  /** Splits the byte stream into channel messages (with running status) and hands them to the page. */
  class Parser extends MidiReceiver {
    int status = 0, need = 0, have = 0; final int[] data = new int[2];
    @Override public void onSend(byte[] msg, int offset, int count, long timestamp) {
      for (int i = offset; i < offset + count; i++) {
        int x = msg[i] & 0xff;
        if (x >= 0xf8) { if (x <= 0xfc) send(x, 0, 0); continue; }   // real time: clock, start, continue, stop
        if (x >= 0x80) {
          if (x == 0xf2) { status = x; have = 0; need = 2; continue; }  // song position
          if (x >= 0xf0) { status = 0; continue; }      // other system common / sysex: ignore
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
  @Override protected void onDestroy() { for (Integer id : new ArrayList<>(open.keySet())) closeDevice(id); super.onDestroy(); }
}
