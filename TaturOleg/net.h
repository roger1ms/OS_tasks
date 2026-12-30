#ifndef PROXY_NET_H
#define PROXY_NET_H

#include "http.h"
#include "target.h"

#include <netinet/in.h>

int set_timeouts(int fd);
int open_listener(const struct sockaddr_in *address);
int connect_origin(const Target *target);
enum relay_result upload_body(Input *source, int upstream, uint64_t length);

#endif
