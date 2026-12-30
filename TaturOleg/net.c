#define _POSIX_C_SOURCE 200809L
#include "net.h"

#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

enum { SOCKET_TIMEOUT = 30 };

int set_timeouts(int fd) {
    const struct timeval timeout = {.tv_sec = SOCKET_TIMEOUT};
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0)
        return -1;
    return setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
}

int open_listener(const struct sockaddr_in *address) {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    if (fd < 0)
        return -1;
    if (bind(fd, (const struct sockaddr *)address, sizeof(*address)) == 0 &&
        listen(fd, SOMAXCONN) == 0)
        return fd;
    int error = errno;
    close(fd);
    errno = error;
    return -1;
}

int connect_origin(const Target *target) {
    struct addrinfo hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM,
                             .ai_flags = AI_NUMERICSERV};
    struct addrinfo *addresses;
    if (getaddrinfo(target->host, target->port, &hints, &addresses) != 0)
        return -1;

    int fd = -1;
    for (const struct addrinfo *address = addresses; address; address = address->ai_next) {
        fd = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (fd < 0)
            continue;
        if (set_timeouts(fd) == 0 && connect(fd, address->ai_addr, address->ai_addrlen) == 0)
            break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(addresses);
    return fd;
}

// RELAY_OK hands control to the response reader, including on an early reply.
enum relay_result upload_body(Input *source, int upstream, uint64_t length) {
    while (length != 0) {
        bool have_data = source->next < source->received;
        struct pollfd events[] = {
            {.fd = upstream, .events = POLLIN | (have_data ? POLLOUT : 0)},
            {.fd = have_data ? -1 : source->fd, .events = POLLIN}
        };
        int ready = poll(events, 2, SOCKET_TIMEOUT * 1000);
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            return RELAY_WRITE_ERROR;
        }
        if (ready == 0) {
            errno = EAGAIN;
            return have_data ? RELAY_WRITE_ERROR : RELAY_READ_ERROR;
        }
        if (events[0].revents & (POLLIN | POLLHUP | POLLERR))
            return RELAY_OK;
        if (events[0].revents & POLLNVAL)
            return RELAY_WRITE_ERROR;

        if (have_data && (events[0].revents & POLLOUT)) {
            size_t size = source->received - source->next;
            if (length < size)
                size = (size_t)length;
            ssize_t sent = send(upstream, source->buffer + source->next, size,
                                MSG_DONTWAIT | MSG_NOSIGNAL);
            if (sent > 0) {
                source->next += (size_t)sent;
                length -= (size_t)sent;
            } else if (sent == 0 ||
                       (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)) {
                // if we couldn’t send it, return RELAY_OK and try to read the server’s response
                return RELAY_OK;
            }
        } else if (!have_data && events[1].revents != 0) {
            size_t size = sizeof(source->buffer);
            if (length < size)
                size = (size_t)length;
            ssize_t received = recv(source->fd, source->buffer, size, MSG_DONTWAIT);
            if (received > 0) {
                source->next = 0;
                source->received = (size_t)received;
            } else if (received == 0) {
                errno = EPROTO;
                return RELAY_READ_ERROR;
            } else if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
                return RELAY_READ_ERROR;
            }
        }
    }
    return RELAY_OK;
}
