# Makefile - Semaforo Inteligente
# Alvos de teste do modulo de simulacao (carro, gerador_carros, sensor, cenario).
# Uso (na raiz do projeto):  make teste   |   make teste-tsan   |   make teste-asan
CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Wpedantic -g -O1 -Iinclude -Itests
SRC      = src/carro.c src/sensor.c src/gerador_carros.c src/cenario.c
TESTSRC  = tests/teste_simulacao.c tests/stubs_Felipe.c

.DEFAULT_GOAL := teste

bin/teste_simulacao: $(SRC) $(TESTSRC) | bin
	$(CC) $(CFLAGS) -pthread $^ -o $@

bin/teste_simulacao_tsan: $(SRC) $(TESTSRC) | bin
	$(CC) $(CFLAGS) -fsanitize=thread -pthread $^ -o $@

bin/teste_simulacao_asan: $(SRC) $(TESTSRC) | bin
	$(CC) $(CFLAGS) -fsanitize=address,undefined -pthread $^ -o $@

bin:
	mkdir -p bin logs

teste: bin/teste_simulacao
	mkdir -p logs && ./bin/teste_simulacao logs/teste_simulacao.log tests/cenario_teste.txt

teste-tsan: bin/teste_simulacao_tsan
	mkdir -p logs && ./bin/teste_simulacao_tsan logs/teste_tsan.log tests/cenario_teste.txt

teste-asan: bin/teste_simulacao_asan
	mkdir -p logs && ./bin/teste_simulacao_asan logs/teste_asan.log tests/cenario_teste.txt

clean:
	rm -rf bin

.PHONY: teste teste-tsan teste-asan clean
