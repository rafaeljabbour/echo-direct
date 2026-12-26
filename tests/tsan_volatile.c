/* What GCC calls for a read or write of something volatile in a build for the thread checker (Makefile SAN_FLAGS; its library has none
 * of these).  Doing nothing leaves such a flag out of the race reports, and nothing else: it is no lock either, so data that
 * one thread hands to another by such a flag alone is reported still */
#define V(n) \
    void __tsan_volatile_read##n(void *p);  void __tsan_volatile_read##n(void *p) { (void)p; } \
    void __tsan_volatile_write##n(void *p); void __tsan_volatile_write##n(void *p) { (void)p; }
V(1) V(2) V(4) V(8) V(16)
