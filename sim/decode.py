import sys
h=[l for l in open(sys.argv[1]).read().split() if all(c in '0123456789abcdef' for c in l) and len(l)>20][0]
b=bytes.fromhex(h); v=[b[i]|b[i+1]<<8 for i in range(0,len(b),2)]
names="saw square csaw pad fm fmfb vowel hpzpulse wavetable1 MORPH SYNSAW SYNSQR SINFLD 3SAW 3SQR VOSIM".split()
print('block',v[32],'progress',v[33],'budget/block',v[32]*512)
for i,n in enumerate(names): print(f'{n:11s} worst {v[2*i]:6d}  avg {v[2*i+1]:6d}  = {v[2*i]/v[32]:.0f} cyc/sample')
