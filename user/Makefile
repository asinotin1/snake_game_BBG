CC      := arm-linux-gnueabihf-gcc
CFLAGS  := -Wall -O2 -static

all: main

main: main.c
	$(CC) $(CFLAGS) -o main main.c

copy:
	scp main debian@192.168.7.2:/home/debian/

clean:
	rm -f main

.PHONY: all copy clean