CFLAGS ?= -std=c11 -O2 -Wall -Wextra


.PHONY: all clean
all: proxy

proxy: proxy.c http.c net.c http.h net.h target.c target.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -pthread proxy.c http.c net.c target.c -o $@ $(LDLIBS)


clean:
	$(RM) proxy
