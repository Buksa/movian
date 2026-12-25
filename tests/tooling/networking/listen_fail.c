#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <netinet/in.h>
#include <sys/socket.h>

typedef int (*listen_fn)(int, int);

int
listen(int fd, int backlog)
{
  static listen_fn real_listen;
  if(real_listen == 0)
    real_listen = (listen_fn)dlsym(RTLD_NEXT, "listen");

  struct sockaddr_in addr;
  socklen_t len = sizeof(addr);
  if(getsockname(fd, (struct sockaddr *)&addr, &len) == 0 &&
     addr.sin_family == AF_INET && ntohs(addr.sin_port) == 42000) {
    errno = EADDRINUSE;
    return -1;
  }
  return real_listen(fd, backlog);
}
