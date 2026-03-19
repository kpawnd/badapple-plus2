PROJECT_ROOT := .
FW_DIR := $(PROJECT_ROOT)/firmware/m5stickc-plus2-diagnostic
COM_PORT ?= COM3

.PHONY: all firmware upload clean

all: firmware

firmware:
	pio run -d $(FW_DIR)

upload:
	pio run -d $(FW_DIR) -t upload --upload-port $(COM_PORT)

clean:
	powershell -NoProfile -Command "if (Test-Path '$(FW_DIR)/.pio/build') { Remove-Item -Recurse -Force '$(FW_DIR)/.pio/build' }"
