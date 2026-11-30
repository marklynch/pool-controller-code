/**
 * Mock lwip/sockets.h for host-based testing: the host's own socket headers
 * provide inet_pton and the address families.
 */

#ifndef LWIP_SOCKETS_H
#define LWIP_SOCKETS_H

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#endif // LWIP_SOCKETS_H
