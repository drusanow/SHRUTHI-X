"""SHRUTHI X factory presets: one source for the firmware bank and the page.

Writes firmware/bass/presets.{h,cc} (PROGMEM bank, loaded from the LOAD page
or by MIDI Program Change) and web/presets.json (names and descriptions for
the emulator page). The prefix in PRESETS gives the category (B- bass,
L- lead, P- pad, D- drums / percussion, X- external audio); it is not stored
in the patch name.
The firmware shows the category in capitals above the name.

Enumerations (see firmware/bass/patch.h, engine.cc):
  shapes  0 off 1 saw 2 sqr 3 tri 4 csaw 5 mrph 6 ssaw 7 ssqr 8 sfld 9 3saw
          10 fm 11 czrs 12 vosm 13 wanl 14 whrm 15 wvoc 16 wmtl 17 wfld 18 wsyn
          19 wres 20 wstr   (1.6: digital and glass removed)
  sources 0 lfo1 1 lfo2 2 envf 3 enva 4 velo 5 note 6 whl 7 aft 8 bend 9 rand
          10 nois 11 ofs
  dests   0 off 1 pit 2 pt1 3 pt2 4 pt3 5 prm 6 pr1 7 pr2 8 pr3 9 lv1 10 lv2
          11 lv3 12 sub 13 noi 14 cut 15 res 16 drv 17 fld 18 vca 19 lr1 20 lr2
          21 rvb 22 aud (how far the VCA opens for the audio input)
  lfo     0 tri 1 sin 2 sqr 3 sdn 4 sup 5 s&h
  op      0 sum 1 ring 2 xor 3 hard sync 4 soft sync 5 ring + hard sync
  sync3   0 off 1 hard 2 soft
  dirt    0 cubic 1 hard 2 tube 3 rectify 4 sine 5 fuzz
  fx      0 reverb (rvb = mix, rvbDecay = decay, rvbDamp = damping)
          1 chorus (rvbDecay = rate, rvbDamp = depth)
          2 flanger (rvbDecay = rate, rvbDamp = feedback)
          3 echo (rvbDecay = time, rvbDamp = feedback); rvb = mix for all
  mode    0 lp 1 bp 2 lpOD 3 bpOD 4 lpFM 5 bpFM 6 lpOF 7 bpOF (Polivoks board:
          overdrive and FM feedback switches)
"""
import json, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

INIT = dict(
    osc=[[1, 0, 0, 0, 100], [2, 64, -12, 3, 70], [0, 0, 0, 0, 0]],
    sub=60, subShape=0, noise=0, drive=0, fold=0,
    cutoff=40, res=20, fenv=30, track=64, mode=0,
    amp=[0, 50, 100, 20], flt=[0, 45, 20, 30], pitchEnv=0, pitchDecay=60,
    glide=0, legato=1, lfo=[[60, 0], [30, 1]], rvb=0, rvbDecay=80, rvbDamp=90,
    mod=[[4, 14, 20], [4, 18, 16], [0, 1, 0], [6, 5, 0], [1, 5, 0], [7, 14, 0],
         [2, 0, 0], [11, 0, 0]],
    name='init', op=0, sync3=0, dirt=0, gain=64, dec=0, bits=0, fx=0)

OFF = [0, 0, 0, 0, 0]

