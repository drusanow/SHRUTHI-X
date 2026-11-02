"""Build web/shruthi-bass.html: the bass firmware page with the emulator inlined."""
import re
strip = lambda s: re.sub(r'^export ', '', s, flags=re.M)
core = strip(open('shruthi-core.js').read())
model = strip(open('pwm-model.js').read()).replace('const F_CPU = 20e6;\n', '')
engine = '\n'.join([open('avr8js.iife.js').read(), core, model, open('engine.js').read()])
assert '</script' not in engine.lower()
page = open('bass.src.html').read()
page = page.replace('/*ENGINE*/', engine).replace('/*FWBASS*/', open('fw_bass.hex').read())
open('shruthi-bass.html', 'w').write(page)
print(len(page))
