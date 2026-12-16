BUILD ?= build
CMAKE ?= cmake

.PHONY: all configure build test install gui run-gui clean

all: build

configure:
	$(CMAKE) -S . -B $(BUILD) -DCMAKE_BUILD_TYPE=Release

build: configure
	$(CMAKE) --build $(BUILD) --parallel

test: build
	ctest --test-dir $(BUILD) --output-on-failure

install: build
	$(CMAKE) --install $(BUILD)

gui:
	python3 -m py_compile gui/all_studio.py

run-gui:
	./all-studio

clean:
	rm -rf $(BUILD)
