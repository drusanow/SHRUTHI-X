"""Build web/shruthi-bass.html: the SHRUTHI X firmware page with its real-time
engine inlined: bass_engine.wasm (host/Makefile) as base64, its wasm2js
translation bass_engine.js as a fallback, and the voice (bass-voice.js)."""
import base64
voice = open('bass-voice.js').read()
wasm = base64.b64encode(open('bass_engine.wasm', 'rb').read()).decode()
js = open('bass_engine.js').read()
assert js.lstrip().startswith('function instantiate(info)')
js = 'var bassEngineJs = (function () {\n' + js + '\nreturn instantiate;\n})();\n'
for part in (voice, js):
    assert '</script' not in part.lower()
page = open('bass.src.html').read()
presets = open('presets.json').read()
page = page.replace('/*PRESETS_JSON*/', presets).replace('/*WASM*/', wasm).replace('/*VOICE*/', voice).replace('/*ENGINEJS*/', js)
open('shruthi-bass.html', 'w').write(page)
print(len(page))
