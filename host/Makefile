# Host / WebAssembly build of the Shruthi BASS engine.
#   make native   -> bass_native (test runner, bit-exactness vs simavr)
#   make wasm     -> ../web/bass_engine.wasm and ../web/bass_engine.js (wasm2js
#                    fallback for hosts that block WebAssembly; needs binaryen)
FW = ../firmware
SRC = bass_host.cc $(FW)/bass/engine.cc $(FW)/bass/fx.cc $(FW)/bass/editor.cc $(FW)/bass/wavetables.cc $(FW)/bass/presets.cc $(FW)/bass/storage.cc \
      $(FW)/shruthi/oscillator.cc $(FW)/shruthi/note_stack.cc $(FW)/shruthi/resources.cc \
      $(FW)/avrlib/random.cc
HDRS = $(wildcard $(FW)/bass/*.h $(FW)/shruthi/*.h $(FW)/avrlib/*.h shim/*/*.h)
FLAGS = -DBASS_BUILD -I shim -I $(FW) -O2 -fno-exceptions -fno-rtti -Wno-narrowing \
        -fno-strict-aliasing -fwrapv -Wno-deprecated-declarations

native: bass_native
bass_native: $(SRC) $(HDRS) native_main.cc
	g++ -std=gnu++14 $(FLAGS) -o $@ $(SRC) native_main.cc

ui_test: $(SRC) $(HDRS) test/ui_test.cc
	g++ -std=gnu++14 $(FLAGS) -o $@ $(SRC) test/ui_test.cc

WASM2JS ?= npx --yes -p binaryen@116.0.0 wasm2js
wasm: ../web/bass_engine.wasm ../web/bass_engine.js
../web/bass_engine.js: ../web/bass_engine.wasm
	$(WASM2JS) $< -O2 --emscripten -o $@
../web/bass_engine.wasm: $(SRC) $(HDRS) libc/libc.c
	mkdir -p obj
	set -e; for f in $(SRC); do \
	  clang++ --target=wasm32 -std=gnu++14 -ffreestanding -nostdlibinc -isystem libc \
	    $$(clang -print-resource-dir | sed 's|$$|/include|;s|^|-isystem |') \
	    $(FLAGS) -fvisibility=hidden -fno-use-cxa-atexit -fno-threadsafe-statics -c $$f -o obj/$$(basename $$f).o; done
	clang --target=wasm32 -ffreestanding -nostdlibinc -isystem libc \
	  $$(clang -print-resource-dir | sed 's|$$|/include|;s|^|-isystem |') -O2 -c libc/libc.c -o obj/libc.o
	wasm-ld --no-entry --export-dynamic --export=__wasm_call_ctors -z stack-size=65536 \
	  --initial-memory=1048576 -o $@ obj/*.o
