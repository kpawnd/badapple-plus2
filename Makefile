PROJECT_ROOT := .
BUILD_DIR := $(PROJECT_ROOT)/build
HOST_SRC := $(PROJECT_ROOT)/host/src/stream_bad_apple.c
HOST_EXE := $(BUILD_DIR)/stream_bad_apple.exe
HOST_OBJ := $(BUILD_DIR)/stream_bad_apple.obj
FW_DIR := $(PROJECT_ROOT)/firmware/m5stickc-plus2-diagnostic
COM_PORT ?= COM3

.PHONY: all build-dir host firmware upload clean

all: host firmware

build-dir:
	powershell -NoProfile -Command "New-Item -ItemType Directory -Force -Path '$(BUILD_DIR)' | Out-Null"

host: build-dir
	cl /nologo /W4 /O2 /D_CRT_SECURE_NO_WARNINGS /Fo$(HOST_OBJ) $(HOST_SRC) /link /OUT:$(HOST_EXE)

firmware:
	pio run -d $(FW_DIR)

upload:
	pio run -d $(FW_DIR) -t upload --upload-port $(COM_PORT)

clean:
	powershell -NoProfile -Command "if (Test-Path '$(BUILD_DIR)') { Remove-Item -Recurse -Force '$(BUILD_DIR)' }"
	powershell -NoProfile -Command "if (Test-Path '$(FW_DIR)/.pio/build') { Remove-Item -Recurse -Force '$(FW_DIR)/.pio/build' }"
