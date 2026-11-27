CC = gcc
CFLAGS = -Wall -Wextra -std=c11 -O2 -Iinclude
TARGET = sysguard
LOAD_TARGET = scripts/load_gen
SRCS = $(wildcard src/*.c)
OBJS = $(SRCS:.c=.o)

all: $(TARGET) $(LOAD_TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $(TARGET) $(OBJS)

$(LOAD_TARGET): scripts/load_generators.c
	$(CC) $(CFLAGS) -o $(LOAD_TARGET) scripts/load_generators.c

src/%.o: src/%.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f src/*.o $(TARGET) $(LOAD_TARGET)

.PHONY: all clean
