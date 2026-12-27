/* Every name hassmic looks up is at this computer, on one port (LD_PRELOAD=build/onedoor.so, ONEDOOR=<port>): what it asks of the internet comes to the
 * test's own server instead, with the name and the path it was meant for, and hassmic itself knows no difference (tests/everyday.py).  An address in
 * numbers stays as it is, and so does a lookup that only asks whether something is one */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <netdb.h>
#include <stdlib.h>

int getaddrinfo(const char *node, const char *service, const struct addrinfo *hints, struct addrinfo **res)
{
    static int (*real)(const char *, const char *, const struct addrinfo *, struct addrinfo **);
    const struct addrinfo number = { .ai_flags = AI_NUMERICHOST }; struct addrinfo *a; const char *door = getenv("ONEDOOR");
    if (!real) real = (int (*)(const char *, const char *, const struct addrinfo *, struct addrinfo **))dlsym(RTLD_NEXT, "getaddrinfo");
    if (!door || !node || (hints && hints->ai_flags & AI_NUMERICHOST)) return real(node, service, hints, res);
    if (!real(node, NULL, &number, &a)) { freeaddrinfo(a); return real(node, service, hints, res); }
    return real("127.0.0.1", door, hints, res);
}
