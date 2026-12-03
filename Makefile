# Makefile - Semaforo Inteligente (mesmos alvos do CMakeLists.txt)
#   make                    compila ./semaforo e ./semaforo_grafico
#   make run_terminal       compila e executa a versao de terminal (ou: make run)
#   make run_grafico        compila e abre a janela (DirectX 11 no Windows, OpenGL no Linux)
#   make BUILD=release      sem simbolos de depuracao (rode "make clean" antes de trocar)
# No Windows use mingw32-make com o MinGW-w64 no PATH.
# make ja define CC=cc, entao "CC ?= gcc" nao teria efeito
ifeq ($(origin CC),default)
CC       = gcc
endif
BUILD   ?= debug
ifeq ($(BUILD),release)
OTIMIZA  = -O3 -DNDEBUG
else
OTIMIZA  = -g
endif
CFLAGS  ?= -std=c11 -Wall -Wextra -Wpedantic $(OTIMIZA) -Iinclude
FONTES   = src/main.c src/aleatorio.c src/atuador.c src/carro.c src/cenario.c src/cli.c \
           src/config.c src/controlador.c src/display.c src/estado.c src/fila_eventos.c \
           src/gerador_carros.c src/logger.c src/seguranca.c src/sensor.c
CABECALHOS = $(wildcard include/*.h compat/*.h)
ALVOS    = semaforo semaforo_grafico

ifeq ($(OS),Windows_NT)
# funcoes POSIX que faltam no MinGW (rand_r), como no CMakeLists.txt
override CFLAGS += -include compat/win32_compat.h
EXE      = .exe
endif

.DEFAULT_GOAL := all
all: $(ALVOS)

semaforo: $(FONTES) $(CABECALHOS)
	$(CC) $(CFLAGS) -pthread $(FONTES) -o $@

ifeq ($(OS),Windows_NT)
# -static: o .exe nao depende das DLLs do MinGW
semaforo_grafico: $(FONTES) src/grafico.c $(CABECALHOS)
	$(CC) $(CFLAGS) -DSEMAFORO_GRAFICO -pthread -static -mwindows $(FONTES) src/grafico.c -o $@ -ld3d11 -ld3dcompiler -ldxguid
else
# precisa das bibliotecas de desenvolvimento do X11 e do OpenGL
semaforo_grafico: $(FONTES) src/grafico.c src/janela_x11.c $(CABECALHOS)
	$(CC) $(CFLAGS) -DSEMAFORO_GRAFICO -pthread $(FONTES) src/grafico.c src/janela_x11.c -o $@ -lGL -lX11 -lm
endif

run run_terminal: semaforo
	./semaforo$(EXE)

run_grafico: semaforo_grafico
	./semaforo_grafico$(EXE)

clean:
	rm -f semaforo semaforo.exe semaforo_grafico semaforo_grafico.exe

.PHONY: all run run_terminal run_grafico clean
