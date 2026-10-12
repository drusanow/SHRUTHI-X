#!/bin/bash
# prof.sh <elf> <midi file> [secs]  -> audio DSP cycles per block, ISR cycles, idle
E=$1; FAB=$(avr-nm -C $E | awk '/ FillAudioBuffer\(\)/{print $1}'); G=$(avr-nm -C $E | awk '/num_glitches_/{print $1}' | sed 's/^0080//')
SUM=$(HIST=1 ./fw_driver $E $FAB $G $2 ${3:-2.0} 2>pcs.txt | grep sim_ms | sed 's/pb_total=[0-9]* final_pc=[0-9a-f]* //')
python3 - "$E" "$SUM" <<'P'
import sys,subprocess,bisect,collections,re
elf,summary=sys.argv[1],sys.argv[2]
syms=[]
for l in subprocess.run(['avr-nm','-C','-n','-S',elf],capture_output=True,text=True).stdout.splitlines():
    p=l.split(None,3)
    if len(p)==4 and p[2] in 'tTwW': syms.append((int(p[0],16),int(p[1],16),p[3]))
addrs=[s[0] for s in syms]
c=collections.Counter(); tot=0
for l in open('pcs.txt'):
    if not l.startswith('PC '): continue
    _,a,n=l.split(); a=int(a,16); n=int(n); tot+=n
    i=bisect.bisect_right(addrs,a)-1
    name=syms[i][2] if i>=0 and a<syms[i][0]+syms[i][1] else '?'
    c[name]+=n
dsp=re.compile(r'Oscillator::|Voice::|Part::ProcessBlock|SubOscillator|TransientGenerator|Envelope::|Lfo::|FillAudioBuffer|__prologue|__epilogue|__mul|__udiv|__div|AudioOutput|RingBuffer<avrlib::AudioOutput|Random::')
isr=re.compile(r'__vector_11')
d=sum(v for k,v in c.items() if dsp.search(k)); i=sum(v for k,v in c.items() if isr.search(k))
blocks=tot/512/40
print(f'{summary}\n  per block: dsp={d/blocks:.0f} isr39k={i/blocks:.0f} other={(tot-d-i)/blocks:.0f} (of 20480)')
for k,v in c.most_common(int(__import__('os').environ.get('TOPN','14'))): print(f'    {v/blocks:7.0f} {k[:60]}')
P