PRESETS = [
    # ---- Bass ----
    ('B-Sub', 'saw + square sub, round', dict(
        osc=[[1, 0, 0, 0, 80], OFF, OFF], sub=110, cutoff=30, res=8, fenv=20,
        amp=[0, 40, 110, 12], flt=[0, 40, 30, 20],
        mod=[[4, 14, 15], [4, 18, 20], [6, 14, 30]])),
    ('B-Reese', '3 detuned saws, LFO on filter', dict(
        osc=[[1, 0, 0, -9, 90], [1, 0, 0, 10, 90], [1, 0, -12, 3, 70]], sub=0,
        cutoff=48, res=22, fenv=10, drive=18, amp=[2, 60, 115, 20],
        lfo=[[18, 0], [8, 1]], mod=[[0, 14, 12], [1, 3, 2], [4, 18, 12], [6, 16, 40]])),
    ('B-Acid', 'pulse into resonant Polivoks, glide', dict(
        osc=[[2, 20, 0, 0, 120], OFF, OFF], sub=0, cutoff=22, res=108, fenv=58,
        track=40, flt=[0, 36, 0, 25], amp=[0, 60, 90, 12], glide=70, legato=1,
        drive=40, mod=[[4, 14, 45], [4, 16, 30], [6, 15, -30]])),
    ('B-Punch', 'pitch envelope, env-swept fold', dict(
        osc=[[1, 0, 0, 0, 100], [3, 0, 0, 0, 60], OFF], sub=90, pitchEnv=30,
        pitchDecay=30, cutoff=50, res=10, fenv=35, flt=[0, 30, 10, 20],
        amp=[0, 35, 70, 15], drive=55, fold=5, mod=[[4, 18, 30], [2, 17, 25]])),
    ('B-Growl', 'LFO scans the fold table, wheel folds', dict(
        osc=[[17, 40, 0, 0, 110], [1, 0, -12, 4, 60], OFF], sub=50, cutoff=70,
        res=30, fenv=15, drive=35, amp=[0, 60, 110, 20], lfo=[[50, 0], [20, 1]],
        mod=[[0, 6, 45], [1, 14, 15], [6, 17, 40], [4, 18, 16]])),
    ('B-Hall', 'saw + sub into a long, dark hall', dict(
        osc=[[1, 0, 0, 0, 100], [1, 0, 12, 6, 50], OFF], sub=80, cutoff=45,
        res=25, fenv=35, flt=[0, 50, 20, 40], amp=[0, 60, 80, 40], rvb=75,
        rvbDecay=122, rvbDamp=45, mod=[[4, 14, 20], [4, 18, 16]])),
    ('B-Sync', 'hard-synced saw, envelope sweeps the slave', dict(
        osc=[[1, 0, 0, 0, 50], [1, 0, 12, 0, 100], OFF], op=3, sub=70,
        cutoff=55, res=30, fenv=25, flt=[0, 40, 10, 25], amp=[0, 55, 90, 15],
        drive=25, mod=[[2, 3, 45], [4, 14, 20], [4, 18, 16], [6, 3, 40]])),
    ('B-Ring', 'saw ring-modulated by a fifth, clean sub', dict(
        osc=[[1, 0, 0, 0, 40], [3, 0, 7, 0, 100], OFF], op=1, sub=95,
        cutoff=50, res=20, fenv=30, flt=[0, 35, 15, 20], amp=[0, 50, 100, 15],
        lfo=[[30, 1], [12, 0]], mod=[[4, 14, 20], [4, 18, 16], [1, 3, 1]])),
    ('B-Tube', 'detuned saws through tube drive, hot Polivoks', dict(
        osc=[[1, 0, 0, -5, 90], [1, 0, 0, 6, 80], OFF], sub=70, cutoff=35,
        res=35, fenv=30, flt=[0, 40, 20, 25], amp=[0, 50, 100, 15], drive=60,
        dirt=2, gain=100, mod=[[4, 14, 20], [4, 18, 16], [6, 16, 40]])),
    ('B-Crush', 'square + sub, 4-bit, decimated', dict(
        osc=[[2, 30, 0, 0, 100], OFF, OFF], sub=90, subShape=3, cutoff=60,
        res=15, fenv=25, flt=[0, 40, 20, 20], amp=[0, 45, 100, 12], dirt=1,
        bits=4, dec=3, mod=[[4, 14, 20], [4, 18, 16], [6, 14, 30]])),
    ('B-Drive', 'Polivoks overdrive: saw + sub growling through the low-pass', dict(
        osc=[[1, 0, 0, 0, 100], [2, 50, 0, 7, 60], OFF], sub=90, mode=2,
        cutoff=38, res=55, fenv=35, flt=[0, 45, 15, 25], amp=[0, 50, 100, 15],
        gain=96, mod=[[4, 14, 20], [4, 18, 16], [6, 14, 35]])),
    ('B-Liquid', 'triangle + soft saw, slow chorus, round and wide', dict(
        osc=[[3, 0, 0, 0, 125], [1, 0, 0, 5, 65], OFF], sub=85, cutoff=55,
        res=20, fenv=20, flt=[0, 50, 30, 25], amp=[0, 55, 105, 20], rvb=110,
        rvbDecay=30, rvbDamp=90, fx=1, mod=[[4, 14, 20], [4, 18, 16], [6, 14, 30]])),
    # ---- Lead ----
    ('L-Metal', 'envelope scans the metal table', dict(
        osc=[[16, 20, 12, 0, 110], [16, 20, 0, 6, 60], OFF], sub=30, cutoff=75,
        res=25, fenv=30, flt=[0, 40, 0, 40], amp=[0, 45, 0, 50], rvb=65,
        rvbDecay=108, rvbDamp=75, mod=[[2, 6, 40], [4, 14, 40], [4, 18, 20]])),
    ('L-PPG', 'harmonic + analog tables, S&H scan', dict(
        osc=[[14, 44, 12, 0, 100], [13, 70, 0, 5, 70], OFF], sub=0, cutoff=90,
        res=18, fenv=20, flt=[0, 50, 40, 40], amp=[0, 70, 60, 55],
        lfo=[[70, 5], [30, 1]], rvb=50, rvbDecay=100, rvbDamp=80,
        mod=[[0, 6, 12], [2, 7, 30], [4, 18, 16]])),
    ('L-SyncLead', 'classic sync lead: wheel and envelope sweep', dict(
        osc=[[1, 0, 0, 0, 40], [1, 0, 7, 0, 110], OFF], op=3, sub=0,
        cutoff=90, res=25, fenv=15, amp=[0, 60, 110, 30], drive=30, glide=30,
        legato=1, lfo=[[75, 1], [30, 1]],
        mod=[[6, 3, 50], [2, 3, 30], [0, 1, 1], [4, 18, 16]])),
    ('L-Bell', 'ring-modulated triangles, bell decay', dict(
        osc=[[3, 0, 0, 0, 30], [3, 0, 19, 0, 110], OFF], op=1, sub=0,
        cutoff=100, res=10, fenv=10, amp=[0, 75, 0, 65], flt=[0, 60, 30, 50],
        rvb=60, rvbDecay=105, rvbDamp=60, mod=[[4, 18, 24], [4, 14, 20]])),
    ('L-Scream', 'band-pass Polivoks, fuzz, aftertouch opens', dict(
        osc=[[1, 0, 0, 0, 100], [2, 40, 12, 4, 70], OFF], sub=0, mode=1,
        cutoff=60, res=100, fenv=20, amp=[0, 60, 110, 25], drive=70, dirt=5,
        gain=90, mod=[[7, 14, 40], [4, 18, 16], [0, 1, 1]], lfo=[[80, 1], [30, 1]])),
    ('L-Hoover', 'super saw + octave, pitch scoops into the note', dict(
        osc=[[9, 90, 0, 0, 100], [1, 0, -12, 5, 80], OFF], sub=0, cutoff=80,
        res=20, fenv=15, amp=[0, 60, 110, 30], pitchEnv=-20, pitchDecay=60,
        glide=60, legato=1, lfo=[[65, 1], [30, 1]], drive=25,
        mod=[[0, 1, 1], [4, 18, 16], [6, 6, 30]])),
    ('L-Square', 'PWM pair, vibrato, light glide', dict(
        osc=[[2, 40, 0, 0, 100], [2, 40, 0, 8, 80], OFF], sub=0, cutoff=85,
        res=15, fenv=10, amp=[0, 60, 110, 25], glide=20, legato=1,
        lfo=[[40, 0], [72, 1]], mod=[[0, 6, 30], [0, 7, -30], [1, 1, 1], [4, 18, 16]])),
    ('L-Reso', 'resonant-sweep table opened by the envelope', dict(
        osc=[[19, 15, 0, 0, 100], [19, 15, 0, 7, 80], OFF], sub=0, cutoff=100,
        res=10, fenv=10, flt=[0, 55, 30, 40], amp=[0, 60, 110, 30], glide=20,
        legato=1, lfo=[[70, 1], [30, 1]],
        mod=[[2, 5, 50], [6, 5, 30], [0, 1, 1], [4, 18, 16]])),
    ('L-SyncWave', 'sync-sweep table: aftertouch and LFO tear it open', dict(
        osc=[[18, 30, 0, 0, 105], [1, 0, -12, 4, 60], OFF], sub=0, cutoff=95,
        res=20, fenv=10, amp=[0, 60, 110, 30], drive=30, lfo=[[35, 0], [70, 1]],
        mod=[[7, 6, 50], [0, 6, 20], [1, 1, 1], [4, 18, 16]])),
    ('L-Howl', 'Polivoks FM feedback in band-pass: vocal, snarling', dict(
        osc=[[1, 0, 0, 0, 120], [2, 30, 12, 6, 85], OFF], sub=0, mode=5,
        cutoff=62, res=70, fenv=25, flt=[0, 50, 30, 35], amp=[0, 60, 110, 30],
        gain=90, glide=25, legato=1, lfo=[[70, 1], [30, 1]],
        mod=[[7, 14, 30], [6, 15, 40], [0, 1, 1], [4, 18, 16]])),
    ('L-Jet', 'super saw through a feedback flanger sweep', dict(
        osc=[[9, 80, 0, 0, 105], [2, 40, -12, 3, 50], OFF], sub=0, cutoff=90,
        res=25, fenv=15, amp=[0, 60, 110, 35], rvb=127, rvbDecay=22,
        rvbDamp=105, fx=2, lfo=[[70, 1], [30, 1]],
        mod=[[0, 1, 1], [4, 18, 16], [6, 14, 30]])),
    ('L-Dub', 'square lead into a long dark echo, wheel brings up the echo', dict(
        osc=[[2, 40, 0, 0, 100], [2, 40, 12, 6, 40], OFF], sub=0, cutoff=70,
        res=30, fenv=25, flt=[0, 50, 20, 30], amp=[0, 50, 90, 25], rvb=80,
        rvbDecay=94, rvbDamp=85, fx=3, glide=15, legato=1, lfo=[[72, 1], [30, 1]],
        mod=[[0, 1, 1], [4, 18, 16], [4, 14, 20], [6, 21, 40]])),
    ('L-Siren', 'dub siren: square wobbles in pitch, echo trails', dict(
        osc=[[2, 64, 12, 0, 95], OFF, OFF], sub=0, cutoff=85, res=35,
        fenv=10, amp=[0, 60, 120, 40], rvb=80, rvbDecay=60, rvbDamp=80, fx=3,
        lfo=[[62, 0], [8, 0]], mod=[[0, 1, 40], [1, 1, 20], [6, 6, 50], [4, 18, 12]])),
    # ---- Pad ----
    ('P-VoxPad', 'formant scan, big dark reverb', dict(
        osc=[[15, 10, 12, -4, 90], [15, 30, 12, 5, 80], [14, 60, 0, 0, 50]],
        sub=0, cutoff=85, res=15, fenv=0, amp=[55, 60, 120, 75],
        lfo=[[22, 0], [9, 1]], rvb=80, rvbDecay=118, rvbDamp=70,
        mod=[[0, 5, 50], [1, 1, 1], [7, 14, 30], [4, 18, 8]])),
    ('P-Glass', 'soft-synced saw over a triangle, shimmer', dict(
        osc=[[3, 0, 0, 0, 60], [1, 0, 12, 0, 90], [3, 0, 19, 3, 40]], op=4,
        sub=0, cutoff=75, res=20, fenv=10, amp=[60, 60, 110, 80],
        lfo=[[25, 1], [10, 0]], rvb=85, rvbDecay=120, rvbDamp=50,
        mod=[[1, 3, 25], [0, 1, 1], [4, 18, 8]])),
    ('P-Warm', 'super saw and sub octave, slow filter drift', dict(
        osc=[[9, 60, 0, 0, 115], [3, 0, -12, 0, 85], OFF], sub=0, cutoff=72,
        res=15, fenv=10, amp=[70, 60, 115, 80], lfo=[[12, 1], [20, 0]], rvb=70,
        rvbDecay=110, rvbDamp=80, mod=[[0, 14, 15], [1, 1, 1], [4, 18, 8]])),
    ('P-Choir', 'detuned vocal tables, vibrato', dict(
        osc=[[15, 40, 0, -6, 90], [15, 60, 0, 7, 85], [15, 20, 12, 0, 40]],
        sub=0, cutoff=80, res=10, fenv=0, amp=[75, 60, 115, 85],
        lfo=[[18, 1], [60, 1]], rvb=90, rvbDecay=118, rvbDamp=60,
        mod=[[0, 5, 40], [1, 1, 1], [4, 18, 8]])),
    ('P-Dark', 'band-pass drone, slow sweep, huge tail', dict(
        osc=[[13, 50, 0, 0, 90], [1, 0, -12, 4, 70], OFF], sub=40, mode=1,
        cutoff=45, res=60, fenv=0, amp=[80, 60, 120, 90], lfo=[[10, 0], [6, 1]],
        rvb=100, rvbDecay=125, rvbDamp=90, mod=[[0, 14, 20], [1, 5, 30], [4, 18, 8]])),
    ('P-Evolve', 'vocal and harmonic tables scanned by S&H and slow LFO', dict(
        osc=[[15, 30, 0, 0, 85], [14, 60, 12, 5, 70], OFF], sub=0, cutoff=70,
        res=20, fenv=10, amp=[65, 60, 115, 80], lfo=[[30, 5], [8, 0]], rvb=80,
        rvbDecay=115, rvbDamp=70, mod=[[0, 6, 50], [1, 7, 40], [4, 18, 8]])),
    ('P-Sweep', 'slow resonant filter envelope over saws', dict(
        osc=[[1, 0, 0, -6, 90], [1, 0, 0, 6, 90], [1, 0, 12, 0, 40]], sub=0,
        cutoff=25, res=70, fenv=50, flt=[90, 100, 40, 90], amp=[50, 60, 115, 80],
        rvb=60, rvbDecay=112, rvbDamp=60, mod=[[4, 18, 8], [0, 15, 10]])),
    ('P-Strings', 'string-ensemble table, three detuned voices', dict(
        osc=[[20, 60, 0, -7, 90], [20, 70, 0, 8, 85], [20, 30, -12, 0, 45]],
        sub=0, cutoff=80, res=10, fenv=0, amp=[70, 60, 120, 85],
        lfo=[[14, 1], [24, 0]], rvb=85, rvbDecay=118, rvbDamp=55,
        mod=[[0, 5, 25], [1, 1, 1], [4, 18, 8]])),
    ('P-Crystal', 'metal table drifting over a triangle, huge tail', dict(
        osc=[[16, 30, 12, 0, 90], [3, 0, 0, 0, 60], [16, 60, 19, 5, 35]],
        sub=0, cutoff=95, res=10, fenv=0, amp=[50, 70, 110, 95],
        lfo=[[10, 1], [6, 0]], rvb=95, rvbDecay=122, rvbDamp=40,
        mod=[[0, 6, 40], [1, 8, 30], [4, 18, 8]])),
    ('P-Ensemble', 'detuned saws and strings table in a deep chorus', dict(
        osc=[[1, 0, 0, -5, 105], [20, 60, 0, 6, 100], [1, 0, 12, 0, 45]], sub=0,
        cutoff=78, res=12, fenv=5, amp=[60, 60, 120, 80], rvb=127,
        rvbDecay=40, rvbDamp=115, fx=1, lfo=[[16, 1], [22, 0]],
        mod=[[0, 14, 10], [1, 1, 1], [4, 18, 8]])),
    ('P-Flange', 'vocal-table pad with a slow, deep flanger', dict(
        osc=[[15, 40, 0, -4, 115], [1, 0, 12, 5, 75], OFF], sub=0, noise=12,
        cutoff=80, res=15, fenv=0, amp=[70, 60, 118, 85], rvb=120,
        rvbDecay=8, rvbDamp=110, fx=2, lfo=[[14, 0], [30, 1]],
        mod=[[0, 5, 30], [1, 1, 1], [4, 18, 8]])),
    # ---- Drums / percussion ----
    ('D-Kick', 'triangle with a fast pitch drop, tube grit', dict(
        osc=[[3, 0, 0, 0, 120], OFF, OFF], sub=0, cutoff=50, res=0, fenv=20,
        flt=[0, 30, 0, 20], amp=[0, 45, 0, 30], pitchEnv=63, pitchDecay=40,
        legato=0, drive=30, dirt=2, mod=[[4, 18, 30]])),
    ('D-Snare', 'triangle body + noise through band-pass', dict(
        osc=[[3, 0, 12, 0, 95], OFF, OFF], sub=0, noise=127, mode=1, cutoff=90, gain=110,
        res=20, fenv=20, flt=[0, 30, 0, 20], amp=[0, 35, 0, 30], pitchEnv=40,
        pitchDecay=20, legato=0, rvb=40, rvbDecay=90, rvbDamp=60,
        mod=[[4, 18, 30]])),
    ('D-Hat', 'noise through a high band-pass, short', dict(
        osc=[OFF, OFF, OFF], sub=0, noise=127, mode=1, cutoff=125, res=55, gain=127,
        fenv=0, amp=[0, 15, 0, 15], legato=0, mod=[[4, 18, 40], [9, 14, 10]])),
    ('D-Tom', 'pitched triangle drum in a room', dict(
        osc=[[3, 0, 0, 0, 110], [2, 30, 12, 0, 30], OFF], sub=0, cutoff=60,
        res=15, fenv=25, flt=[0, 40, 0, 30], amp=[0, 55, 0, 45], pitchEnv=25,
        pitchDecay=55, legato=0, rvb=50, rvbDecay=100, rvbDamp=70,
        mod=[[4, 18, 30]])),
    ('D-Zap', 'FM blip xor square, steep pitch dive', dict(
        osc=[[10, 60, 0, 0, 100], [2, 20, 12, 0, 60], OFF], op=2, sub=0,
        cutoff=100, res=40, fenv=10, amp=[0, 35, 0, 25], pitchEnv=63,
        pitchDecay=25, legato=0, mod=[[2, 6, 40], [4, 18, 30]])),
    ('D-DubStab', 'saw + fifth stab, resonant pluck, echo tail', dict(
        osc=[[1, 0, 0, 0, 110], [1, 0, 7, 4, 95], [1, 0, 12, 0, 60]], sub=0,
        cutoff=55, res=45, fenv=40, flt=[0, 40, 0, 25], amp=[0, 55, 0, 35],
        legato=0, rvb=100, rvbDecay=80, rvbDamp=100, fx=3,
        mod=[[4, 14, 25], [4, 18, 24]])),
    # ---- External audio (the Shruthi's audio input, mixed into the Polivoks
    # board in analog: it reaches the filter and VCA, not the digital reverb)
    ('X-AudioIn', 'audio input through the Polivoks: VCA open, LFO sweeps the filter', dict(
        osc=[OFF, OFF, OFF], sub=0, noise=0, cutoff=48, res=88, fenv=0, track=0,
        amp=[0, 40, 127, 30], lfo=[[34, 0], [6, 1]], rvb=0,
        mod=[[11, 22, 63], [0, 14, 24], [1, 19, 14], [6, 14, 30], [7, 15, 30]])),
    ('Init', 'saw + square + sub', dict()),
]


