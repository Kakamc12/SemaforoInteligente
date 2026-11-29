# Makefile - Semaforo Inteligente (versao de terminal)
#   make          compila ./semaforo
#   make run      compila e executa
# A janela grafica (Windows) e compilada pelo CMake: alvo semaforo_grafico.
# make ja define CC=cc, entao "CC ?= gcc" nao teria efeito
ifeq ($(origin CC),default)
CC       = gcc
endif
CFLAGS  ?= -std=c11 -Wall -Wextra -Wpedantic -g -O1 -Iinclude
FONTES   = src/main.c src/aleatorio.c src/atuador.c src/carro.c src/cenario.c src/cli.c \
           src/config.c src/controlador.c src/display.c src/estado.c src/fila_eventos.c \
           src/gerador_carros.c src/logger.c src/seguranca.c src/sensor.c

# funcoes POSIX que faltam no MinGW (rand_r), como no CMakeLists.txt
ifeq ($(OS),Windows_NT)
override CFLAGS += -include compat/win32_compat.h
endif

.DEFAULT_GOAL := semaforo

semaforo: $(FONTES)
	$(CC) $(CFLAGS) -pthread $^ -o $@

run: semaforo
	mkdir -p logs && ./semaforo

clean:
	rm -f semaforo semaforo.exe

.PHONY: run clean
