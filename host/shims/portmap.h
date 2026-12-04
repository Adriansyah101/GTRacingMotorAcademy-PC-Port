#ifndef GT_PORTMAP_H
#define GT_PORTMAP_H

#include <stdint.h>

int portmap_open(uint16_t local_port, uint32_t *ext_ip_be, uint16_t *ext_port);
void portmap_close(void);
int portmap_addr_public(uint32_t ip_be);

#endif
