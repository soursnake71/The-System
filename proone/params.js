/* Omega Pro-One: every parameter, in one table shared by the web app, the audio engine and the plugin
   (tools/gen.mjs writes plugins/proone/Params.inc from it, so the order here is the order everywhere).
   [id, label, default, min, max, steps, group, choices]
   steps 0 = continuous; otherwise an integer switch with that many positions (choices name them, top to bottom
   as printed on the panel). Knobs on the panel run 0..1 (0..10 printed). */
export const PARAMS = [
  // MODULATION: three sources, each through the wheel or direct, and five destinations (WH / OFF / DIR)
  ['feAmt', 'Fil Env Amount', 0, 0, 1, 0, 'mod'],
  ['obAmt', 'Osc B Amount', 0, 0, 1, 0, 'mod'],
  ['lfoAmt', 'LFO Amount', 0, 0, 1, 0, 'mod'],
  ['feWh', 'Fil Env Route', 1, 0, 1, 2, 'mod', ['Wheel', 'Direct']],
  ['obWh', 'Osc B Route', 1, 0, 1, 2, 'mod', ['Wheel', 'Direct']],
  ['lfoWh', 'LFO Route', 0, 0, 1, 2, 'mod', ['Wheel', 'Direct']],
  ['toAF', 'To Osc A Freq', 1, 0, 2, 3, 'mod', ['Wheel', 'Off', 'Direct']],
  ['toAPW', 'To Osc A PW', 1, 0, 2, 3, 'mod', ['Wheel', 'Off', 'Direct']],
  ['toBF', 'To Osc B Freq', 1, 0, 2, 3, 'mod', ['Wheel', 'Off', 'Direct']],
  ['toBPW', 'To Osc B PW', 1, 0, 2, 3, 'mod', ['Wheel', 'Off', 'Direct']],
  ['toFil', 'To Filter', 1, 0, 2, 3, 'mod', ['Wheel', 'Off', 'Direct']],
  // OSCILLATOR A (CEM3340)
  ['aFreq', 'Osc A Frequency', .5, 0, 1, 0, 'oscA'],
  ['aOct', 'Osc A Octave', 1, 0, 3, 4, 'oscA', ['0', '1', '2', '3']],
  ['aSaw', 'Osc A Saw', 0, 0, 1, 2, 'oscA', ['On', 'Off']],
  ['aPul', 'Osc A Pulse', 1, 0, 1, 2, 'oscA', ['On', 'Off']],
  ['aPW', 'Osc A Pulse Width', .5, 0, 1, 0, 'oscA'],
  ['sync', 'Sync', 1, 0, 1, 2, 'oscA', ['Sync', 'Off']],
  // OSCILLATOR B (CEM3340)
  ['bFreq', 'Osc B Frequency', .5, 0, 1, 0, 'oscB'],
  ['bOct', 'Osc B Octave', 1, 0, 3, 4, 'oscB', ['0', '1', '2', '3']],
  ['bSaw', 'Osc B Saw', 0, 0, 1, 2, 'oscB', ['On', 'Off']],
  ['bTri', 'Osc B Triangle', 1, 0, 1, 2, 'oscB', ['On', 'Off']],
  ['bPul', 'Osc B Pulse', 1, 0, 1, 2, 'oscB', ['On', 'Off']],
  ['bPW', 'Osc B Pulse Width', .5, 0, 1, 0, 'oscB'],
  ['bLo', 'Osc B Lo Freq', 1, 0, 1, 2, 'oscB', ['Lo Freq', 'Normal']],
  ['bKbd', 'Osc B Keyboard', 0, 0, 1, 2, 'oscB', ['Kybd', 'Off']],
  // MIXER
  ['mixA', 'Mixer Osc A', .8, 0, 1, 0, 'mix'],
  ['mixB', 'Mixer Osc B', 0, 0, 1, 0, 'mix'],
  ['mixN', 'Mixer Noise', 0, 0, 1, 0, 'mix'],
  // GLIDE
  ['glide', 'Glide Rate', 0, 0, 1, 0, 'glide'],
  ['glAuto', 'Glide Auto', 1, 0, 1, 2, 'glide', ['Auto', 'Normal']],
  // LFO / CLOCK
  ['lfoRate', 'LFO Frequency', .45, 0, 1, 0, 'lfo'],
  ['lfoSaw', 'LFO Saw', 1, 0, 1, 2, 'lfo', ['On', 'Off']],
  ['lfoTri', 'LFO Triangle', 0, 0, 1, 2, 'lfo', ['On', 'Off']],
  ['lfoSq', 'LFO Square', 1, 0, 1, 2, 'lfo', ['On', 'Off']],
  // SEQUENCER, ARPEGGIATE, MODE
  ['seq', 'Sequencer', 1, 0, 2, 3, 'seq', ['Seq 1', 'Off', 'Seq 2']],
  ['seqRec', 'Record / Play', 1, 0, 1, 2, 'seq', ['Record', 'Play']],
  ['arp', 'Arpeggiate', 1, 0, 2, 3, 'seq', ['Up', 'Off', 'Up/Down']],
  ['retrig', 'Retrig', 1, 0, 1, 2, 'mode', ['Retrig', 'Normal']],
  ['repeat', 'Repeat', 1, 0, 1, 2, 'mode', ['Repeat', 'Normal']],
  ['drone', 'Drone', 1, 0, 1, 2, 'mode', ['Drone', 'Off']],
  // FILTER (CEM3320) and its envelope (CEM3310)
  ['cut', 'Cutoff', .6, 0, 1, 0, 'filter'],
  ['res', 'Resonance', 0, 0, 1, 0, 'filter'],
  ['fenv', 'Envelope Amount', .4, 0, 1, 0, 'filter'],
  ['fkbd', 'Keyboard Amount', .5, 0, 1, 0, 'filter'],
  ['fA', 'Filter Attack', 0, 0, 1, 0, 'filter'],
  ['fD', 'Filter Decay', .45, 0, 1, 0, 'filter'],
  ['fS', 'Filter Sustain', .4, 0, 1, 0, 'filter'],
  ['fR', 'Filter Release', .35, 0, 1, 0, 'filter'],
  // AMPLIFIER (CEM3310 into the CA3080 VCA)
  ['aA', 'Amp Attack', 0, 0, 1, 0, 'amp'],
  ['aD', 'Amp Decay', .45, 0, 1, 0, 'amp'],
  ['aS', 'Amp Sustain', 1, 0, 1, 0, 'amp'],
  ['aR', 'Amp Release', .3, 0, 1, 0, 'amp'],
  ['tune', 'Master Tune', .5, 0, 1, 0, 'master'],
  ['vol', 'Volume', .7, 0, 1, 0, 'master'],
  // EXTENDED (not on the 1981 panel)
  ['bendRng', 'Bend Range', 2, 0, 12, 13, 'ext'],
  ['velAmp', 'Velocity to Amp', 0, 0, 1, 0, 'ext'],
  ['velFil', 'Velocity to Filter', 0, 0, 1, 0, 'ext'],
  ['drift', 'Analog Drift', .35, 0, 1, 0, 'ext'],
  ['prio', 'Key Priority', 0, 0, 2, 3, 'ext', ['Last', 'Low', 'High']],
  ['clock', 'Clock', 1, 0, 1, 2, 'ext', ['LFO', 'Tempo']],
  ['clkDiv', 'Clock Division', 2, 0, 5, 6, 'ext', ['1/4', '1/8', '1/16', '1/32', '1/8T', '1/16T']],
  ['bpm', 'Tempo', 120, 40, 240, 0, 'ext'],
  ['swing', 'Swing', 0, 0, .5, 0, 'ext'],
  ['gateLen', 'Gate Length', .55, .05, 1, 0, 'ext'],
  ['arpOct', 'Arp Octaves', 1, 1, 4, 4, 'ext'],
  ['latch', 'Arp / Seq Latch', 0, 0, 1, 2, 'ext', ['Off', 'On']],
  ['accAmt', 'Accent Amount', .5, 0, 1, 0, 'ext'],
  // FX: REV7-style digital reverb
  ['revProg', 'Reverb Program', 0, 0, 9, 10, 'rev', ['Hall', 'Room', 'Vocal', 'Plate', 'Early Ref 1', 'Early Ref 2', 'Gate Reverb', 'Reverse Gate', 'White Room', 'Tunnel']],
  ['revTime', 'Reverb Time', .45, 0, 1, 0, 'rev'],
  ['revHigh', 'Reverb High Ratio', .6, 0, 1, 0, 'rev'],
  ['revPre', 'Reverb Delay', .12, 0, 1, 0, 'rev'],
  ['revER', 'ER / Rev Balance', .35, 0, 1, 0, 'rev'],
  ['revDiff', 'Reverb Diffusion', .75, 0, 1, 0, 'rev'],
  ['revLPF', 'Reverb LPF', .7, 0, 1, 0, 'rev'],
  // FX: TC 2290-style digital delay
  ['dlyTime', 'Delay Time', .4, 0, 1, 0, 'dly'],
  ['dlySync', 'Delay Sync', 1, 0, 1, 2, 'dly', ['Free', 'Tempo']],
  ['dlyDiv', 'Delay Division', 4, 0, 8, 9, 'dly', ['1/32', '1/16', '1/16D', '1/8T', '1/8', '1/8D', '1/4T', '1/4', '1/4D']],
  ['dlyFb', 'Delay Feedback', .35, 0, 1, 0, 'dly'],
  ['dlyMod', 'Delay Mod Depth', .08, 0, 1, 0, 'dly'],
  ['dlyRate', 'Delay Mod Rate', .3, 0, 1, 0, 'dly'],
  ['dlyHi', 'Delay High Cut', .7, 0, 1, 0, 'dly'],
  ['dlyLo', 'Delay Low Cut', .1, 0, 1, 0, 'dly'],
  ['dlyDuck', 'Delay Dynamics', 0, 0, 1, 0, 'dly'],
  ['dlyPing', 'Delay Ping-Pong', 1, 0, 1, 2, 'dly', ['On', 'Off']],
  // FX MIXER
  ['synLvl', 'Synth Level', .8, 0, 1, 0, 'mixer'],
  ['synPan', 'Synth Pan', .5, 0, 1, 0, 'mixer'],
  ['synRev', 'Synth to Reverb', .18, 0, 1, 0, 'mixer'],
  ['synDly', 'Synth to Delay', .12, 0, 1, 0, 'mixer'],
  ['dlyRev', 'Delay to Reverb', .15, 0, 1, 0, 'mixer'],
  ['revRet', 'Reverb Return', .7, 0, 1, 0, 'mixer'],
  ['dlyRet', 'Delay Return', .7, 0, 1, 0, 'mixer'],
  ['master', 'Master', .8, 0, 1, 0, 'mixer'],
  ['synMute', 'Synth Mute', 0, 0, 1, 2, 'mixer', ['Off', 'On']],
  ['revMute', 'Reverb Mute', 0, 0, 1, 2, 'mixer', ['Off', 'On']],
  ['dlyMute', 'Delay Mute', 0, 0, 1, 2, 'mixer', ['Off', 'On']],
];
/* switches whose "on" state is the top position (index 0), as printed: a value of 0 means ON for these */
export const P = {}; PARAMS.forEach((d, i) => P[d[0]] = i);
export const NP = PARAMS.length;
export const defaults = () => Float64Array.from(PARAMS, d => d[2]);
