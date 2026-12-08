# Compila el firmware con el nucleo oficial ArduinoCore-avr y su biblioteca
# SoftwareSerial, con las opciones del Arduino IDE para el UNO.
#   make -f Makefile.mk
#   make -f Makefile.mk DEFS_EXTRA='-DPERIODO_TELEMETRIA=5000UL'
#   make -f Makefile.mk RED=banco   (red y servidor del banco de pruebas simavr)
CORE   ?= ../../ArduinoCore-avr
SKETCH ?= wifi_esp01
OUT    := build_$(SKETCH)
MCU    := atmega328p
SS     := $(CORE)/libraries/SoftwareSerial/src
ifeq ($(RED),banco)
DEFS_EXTRA += -DWIFI_SSID='"IoT-Lab"' -DWIFI_CLAVE='"poligran2026"' \
              -DSERVIDOR_IP='"192.168.1.10"' -DSERVIDOR_PUERTO=9000 -DSERVIDOR_RUTA='"/telemetria"'
endif
DEFS   := -DF_CPU=16000000L -DARDUINO=10819 -DARDUINO_AVR_UNO -DARDUINO_ARCH_AVR $(DEFS_EXTRA)
INC    := -I$(CORE)/cores/arduino -I$(CORE)/variants/standard -I$(SS)
CFLAGS := -mmcu=$(MCU) -Os -g -ffunction-sections -fdata-sections -flto $(DEFS) $(INC)
CXXFLAGS := $(CFLAGS) -std=gnu++11 -fpermissive -fno-exceptions -fno-threadsafe-statics
LDFLAGS := -mmcu=$(MCU) -Os -flto -fuse-linker-plugin -Wl,--gc-sections

CORE_C   := $(wildcard $(CORE)/cores/arduino/*.c)
CORE_CPP := $(wildcard $(CORE)/cores/arduino/*.cpp)
CORE_OBJ := $(patsubst $(CORE)/cores/arduino/%,$(OUT)/core/%.o,$(CORE_C) $(CORE_CPP)) $(OUT)/SoftwareSerial.o

all: $(OUT)/$(SKETCH).elf $(OUT)/$(SKETCH).hex

$(OUT)/core/%.c.o: $(CORE)/cores/arduino/%.c
	@mkdir -p $(dir $@)
	avr-gcc $(CFLAGS) -std=gnu11 -c $< -o $@
$(OUT)/core/%.cpp.o: $(CORE)/cores/arduino/%.cpp
	@mkdir -p $(dir $@)
	avr-g++ $(CXXFLAGS) -c $< -o $@
$(OUT)/SoftwareSerial.o: $(SS)/SoftwareSerial.cpp
	@mkdir -p $(dir $@)
	avr-g++ $(CXXFLAGS) -c $< -o $@
$(OUT)/sketch.cpp: $(SKETCH)/$(SKETCH).ino
	@mkdir -p $(OUT)
	( echo '#include <Arduino.h>'; echo '#line 1 "$(SKETCH).ino"'; cat $< ) > $@
$(OUT)/sketch.o: $(OUT)/sketch.cpp
	avr-g++ $(CXXFLAGS) -c $< -o $@
$(OUT)/$(SKETCH).elf: $(OUT)/sketch.o $(CORE_OBJ)
	avr-gcc $(LDFLAGS) $^ -o $@
	avr-size -C --mcu=$(MCU) $@
$(OUT)/$(SKETCH).hex: $(OUT)/$(SKETCH).elf
	avr-objcopy -O ihex -R .eeprom $< $@
clean:
	rm -rf build_*
.PHONY: all clean
