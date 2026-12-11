#define _QNX_SOURCE
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <sys/socket.h>
int main(void){int s=socket(AF_INET,SOCK_STREAM,0);printf("TCP fd=%d errno=%d %s\n",s,errno,strerror(errno));s=socket(AF_INET,SOCK_DGRAM,0);printf("UDP fd=%d errno=%d %s\n",s,errno,strerror(errno));return 0;}
