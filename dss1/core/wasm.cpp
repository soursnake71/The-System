// Omega DSS-1 as WebAssembly for the Android / web app (built by dss1/tools/build-wasm.sh).
#include "dss1.h"
#include <cstdlib>
#include <new>
void* operator new(size_t n) { void* p = std::malloc(n ? n : 1); if (!p) std::abort(); return p; }
void* operator new[](size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }
extern "C" void* __cxa_allocate_exception(size_t) { std::abort(); }
extern "C" void __cxa_throw(void*, void*, void (*)(void*)) { std::abort(); }
using namespace dss;
static Dss1* D;
static float outL[4096], outR[4096], inBuf[4096];
static uint8_t scratch[6 * 1024 * 1024];
static std::vector<uint8_t> blob;
static std::string text;
#define EXPORT extern "C" __attribute__((visibility("default")))
EXPORT void ds_init(double sr) { D = new Dss1(); D->prepare(sr, 4096); }
EXPORT uint8_t* ds_scratch() { return scratch; }
EXPORT int ds_scratch_size() { return sizeof scratch; }
// the four ROMs, one after another in scratch: IC19 (32K), IC18 (32K), IC12 (8K), IC15 (16K)
EXPORT int ds_load_roms() { D->loadRoms(scratch, scratch + 0x8000, scratch + 0x10000, scratch + 0x12000); return 1; }
EXPORT void ds_reset() { D->M.reset(); }
EXPORT float* ds_out_l() { return outL; }
EXPORT float* ds_out_r() { return outR; }
EXPORT float* ds_in() { return inBuf; }
EXPORT void ds_process(int n, int withInput) { if (n > 4096) n = 4096; D->process(outL, outR, withInput ? inBuf : nullptr, n); }
EXPORT void ds_panel(int k, int down) { int c = k >> 3, r = k & 7; if (c < 0 || c > 3) return; if (down) D->M.panel[c] &= (uint8_t)~(1 << r); else D->M.panel[c] |= (uint8_t)(1 << r); }
EXPORT void ds_key(int key, int vel, int down) { if (down) D->keyDown(key, vel); else D->keyUp(key); D->seqRecordNote(key + 36, vel, down != 0); }
EXPORT void ds_analog(int ch, double v) { if (ch >= 0 && ch < 8) D->M.analogIn[ch] = v < 0 ? 0 : (v > 1 ? 1 : v); }
EXPORT void ds_pedal(int damper, int progUp) { D->M.damper = damper; D->M.progUpFs = progUp; }
EXPORT void ds_midi_in(int len) { D->midiIn(scratch, len); }
EXPORT void ds_midi3(int a, int b, int c) { uint8_t m[3] = {(uint8_t)a, (uint8_t)b, (uint8_t)c}; int n = (a & 0xF0) == 0xC0 || (a & 0xF0) == 0xD0 ? 2 : 3; D->midiIn(m, n); }
EXPORT int ds_midi_out() { int n = (int)std::min(D->midiOut.size(), sizeof scratch); std::memcpy(scratch, D->midiOut.data(), n); D->midiOut.clear(); return n; }
EXPORT void ds_sysex_send(int len) { D->sendSysexStream(scratch, len); }
EXPORT int ds_sysex_pending() { return (int)D->sxQueue.size() + (D->sxWait > 0 ? 1 : 0); }
EXPORT int ds_sysex_ok() { return D->sxOk; }
EXPORT int ds_sysex_err() { return D->sxErr; }
EXPORT int ds_sysex_captured() {   // all the SysEx the machine has sent since the last call, as one .syx stream
  size_t n = 0; for (auto& m : D->sxCaptured) { if (n + m.size() > sizeof scratch) break; std::memcpy(scratch + n, m.data(), m.size()); n += m.size(); }
  D->sxCaptured.clear(); return (int)n;
}
EXPORT void ds_request(int fn, int arg) { std::vector<uint8_t> d; if (arg >= 0) d.push_back((uint8_t)arg); D->sendSysex(sysex(D->midiCh, (uint8_t)fn, d, false)); }
EXPORT void ds_request_pcm(int start, int end) { std::vector<uint8_t> d; a6(d, (uint32_t)start); a6(d, (uint32_t)end); D->sendSysex(sysex(D->midiCh, 0x14, d, false)); }
EXPORT void ds_set_param(int num, int v) { D->setParam(num, v); }
EXPORT void ds_request_program() { D->requestProgram(); }
EXPORT uint8_t* ds_program() { return D->prog; }
EXPORT int ds_program_seq() { return D->progValid ? D->progSeq : 0; }
EXPORT void ds_random_sound(int seed, int nms) { D->randomSound((uint32_t)seed, nms); }
EXPORT void ds_random_fx(int seed) { D->randomFx((uint32_t)seed); }
EXPORT void ds_set_channel(int ch) { D->midiCh = ch & 15; }
// going through the sounds: pick a program, load a system from the disk, and the names the machine reports
EXPORT void ds_program_change(int n) { D->programChange(n); }
EXPORT void ds_load_system(int letter) { D->loadSystem(letter); }
EXPORT int ds_loader_result() { return D->ld.result; }
EXPORT int ds_loader_busy() { return D->ld.state; }
EXPORT void ds_request_names() { D->requestNames(); }
EXPORT int ds_names_seq() { return D->namesSeq; }
EXPORT const char* ds_prog_names() { return &D->progNames[0][0]; }   // 32 x 9 (8 letters and a 0)
EXPORT int ds_ms_count() { return D->msCount; }
EXPORT const char* ds_ms_names() { return &D->msNames[0][0]; }       // 64 x 9
// the display
EXPORT const char* ds_lcd() { static char t[48]; D->M.lcd.text(t); t[40] = 0; return t; }
EXPORT int ds_lcd_cursor() { return D->M.lcd.cursorPos(); }
EXPORT int ds_leds() { return D->M.ramA[0x1902]; }
EXPORT uint8_t* ds_cgram() { return D->M.lcd.cgram; }
EXPORT const char* ds_version() { text = D->version(); return text.c_str(); }
EXPORT int ds_busy() { return D->M.fdc.phase != Fdc765::CMD ? 1 : 0; }
// the disk drive
EXPORT int ds_disk_insert(int len) { std::vector<uint8_t> img; if (!loadDiskFile(scratch, (size_t)len, img)) return 0; D->M.disk.insert(img.data(), img.size()); return 1; }
EXPORT int ds_disk_blank() { D->M.disk.insertBlank(); return 1; }
EXPORT void ds_disk_eject() { D->M.disk.eject(); }
EXPORT int ds_disk_present() { return D->M.disk.present ? (D->M.disk.dirty ? 3 : 1) : 0; }
EXPORT void ds_disk_protect(int on) { D->M.disk.writeProtect = on != 0; }
EXPORT int ds_disk_get(int hfeFormat) {
  if (!D->M.disk.present) return 0;
  blob = hfeFormat ? hfe::write(D->M.disk.data) : D->M.disk.data;
  if (blob.size() > sizeof scratch) return -1;
  std::memcpy(scratch, blob.data(), blob.size()); D->M.disk.dirty = false; return (int)blob.size();
}
EXPORT int ds_disk_list() {   // the files on the disk in the drive, one per line: name.ext size
  text.clear(); if (!D->M.disk.present) return 0;
  DiskFs fs(D->M.disk.data);
  for (auto& f : fs.list()) { char b[64]; std::snprintf(b, sizeof b, "%s.%s %d\n", f.name.c_str(), f.ext.c_str(), (int)f.secs.size()); text += b; }
  return (int)text.size();
}
EXPORT const char* ds_text() { return text.c_str(); }
// a WAV the app decoded (float mono in scratch) -> a multisound sent by SysEx; fsCode 0 32k 1 24k 2 16k 3 48k
EXPORT int ds_import_sample(int len, int origKey, int fsCode, int loop, int loopStart) {
  const float* x = (const float*)scratch; MultiSound m; m.name = "IMPORT  "; m.loop = loop != 0;
  int n = std::min(len, 200000);
  for (int i = 0; i < n; i++) { float v = x[i]; v = v < -1 ? -1 : (v > 1 ? 1 : v); m.pcm.push_back((int16_t)std::lround(v * 2047)); }
  Sound s; s.orig = (uint8_t)origKey; s.top = (uint8_t)std::min(127, origKey + 12); s.start = 0; s.len = (uint32_t)n; s.fs = (uint8_t)(fsCode & 3);
  s.loopStart = (uint32_t)std::max(0, std::min(loopStart, n - 1)); s.loopLen = (uint32_t)n - s.loopStart; m.sounds.push_back(s);
  for (auto& msg : multisoundDumps(D->midiCh, {m})) D->sendSysex(msg);
  return 1;
}
EXPORT void ds_set_name(int slot, int len) { (void)slot; (void)len; }
// the fold-out mixer
EXPORT float* ds_meters() { return D->meter; }
EXPORT float* ds_out_peaks() { return D->outPeak; }
EXPORT void ds_mix(int v, int what, double x) {
  if (v < 0 || v > 8) return;
  if (v == 8) { if (what == 0) D->master = (float)x; else if (what == 1) D->machineFx = (float)x; else if (what == 2) D->rackRet = (float)x; else if (what == 3) D->foldMixer = x != 0; return; }
  switch (what) { case 0: D->vol[v] = (float)x; break; case 1: D->pan[v] = (float)x; break; case 2: D->rev[v] = (float)x; break; case 3: D->dly[v] = (float)x; break; case 4: D->mute[v] = x != 0; break; case 5: D->solo[v] = x != 0; break; }
}
EXPORT double ds_mix_get(int v, int what) {
  if (v == 8) return what == 0 ? D->master : what == 1 ? D->machineFx : what == 2 ? D->rackRet : what == 3 ? (D->foldMixer ? 1 : 0) : what == 4 ? D->fxPeak : 0;
  if (v < 0 || v > 7) return 0;
  switch (what) { case 0: return D->vol[v]; case 1: return D->pan[v]; case 2: return D->rev[v]; case 3: return D->dly[v]; case 4: return D->mute[v]; case 5: return D->solo[v]; }
  return 0;
}
// the rack (the same units as the XR10's fold-out)
EXPORT int ds_rack_units() { int n; xrack::unitTypes(n); return n; }
EXPORT const char* ds_rack_unit_name(int i) { int n; const xrack::UnitType* T = xrack::unitTypes(n); return i >= 0 && i < n ? T[i].name : ""; }
EXPORT void ds_rack_set_type(int slot, int t) { D->R.setType(slot, t); }
EXPORT int ds_rack_type(int slot) { return slot >= 0 && slot < xrack::Rack::NSLOT ? D->R.slot[slot].type : -1; }
EXPORT int ds_rack_describe(int slot) { text = D->R.describe(slot); return (int)text.size(); }
EXPORT void ds_rack_set_param(int slot, int p, double v) { D->R.setParam(slot, p, v); }
EXPORT void ds_rack_preset(int slot, int k) { D->R.applyPreset(slot, k); }
EXPORT void ds_rack_bypass(int slot, int on) { if (slot >= 0 && slot < xrack::Rack::NSLOT) D->R.slot[slot].bypass = on != 0; }
EXPORT void ds_rack_parallel(int slot, int on) { if (slot >= 0 && slot < xrack::Rack::NSLOT) D->R.slot[slot].parallel = on != 0; }
EXPORT int ds_rack_flags(int slot) { return slot >= 0 && slot < xrack::Rack::NSLOT ? (D->R.slot[slot].bypass ? 1 : 0) | (D->R.slot[slot].parallel ? 2 : 0) : 0; }
EXPORT float ds_rack_peak(int i) { return i == 0 ? D->R.peakIn : (i == 1 ? D->R.peakOut : (i - 2 >= 0 && i - 2 < xrack::Rack::NSLOT ? D->R.slot[i - 2].peak : 0)); }
// the sequencer
EXPORT void ds_seq(int what, double v) {
  auto& S = D->seq;
  switch (what) {
    case 0: if (v) D->seqStart(); else D->seqStop(); break;
    case 1: S.recording = v != 0; break;
    case 2: S.bpm = std::max(30.0, std::min(300.0, v)); break;
    case 3: S.cur = std::max(0, std::min(Sequencer::NPAT - 1, (int)v)); break;
    case 4: S.P().steps = std::max(1, std::min(64, (int)v)); break;
    case 5: S.songMode = v != 0; break;
    case 6: S.swing = v; break;
    case 7: S.P().notes.clear(); break;
    case 8: S.quant = (int)v; break;
  }
}
EXPORT double ds_seq_get(int what) {
  auto& S = D->seq;
  switch (what) { case 0: return S.playing; case 1: return S.recording; case 2: return S.bpm; case 3: return S.cur; case 4: return S.P().steps; case 5: return S.songMode; case 6: return S.swing; case 7: return S.pos; case 8: return S.quant; case 9: return S.songPos; case 10: return (double)S.song.size(); }
  return 0;
}
// a step cell: toggle a note (step 0..63, note) with length in steps
EXPORT void ds_seq_toggle(int step, int note, int len, int vel) {
  auto& N = D->seq.P().notes; double b = step / 4.0;
  for (auto it = N.begin(); it != N.end(); ++it) if (it->note == note && std::fabs(it->beat - b) < 1e-6) { N.erase(it); return; }
  N.push_back({b, len / 4.0, (uint8_t)note, (uint8_t)vel});
}
EXPORT int ds_seq_notes() {   // the current pattern's notes, 4 bytes each: step, note, length (steps), velocity
  auto& N = D->seq.P().notes; int k = 0;
  for (auto& e : N) { if (k * 4 + 4 > (int)sizeof scratch) break; scratch[k * 4] = (uint8_t)std::lround(e.beat * 4); scratch[k * 4 + 1] = e.note; scratch[k * 4 + 2] = (uint8_t)std::max(1L, std::lround(e.len * 4)); scratch[k * 4 + 3] = e.vel; k++; }
  return k;
}
EXPORT void ds_song_set(int len) { D->seq.song.clear(); for (int i = 0; i < len; i++) D->seq.song.push_back(scratch[i] % Sequencer::NPAT); }
EXPORT int ds_song_get() { int n = 0; for (int p : D->seq.song) scratch[n++] = (uint8_t)p; return n; }
EXPORT int ds_midi_export(int song) { blob = D->exportMidi(song != 0); std::memcpy(scratch, blob.data(), std::min(blob.size(), sizeof scratch)); return (int)blob.size(); }
EXPORT int ds_midi_import(int len) { return D->importMidi(scratch, (size_t)len); }
// snapshots (the app's memory file)
EXPORT int ds_save() { blob = D->save(); if (blob.size() > sizeof scratch) return -1; std::memcpy(scratch, blob.data(), blob.size()); return (int)blob.size(); }
EXPORT int ds_load(int len) { return D->load(scratch, (size_t)len) ? 1 : 0; }
EXPORT int ds_voice_active(int v) { return D->M.cvVca[v & 7] > 8 ? 1 : 0; }
