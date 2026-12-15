CXX ?= g++
LD ?= ld
BUILD := build
A2EX_PACK := formats/A2EX/build/a2ex-pack

.PHONY: all tools hello editor a2cc-square clean
all: tools hello editor

tools:
	$(MAKE) -C formats/A2EX

$(BUILD):
	mkdir -p $(BUILD)

hello: tools | $(BUILD)
	$(MAKE) -C SDK/examples/SQUARE/hello BUILD=$(abspath $(BUILD)) PACKER=$(abspath $(A2EX_PACK))

editor: tools | $(BUILD)
	$(MAKE) -C SDK/examples/SQUARE/editor BUILD=$(abspath $(BUILD)) PACKER=$(abspath $(A2EX_PACK))

a2cc-square:
	chmod +x SDK/examples/SQUARE/a2cc/a2cc-square.sh

clean:
	rm -rf $(BUILD)
	$(MAKE) -C formats/A2EX clean

test: all
	SDK/examples/SQUARE/a2cc/a2cc-square.sh tests/square-smoke.cpp $(BUILD)/a2cc-square-smoke.a2ex
	$(A2EX_PACK) --arch square $(BUILD)/hello-square.elf $(BUILD)/hello-square-repacked.a2ex
	$(A2EX_PACK) --arch square $(BUILD)/editor-square.elf $(BUILD)/editor-square-repacked.a2ex
	$(MAKE) -C formats/A2EX >/dev/null
	formats/A2EX/build/a2ex-inspect $(BUILD)/hello-square.a2ex
	formats/A2EX/build/a2ex-inspect $(BUILD)/editor-square.a2ex
	formats/A2EX/build/a2ex-inspect $(BUILD)/a2cc-square-smoke.a2ex
.PHONY: test