def patch_bytes(name, o):
    p = dict(INIT)
    p.update(o)
    if 'mod' in o:
        p['mod'] = list(o['mod']) + [[0, 0, 0]] * (8 - len(o['mod']))
    b = []
    for shape, param, rng, det, level in p['osc']:
        b += [shape, param, rng & 0xff, det & 0xff, level]
    b += [p['sub'], p['subShape'], p['noise'], p['drive'], p['fold'],
          p['cutoff'], p['res'], p['fenv'] & 0xff, p['track'], p['mode']]
    b += p['amp'] + p['flt']
    b += [p['pitchEnv'] & 0xff, p['pitchDecay'], p['glide'], p['legato']]
    b += p['lfo'][0] + p['lfo'][1]
    b += [p['rvb'], p['rvbDecay'], p['rvbDamp']]
    for src, dst, amt in p['mod']:
        b += [src, dst, amt & 0xff]
    label = name[2:] if name[1:2] == '-' else name
    assert len(label) <= 8, label
    b += [ord(c) for c in (label + ' ' * 8)[:8]]
    b += [p['op'], p['sync3'], p['dirt'], p['gain'], p['dec'], p['bits'] | (p['fx'] << 4)]
    assert len(b) == 82, (name, len(b))
    return b


CATEGORIES = ['BASS', 'LEAD', 'PAD', 'PERC', 'INIT', 'EXT']


