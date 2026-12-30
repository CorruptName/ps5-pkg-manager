#include "scan_path.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    const char *hidden[]={".game.pkg","/mnt/usb0/.trash/game.pkg","smb://192.168.0.103/PS5/.hidden/game.pkg","smb://nas.local/share/title/.file.pkg","PS5\\.hidden\\file.pkg","/mnt/.hidden",".hidden/subdir"};
    const char *shown[]={"smb://192.168.0.103/PS5/[[ VERIFIED ]]/Lies of P ~ v1.12.pkg","/mnt/usb0/Game.Name.pkg","PS5/DLC/Game 1.2.pkg","smb://nas.local/share/game.pkg",""};
    for(unsigned i=0;i<sizeof(hidden)/sizeof(*hidden);i++)assert(scan_path_hidden(hidden[i]));
    for(unsigned i=0;i<sizeof(shown)/sizeof(*shown);i++)assert(!scan_path_hidden(shown[i]));
    puts("Hidden path component exclusions passed");return 0;
}
