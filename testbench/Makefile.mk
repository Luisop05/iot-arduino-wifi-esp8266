# Banco de pruebas: simavr 1.6 con el parche del UART (ver entrega 2)
SIMAVR_SRC ?= ../../simavr-src
tb_esp01: tb_esp01.c
	gcc -O2 -Wall -o $@ $< $(SIMAVR_SRC)/simavr/obj-x86_64-linux-gnu/libsimavr.a -lelf -lm
clean:
	rm -f tb_esp01