def category(name):
    return {'B': 0, 'L': 1, 'P': 2, 'D': 3, 'X': 5}[name[0]] if name[1:2] == '-' else 4


def main():
    rows = [(n, d, patch_bytes(n, o)) for n, d, o in PRESETS]
    names = [n[2:] if n[1:2] == '-' else n for n, _, _ in rows]
    assert len(set(names)) == len(names), names
    # Packed storage (saves ~0.9 KB of flash): the last preset (Init) is
    # stored whole as preset_base; every preset is a 10-byte mask over the
    # 74 non-name bytes (0..67, 76..81; bit set = differs from the base)
    # followed by the differing bytes. Names are a separate table.
    base = rows[-1][2]
    fields = [i for i in range(82) if not 68 <= i < 76]
    packed = []
    for n, d, b in rows:
        mask = [0] * 10
        values = []
        for k, i in enumerate(fields):
            if b[i] != base[i]:
                mask[k >> 3] |= 1 << (k & 7)
                values.append(b[i])
        packed.append((n, d, mask + values))
    h = os.path.join(ROOT, 'firmware/bass/presets.h')
    cc = os.path.join(ROOT, 'firmware/bass/presets.cc')
    with open(h, 'w') as f:
        f.write('// Generated by tools/bass_presets.py -- do not edit.\n'
                '#ifndef BASS_PRESETS_H_\n#define BASS_PRESETS_H_\n\n'
                '#include <avr/pgmspace.h>\n\n#include "avrlib/base.h"\n#include "bass/patch.h"\n\n'
                'namespace bass {\n\n'
                'static const uint8_t kNumPresets = %d;\n'
                '// Unpacks factory preset n into a patch.\n'
                'void ReadPreset(uint8_t n, uint8_t* patch);\n'
                'extern const prog_char preset_names[kNumPresets][8] PROGMEM;\n'
                '// 0 bass, 1 lead, 2 pad, 3 percussion, 4 init, 5 external audio.\n'
                'extern const prog_uint8_t preset_category[kNumPresets] PROGMEM;\n\n'
                '}  // namespace bass\n\n#endif  // BASS_PRESETS_H_\n' % len(rows))
    with open(cc, 'w') as f:
        f.write('// Generated by tools/bass_presets.py -- do not edit.\n'
                '#include "bass/presets.h"\n\n#include <string.h>\n\nnamespace bass {\n\n'
                '// Init, whole: every preset is stored as its differences from it.\n'
                'static const prog_uint8_t preset_base[kPatchSize] PROGMEM = {\n  %s\n};\n\n'
                '// Per preset: 10-byte mask over bytes 0..67 and 76..81 (set = differs\n'
                '// from preset_base), then the differing bytes.\n'
                'static const prog_uint8_t preset_packed[] PROGMEM = {\n'
                % ', '.join(str(x) for x in base))
        for n, d, b in packed:
            f.write('  // %s: %s\n  %s,\n' % (n, d, ', '.join(str(x) for x in b)))
        f.write('};\n\nconst prog_char preset_names[kNumPresets][8] PROGMEM = {\n')
        for n, d, b in rows:
            f.write('  { %s },\n' % ', '.join(str(x) for x in b[68:76]))
        f.write('};\n\nconst prog_uint8_t preset_category[kNumPresets] PROGMEM = {\n  %s\n};\n'
                % ', '.join(str(category(n)) for n, _, _ in rows))
        f.write('''
void ReadPreset(uint8_t n, uint8_t* patch) {
  memcpy_P(patch, preset_base, kPatchSize);
  memcpy_P(patch + 68, preset_names[n], 8);
  const prog_uint8_t* p = preset_packed;
  while (true) {
    const prog_uint8_t* value = p + 10;
    uint8_t index = 0;
    for (uint8_t i = 0; i < 10; ++i) {
      uint8_t mask = pgm_read_byte(p + i);
      for (uint8_t bit = 0; bit < 8; ++bit) {
        if (index == 68) index = 76;  // the name is stored apart
        if (mask & 1) {
          if (!n) patch[index] = pgm_read_byte(value);
          ++value;
        }
        mask >>= 1;
        ++index;
      }
    }
    if (!n) return;
    --n;
    p = value;
  }
}
''')
        f.write('\n}  // namespace bass\n')
    with open(os.path.join(ROOT, 'web/presets.json'), 'w') as f:
        json.dump([{'name': n[2:] if n[1:2] == '-' else n, 'd': d,
                    'cat': CATEGORIES[category(n)]}
                   for n, d, _ in rows], f, indent=1)
    print('%d presets' % len(rows))


if __name__ == '__main__':
    main()
