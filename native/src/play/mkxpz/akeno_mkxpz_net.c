/* Akeno Gaming Hub - name resolution for mkxp-z's HTTP binding (cpp-httplib) on the PS5.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The title's libc exports no getaddrinfo/getnameinfo. RGSS games do not need the network;
 * mkxp-z's HTTPLite.get/post then fail with an ordinary "host not found" instead of the link
 * failing. Local to the mkxp-z object (tools/mkxpz.sh localizes every symbol).
 */
#include <netdb.h>
#include <stddef.h>
#include <sys/socket.h>

int getaddrinfo(const char *node, const char *service, const struct addrinfo *hints, struct addrinfo **res)
{
    (void)node;
    (void)service;
    (void)hints;
    if (res)
        *res = NULL;
    return EAI_FAIL;
}

void freeaddrinfo(struct addrinfo *ai) { (void)ai; }

int getnameinfo(const struct sockaddr *sa, socklen_t salen, char *host, size_t hostlen, char *serv, size_t servlen,
                int flags)
{
    (void)sa;
    (void)salen;
    (void)host;
    (void)hostlen;
    (void)serv;
    (void)servlen;
    (void)flags;
    return EAI_FAIL;
}
