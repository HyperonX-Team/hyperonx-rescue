# Legacy Invoice Engine - inherited from a departed contractor (circa 2011)
# No tests. No docs. Good luck.

CC      = gcc
CFLAGS  = -O2 -Wall -std=c99
LDFLAGS =
TARGET  = invoice

SRCS = main.c invoice.c parser.c legacy_util.c report_module.c
OBJS = $(SRCS:.c=.o)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(OBJS) -o $(TARGET) $(LDFLAGS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(TARGET) $(OBJS)

.PHONY: all clean
