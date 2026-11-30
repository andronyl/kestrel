/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * Name resolution without a network: numeric addresses and "localhost"
 * resolve; everything else does not exist.
 */
#include <arpa/inet.h>
#include <netdb.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int h_errno;

static int port_of(const char *service, int flags, int *port)
{
	char *end;
	long v;

	*port = 0;
	if (!service)
		return 0;
	v = strtol(service, &end, 10);
	if (*service && !*end && v >= 0 && v <= 65535) {
		*port = v;
		return 0;
	}
	(void)flags;
	return EAI_SERVICE;	/* no services database */
}

static int add(struct addrinfo **list, int family, const void *addr,
    int port, const struct addrinfo *hints, const char *canon)
{
	struct addrinfo *ai = calloc(1, sizeof(*ai) +
	    sizeof(struct sockaddr_in6));
	if (!ai)
		return EAI_MEMORY;
	ai->ai_family = family;
	ai->ai_socktype = hints ? hints->ai_socktype : 0;
	ai->ai_protocol = hints ? hints->ai_protocol : 0;
	ai->ai_addr = (struct sockaddr *)(ai + 1);
	if (family == AF_INET) {
		struct sockaddr_in *s = (void *)ai->ai_addr;
		s->sin_family = AF_INET;
		s->sin_port = htons(port);
		memcpy(&s->sin_addr, addr, 4);
		ai->ai_addrlen = sizeof(*s);
	} else {
		struct sockaddr_in6 *s = (void *)ai->ai_addr;
		s->sin6_family = AF_INET6;
		s->sin6_port = htons(port);
		memcpy(&s->sin6_addr, addr, 16);
		ai->ai_addrlen = sizeof(*s);
	}
	if (canon && hints && (hints->ai_flags & AI_CANONNAME))
		ai->ai_canonname = strdup(canon);
	ai->ai_next = *list;
	*list = ai;
	return 0;
}

int getaddrinfo(const char *restrict node, const char *restrict service,
    const struct addrinfo *restrict hints, struct addrinfo **restrict res)
{
	int family = hints ? hints->ai_family : AF_UNSPEC;
	int flags = hints ? hints->ai_flags : 0;
	unsigned char a4[4], a6[16];
	struct addrinfo *list = NULL;
	int port, err;

	if (!node && !service)
		return EAI_NONAME;
	if (family != AF_UNSPEC && family != AF_INET && family != AF_INET6)
		return EAI_FAMILY;
	if ((err = port_of(service, flags, &port)) != 0)
		return err;

	if (!node || !strcmp(node, "localhost")) {
		/* The loopback, or with AI_PASSIVE the wildcard address. */
		bool any = !node && (flags & AI_PASSIVE);
		uint32_t v4 = htonl(any ? INADDR_ANY : INADDR_LOOPBACK);
		if (family != AF_INET && (err = add(&list, AF_INET6, any ?
		    &in6addr_any : &in6addr_loopback, port, hints, "localhost")))
			goto fail;
		if (family != AF_INET6 && (err = add(&list, AF_INET, &v4, port,
		    hints, "localhost")))
			goto fail;
	} else if (family != AF_INET6 && inet_pton(AF_INET, node, a4) == 1) {
		if ((err = add(&list, AF_INET, a4, port, hints, node)))
			goto fail;
	} else if (family != AF_INET && inet_pton(AF_INET6, node, a6) == 1) {
		if ((err = add(&list, AF_INET6, a6, port, hints, node)))
			goto fail;
	} else {
		return EAI_NONAME;
	}
	*res = list;
	return 0;
fail:
	freeaddrinfo(list);
	return err;
}

void freeaddrinfo(struct addrinfo *ai)
{
	while (ai) {
		struct addrinfo *next = ai->ai_next;
		free(ai->ai_canonname);
		free(ai);
		ai = next;
	}
}

const char *gai_strerror(int err)
{
	switch (err) {
	case EAI_BADFLAGS:	return "Invalid flags";
	case EAI_NONAME:	return "Name does not resolve";
	case EAI_AGAIN:		return "Temporary failure in name resolution";
	case EAI_FAIL:		return "Non-recoverable failure in name resolution";
	case EAI_FAMILY:	return "Address family not supported";
	case EAI_SOCKTYPE:	return "Socket type not supported";
	case EAI_SERVICE:	return "Service not available";
	case EAI_MEMORY:	return "Out of memory";
	case EAI_SYSTEM:	return "System error";
	case EAI_OVERFLOW:	return "Buffer overflow";
	default:		return "Unknown error";
	}
}

int getnameinfo(const struct sockaddr *restrict sa, socklen_t salen,
    char *restrict host, socklen_t hostlen, char *restrict serv,
    socklen_t servlen, int flags)
{
	int port;

	if (sa->sa_family == AF_INET && salen >= sizeof(struct sockaddr_in)) {
		const struct sockaddr_in *s = (const void *)sa;
		port = ntohs(s->sin_port);
		if (host && hostlen && !inet_ntop(AF_INET, &s->sin_addr, host,
		    hostlen))
			return EAI_OVERFLOW;
	} else if (sa->sa_family == AF_INET6 &&
	    salen >= sizeof(struct sockaddr_in6)) {
		const struct sockaddr_in6 *s = (const void *)sa;
		port = ntohs(s->sin6_port);
		if (host && hostlen && !inet_ntop(AF_INET6, &s->sin6_addr,
		    host, hostlen))
			return EAI_OVERFLOW;
	} else {
		return EAI_FAMILY;
	}
	if (host && hostlen && (flags & NI_NAMEREQD))
		return EAI_NONAME;
	if (serv && servlen &&
	    snprintf(serv, servlen, "%d", port) >= (int)servlen)
		return EAI_OVERFLOW;
	return 0;
}

struct hostent *gethostbyname(const char *name)
{
	static struct hostent h;
	static struct in_addr addr;
	static char *addrs[2], *aliases[1];
	static char namebuf[256];

	if (!strcmp(name, "localhost"))
		addr.s_addr = htonl(INADDR_LOOPBACK);
	else if (!inet_aton(name, &addr)) {
		h_errno = HOST_NOT_FOUND;
		return NULL;
	}
	snprintf(namebuf, sizeof(namebuf), "%s", name);
	addrs[0] = (char *)&addr;
	h.h_name = namebuf;
	h.h_aliases = aliases;
	h.h_addrtype = AF_INET;
	h.h_length = 4;
	h.h_addr_list = addrs;
	return &h;
}

struct hostent *gethostbyaddr(const void *addr, socklen_t len, int type)
{
	(void)addr, (void)len, (void)type;
	h_errno = HOST_NOT_FOUND;
	return NULL;
}

struct servent *getservbyname(const char *name, const char *proto)
{
	(void)name, (void)proto;
	return NULL;
}

struct servent *getservbyport(int port, const char *proto)
{
	(void)port, (void)proto;
	return NULL;
}

struct protoent *getprotobyname(const char *name)
{
	static char *none[1];
	static struct protoent tcp = { "tcp", none, 6 }, udp = { "udp", none, 17 };

	return !strcmp(name, "tcp") ? &tcp : !strcmp(name, "udp") ? &udp : NULL;
}

struct protoent *getprotobynumber(int proto)
{
	return proto == 6 ? getprotobyname("tcp") :
	    proto == 17 ? getprotobyname("udp") : NULL;
}

void endhostent(void) {}
void sethostent(int stayopen) { (void)stayopen; }
void endservent(void) {}
void setservent(int stayopen) { (void)stayopen; }
